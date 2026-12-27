#include <cmath>

#include "analyses.hpp"
#include "nodewise/quantity.hpp"
#include "solver.hpp"

namespace nodewise {

using detail::CurrentPlaces;
using detail::Element;
using detail::Equations;
using detail::Network;
using detail::none;
using detail::Sensitive;
using detail::Wide;
using detail::WideComplex;

namespace {

constexpr double pi = 3.14159265358979323846;

// The circuit for small changes around an operating point: every value is a complex amplitude.
class SmallSignal {
public:
    SmallSignal(const Network& network, const detail::Solver& at_rest) : network_(network), equations_(network.unknowns) {
        places_.resize(network.elements.size());
        for (std::size_t i = 0; i < network.elements.size(); ++i) {
            const Element& e = network.elements[i];
            Places& places = places_[i];
            if (e.current != none)
                places.branch = detail::BranchPlaces::make(equations_, e.a, e.b, e.current, e.kind == PartKind::inductor);
            switch (e.kind) {
                case PartKind::resistor:
                case PartKind::capacitor: places.through = CurrentPlaces::make(equations_, e.a, e.b, e.a, e.b); break;
                case PartKind::voltage_controlled_current:
                    places.through = CurrentPlaces::make(equations_, e.a, e.b, e.sense_a, e.sense_b);
                    break;
                case PartKind::voltage_controlled_voltage:
                    if (e.sense_a == e.sense_b) break;  // as in CurrentPlaces
                    places.first_control = equations_.place(e.current, e.sense_a);
                    places.second_control = equations_.place(e.current, e.sense_b);
                    break;
                case PartKind::current_controlled_current:
                    if (e.a == e.b) break;
                    places.first_control = equations_.place(e.a, e.control);
                    places.second_control = equations_.place(e.b, e.control);
                    break;
                case PartKind::current_controlled_voltage:
                    places.first_control = equations_.place(e.current, e.control);
                    break;
                case PartKind::diode: {
                    const detail::Junction& junction = network.junctions[static_cast<std::size_t>(e.junction)];
                    if (junction.series_resistance > 0)
                        places.through = CurrentPlaces::make(equations_, e.a, junction.a, e.a, junction.a);
                    places.junction = CurrentPlaces::make(equations_, junction.a, junction.b, junction.a, junction.b);
                    conductance_.push_back(at_rest.junction_conductance(static_cast<std::size_t>(e.junction)));
                    break;
                }
                default: break;
            }
        }
        equations_.finish();
    }

    void solve(double frequency) {
        const std::string when = " at " + format_engineering(frequency, "Hz", 6);
        const Wide omega = Wide(2 * pi) * Wide(frequency);
        std::fill(equations_.values.begin(), equations_.values.end(), WideComplex());
        std::fill(equations_.right.begin(), equations_.right.end(), WideComplex());
        std::vector<Sensitive<WideComplex>> sensitive;
        for (std::size_t i = 0; i < places_.size(); ++i) enter(i, omega, sensitive);
        if (!equations_.factor()) {
            if (!equations_.is_finite()) fail(ErrorKind::overflow, equations_.failed_unknown(), when);
            fail(ErrorKind::singular, equations_.failed_unknown(), when);
        }
        solution_ = equations_.right;
        equations_.solve(solution_);
        for (std::size_t i = 0; i < solution_.size(); ++i) {
            if (!std::isfinite(magnitude(solution_[i])) || !std::isfinite(solution_[i].re.lo + solution_[i].im.lo))
                fail(ErrorKind::overflow, static_cast<int>(i), when);
        }
        equations_.remove_noise(solution_, network_.voltages);
        const int unknown = detail::find_undetermined(equations_, sensitive, network_.voltages);
        if (unknown != none) fail(ErrorKind::singular, unknown, when);
        omega_ = omega;
    }

    std::complex<double> read(const detail::Probe& probe) const {
        const WideComplex value =
            probe.kind == Quantity::Kind::voltage ? voltage(probe.a, probe.b) : current(probe.element);
        return {value.re.hi, value.im.hi};
    }

private:
    struct Places {
        CurrentPlaces through;
        CurrentPlaces junction;
        detail::BranchPlaces branch;
        int first_control = none;
        int second_control = none;
    };

    // 1 for the part's value as a conductance at this frequency.
    WideComplex admittance(const Element& e, const Wide& omega) const {
        const Wide value = e.part->value;
        return e.kind == PartKind::resistor ? WideComplex(Wide(1) / value) : WideComplex(Wide(), omega * value);
    }
    WideComplex junction_admittance(const Element& e, const Wide& omega) const {
        const detail::Junction& junction = network_.junctions[static_cast<std::size_t>(e.junction)];
        const double farads =
            junction.storage == none ? 0 : network_.storages[static_cast<std::size_t>(junction.storage)].value;
        return {Wide(conductance_[static_cast<std::size_t>(e.junction)]), omega * Wide(farads)};
    }

    void enter(std::size_t index, const Wide& omega, std::vector<Sensitive<WideComplex>>& sensitive) {
        const Element& e = network_.elements[index];
        const Places& places = places_[index];
        const int part = static_cast<int>(index);
        const WideComplex value(e.part->value);
        if (e.current != none) places.branch.add(equations_);
        const auto note = [&](const CurrentPlaces& p, const WideComplex& y) {
            sensitive.insert(sensitive.end(), {{part, p.ac, y}, {part, p.ad, -y}, {part, p.bc, -y}, {part, p.bd, y}});
        };
        const auto control = [&](const WideComplex& first) {
            equations_.add(places.first_control, first);
            equations_.add(places.second_control, -first);
            sensitive.insert(sensitive.end(),
                             {{part, places.first_control, first}, {part, places.second_control, -first}});
        };
        switch (e.kind) {
            case PartKind::resistor:
            case PartKind::capacitor: {
                const WideComplex y = admittance(e, omega);
                places.through.add(equations_, y);
                if (e.kind == PartKind::capacitor || e.part->value < 0) note(places.through, y);
                break;
            }
            case PartKind::inductor: {
                const WideComplex impedance(Wide(), omega * Wide(e.part->value));
                equations_.add(places.branch.i_i, -impedance);
                sensitive.push_back({part, places.branch.i_i, -impedance});
                break;
            }
            case PartKind::diode: {
                const detail::Junction& junction = network_.junctions[static_cast<std::size_t>(e.junction)];
                if (junction.series_resistance > 0)
                    places.through.add(equations_, WideComplex(Wide(1) / Wide(junction.series_resistance)));
                const WideComplex y = junction_admittance(e, omega);
                places.junction.add(equations_, y);
                if (junction.storage != none) note(places.junction, WideComplex(Wide(), y.im));
                break;
            }
            case PartKind::voltage_source:
                if (e.current != none) equations_.add_right(e.current, amplitude(*e.part));
                break;
            case PartKind::current_source:
                if (e.a == e.b) break;
                equations_.add_right(e.a, -amplitude(*e.part));
                equations_.add_right(e.b, amplitude(*e.part));
                break;
            case PartKind::voltage_controlled_current:
                places.through.add(equations_, value);
                note(places.through, value);
                break;
            case PartKind::voltage_controlled_voltage: control(-value); break;
            case PartKind::current_controlled_current: control(value); break;
            case PartKind::current_controlled_voltage: control(-value); break;
            case PartKind::wire: break;
        }
    }

    static WideComplex amplitude(const Part& part) {
        // Quarter turns are common and shall be exact.
        const double turn = std::remainder(part.source.ac_phase, 360.0);
        const double size = part.source.ac_magnitude;
        if (turn == 0) return {size};
        if (std::fabs(turn) == 180) return {-size};
        if (std::fabs(turn) == 90) return {Wide(), Wide(turn > 0 ? size : -size)};
        return {Wide(size * std::cos(turn * pi / 180)), Wide(size * std::sin(turn * pi / 180))};
    }

    WideComplex voltage(int a, int b) const {
        const auto at = [this](int node) { return node == none ? WideComplex() : solution_[static_cast<std::size_t>(node)]; };
        const WideComplex difference = at(a) - at(b);
        const double largest = std::max(magnitude(at(a)), magnitude(at(b)));
        return magnitude(difference) <= detail::noise_level * largest ? WideComplex() : difference;
    }

    WideComplex current(std::size_t index) const {
        const Element& e = network_.elements[index];
        if (e.current != none) return solution_[static_cast<std::size_t>(e.current)];
        const WideComplex value(e.part->value);
        switch (e.kind) {
            case PartKind::resistor:
            case PartKind::capacitor: return admittance(e, omega_) * voltage(e.a, e.b);
            case PartKind::current_source: return amplitude(*e.part);
            case PartKind::voltage_controlled_current: return value * voltage(e.sense_a, e.sense_b);
            case PartKind::current_controlled_current:
                return e.control == none ? WideComplex() : value * solution_[static_cast<std::size_t>(e.control)];
            case PartKind::diode: {
                const detail::Junction& junction = network_.junctions[static_cast<std::size_t>(e.junction)];
                return junction_admittance(e, omega_) * voltage(junction.a, junction.b);
            }
            default: return {};
        }
    }

    [[noreturn]] void fail(ErrorKind kind, int unknown, const std::string& when) const {
        const std::string what = network_.describe_unknown(unknown);
        const std::string text = kind == ErrorKind::singular
                                     ? "the circuit has no unique solution" + when + ": nothing determines " + what
                                     : what + " is too large for a floating point number" + when;
        throw Error(kind, text, {network_.unknown_name(unknown)});
    }

    const Network& network_;
    Equations<WideComplex> equations_;
    std::vector<Places> places_;
    std::vector<double> conductance_;  // of the junctions at the operating point
    std::vector<WideComplex> solution_;
    Wide omega_;
};

class Frequencies {
public:
    explicit Frequencies(const AcSweep& sweep) : sweep_(sweep) {
        const auto count = static_cast<double>(sweep.count);
        if (sweep.spacing == AcSweep::Spacing::linear) {
            points = count;
        } else {
            base_ = sweep.spacing == AcSweep::Spacing::decade ? 10 : 2;
            const double ratio = sweep.stop / sweep.start;
            const double distance = std::isfinite(ratio) ? std::log(ratio) : std::log(sweep.stop) - std::log(sweep.start);
            points = std::floor(distance / std::log(base_) * count + 1e-9) + 1;
        }
    }

    double at(std::uint64_t index) const {
        const auto i = static_cast<double>(index);
        double value = sweep_.start;
        if (sweep_.spacing == AcSweep::Spacing::linear) {
            if (index > 0) value += (sweep_.stop - sweep_.start) * (i / (points - 1));
        } else {
            value *= std::pow(base_, i / static_cast<double>(sweep_.count));
        }
        // Rounding shall not turn the last frequency into 99999.99999.
        return std::fabs(value - sweep_.stop) <= 1e-9 * sweep_.stop ? sweep_.stop : value;
    }

    double points = 0;

private:
    const AcSweep& sweep_;
    double base_ = 0;
};

}  // namespace

void ac_sweep(const Circuit& circuit, const AcSweep& sweep, const std::vector<Quantity>& outputs,
              const AcReceiver& receiver, const RunLimits& limits) {
    detail::require_valid(circuit, sweep);
    for (const Quantity& quantity : outputs) {
        if (quantity.kind == Quantity::Kind::power)
            throw Error(ErrorKind::unsuitable_part, quantity.text() + " is not defined in an ac analysis", {quantity.first});
    }
    const Network network(circuit);
    detail::check_structure(network, true);
    const detail::ProbeList probes = detail::make_probes(network, outputs);
    const Frequencies frequencies(sweep);
    detail::check_row_count(frequencies.points, limits);

    std::vector<Column> columns = {{"frequency", "Hz"}};
    columns.insert(columns.end(), probes.columns.begin(), probes.columns.end());
    receiver.begin(columns);

    detail::Solver at_rest(network);
    at_rest.solve_or_throw("");
    SmallSignal signal(network, at_rest);
    std::vector<std::complex<double>> row;
    const auto points = static_cast<std::uint64_t>(frequencies.points);
    for (std::uint64_t i = 0; i < points; ++i) {
        const double frequency = frequencies.at(i);
        signal.solve(frequency);
        row.assign(1, frequency);
        for (std::size_t k = 0; k < probes.probes.size(); ++k) {
            row.push_back(signal.read(probes.probes[k]));
            if (!std::isfinite(std::abs(row.back()))) detail::fail_too_large(probes.columns[k].name);
        }
        receiver.row(row);
    }
}

AcTable ac_sweep(const Circuit& circuit, const AcSweep& sweep, const std::vector<Quantity>& outputs, const RunLimits& limits) {
    AcTable table;
    ac_sweep(circuit, sweep, outputs, detail::collect_into(table), limits);
    return table;
}

}  // namespace nodewise
