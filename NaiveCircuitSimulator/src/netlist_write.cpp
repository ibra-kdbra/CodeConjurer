#include <string>
#include <type_traits>
#include <vector>

#include "nodewise/netlist.hpp"
#include "nodewise/quantity.hpp"

namespace nodewise {

namespace {

// Joins words with blanks and continues on the next line when a line gets long.
class Line {
public:
    explicit Line(std::string start) : text_(std::move(start)), width_(text_.size()) {}

    Line& word(const std::string& text) { return append(" ", text); }
    Line& number(double value) { return word(write_number(value)); }
    Line& setting(const std::string& key, double value) { return word(key + "=" + write_number(value)); }
    Line& arguments(const std::string& name, const std::vector<double>& values) {
        word(name + "(" + write_number(values.front()));
        for (std::size_t i = 1; i < values.size(); ++i) number(values[i]);
        return append("", ")");
    }
    std::string end() const { return text_ + "\n"; }

private:
    Line& append(const char* gap, const std::string& text) {
        constexpr std::size_t widest = 100;
        if (width_ + 1 + text.size() > widest) {
            text_ += "\n+ ";
            width_ = 2;
        } else {
            text_ += gap;
            ++width_;
        }
        text_ += text;
        width_ += text.size();
        return *this;
    }

    std::string text_;
    std::size_t width_;
};

void write_waveform(Line& line, const Waveform& waveform) {
    std::visit(
        [&](const auto& wave) {
            using Wave = std::decay_t<decltype(wave)>;
            if constexpr (std::is_same_v<Wave, SineWave>) {
                line.arguments("sin", {wave.offset, wave.amplitude, wave.frequency, wave.delay, wave.damping, wave.phase});
            } else if constexpr (std::is_same_v<Wave, PulseWave>) {
                std::vector<double> values = {wave.low, wave.high, wave.delay, wave.rise, wave.fall};
                if (wave.width) values.push_back(*wave.width);
                if (wave.width && wave.period) values.push_back(*wave.period);
                line.arguments("pulse", values);
            } else if constexpr (std::is_same_v<Wave, ExponentialWave>) {
                std::vector<double> values = {wave.low, wave.high, wave.rise_delay, wave.rise_time};
                if (wave.fall_delay) values.push_back(*wave.fall_delay);
                if (wave.fall_delay && wave.fall_time) values.push_back(*wave.fall_time);
                line.arguments("exp", values);
            } else if constexpr (std::is_same_v<Wave, PiecewiseLinearWave>) {
                std::vector<double> values;
                for (const auto& [time, value] : wave.points) values.insert(values.end(), {time, value});
                line.arguments("pwl", values);
            }
        },
        waveform);
}

std::string part_line(const Part& part) {
    Line line(part.name);
    line.word(part.first).word(part.second);
    switch (part.kind) {
        case PartKind::resistor: line.number(part.value); break;
        case PartKind::capacitor:
        case PartKind::inductor:
            line.number(part.value);
            if (part.initial) line.setting("ic", *part.initial);
            break;
        case PartKind::wire: break;
        case PartKind::diode:
            if (!part.model.empty()) line.word(part.model);
            break;
        case PartKind::voltage_source:
        case PartKind::current_source:
            if (part.source.dc) line.word("dc").number(*part.source.dc);
            if (part.source.ac_magnitude != 0 || part.source.ac_phase != 0)
                line.word("ac").number(part.source.ac_magnitude).number(part.source.ac_phase);
            write_waveform(line, part.source.waveform);
            break;
        case PartKind::voltage_controlled_voltage:
        case PartKind::voltage_controlled_current:
            line.word(part.sense_first).word(part.sense_second).number(part.value);
            break;
        case PartKind::current_controlled_current:
        case PartKind::current_controlled_voltage: line.word(part.control).number(part.value); break;
    }
    return line.end();
}

std::string options_line(const SolverOptions& options) {
    const SolverOptions normal;
    Line line(".options");
    const std::string bare = line.end();
    if (options.relative_tolerance != normal.relative_tolerance) line.setting("reltol", options.relative_tolerance);
    if (options.current_tolerance != normal.current_tolerance) line.setting("abstol", options.current_tolerance);
    if (options.voltage_tolerance != normal.voltage_tolerance) line.setting("vntol", options.voltage_tolerance);
    if (options.junction_conductance != normal.junction_conductance) line.setting("gmin", options.junction_conductance);
    if (options.iteration_limit != normal.iteration_limit) line.setting("itl", options.iteration_limit);
    if (options.integration != normal.integration) line.word("method=be");
    if (options.allow_negative_resistance) line.word("negr=1");
    if (options.largest_step) line.setting("maxstep", *options.largest_step);
    const std::string text = line.end();
    return text == bare ? "" : text;
}

std::string model_line(const DiodeModel& model) {
    Line line(".model " + model.name + " d(is=" + write_number(model.saturation_current));
    line.setting("n", model.emission).setting("rs", model.series_resistance).setting("cjo", model.capacitance);
    if (model.breakdown_voltage) line.setting("bv", *model.breakdown_voltage);
    return line.setting("ibv", model.breakdown_current).word(")").end();
}

void write_axis(Line& line, const DcSweep::Axis& axis) {
    line.word(axis.part).number(axis.start).number(axis.stop).number(axis.step);
}

std::string analysis_line(const Analysis& analysis) {
    if (const auto* sweep = std::get_if<DcSweep>(&analysis)) {
        Line line(".dc");
        write_axis(line, sweep->inner);
        if (sweep->outer) write_axis(line, *sweep->outer);
        return line.end();
    }
    if (const auto* sweep = std::get_if<AcSweep>(&analysis)) {
        const char* spacing = sweep->spacing == AcSweep::Spacing::decade   ? "dec"
                              : sweep->spacing == AcSweep::Spacing::octave ? "oct"
                                                                           : "lin";
        return Line(".ac").word(spacing).word(std::to_string(sweep->count)).number(sweep->start).number(sweep->stop).end();
    }
    if (const auto* run = std::get_if<TransientRun>(&analysis)) {
        Line line(".tran");
        line.number(run->step).number(run->stop).number(run->start);
        if (run->use_initial) line.word("uic");
        return line.end();
    }
    return ".op\n";
}

}  // namespace

std::string write_netlist(const Circuit& circuit) {
    std::string text;
    if (!circuit.title().empty()) text += ".title " + circuit.title() + "\n";
    if (circuit.temperature() != 27) text += Line(".temp").number(circuit.temperature()).end();
    text += options_line(circuit.options());
    for (const DiodeModel& model : circuit.models()) text += model_line(model);
    for (const Part& part : circuit.parts()) text += part_line(part);
    for (const Analysis& analysis : circuit.analyses()) text += analysis_line(analysis);
    if (!circuit.outputs().empty()) {
        Line line(".print");
        for (const Quantity& quantity : circuit.outputs()) line.word(quantity.text());
        text += line.end();
    }
    for (const Part& part : circuit.parts()) {
        if (!part.placement) continue;
        const Placement& p = *part.placement;
        Line line(".place " + part.name);
        text += line.word(std::to_string(p.x1)).word(std::to_string(p.y1)).word(std::to_string(p.x2)).word(std::to_string(p.y2)).end();
    }
    return text + ".end\n";
}

}  // namespace nodewise
