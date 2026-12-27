#include "sheet.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <unordered_map>

#include "nodewise/quantity.hpp"

namespace nodewise::editor {

namespace {

constexpr std::size_t most_changes = 200;           // that can be taken back
constexpr std::size_t most_kept_symbols = 100'000;  // in all of the remembered drawings together
constexpr int farthest = 100'000;                   // coordinate

bool has_symbol(PartKind kind) {
    switch (kind) {
        case PartKind::voltage_controlled_voltage:
        case PartKind::voltage_controlled_current:
        case PartKind::current_controlled_current:
        case PartKind::current_controlled_voltage: return false;
        default: return true;
    }
}

bool are_neighbours(Point a, Point b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y) == 1; }

using Edge = std::pair<Point, Point>;
Edge edge_between(Point a, Point b) { return a < b ? Edge(a, b) : Edge(b, a); }

// The smallest number that makes a new name.
template <class IsUsed>
std::string free_name(const std::string& start, IsUsed is_used) {
    for (int number = 1;; ++number) {
        const std::string name = start + std::to_string(number);
        if (!is_used(name)) return name;
    }
}

double usual_value(PartKind kind) {
    switch (kind) {
        case PartKind::resistor: return 1000;
        case PartKind::capacitor: return 1e-6;
        case PartKind::inductor: return 1e-3;
        case PartKind::voltage_source: return 9;
        case PartKind::current_source: return 5e-3;
        default: return 0;
    }
}

}  // namespace

// ---- reading a circuit -------------------------------------------------------------------------------------------------

Sheet::Sheet(const Circuit& circuit) {
    if (circuit.parts().size() > most_symbols)
        throw Error(ErrorKind::limit_exceeded, "the editor shows at most " + std::to_string(most_symbols) + " parts, this circuit has " +
                                                   std::to_string(circuit.parts().size()));
    for (const Part& part : circuit.parts()) {
        if (!has_symbol(part.kind))
            throw Error(ErrorKind::unsuitable_part, "the editor has no symbol for " + part.name + "; it knows R C L W D V and I", {part.name});
    }
    drawing_.frame = circuit;
    drawing_.frame.clear_parts();
    if (use_positions(circuit)) return;
    was_arranged_ = true;
    arrange(circuit);
}

bool Sheet::use_positions(const Circuit& circuit) {
    Drawing drawing;
    std::set<Edge> taken;
    for (const Part& part : circuit.parts()) {
        if (!part.placement) return false;
        const Point first{part.placement->x1, part.placement->y1};
        const Point second{part.placement->x2, part.placement->y2};
        for (const int coordinate : {first.x, first.y, second.x, second.y}) {
            if (coordinate < -farthest || coordinate > farthest) return false;
        }
        if (first == second || !taken.insert(edge_between(first, second)).second) return false;
        for (const auto& [point, node] : {std::pair(first, part.first), std::pair(second, part.second)}) {
            const auto [entry, is_new] = drawing.nodes.emplace(point, node);
            if (!is_new && fold_node(entry->second) != fold_node(node)) return false;
        }
        drawing.symbols.push_back({part, first, second});
    }
    drawing_.symbols = std::move(drawing.symbols);
    drawing_.nodes = std::move(drawing.nodes);
    for (Symbol& symbol : drawing_.symbols) symbol.part.first = symbol.part.second = "";
    return true;
}

// Draws every part between neighbouring points: beside a point of one of its nodes if there is room, and otherwise in a
// free place, where the names of the nodes tell what it is connected to.
void Sheet::arrange(const Circuit& circuit) {
    const int widest = 6 + static_cast<int>(std::sqrt(2.0 * static_cast<double>(circuit.parts().size())));
    std::unordered_map<std::string, std::vector<Point>> points_of;
    std::set<Edge> taken;
    auto& nodes = drawing_.nodes;

    const auto draw = [&](const Part& part, Point first, Point second) {
        for (const auto& [point, node] : {std::pair(first, part.first), std::pair(second, part.second)}) {
            if (nodes.emplace(point, node).second) points_of[fold_node(node)].push_back(point);
        }
        taken.insert(edge_between(first, second));
        Symbol symbol{part, first, second};
        symbol.part.first = symbol.part.second = "";
        drawing_.symbols.push_back(std::move(symbol));
    };
    // A place for a part that begins at a known point. Its other end lies on a point of the right node or a new one.
    const auto find_place = [&](const std::string& from, const std::string& to) -> std::optional<Edge> {
        std::optional<Edge> new_point;
        const std::vector<Point>& known = points_of[fold_node(from)];
        const std::size_t oldest = known.size() > 50 ? known.size() - 50 : 0;  // the reference can have very many
        for (std::size_t i = oldest; i < known.size(); ++i) {
            const Point start = known[i];
            for (const auto& [dx, dy] : {std::pair(1, 0), std::pair(0, 1), std::pair(-1, 0), std::pair(0, -1)}) {
                const Point end{start.x + dx, start.y + dy};
                if (end.x < 0 || end.y < 0 || end.x > widest || taken.count(edge_between(start, end)) != 0) continue;
                const auto there = nodes.find(end);
                if (there != nodes.end() && fold_node(there->second) == fold_node(to)) return Edge(start, end);
                if (there == nodes.end() && !new_point) new_point = Edge(start, end);
            }
        }
        return new_point;
    };
    // The first place with no point nearby, from left to right and downwards. Places before the last one stay full.
    Point next;
    const auto find_free_place = [&]() -> Edge {
        for (;;) {
            const Point start = next;
            next = start.x + 5 <= widest ? Point{start.x + 4, start.y} : Point{0, start.y + 2};
            bool is_free = true;
            for (int x = start.x - 1; x <= start.x + 2; ++x) {
                for (int y = start.y - 1; y <= start.y + 1; ++y) is_free = is_free && nodes.count({x, y}) == 0;
            }
            if (is_free) return {start, {start.x + 1, start.y}};
        }
    };
    for (const Part& part : circuit.parts()) {
        if (const auto place = find_place(part.first, part.second)) {
            draw(part, place->first, place->second);
        } else if (const auto reverse = find_place(part.second, part.first)) {
            draw(part, reverse->second, reverse->first);
        } else {
            const Edge place = find_free_place();
            draw(part, place.first, place.second);
        }
    }
}

// ---- looking -----------------------------------------------------------------------------------------------------------

std::optional<std::size_t> Sheet::between(Point a, Point b) const {
    for (std::size_t i = 0; i < drawing_.symbols.size(); ++i) {
        if (edge_between(drawing_.symbols[i].first, drawing_.symbols[i].second) == edge_between(a, b)) return i;
    }
    return std::nullopt;
}

std::optional<std::string> Sheet::node_at(Point point) const {
    const auto found = drawing_.nodes.find(point);
    return found == drawing_.nodes.end() ? std::nullopt : std::optional<std::string>(found->second);
}

std::string Sheet::reference() const {
    for (const auto& [point, node] : drawing_.nodes) {
        if (is_reference(node)) return node;
    }
    for (const Symbol& symbol : drawing_.symbols) {
        if (symbol.part.kind == PartKind::voltage_source || symbol.part.kind == PartKind::current_source)
            return drawing_.nodes.at(symbol.second);
    }
    return {};
}

std::string Sheet::name_in_circuit(const std::string& node) const {
    return fold_node(node) == fold_node(reference()) ? "0" : node;
}

Circuit Sheet::circuit() const {
    Circuit circuit = drawing_.frame;
    circuit.clear_analyses();
    circuit.clear_outputs();
    const std::string reference = fold_node(this->reference());
    const auto name = [&](Point point) {
        const std::string& node = drawing_.nodes.at(point);
        return fold_node(node) == reference ? "0" : node;
    };
    for (const Symbol& symbol : drawing_.symbols) {
        Part part = symbol.part;
        part.first = name(symbol.first);
        part.second = name(symbol.second);
        part.placement = Placement{symbol.first.x, symbol.first.y, symbol.second.x, symbol.second.y};
        circuit.add(std::move(part));
    }
    // What asks for something that has been erased goes with it.
    const auto exists = [&](const DcSweep::Axis& axis) { return circuit.find(axis.part) != nullptr; };
    for (const Analysis& analysis : drawing_.frame.analyses()) {
        const auto* sweep = std::get_if<DcSweep>(&analysis);
        if (sweep == nullptr || (exists(sweep->inner) && (!sweep->outer || exists(*sweep->outer)))) circuit.add_analysis(analysis);
    }
    for (Quantity output : drawing_.frame.outputs()) {
        if (output.kind == Quantity::Kind::voltage && !reference.empty()) {
            for (std::string* node : {&output.first, &output.second}) {
                if (fold_node(*node) == reference) *node = "0";
            }
        }
        const auto known = [&](const std::string& node) { return is_reference(node) || circuit.find_node(node).has_value(); };
        const bool keep = output.kind == Quantity::Kind::voltage
                              ? known(output.first) && (output.second.empty() || known(output.second))
                              : circuit.find(output.first) != nullptr;
        if (keep) circuit.add_output(std::move(output));
    }
    return circuit;
}

// ---- changing ----------------------------------------------------------------------------------------------------------

// Makes a new drawing the current one, unless it breaks a rule for circuits: a voltage source, for example, cannot have
// both ends on one node.
std::string Sheet::commit(Drawing changed) {
    name_points(changed);
    std::swap(drawing_, changed);
    try {
        circuit().validate();
    } catch (const Error& error) {
        drawing_ = std::move(changed);
        return error.what();
    }
    past_.push_back(std::move(changed));
    while (past_.size() > most_changes || past_.size() * drawing_.symbols.size() > most_kept_symbols) past_.erase(past_.begin());
    future_.clear();
    return {};
}

std::string Sheet::can_lie(Point first, Point second, std::optional<std::size_t> except) const {
    for (const int coordinate : {first.x, first.y, second.x, second.y}) {
        if (coordinate < -farthest || coordinate > farthest) return "that is beyond the edge of the sheet";
    }
    const std::optional<std::size_t> other = between(first, second);
    if (other && other != except) return drawing_.symbols[*other].part.name + " is already in this place";
    return {};
}

// Gives names to new points and forgets the names of points without parts.
void Sheet::name_points(Drawing& drawing) {
    std::map<Point, std::string> nodes;
    std::vector<Point> without_name;
    for (const Symbol& symbol : drawing.symbols) {
        for (const Point point : {symbol.first, symbol.second}) {
            const auto old = drawing.nodes.find(point);
            if (old != drawing.nodes.end()) nodes.insert(*old);
            else without_name.push_back(point);
        }
    }
    std::set<std::string> used;
    for (const auto& [point, node] : nodes) used.insert(fold_node(node));
    for (const Point point : without_name) {
        if (nodes.count(point) != 0) continue;
        const std::string name = free_name("n", [&](const std::string& candidate) { return used.count(candidate) != 0; });
        used.insert(name);
        nodes.emplace(point, name);
    }
    drawing.nodes = std::move(nodes);
}

std::string Sheet::place(PartKind kind, Point first, Point second) {
    if (!has_symbol(kind)) return "there is no symbol for this kind of part";
    if (!are_neighbours(first, second)) return "a part goes from one point to a neighbouring one";
    if (std::string reason = can_lie(first, second, std::nullopt); !reason.empty()) return reason;
    if (drawing_.symbols.size() >= most_symbols) return "the sheet is full: " + std::to_string(most_symbols) + " parts";
    Symbol symbol;
    symbol.part.kind = kind;
    symbol.part.name = free_name(std::string(1, letter_of(kind)), [&](const std::string& candidate) {
        return std::any_of(drawing_.symbols.begin(), drawing_.symbols.end(),
                           [&](const Symbol& other) { return fold_name(other.part.name) == fold_name(candidate); });
    });
    if (kind == PartKind::voltage_source || kind == PartKind::current_source) symbol.part.source = usual_value(kind);
    else symbol.part.value = usual_value(kind);
    symbol.first = first;
    symbol.second = second;
    Drawing changed = drawing_;
    changed.symbols.push_back(std::move(symbol));
    return commit(std::move(changed));
}

std::string Sheet::erase(std::size_t symbol) {
    Drawing changed = drawing_;
    changed.symbols.erase(changed.symbols.begin() + static_cast<std::ptrdiff_t>(symbol));
    return commit(std::move(changed));
}

// Moves both ends. A point that belongs to this part alone takes its name along.
std::string Sheet::put(std::size_t index, Point first, Point second) {
    if (std::string reason = can_lie(first, second, index); !reason.empty()) return reason;
    Drawing changed = drawing_;
    Symbol& symbol = changed.symbols[index];
    const auto take_name = [&](Point point) -> std::string {
        for (std::size_t i = 0; i < changed.symbols.size(); ++i) {
            if (i != index && (changed.symbols[i].first == point || changed.symbols[i].second == point)) return {};
        }
        const auto node = changed.nodes.find(point);
        std::string name = std::move(node->second);
        changed.nodes.erase(node);
        return name;
    };
    const std::string first_name = take_name(symbol.first);
    const std::string second_name = take_name(symbol.second);
    symbol.first = first;
    symbol.second = second;
    if (!first_name.empty()) changed.nodes.emplace(first, first_name);
    if (!second_name.empty()) changed.nodes.emplace(second, second_name);
    return commit(std::move(changed));
}

std::string Sheet::move(std::size_t index, int dx, int dy) {
    if (dx == 0 && dy == 0) return {};
    const Symbol& symbol = drawing_.symbols[index];
    return put(index, {symbol.first.x + dx, symbol.first.y + dy}, {symbol.second.x + dx, symbol.second.y + dy});
}

std::string Sheet::rotate(std::size_t index) {
    const Symbol& symbol = drawing_.symbols[index];
    const int dx = symbol.second.x - symbol.first.x;
    const int dy = symbol.second.y - symbol.first.y;
    return put(index, symbol.first, {symbol.first.x - dy, symbol.first.y + dx});
}

std::string Sheet::flip(std::size_t index) {
    Drawing changed = drawing_;
    std::swap(changed.symbols[index].first, changed.symbols[index].second);
    return commit(std::move(changed));
}

std::string Sheet::set_value(std::size_t index, std::string_view text) {
    if (text.size() > longest_value) return "a value has at most " + std::to_string(longest_value) + " characters";
    Part part = drawing_.symbols[index].part;
    if (value_text(part).empty()) return std::string("a ") + name_of(part.kind) + " has no value to change";
    try {
        const double value = read_number(text).value;
        if (part.kind == PartKind::voltage_source || part.kind == PartKind::current_source) part.source.dc = value;
        else part.value = value;
    } catch (const Error& error) {
        return error.what();
    }
    Drawing changed = drawing_;
    changed.symbols[index].part = std::move(part);
    return commit(std::move(changed));  // which checks the value
}

std::string Sheet::set_reference(Point point) {
    const std::optional<std::string> chosen = node_at(point);
    if (!chosen) return "there is no part at this point";
    if (is_reference(*chosen)) return {};
    Drawing changed = drawing_;
    // The names change places, so that the old reference has a name again. Without a node 0 it had one all the time.
    const std::string old = reference();
    const auto renamed = [&](const std::string& node) -> std::string {
        if (is_reference(node)) return is_reference(old) ? *chosen : old;
        return fold_node(node) == fold_node(*chosen) ? "0" : node;
    };
    for (auto& [place, node] : changed.nodes) node = renamed(node);
    changed.frame.clear_outputs();
    for (Quantity output : drawing_.frame.outputs()) {
        if (output.kind == Quantity::Kind::voltage) {
            output.first = renamed(output.first);
            output.second = renamed(output.second.empty() ? "0" : output.second);
            if (is_reference(output.second)) output.second.clear();
        }
        changed.frame.add_output(std::move(output));
    }
    return commit(std::move(changed));
}

bool Sheet::undo() {
    if (past_.empty()) return false;
    future_.push_back(std::move(drawing_));
    drawing_ = std::move(past_.back());
    past_.pop_back();
    return true;
}

bool Sheet::redo() {
    if (future_.empty()) return false;
    past_.push_back(std::move(drawing_));
    drawing_ = std::move(future_.back());
    future_.pop_back();
    return true;
}

// ---- solving ----------------------------------------------------------------------------------------------------------

Answer solve(const Sheet& sheet) {
    Answer answer;
    if (sheet.symbols().empty()) return answer;
    try {
        answer.point = operating_point(sheet.circuit());
    } catch (const Error& error) {
        answer.error = error.what();
        answer.faulty = error.names();
    }
    return answer;
}

std::string value_text(const Part& part) {
    switch (part.kind) {
        case PartKind::resistor: return format_engineering(part.value, "ohm", 6);
        case PartKind::capacitor: return format_engineering(part.value, "F", 6);
        case PartKind::inductor: return format_engineering(part.value, "H", 6);
        case PartKind::voltage_source: return format_engineering(part.source.dc.value_or(0), "V", 6);
        case PartKind::current_source: return format_engineering(part.source.dc.value_or(0), "A", 6);
        default: return {};
    }
}

}  // namespace nodewise::editor
