#include "session.hpp"

#include <algorithm>
#include <cmath>

#include "layout.hpp"
#include "nodewise/netlist.hpp"
#include "nodewise/quantity.hpp"

namespace nodewise::editor {

namespace {

constexpr double usual_scale = 96;  // pixels between two grid points
constexpr double smallest_scale = 12;
constexpr double largest_scale = 240;
constexpr double point_reach = 0.2;  // how far from a point or a part it can be pointed at, in grid units
constexpr double part_reach = 0.28;

double distance_to(Spot spot, Point a, Point b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double along = std::clamp(((spot.x - a.x) * dx + (spot.y - a.y) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
    return std::hypot(spot.x - a.x - along * dx, spot.y - a.y - along * dy);
}

std::size_t characters(std::string_view text) {
    return static_cast<std::size_t>(std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xc0) != 0x80; }));
}

}  // namespace

Session::Session(int width, int height) : width_(width), height_(height) {
    refresh();
    saved_netlist_ = netlist_;
    fit();
}

// ---- from pixels to the sheet and back ---------------------------------------------------------------------------------

Spot Session::spot_of(Point point) const { return {origin_.x + point.x * scale_, origin_.y + point.y * scale_}; }
Spot Session::on_sheet(Spot spot) const { return {(spot.x - origin_.x) / scale_, (spot.y - origin_.y) / scale_}; }

Spot Session::tool_spot(Tool tool) const {
    return {layout::strip_width / 2.0, layout::tool_height * (static_cast<int>(tool) + 0.5)};
}

void Session::resize(int width, int height) {
    width_ = width;
    height_ = height;
}

// Shows the whole drawing.
void Session::fit() {
    double left = 0;
    double top = 0;
    double right = 0;
    double bottom = 0;
    const auto& nodes = sheet_.nodes();
    if (!nodes.empty()) {
        left = right = nodes.begin()->first.x;
        top = bottom = nodes.begin()->first.y;
    }
    for (const auto& [point, node] : nodes) {
        left = std::min<double>(left, point.x);
        right = std::max<double>(right, point.x);
        top = std::min<double>(top, point.y);
        bottom = std::max<double>(bottom, point.y);
    }
    const double width = std::max(1.0, width_ - 1.0 * layout::strip_width);
    const double height = std::max(1.0, height_ - 1.0 * layout::panel_height);
    // Two units more than the drawing, so that the lettering at its edges has room.
    scale_ = std::clamp(std::min(width / (right - left + 2), height / (bottom - top + 2)), smallest_scale, usual_scale * 1.25);
    if (nodes.empty()) scale_ = usual_scale;
    origin_ = {layout::strip_width + width / 2 - (left + right) / 2 * scale_, height / 2 - (top + bottom) / 2 * scale_};
}

void Session::zoom(Spot spot, double factor) {
    const Spot fixed = on_sheet(spot);
    scale_ = std::clamp(scale_ * factor, smallest_scale, largest_scale);
    origin_ = {spot.x - fixed.x * scale_, spot.y - fixed.y * scale_};
}

Session::Target Session::target_at(Spot spot) const {
    Target target;
    if (spot.x < layout::strip_width || spot.y >= height_ - layout::panel_height || spot.y < 0 || spot.x >= width_) return target;
    const Spot there = on_sheet(spot);
    const Point nearest{static_cast<int>(std::lround(there.x)), static_cast<int>(std::lround(there.y))};
    if (std::hypot(there.x - nearest.x, there.y - nearest.y) < point_reach && sheet_.node_at(nearest)) {
        target.point = nearest;
        return target;
    }
    double best = part_reach;
    const auto& symbols = sheet_.symbols();
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        const double distance = distance_to(there, symbols[i].first, symbols[i].second);
        if (distance >= best) continue;
        best = distance;
        target.symbol = i;
    }
    return target;
}

Session::Target Session::focus() const {
    if (!drag_) {
        if (const Target pointed = target_at(pointer_)) return pointed;
    }
    return selection_;
}

// ---- pointer -----------------------------------------------------------------------------------------------------------

void Session::pointer_moves(Spot spot) {
    pointer_ = spot;
    if (!drag_ || drag_->kind != Drag::Kind::pan) return;
    origin_.x += spot.x - drag_->last.x;
    origin_.y += spot.y - drag_->last.y;
    drag_->last = spot;
}

void Session::button_down(Spot spot, Button button) {
    pointer_ = spot;
    if (drag_ || entry_) return;
    warned_about_changes_ = false;
    if (spot.x < layout::strip_width) {
        const int index = static_cast<int>(std::floor(spot.y / layout::tool_height));
        if (button == Button::left && index >= 0 && index < tool_count) tool_ = static_cast<Tool>(index);
        return;
    }
    if (spot.y >= height_ - layout::panel_height) return;
    Drag drag;
    drag.button = button;
    drag.last = spot;
    drag.grabbed = on_sheet(spot);
    const Target target = target_at(spot);
    if (button == Button::right) {
        drag_ = drag;
    } else if (tool_ == Tool::select) {
        selection_ = target;
        if (target.symbol) {
            drag.kind = Drag::Kind::move;
            drag.symbol = *target.symbol;
        }
        if (!target.point) drag_ = drag;
    } else if (tool_ == Tool::erase) {
        if (target.symbol) act(sheet_.erase(*target.symbol));
    } else {
        drag.kind = Drag::Kind::place;
        drag.from = {static_cast<int>(std::lround(drag.grabbed.x)), static_cast<int>(std::lround(drag.grabbed.y))};
        drag_ = drag;
    }
}

// The neighbour of the first point that the pointer is dragged to.
std::optional<Point> Session::place_target() const {
    const Spot there = on_sheet(pointer_);
    const double dx = there.x - drag_->from.x;
    const double dy = there.y - drag_->from.y;
    if (std::max(std::fabs(dx), std::fabs(dy)) < 0.5) return std::nullopt;
    if (std::fabs(dx) >= std::fabs(dy)) return Point{drag_->from.x + (dx > 0 ? 1 : -1), drag_->from.y};
    return Point{drag_->from.x, drag_->from.y + (dy > 0 ? 1 : -1)};
}

Point Session::move_distance() const {
    const Spot there = on_sheet(pointer_);
    return {static_cast<int>(std::lround(there.x - drag_->grabbed.x)), static_cast<int>(std::lround(there.y - drag_->grabbed.y))};
}

void Session::button_up(Spot spot, Button button) {
    pointer_moves(spot);
    if (!drag_ || drag_->button != button) return;
    const std::optional<Point> target = drag_->kind == Drag::Kind::place ? place_target() : std::nullopt;
    const Point distance = move_distance();
    const Drag drag = *drag_;
    drag_.reset();
    if (drag.kind == Drag::Kind::move && distance != Point{}) act(sheet_.move(drag.symbol, distance.x, distance.y));
    if (drag.kind != Drag::Kind::place) return;
    if (!target) {
        report("press on a point and drag to its neighbour", false);
        return;
    }
    const std::string refusal = sheet_.place(layout::kind_of(tool_), drag.from, *target);
    act(refusal);
    if (refusal.empty()) selection_ = {sheet_.symbols().size() - 1, std::nullopt};
}

void Session::wheel(Spot spot, int steps) {
    if (spot.x >= layout::strip_width && !drag_) zoom(spot, std::pow(1.15, std::clamp(steps, -10, 10)));
}

// ---- keys --------------------------------------------------------------------------------------------------------------

void Session::press(Key key) {
    if (entry_) {
        if (key == Key::enter) finish_entry();
        if (key == Key::escape) entry_.reset();
        if (key == Key::backspace) {
            while (entry_->text.size() > 1 && (entry_->text.back() & 0xc0) == 0x80) entry_->text.pop_back();
            if (!entry_->text.empty()) entry_->text.pop_back();
            entry_->refusal.clear();
            entry_->is_cut = false;
        }
        return;
    }
    if (key == Key::escape) {
        drag_.reset();
        selection_ = {};
        message_.clear();
        return;
    }
    if (drag_) return;  // a part must not disappear while it is held
    if (key != Key::open) warned_about_changes_ = false;
    switch (key) {
        case Key::enter: ask_for_value(); break;
        case Key::remove:
        case Key::backspace: change_selected(&Sheet::erase); break;
        case Key::fit: fit(); break;
        case Key::undo:
        case Key::redo:
            if (key == Key::undo ? sheet_.undo() : sheet_.redo()) act("");
            else report(key == Key::undo ? "there is nothing to take back" : "there is nothing to repeat", false);
            break;
        case Key::open:
            if (may_close()) ask_for_path(false);
            break;
        case Key::save:
            if (path_.empty()) ask_for_path(true);
            else request_ = FileRequest{true, path_};
            break;
        case Key::save_as: ask_for_path(true); break;
        case Key::escape: break;
    }
}

void Session::type(std::string_view text) {
    if (!entry_) {
        for (const char c : text) command(c);
        return;
    }
    if (std::any_of(text.begin(), text.end(), [](char c) { return (c >= 0 && c < 32) || c == 127; })) return;
    // Nothing may follow the gap, and Enter does not accept the text: a number or a file name without its end is another
    // one than the user typed. Backspace shows that the user has seen it.
    if (entry_->is_cut) return;
    const bool is_value = entry_->purpose == Entry::Purpose::value;
    const std::size_t most = is_value ? longest_value : longest_path;
    if (characters(entry_->text) + characters(text) > most) {
        entry_->is_cut = true;
        entry_->refusal = "at most " + std::to_string(most) + " characters, the rest is missing; Backspace to correct it, Esc to leave";
        return;
    }
    entry_->text += text;
    entry_->refusal.clear();
}

void Session::command(char letter) {
    if (drag_) return;
    warned_about_changes_ = false;
    for (int i = 0; i < tool_count; ++i) {
        if (fold_name(std::string(1, letter)) == fold_name(std::string(1, layout::tools[i].key))) tool_ = static_cast<Tool>(i);
    }
    const Spot middle{(layout::strip_width + width_) / 2.0, (height_ - layout::panel_height) / 2.0};
    switch (letter) {
        case 't':
        case 'T': change_selected(&Sheet::rotate); break;
        case 'f':
        case 'F': change_selected(&Sheet::flip); break;
        case 'g':
        case 'G':
            if (const Target target = focus(); target.point) act(sheet_.set_reference(*target.point));
            else report("point at the place that is to be the reference, then press G", false);
            break;
        case '+': zoom(middle, 1.25); break;
        case '-': zoom(middle, 0.8); break;
        default: break;
    }
}

void Session::change_selected(std::string (Sheet::*change)(std::size_t)) {
    if (!selection_.symbol) {
        report("select a part first", false);
        return;
    }
    act((sheet_.*change)(*selection_.symbol));
}

void Session::ask_for_value() {
    if (!selection_.symbol) {
        report("select a part first", false);
        return;
    }
    const Part& part = sheet_.symbols()[*selection_.symbol].part;
    const std::string old = value_text(part);
    if (old.empty()) {
        report(std::string("a ") + name_of(part.kind) + " has no value to change", false);
        return;
    }
    entry_ = Entry{Entry::Purpose::value, "value of " + part.name + ", now " + old + ": ", "", "", *selection_.symbol};
}

void Session::ask_for_path(bool save) {
    entry_ = Entry{save ? Entry::Purpose::save : Entry::Purpose::open, save ? "save as: " : "open: ", save ? path_ : "", "", 0};
}

void Session::finish_entry() {
    if (entry_->is_cut) return;  // the refusal stays
    if (entry_->text.empty()) {
        entry_->refusal = "nothing was typed in; Esc leaves everything as it is";
        return;
    }
    if (entry_->purpose == Entry::Purpose::value) {
        const std::string refusal = sheet_.set_value(entry_->symbol, entry_->text);
        if (refusal.empty()) {
            entry_.reset();
            act("");
        } else {
            entry_->refusal = refusal;
        }
        return;
    }
    const bool save = entry_->purpose == Entry::Purpose::save;
    const std::string path = entry_->text;
    entry_.reset();
    request_ = FileRequest{save, path};
}

// ---- changes ----------------------------------------------------------------------------------------------------------

void Session::act(const std::string& refusal) {
    if (!refusal.empty()) {
        report(refusal, true);
        return;
    }
    message_.clear();
    warned_about_changes_ = false;
    refresh();
}

void Session::refresh() {
    answer_ = solve(sheet_);
    netlist_ = write_netlist(sheet_.circuit());
    if (selection_.symbol && *selection_.symbol >= sheet_.symbols().size()) selection_ = {};
    if (selection_.point && !sheet_.node_at(*selection_.point)) selection_ = {};
}

void Session::report(std::string text, bool is_error) {
    message_ = std::move(text);
    message_is_error_ = is_error;
}

bool Session::may_close() {
    if (!has_changes() || warned_about_changes_) return true;
    entry_.reset();  // it would hide the question
    warned_about_changes_ = true;
    report("there are unsaved changes: Ctrl+S saves them, the same again drops them", true);
    return false;
}

// ---- files -------------------------------------------------------------------------------------------------------------

void Session::drop_file(const std::string& path) {
    if (may_close()) request_ = FileRequest{false, path};
}

std::optional<Session::FileRequest> Session::take_request() {
    std::optional<FileRequest> request = std::move(request_);
    request_.reset();
    return request;
}

bool Session::open(const std::string& path, std::string_view netlist) {
    ReadResult result = read_netlist(netlist);
    if (!result.circuit) {
        const auto error = std::find_if(result.messages.begin(), result.messages.end(), [](const Message& m) { return !m.is_warning; });
        report(path + (error->line > 0 ? ", line " + std::to_string(error->line) : "") + ": " + error->text, true);
        return false;
    }
    try {
        show(Sheet(*result.circuit), path);
    } catch (const Error& error) {
        report(path + ": " + error.what(), true);
        return false;
    }
    return true;
}

void Session::show(Sheet sheet, const std::string& path) {
    sheet_ = std::move(sheet);
    path_ = path;
    selection_ = {};
    drag_.reset();
    entry_.reset();
    warned_about_changes_ = false;
    refresh();
    saved_netlist_ = netlist_;
    fit();
    report(path + (sheet_.was_arranged() ? ": the parts have no usable positions and were arranged" : ""), false);
}

void Session::saved(const std::string& path) {
    path_ = path;
    saved_netlist_ = netlist_;
    warned_about_changes_ = false;
    report("saved " + path, false);
}

// ---- texts -------------------------------------------------------------------------------------------------------------

std::string Session::status() const {
    if (!entry_) return message_;
    return entry_->label + entry_->text + "_" + (entry_->refusal.empty() ? "" : "   (" + entry_->refusal + ")");
}

std::string Session::focus_text() const {
    const Target target = focus();
    const auto& point = answer_.point;
    if (target.point) {
        const std::string node = *sheet_.node_at(*target.point);
        const std::string name = sheet_.name_in_circuit(node);
        return "node " + node + (point ? "   " + format_engineering(point->voltage(name), "V", 6) : "") +
               (name == "0" ? "   reference" : "");
    }
    if (!target.symbol) return {};
    const Symbol& symbol = sheet_.symbols()[*target.symbol];
    const Part& part = symbol.part;
    std::string text = part.name + "   " + name_of(part.kind);
    if (const std::string value = value_text(part); !value.empty()) text += " " + value;
    text += "   " + *sheet_.node_at(symbol.first) + " > " + *sheet_.node_at(symbol.second);
    if (point) {
        const PartResult& result = point->part_result(part.name);
        text += "   V " + format_engineering(result.voltage, "V", 6) + "   I " + format_engineering(result.current, "A", 6) +
                "   P " + format_engineering(result.power, "W", 6);
    }
    return text;
}

}  // namespace nodewise::editor
