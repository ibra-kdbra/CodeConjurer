#include "nodewise/circuit.hpp"

#include <algorithm>
#include <array>
#include <type_traits>
#include <unordered_set>

#include "rules.hpp"
#include "text.hpp"

namespace nodewise {

using detail::quote;
using detail::raise;
using detail::Violation;

bool is_circuit_fault(ErrorKind kind) noexcept { return kind >= ErrorKind::empty_circuit; }

namespace {

struct KindNames {
    PartKind kind;
    char letter;
    const char* name;
};
constexpr KindNames kind_names[] = {{PartKind::resistor, 'R', "resistor"},
                                    {PartKind::capacitor, 'C', "capacitor"},
                                    {PartKind::inductor, 'L', "inductor"},
                                    {PartKind::wire, 'W', "wire"},
                                    {PartKind::diode, 'D', "diode"},
                                    {PartKind::voltage_source, 'V', "voltage source"},
                                    {PartKind::current_source, 'I', "current source"},
                                    {PartKind::voltage_controlled_voltage, 'E', "voltage controlled voltage source"},
                                    {PartKind::voltage_controlled_current, 'G', "voltage controlled current source"},
                                    {PartKind::current_controlled_current, 'F', "current controlled current source"},
                                    {PartKind::current_controlled_voltage, 'H', "current controlled voltage source"}};

Part two_ends(PartKind kind, std::string name, std::string first, std::string second, double value = 0) {
    Part part;
    part.kind = kind;
    part.name = std::move(name);
    part.first = std::move(first);
    part.second = std::move(second);
    part.value = value;
    return part;
}

}  // namespace

char letter_of(PartKind kind) noexcept { return kind_names[static_cast<std::size_t>(kind)].letter; }
const char* name_of(PartKind kind) noexcept { return kind_names[static_cast<std::size_t>(kind)].name; }

std::optional<PartKind> kind_of_letter(char letter) noexcept {
    for (const KindNames& names : kind_names) {
        if (detail::lower(names.letter) == detail::lower(letter)) return names.kind;
    }
    return std::nullopt;
}

Part resistor(std::string name, std::string first, std::string second, double ohms) {
    return two_ends(PartKind::resistor, std::move(name), std::move(first), std::move(second), ohms);
}
Part capacitor(std::string name, std::string first, std::string second, double farads,
               std::optional<double> initial_voltage) {
    Part part = two_ends(PartKind::capacitor, std::move(name), std::move(first), std::move(second), farads);
    part.initial = initial_voltage;
    return part;
}
Part inductor(std::string name, std::string first, std::string second, double henries,
              std::optional<double> initial_current) {
    Part part = two_ends(PartKind::inductor, std::move(name), std::move(first), std::move(second), henries);
    part.initial = initial_current;
    return part;
}
Part wire(std::string name, std::string first, std::string second) {
    return two_ends(PartKind::wire, std::move(name), std::move(first), std::move(second));
}
Part diode(std::string name, std::string anode, std::string cathode, std::string model) {
    Part part = two_ends(PartKind::diode, std::move(name), std::move(anode), std::move(cathode));
    part.model = std::move(model);
    return part;
}
Part voltage_source(std::string name, std::string first, std::string second, Source source) {
    Part part = two_ends(PartKind::voltage_source, std::move(name), std::move(first), std::move(second));
    part.source = std::move(source);
    return part;
}
Part current_source(std::string name, std::string first, std::string second, Source source) {
    Part part = two_ends(PartKind::current_source, std::move(name), std::move(first), std::move(second));
    part.source = std::move(source);
    return part;
}
Part voltage_controlled_voltage(std::string name, std::string first, std::string second, std::string sense_first,
                                std::string sense_second, double gain) {
    Part part = two_ends(PartKind::voltage_controlled_voltage, std::move(name), std::move(first), std::move(second), gain);
    part.sense_first = std::move(sense_first);
    part.sense_second = std::move(sense_second);
    return part;
}
Part voltage_controlled_current(std::string name, std::string first, std::string second, std::string sense_first,
                                std::string sense_second, double siemens) {
    Part part = voltage_controlled_voltage(std::move(name), std::move(first), std::move(second), std::move(sense_first),
                                           std::move(sense_second), siemens);
    part.kind = PartKind::voltage_controlled_current;
    return part;
}
Part current_controlled_current(std::string name, std::string first, std::string second, std::string control,
                                double gain) {
    Part part = two_ends(PartKind::current_controlled_current, std::move(name), std::move(first), std::move(second), gain);
    part.control = std::move(control);
    return part;
}
Part current_controlled_voltage(std::string name, std::string first, std::string second, std::string control,
                                double ohms) {
    Part part = two_ends(PartKind::current_controlled_voltage, std::move(name), std::move(first), std::move(second), ohms);
    part.control = std::move(control);
    return part;
}

std::string Quantity::text() const {
    const char* letter = kind == Kind::voltage ? "v(" : (kind == Kind::current ? "i(" : "p(");
    return letter + first + (second.empty() ? "" : "," + second) + ")";
}

std::string fold_name(std::string_view name) {
    std::string folded(name);
    std::transform(folded.begin(), folded.end(), folded.begin(), detail::lower);
    return folded;
}

std::string fold_node(std::string_view name) {
    std::string folded = fold_name(name);
    return folded == "gnd" ? "0" : folded;
}

// ---- parts and nodes ---------------------------------------------------------------------------------------------

std::string Circuit::enter_node(const std::string& name) {
    const std::string folded = fold_node(name);
    NodeUse& node = nodes_[folded];
    if (node.uses++ == 0) node.spelling = folded == "0" ? folded : name;
    return node.spelling;
}

void Circuit::leave_node(const std::string& name) {
    const auto found = nodes_.find(fold_node(name));
    if (found != nodes_.end() && --found->second.uses == 0) nodes_.erase(found);
}

void Circuit::enter_nodes(Part& part) {
    part.first = enter_node(part.first);
    part.second = enter_node(part.second);
    if (part.sense_first.empty()) return;
    part.sense_first = enter_node(part.sense_first);
    part.sense_second = enter_node(part.sense_second);
}

void Circuit::leave_nodes(const Part& part) {
    leave_node(part.first);
    leave_node(part.second);
    if (part.sense_first.empty()) return;
    leave_node(part.sense_first);
    leave_node(part.sense_second);
}

namespace {

// Clears what does not belong to the kind, so that forgotten values cannot make two equal parts different.
void keep_what_counts(Part& part) {
    const PartKind kind = part.kind;
    const bool by_voltage = kind == PartKind::voltage_controlled_voltage || kind == PartKind::voltage_controlled_current;
    const bool by_current = kind == PartKind::current_controlled_current || kind == PartKind::current_controlled_voltage;
    const bool stores = kind == PartKind::capacitor || kind == PartKind::inductor;
    const bool source = kind == PartKind::voltage_source || kind == PartKind::current_source;
    if (!by_voltage) {
        part.sense_first.clear();
        part.sense_second.clear();
    }
    if (!by_current) part.control.clear();
    if (kind != PartKind::diode) part.model.clear();
    if (!by_voltage && !by_current && !stores && kind != PartKind::resistor) part.value = 0;
    if (!stores) part.initial.reset();
    if (!source) part.source = {};
}

}  // namespace

void Circuit::check(const Part& part) const {
    if (const auto fault = detail::check_part(part, options_.allow_negative_resistance)) raise(*fault);
}

Circuit& Circuit::add(Part part) {
    keep_what_counts(part);
    check(part);
    if (!part_index_.emplace(fold_name(part.name), parts_.size()).second)
        throw Error(ErrorKind::duplicate_name, "part name " + quote(part.name) + " is already used", {part.name});
    enter_nodes(part);
    parts_.push_back(std::move(part));
    return *this;
}

void Circuit::replace(std::string_view name, Part part) {
    const auto found = part_index_.find(fold_name(name));
    if (found == part_index_.end())
        throw Error(ErrorKind::unknown_name, "there is no part " + quote(name), {std::string(name)});
    keep_what_counts(part);
    check(part);
    const std::string folded = fold_name(part.name);
    const std::size_t position = found->second;
    if (folded != found->first) {
        if (!part_index_.emplace(folded, position).second)
            throw Error(ErrorKind::duplicate_name, "part name " + quote(part.name) + " is already used", {part.name});
        part_index_.erase(fold_name(name));
    }
    leave_nodes(parts_[position]);
    enter_nodes(part);
    parts_[position] = std::move(part);
}

void Circuit::remove(std::string_view name) {
    const auto found = part_index_.find(fold_name(name));
    if (found == part_index_.end())
        throw Error(ErrorKind::unknown_name, "there is no part " + quote(name), {std::string(name)});
    const std::size_t position = found->second;
    leave_nodes(parts_[position]);
    part_index_.erase(found);
    parts_.erase(parts_.begin() + static_cast<std::ptrdiff_t>(position));
    for (std::size_t i = position; i < parts_.size(); ++i) part_index_[fold_name(parts_[i].name)] = i;
}

void Circuit::clear_parts() {
    parts_.clear();
    part_index_.clear();
    nodes_.clear();
}

const Part* Circuit::find(std::string_view name) const {
    const auto found = part_index_.find(fold_name(name));
    return found == part_index_.end() ? nullptr : &parts_[found->second];
}

const Part& Circuit::part(std::string_view name) const {
    if (const Part* found = find(name)) return *found;
    throw Error(ErrorKind::unknown_name, "there is no part " + quote(name), {std::string(name)});
}

std::vector<std::string> Circuit::nodes() const {
    std::vector<std::string> names;
    names.reserve(nodes_.size());
    std::unordered_set<std::string_view> seen;  // the spelling is the same everywhere
    for (const Part& part : parts_) {
        for (const std::string* node : {&part.first, &part.second, &part.sense_first, &part.sense_second}) {
            if (!node->empty() && seen.insert(*node).second) names.push_back(*node);
        }
    }
    return names;
}

std::optional<std::string> Circuit::find_node(std::string_view name) const {
    const auto found = nodes_.find(fold_node(name));
    if (found == nodes_.end()) return std::nullopt;
    return found->second.spelling;
}

// ---- settings ----------------------------------------------------------------------------------------------------

void Circuit::set_title(std::string title) {
    const auto is_edge = [](char c) { return detail::is_blank(c); };
    title.erase(title.begin(), std::find_if_not(title.begin(), title.end(), is_edge));
    title.erase(std::find_if_not(title.rbegin(), title.rend(), is_edge).base(), title.end());
    if (const auto fault = detail::check_title(title)) raise(*fault);
    title_ = std::move(title);
}

void Circuit::add_model(DiodeModel model) {
    if (const auto fault = detail::check_model(model)) raise(*fault);
    if (find_model(model.name) != nullptr)
        throw Error(ErrorKind::duplicate_name, "model name " + quote(model.name) + " is already used", {model.name});
    models_.push_back(std::move(model));
}

const DiodeModel* Circuit::find_model(std::string_view name) const {
    const std::string folded = fold_name(name);
    const auto found = std::find_if(models_.begin(), models_.end(),
                                    [&](const DiodeModel& model) { return fold_name(model.name) == folded; });
    return found == models_.end() ? nullptr : &*found;
}

void Circuit::set_options(const SolverOptions& options) {
    if (const auto fault = detail::check_options(options)) raise(*fault);
    if (!options.allow_negative_resistance) {
        for (const Part& part : parts_) {
            if (part.kind == PartKind::resistor && part.value < 0)
                throw Error(ErrorKind::invalid_value,
                            "the negative resistance of " + part.name + " needs the option negr", {part.name});
        }
    }
    options_ = options;
}

void Circuit::set_temperature(double celsius) {
    if (const auto fault = detail::check_temperature(celsius)) raise(*fault);
    temperature_ = celsius;
}

void Circuit::add_analysis(Analysis analysis) { analyses_.push_back(std::move(analysis)); }
void Circuit::add_output(Quantity quantity) { outputs_.push_back(std::move(quantity)); }

void Circuit::validate() const {
    for (const Part& part : parts_) {
        if (const auto fault = detail::check_references(*this, part)) raise(*fault);
    }
    for (const Analysis& analysis : analyses_) {
        if (const auto fault = detail::check_analysis(*this, analysis)) raise(*fault);
    }
    for (const Quantity& quantity : outputs_) {
        if (const auto fault = detail::check_output(*this, quantity)) raise(*fault);
    }
}

// ---- equality ----------------------------------------------------------------------------------------------------

namespace {

bool same_name(const std::string& a, const std::string& b) { return fold_name(a) == fold_name(b); }
bool same_node(const std::string& a, const std::string& b) { return fold_node(a) == fold_node(b); }

bool same(const Waveform& a, const Waveform& b) {
    if (a.index() != b.index()) return false;
    return std::visit(
        [&](const auto& x) {
            using Wave = std::decay_t<decltype(x)>;
            const Wave& y = std::get<Wave>(b);
            if constexpr (std::is_same_v<Wave, SineWave>) {
                return x.offset == y.offset && x.amplitude == y.amplitude && x.frequency == y.frequency &&
                       x.delay == y.delay && x.damping == y.damping && x.phase == y.phase;
            } else if constexpr (std::is_same_v<Wave, PulseWave>) {
                return x.low == y.low && x.high == y.high && x.delay == y.delay && x.rise == y.rise &&
                       x.fall == y.fall && x.width == y.width && x.period == y.period;
            } else if constexpr (std::is_same_v<Wave, ExponentialWave>) {
                return x.low == y.low && x.high == y.high && x.rise_delay == y.rise_delay &&
                       x.rise_time == y.rise_time && x.fall_delay == y.fall_delay && x.fall_time == y.fall_time;
            } else if constexpr (std::is_same_v<Wave, PiecewiseLinearWave>) {
                return x.points == y.points;
            } else {
                return true;
            }
        },
        a);
}

bool same(const Part& a, const Part& b) {
    const auto place = [](const Placement& p) { return std::array<int, 4>{p.x1, p.y1, p.x2, p.y2}; };
    return a.kind == b.kind && same_name(a.name, b.name) && same_node(a.first, b.first) &&
           same_node(a.second, b.second) && same_node(a.sense_first, b.sense_first) &&
           same_node(a.sense_second, b.sense_second) && same_name(a.control, b.control) && same_name(a.model, b.model) &&
           a.value == b.value && a.initial == b.initial && a.source.dc == b.source.dc &&
           a.source.ac_magnitude == b.source.ac_magnitude && a.source.ac_phase == b.source.ac_phase &&
           same(a.source.waveform, b.source.waveform) && a.placement.has_value() == b.placement.has_value() &&
           (!a.placement || place(*a.placement) == place(*b.placement));
}

bool same(const DiodeModel& a, const DiodeModel& b) {
    return same_name(a.name, b.name) && a.saturation_current == b.saturation_current && a.emission == b.emission &&
           a.series_resistance == b.series_resistance && a.capacitance == b.capacitance &&
           a.breakdown_voltage == b.breakdown_voltage && a.breakdown_current == b.breakdown_current;
}

bool same(const SolverOptions& a, const SolverOptions& b) {
    return a.relative_tolerance == b.relative_tolerance && a.current_tolerance == b.current_tolerance &&
           a.voltage_tolerance == b.voltage_tolerance && a.junction_conductance == b.junction_conductance &&
           a.iteration_limit == b.iteration_limit && a.integration == b.integration &&
           a.allow_negative_resistance == b.allow_negative_resistance && a.largest_step == b.largest_step;
}

bool same(const DcSweep::Axis& a, const DcSweep::Axis& b) {
    return same_name(a.part, b.part) && a.start == b.start && a.stop == b.stop && a.step == b.step;
}

bool same(const Analysis& a, const Analysis& b) {
    if (a.index() != b.index()) return false;
    if (const auto* x = std::get_if<DcSweep>(&a)) {
        const auto& y = std::get<DcSweep>(b);
        return same(x->inner, y.inner) && x->outer.has_value() == y.outer.has_value() &&
               (!x->outer || same(*x->outer, *y.outer));
    }
    if (const auto* x = std::get_if<AcSweep>(&a)) {
        const auto& y = std::get<AcSweep>(b);
        return x->spacing == y.spacing && x->count == y.count && x->start == y.start && x->stop == y.stop;
    }
    if (const auto* x = std::get_if<TransientRun>(&a)) {
        const auto& y = std::get<TransientRun>(b);
        return x->step == y.step && x->stop == y.stop && x->start == y.start && x->use_initial == y.use_initial;
    }
    return true;
}

bool same(const Quantity& a, const Quantity& b) {
    if (a.kind != b.kind) return false;
    if (a.kind == Quantity::Kind::voltage) return same_node(a.first, b.first) && same_node(a.second, b.second);
    return same_name(a.first, b.first);
}

template <class Item>
bool same(const std::vector<Item>& a, const std::vector<Item>& b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](const Item& x, const Item& y) { return same(x, y); });
}

}  // namespace

bool operator==(const Circuit& a, const Circuit& b) {
    return a.title() == b.title() && a.temperature() == b.temperature() && same(a.options(), b.options()) &&
           same(a.models(), b.models()) && same(a.parts(), b.parts()) && same(a.analyses(), b.analyses()) &&
           same(a.outputs(), b.outputs());
}

}  // namespace nodewise
