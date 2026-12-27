#include "rules.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "nodewise/quantity.hpp"
#include "text.hpp"

namespace nodewise::detail {

namespace {

std::string got(double value) { return ", got " + write_number(value); }

bool controls_by_voltage(PartKind kind) {
    return kind == PartKind::voltage_controlled_voltage || kind == PartKind::voltage_controlled_current;
}
bool controls_by_current(PartKind kind) {
    return kind == PartKind::current_controlled_current || kind == PartKind::current_controlled_voltage;
}

// The parameters of a waveform in the order of the netlist, with their rules.
struct Parameter {
    const char* name;
    double value;
    enum { any, not_negative, positive } rule;
};

std::vector<Parameter> parameters_of(const Waveform& waveform) {
    return std::visit(
        [](const auto& wave) -> std::vector<Parameter> {
            using Wave = std::decay_t<decltype(wave)>;
            if constexpr (std::is_same_v<Wave, SineWave>) {
                return {{"offset", wave.offset, Parameter::any},
                        {"amplitude", wave.amplitude, Parameter::any},
                        {"frequency", wave.frequency, Parameter::positive},
                        {"delay", wave.delay, Parameter::not_negative},
                        {"damping", wave.damping, Parameter::not_negative},
                        {"phase", wave.phase, Parameter::any}};
            } else if constexpr (std::is_same_v<Wave, PulseWave>) {
                return {{"low value", wave.low, Parameter::any},
                        {"high value", wave.high, Parameter::any},
                        {"delay", wave.delay, Parameter::not_negative},
                        {"rise time", wave.rise, Parameter::not_negative},
                        {"fall time", wave.fall, Parameter::not_negative},
                        {"width", wave.width.value_or(0), Parameter::not_negative},
                        {"period", wave.period.value_or(1), Parameter::positive}};
            } else if constexpr (std::is_same_v<Wave, ExponentialWave>) {
                return {{"low value", wave.low, Parameter::any},
                        {"high value", wave.high, Parameter::any},
                        {"first delay", wave.rise_delay, Parameter::not_negative},
                        {"first time constant", wave.rise_time, Parameter::not_negative},
                        {"second delay", wave.fall_delay.value_or(0), Parameter::not_negative},
                        {"second time constant", wave.fall_time.value_or(1), Parameter::positive}};
            } else {
                return {};
            }
        },
        waveform);
}

std::optional<PartViolation> check_waveform(const Part& part) {
    const auto violation = [&](std::size_t index, const std::string& text) {
        return PartViolation{{ErrorKind::invalid_value, text, {part.name}}, PartField::waveform, index};
    };
    const std::vector<Parameter> parameters = parameters_of(part.source.waveform);
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        const Parameter& parameter = parameters[i];
        if (!std::isfinite(parameter.value))
            return violation(i, std::string(parameter.name) + " must be a finite number");
        if (parameter.rule == Parameter::positive && parameter.value <= 0)
            return violation(i, std::string(parameter.name) + " must be greater than 0" + got(parameter.value));
        if (parameter.rule == Parameter::not_negative && parameter.value < 0)
            return violation(i, std::string(parameter.name) + " must not be negative" + got(parameter.value));
    }
    if (const auto* pulse = std::get_if<PulseWave>(&part.source.waveform)) {
        if (pulse->period && !pulse->width) return violation(5, "a pulse with a period needs a width");
        const double needed = pulse->rise + pulse->fall + pulse->width.value_or(0);
        if (pulse->period && needed > *pulse->period * (1 + 1e-12))
            return violation(6, "period must not be shorter than rise, width and fall together, " +
                                    write_number(needed) + " s" + got(*pulse->period));
    }
    if (const auto* wave = std::get_if<ExponentialWave>(&part.source.waveform)) {
        if (wave->fall_time && !wave->fall_delay) return violation(4, "a second time constant needs a second delay");
        if (wave->fall_delay && *wave->fall_delay < wave->rise_delay)
            return violation(4, "second delay must not be before the first one" + got(*wave->fall_delay));
    }
    if (const auto* list = std::get_if<PiecewiseLinearWave>(&part.source.waveform)) {
        if (list->points.empty()) return violation(0, "pwl needs at least one pair of time and value");
        for (std::size_t i = 0; i < list->points.size(); ++i) {
            const auto [time, value] = list->points[i];
            if (!std::isfinite(time) || time < 0)
                return violation(2 * i, "pwl times must not be negative" + got(time));
            if (!std::isfinite(value)) return violation(2 * i + 1, "pwl values must be finite numbers");
            if (i > 0 && time <= list->points[i - 1].first)
                return violation(2 * i, "pwl times must increase" + got(time) + " after " +
                                            write_number(list->points[i - 1].first));
        }
    }
    return std::nullopt;
}

bool is_silent(const Source& source) {
    if (source.dc.value_or(0) != 0 || source.ac_magnitude != 0) return false;
    if (std::holds_alternative<std::monostate>(source.waveform)) return true;
    return false;
}

std::optional<PartViolation> check_source(const Part& part) {
    const auto violation = [&](PartField field, const char* text) {
        return PartViolation{{ErrorKind::invalid_value, text, {part.name}}, field};
    };
    if (part.source.dc && !std::isfinite(*part.source.dc))
        return violation(PartField::dc, "the value of a source must be a finite number");
    if (!std::isfinite(part.source.ac_magnitude))
        return violation(PartField::ac_magnitude, "the ac magnitude must be a finite number");
    if (!std::isfinite(part.source.ac_phase))
        return violation(PartField::ac_phase, "the ac phase must be a finite number");
    return check_waveform(part);
}

const char* value_name(PartKind kind) {
    switch (kind) {
        case PartKind::resistor: return "resistance";
        case PartKind::capacitor: return "capacitance";
        case PartKind::inductor: return "inductance";
        default: return "gain";
    }
}

}  // namespace

std::optional<std::string> name_fault(const std::string& name) {
    if (name.empty()) return "a name is missing";
    if (name.size() > longest_name)
        return "the name " + quote(name) + " is longer than " + std::to_string(longest_name) + " characters";
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (is_name_character(name[i])) continue;
        const std::size_t length = std::max<std::size_t>(1, character_length(std::string_view(name).substr(i)));
        return "the name " + quote(name) + " contains " + quote(name.substr(i, length)) +
               "; allowed are letters, digits and _ + - . : / $ [ ]";
    }
    return std::nullopt;
}

std::optional<PartViolation> check_part(const Part& part, bool allow_negative_resistance) {
    const auto bad_name = [&](PartField field, const std::string& name) -> std::optional<PartViolation> {
        if (const auto fault = name_fault(name))
            return PartViolation{{ErrorKind::invalid_name, *fault, {name}}, field};
        return std::nullopt;
    };
    if (auto fault = bad_name(PartField::name, part.name)) return fault;
    if (kind_of_letter(part.name[0]) != part.kind)
        return PartViolation{{ErrorKind::invalid_name,
                              std::string("the name of a ") + name_of(part.kind) + " must begin with " +
                                  letter_of(part.kind) + ", got " + quote(part.name),
                              {part.name}},
                             PartField::name};
    if (auto fault = bad_name(PartField::first, part.first)) return fault;
    if (auto fault = bad_name(PartField::second, part.second)) return fault;
    if (controls_by_voltage(part.kind)) {
        if (auto fault = bad_name(PartField::sense_first, part.sense_first)) return fault;
        if (auto fault = bad_name(PartField::sense_second, part.sense_second)) return fault;
    }
    if (controls_by_current(part.kind)) {
        if (auto fault = bad_name(PartField::control, part.control)) return fault;
    }

    const auto bad_value = [&](PartField field, const std::string& text) {
        return PartViolation{{ErrorKind::invalid_value, text, {part.name}}, field};
    };
    const std::string what = value_name(part.kind);
    const bool same_ends = fold_node(part.first) == fold_node(part.second);
    switch (part.kind) {
        case PartKind::resistor:
            if (part.value == 0)
                return bad_value(PartField::value, "resistance must be greater than 0, got 0; use a part W for an ideal wire");
            if (std::isfinite(part.value) && (part.value > 0 || allow_negative_resistance)) return std::nullopt;
            return bad_value(PartField::value, "resistance must be greater than 0" + got(part.value));
        case PartKind::capacitor:
        case PartKind::inductor:
            if (!std::isfinite(part.value) || part.value <= 0)
                return bad_value(PartField::value, what + " must be greater than 0" + got(part.value));
            if (part.initial && !std::isfinite(*part.initial))
                return bad_value(PartField::initial, "the initial value must be a finite number");
            return std::nullopt;
        case PartKind::wire: return std::nullopt;
        case PartKind::diode:
            return part.model.empty() ? std::nullopt : bad_name(PartField::model, part.model);
        case PartKind::voltage_source:
        case PartKind::current_source:
            if (auto fault = check_source(part)) return fault;
            if (part.kind == PartKind::voltage_source && same_ends && !is_silent(part.source))
                return bad_value(PartField::second, "both ends of " + part.name + " are on node " + quote(part.first) +
                                                        ", which leaves no room for its voltage");
            return std::nullopt;
        case PartKind::voltage_controlled_voltage:
        case PartKind::voltage_controlled_current:
        case PartKind::current_controlled_current:
        case PartKind::current_controlled_voltage:
            if (!std::isfinite(part.value)) return bad_value(PartField::value, "the gain must be a finite number");
            if (part.kind == PartKind::voltage_controlled_voltage && same_ends && part.value != 0)
                return bad_value(PartField::second, "both ends of " + part.name + " are on node " + quote(part.first) +
                                                        ", which leaves no room for its voltage");
            return std::nullopt;
    }
    return std::nullopt;
}

std::string idle_part_warning(const Part& part) {
    if (fold_node(part.first) != fold_node(part.second)) return {};
    return "both ends of " + part.name + " are on node " + quote(part.first);
}

std::optional<Violation> check_model(const DiodeModel& model) {
    if (const auto fault = name_fault(model.name)) return Violation{ErrorKind::invalid_name, *fault, {model.name}};
    const struct {
        const char* key;
        double value;
        bool zero_allowed;
    } rules[] = {{"is", model.saturation_current, false}, {"n", model.emission, false},
                 {"rs", model.series_resistance, true},   {"cjo", model.capacitance, true},
                 {"bv", model.breakdown_voltage.value_or(1), false}, {"ibv", model.breakdown_current, false}};
    for (const auto& rule : rules) {
        if (std::isfinite(rule.value) && (rule.value > 0 || (rule.zero_allowed && rule.value == 0))) continue;
        return Violation{ErrorKind::invalid_value,
                         std::string(rule.key) + (rule.zero_allowed ? " must not be negative" : " must be greater than 0") +
                             got(rule.value),
                         {model.name}};
    }
    return std::nullopt;
}

std::optional<Violation> check_options(const SolverOptions& options) {
    const auto violation = [](const std::string& text) { return Violation{ErrorKind::invalid_value, text, {}}; };
    const auto positive = [](double value) { return std::isfinite(value) && value > 0; };
    if (!positive(options.relative_tolerance) || options.relative_tolerance > 1)
        return violation("reltol must be greater than 0 and at most 1" + got(options.relative_tolerance));
    if (!positive(options.current_tolerance))
        return violation("abstol must be greater than 0" + got(options.current_tolerance));
    if (!positive(options.voltage_tolerance))
        return violation("vntol must be greater than 0" + got(options.voltage_tolerance));
    if (!std::isfinite(options.junction_conductance) || options.junction_conductance < 0)
        return violation("gmin must not be negative" + got(options.junction_conductance));
    if (options.iteration_limit < 1 || options.iteration_limit > 1'000'000)
        return violation("itl must be from 1 to 1000000, got " + std::to_string(options.iteration_limit));
    if (options.largest_step && !positive(*options.largest_step))
        return violation("maxstep must be greater than 0" + got(*options.largest_step));
    return std::nullopt;
}

std::optional<Violation> check_temperature(double celsius) {
    if (std::isfinite(celsius) && celsius > -273.15) return std::nullopt;
    return Violation{ErrorKind::invalid_value, "the temperature must be above -273.15 degrees Celsius" + got(celsius), {}};
}

std::optional<Violation> check_title(const std::string& title) {
    const auto violation = [](const std::string& text) { return Violation{ErrorKind::invalid_value, text, {}}; };
    if (title.size() > 4096) return violation("the title is longer than 4096 bytes");
    if (title.find_first_of(";#") != std::string::npos)
        return violation("a title cannot contain ';' or '#', which begin a comment");
    if (title.find_first_of("\n\t\r\f\v") != std::string::npos || printable(title) != title)
        return violation("a title cannot contain control characters");
    return std::nullopt;
}

std::optional<Violation> check_references(const Circuit& circuit, const Part& part) {
    if (part.kind == PartKind::diode && !part.model.empty() && circuit.find_model(part.model) == nullptr)
        return Violation{ErrorKind::unknown_name,
                         part.name + " uses the model " + quote(part.model) + ", which does not exist",
                         {part.name, part.model}};
    if (!controls_by_current(part.kind)) return std::nullopt;
    const Part* control = circuit.find(part.control);
    if (control == nullptr)
        return Violation{ErrorKind::unknown_name,
                         part.name + " is controlled by " + quote(part.control) + ", which does not exist",
                         {part.name, part.control}};
    switch (control->kind) {
        case PartKind::voltage_source:
        case PartKind::wire:
        case PartKind::inductor:
        case PartKind::voltage_controlled_voltage:
        case PartKind::current_controlled_voltage: return std::nullopt;
        default: break;
    }
    return Violation{ErrorKind::unsuitable_part,
                     part.name + " cannot be controlled by " + quote(control->name) + ", a " + name_of(control->kind) +
                         "; possible are V, W, L, E and H (put a part W in series to measure a current)",
                     {part.name, control->name}};
}

namespace {

std::optional<Violation> check_axis(const Circuit& circuit, const DcSweep::Axis& axis) {
    const Part* part = circuit.find(axis.part);
    if (part == nullptr)
        return Violation{ErrorKind::unknown_name, "the part " + quote(axis.part) + " to be swept does not exist", {axis.part}};
    if (part->kind != PartKind::voltage_source && part->kind != PartKind::current_source && part->kind != PartKind::resistor)
        return Violation{ErrorKind::unsuitable_part,
                         "only parts V, I and R can be swept, and " + quote(part->name) + " is a " + name_of(part->kind),
                         {part->name}};
    const auto violation = [&](const std::string& text) { return Violation{ErrorKind::invalid_value, text, {part->name}}; };
    if (!std::isfinite(axis.start) || !std::isfinite(axis.stop) || !std::isfinite(axis.step))
        return violation("start, stop and step of a sweep must be finite numbers");
    if (axis.step == 0) return violation("the step of a sweep must not be 0");
    if ((axis.stop > axis.start && axis.step < 0) || (axis.stop < axis.start && axis.step > 0))
        return violation("the step " + write_number(axis.step) + " leads away from " + write_number(axis.stop) +
                         " when starting at " + write_number(axis.start));
    if (part->kind == PartKind::resistor) {
        const double lowest = std::min(axis.start, axis.stop);
        const double highest = std::max(axis.start, axis.stop);
        if (lowest <= 0 && (!circuit.options().allow_negative_resistance || highest >= 0))
            return violation("resistance must be greater than 0, but the sweep of " + part->name + " reaches " +
                             write_number(lowest));
    }
    if (part->kind == PartKind::voltage_source && fold_node(part->first) == fold_node(part->second))
        return violation("both ends of " + part->name + " are on node " + quote(part->first) +
                         ", so its voltage cannot be swept");
    return std::nullopt;
}

struct AnalysisCheck {
    const Circuit& circuit;

    static Violation violation(const std::string& text) { return {ErrorKind::invalid_value, text, {}}; }

    std::optional<Violation> operator()(const OperatingPointRequest&) const { return std::nullopt; }

    std::optional<Violation> operator()(const DcSweep& sweep) const {
        if (auto fault = check_axis(circuit, sweep.inner)) return fault;
        if (!sweep.outer) return std::nullopt;
        if (auto fault = check_axis(circuit, *sweep.outer)) return fault;
        if (fold_name(sweep.inner.part) == fold_name(sweep.outer->part))
            return Violation{ErrorKind::invalid_value, "the two swept parts must be different", {sweep.inner.part}};
        return std::nullopt;
    }

    std::optional<Violation> operator()(const AcSweep& sweep) const {
        if (sweep.count < 1) return violation("the number of points must be at least 1, got 0");
        if (!std::isfinite(sweep.start) || sweep.start <= 0)
            return violation("the first frequency must be greater than 0" + got(sweep.start));
        if (!std::isfinite(sweep.stop) || sweep.stop < sweep.start)
            return violation("the last frequency must not be below the first one, " + write_number(sweep.start) + " Hz" +
                             got(sweep.stop));
        return std::nullopt;
    }

    std::optional<Violation> operator()(const TransientRun& run) const {
        if (!std::isfinite(run.step) || run.step <= 0)
            return violation("the print step must be greater than 0" + got(run.step));
        if (!std::isfinite(run.stop) || run.stop < run.step)
            return violation("the stop time must not be shorter than the print step, " + write_number(run.step) + " s" +
                             got(run.stop));
        // Beyond this, the products of times and conductances leave the range of the numbers.
        if (run.stop < 1e-200 || run.stop > 1e200)
            return violation("the stop time must be from 1e-200 to 1e+200 s" + got(run.stop));
        if (!std::isfinite(run.start) || run.start < 0)
            return violation("the start time must not be negative" + got(run.start));
        if (run.start >= run.stop)
            return violation("the start time must be before the stop time, " + write_number(run.stop) + " s" +
                             got(run.start));
        return std::nullopt;
    }
};

}  // namespace

std::optional<Violation> check_analysis(const Circuit& circuit, const Analysis& analysis) {
    return std::visit(AnalysisCheck{circuit}, analysis);
}

std::optional<Violation> check_output(const Circuit& circuit, const Quantity& quantity) {
    if (quantity.kind != Quantity::Kind::voltage) {
        if (circuit.find(quantity.first) != nullptr) return std::nullopt;
        return Violation{ErrorKind::unknown_name,
                         quantity.text() + " asks for the part " + quote(quantity.first) + ", which does not exist",
                         {quantity.first}};
    }
    const auto missing = [&](const std::string& node) { return !is_reference(node) && !circuit.find_node(node); };
    const bool first_missing = missing(quantity.first);
    if (!first_missing && (quantity.second.empty() || !missing(quantity.second))) return std::nullopt;
    const std::string& node = first_missing ? quantity.first : quantity.second;
    return Violation{ErrorKind::unknown_name,
                     quantity.text() + " asks for the node " + quote(node) + ", which does not exist",
                     {node}};
}

void raise(const Violation& violation) { throw Error(violation.kind, violation.text, violation.names); }

}  // namespace nodewise::detail
