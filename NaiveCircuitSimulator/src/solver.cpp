#include "solver.hpp"

#include <algorithm>
#include <cmath>

#include "nodewise/quantity.hpp"
#include "rules.hpp"
#include "text.hpp"
#include "waveform.hpp"

namespace nodewise::detail {

namespace {

// exp(x) and its derivative, continued by a straight line before the numbers get too large. The iteration may pass
// through there, but no solution may lie there.
constexpr double largest_exponent = 600;
struct Exponential {
    double value;
    double slope;
};
Exponential bounded_exp(double x) {
    if (x <= largest_exponent) return {std::exp(x), std::exp(x)};
    const double edge = std::exp(largest_exponent);
    return {edge * (1 + (x - largest_exponent)), edge};
}

}  // namespace

Solver::Solver(const Network& network)
    : network_(network),
      equations_(network.unknowns),
      places_(network.elements.size()),
      source_(network.elements.size()),
      value_(network.elements.size()),
      junctions_(network.junctions.size()),
      storages_(network.storages.size()),
      solution_(static_cast<std::size_t>(network.unknowns)),
      next_(solution_.size()),
      shunt_(network.circuit.options().junction_conductance) {
    for (std::size_t i = 0; i < network.elements.size(); ++i) {
        const Element& e = network.elements[i];
        Places& places = places_[i];
        if (e.current != none) places.branch = BranchPlaces::make(equations_, e.a, e.b, e.current, e.kind == PartKind::inductor);
        switch (e.kind) {
            case PartKind::resistor:
                places.through = CurrentPlaces::make(equations_, e.a, e.b, e.a, e.b);
                set_resistance(i, e.part->value);
                break;
            case PartKind::diode: {
                const Junction& junction = network.junctions[static_cast<std::size_t>(e.junction)];
                if (junction.series_resistance > 0) {
                    places.through = CurrentPlaces::make(equations_, e.a, junction.a, e.a, junction.a);
                    value_[i] = Wide(1) / Wide(junction.series_resistance);
                }
                junctions_[static_cast<std::size_t>(e.junction)].places =
                    CurrentPlaces::make(equations_, junction.a, junction.b, junction.a, junction.b);
                break;
            }
            case PartKind::voltage_source:
            case PartKind::current_source: source_[i] = rest_value(e.part->source); break;
            case PartKind::voltage_controlled_current:
                places.through = CurrentPlaces::make(equations_, e.a, e.b, e.sense_a, e.sense_b);
                value_[i] = e.part->value;
                break;
            case PartKind::voltage_controlled_voltage:
                value_[i] = e.part->value;
                if (e.sense_a == e.sense_b) break;  // as in CurrentPlaces
                places.first_control = equations_.place(e.current, e.sense_a);
                places.second_control = equations_.place(e.current, e.sense_b);
                break;
            case PartKind::current_controlled_current:
                value_[i] = e.part->value;
                if (e.a == e.b) break;
                places.first_control = equations_.place(e.a, e.control);
                places.second_control = equations_.place(e.b, e.control);
                break;
            case PartKind::current_controlled_voltage:
                places.first_control = equations_.place(e.current, e.control);
                value_[i] = e.part->value;
                break;
            case PartKind::capacitor:
            case PartKind::inductor:
            case PartKind::wire: break;
        }
    }
    for (std::size_t i = 0; i < network.storages.size(); ++i) {
        const Storage& storage = network.storages[i];
        if (!storage.is_inductor)
            storages_[i].places = CurrentPlaces::make(equations_, storage.a, storage.b, storage.a, storage.b);
    }
    equations_.finish();
    forget();
    for (const Junction& junction : network.junctions) {
        least_voltage_ = std::max(least_voltage_, junction.slope_voltage);
        least_current_ = std::max(least_current_, junction.saturation);
    }
}

void Solver::set_resistance(std::size_t element, double ohms) {
    value_[element] = Wide(1) / Wide(ohms);
    matrix_is_current_ = false;
}

void Solver::hold_storages() {
    for (StorageState& storage : storages_) storage.driven = false;
    matrix_is_current_ = false;
}

void Solver::drive_storage(std::size_t storage, const Wide& coupling, const Wide& memory) {
    StorageState& state = storages_[storage];
    if (!state.driven || state.coupling.hi != coupling.hi || state.coupling.lo != coupling.lo) matrix_is_current_ = false;
    state.driven = true;
    state.coupling = coupling;
    state.memory = memory;
}

void Solver::forget() {
    std::fill(solution_.begin(), solution_.end(), Wide());
    // Diodes start at the knee of their characteristic, from where a few steps lead to either side.
    for (std::size_t i = 0; i < junctions_.size(); ++i)
        junctions_[i].voltage = std::max(0.0, network_.junctions[i].critical_voltage);
}

// ---- equations ---------------------------------------------------------------------------------------------------

void Solver::linearize(std::size_t index) {
    const Junction& junction = network_.junctions[index];
    JunctionState& state = junctions_[index];
    const double v = state.voltage;
    const double scale = junction.slope_voltage;
    const double forward = v / scale;
    const Exponential e = bounded_exp(forward);
    // expm1 keeps the digits of the small currents around 0 V.
    state.current = junction.saturation * (forward < 1 ? std::expm1(forward) : e.value - 1) + shunt_ * v;
    state.conductance = junction.saturation * e.slope / scale + shunt_;
    if (junction.breakdown_voltage > 0) {
        // A second exponential in the other direction; the constant makes the current 0 at 0 V.
        const Exponential reverse = bounded_exp(-(v + junction.breakdown_voltage) / scale);
        const double at_rest = std::exp(-junction.breakdown_voltage / scale);
        state.current -= junction.breakdown_current * (reverse.value - at_rest);
        state.conductance += junction.breakdown_current * reverse.slope / scale;
    }
}

void Solver::build_matrix() {
    std::fill(equations_.values.begin(), equations_.values.end(), Wide());
    for (std::size_t i = 0; i < places_.size(); ++i) {
        const Element& e = network_.elements[i];
        const Places& places = places_[i];
        const Wide& value = value_[i];
        if (e.current != none) places.branch.add(equations_);
        switch (e.kind) {
            case PartKind::resistor:
            case PartKind::voltage_controlled_current:
            case PartKind::diode: places.through.add(equations_, value); break;
            case PartKind::voltage_controlled_voltage:
                equations_.add(places.first_control, -value);
                equations_.add(places.second_control, value);
                break;
            case PartKind::current_controlled_current:
                equations_.add(places.first_control, value);
                equations_.add(places.second_control, -value);
                break;
            case PartKind::current_controlled_voltage: equations_.add(places.first_control, -value); break;
            case PartKind::inductor: {
                const StorageState& storage = storages_[static_cast<std::size_t>(e.storage)];
                if (storage.driven) equations_.add(places.branch.i_i, -storage.coupling);
                break;
            }
            case PartKind::capacitor:
            case PartKind::voltage_source:
            case PartKind::current_source:
            case PartKind::wire: break;
        }
    }
    for (const JunctionState& junction : junctions_) junction.places.add(equations_, Wide(junction.conductance));
    for (std::size_t i = 0; i < storages_.size(); ++i) {
        if (storages_[i].driven && !network_.storages[i].is_inductor) storages_[i].places.add(equations_, storages_[i].coupling);
    }
}

void Solver::build_right_side() {
    std::fill(equations_.right.begin(), equations_.right.end(), Wide());
    for (std::size_t i = 0; i < places_.size(); ++i) {
        const Element& e = network_.elements[i];
        if (e.kind == PartKind::voltage_source && e.current != none) {
            equations_.add_right(e.current, Wide(source_scale_) * source_[i]);
        } else if (e.kind == PartKind::current_source && e.a != e.b) {
            equations_.add_right(e.a, Wide(-source_scale_) * source_[i]);
            equations_.add_right(e.b, Wide(source_scale_) * source_[i]);
        }
    }
    for (std::size_t i = 0; i < junctions_.size(); ++i) {
        const JunctionState& state = junctions_[i];
        // The tangent: conductance * v + (current - conductance * voltage).
        const Wide offset = Wide(state.current) - Wide(state.conductance) * Wide(state.voltage);
        equations_.add_right(network_.junctions[i].a, -offset);
        equations_.add_right(network_.junctions[i].b, offset);
    }
    for (std::size_t i = 0; i < storages_.size(); ++i) {
        if (!storages_[i].driven) continue;
        const Storage& storage = network_.storages[i];
        if (storage.is_inductor) {
            equations_.add_right(storage.current, -storages_[i].memory);
        } else {
            equations_.add_right(storage.a, storages_[i].memory);
            equations_.add_right(storage.b, -storages_[i].memory);
        }
    }
}

// ---- Newton's method ---------------------------------------------------------------------------------------------

// Where to place the next tangent. A full step along the tangent of an exponential would overshoot by many orders of
// magnitude, so above the knee the step follows the logarithm of the current instead (the idea is that of the junction
// limiting in SPICE: L. W. Nagel, 1975).
double Solver::limited(std::size_t index, double wanted) const {
    const Junction& junction = network_.junctions[index];
    const double scale = junction.slope_voltage;
    const auto limit = [scale](double from, double to, double critical) {
        if (to <= critical || std::fabs(to - from) <= 2 * scale) return to;
        if (from <= 0) return scale * std::log(std::max(to / scale, 1.0));
        const double growth = 1 + (to - from) / scale;
        return growth > 0 ? from + scale * std::log(growth) : critical;
    };
    const double from = junctions_[index].voltage;
    if (junction.breakdown_voltage > 0 && wanted < -junction.breakdown_voltage) {
        // The same for the breakdown, seen from the other side.
        const double critical = scale * std::log(scale / (std::sqrt(2.0) * junction.breakdown_current));
        const double shift = junction.breakdown_voltage;
        return -(limit(-(from + shift), -(wanted + shift), std::max(critical, 0.0)) + shift);
    }
    return limit(from, wanted, junction.critical_voltage);
}

Solver::Outcome Solver::solve() {
    const SolverOptions& options = network_.circuit.options();
    const int most = junctions_.empty() ? 1 : options.iteration_limit;
    excess_ = none;
    bool settled_before = false;
    for (int iteration = 1; iteration <= most; ++iteration) {
        ++iterations_;
        for (std::size_t i = 0; i < junctions_.size(); ++i) linearize(i);
        if (!junctions_.empty() || !matrix_is_current_) {
            build_matrix();
            matrix_is_current_ = false;
            if (!equations_.factor()) {
                worst_unknown_ = equations_.failed_unknown();
                return equations_.is_finite() ? Outcome::singular : Outcome::overflow;
            }
            matrix_is_current_ = true;
        }
        build_right_side();
        next_ = equations_.right;
        equations_.solve(next_);
        for (std::size_t i = 0; i < next_.size(); ++i) {
            if (std::isfinite(next_[i].hi) && std::isfinite(next_[i].lo)) continue;
            worst_unknown_ = static_cast<int>(i);
            return Outcome::overflow;
        }
        equations_.remove_noise(next_, network_.voltages, least_voltage_, least_current_);

        // Settled when no unknown changes any more, and when the tangents meet the characteristics at the new voltages,
        // so that the currents add up.
        bool settled = true;
        double worst_excess = 0;
        const auto voltages = static_cast<std::size_t>(network_.voltages);
        for (std::size_t i = 0; i < next_.size() && !junctions_.empty(); ++i) {
            const double change = magnitude(next_[i] - solution_[i]);
            const double tolerance = options.relative_tolerance * std::max(magnitude(next_[i]), magnitude(solution_[i])) +
                                     (i < voltages ? options.voltage_tolerance : options.current_tolerance);
            if (change > tolerance) settled = false;
            if (i < voltages && change / tolerance > worst_excess) {
                worst_excess = change / tolerance;
                worst_unknown_ = static_cast<int>(i);
                worst_change_ = change;
            }
        }
        solution_.swap(next_);
        std::vector<double> tangent_points(junctions_.size());
        for (std::size_t i = 0; i < junctions_.size(); ++i) {
            JunctionState& state = junctions_[i];
            const double reached = voltage(network_.junctions[i].a, network_.junctions[i].b).hi;
            const double on_tangent = state.current + state.conductance * (reached - state.voltage);
            const double next_point = limited(i, reached);
            if (next_point != reached) settled = false;
            const JunctionState before = state;
            state.voltage = reached;
            linearize(i);
            const double tolerance =
                options.relative_tolerance * std::max(std::fabs(state.current), std::fabs(on_tangent)) + options.current_tolerance;
            if (!(std::fabs(state.current - on_tangent) <= tolerance)) settled = false;
            state = before;  // the solution belongs to the old tangents
            tangent_points[i] = next_point;
        }
        // Once more from there: the error is squared with every iteration, so this gives nearly all digits.
        if (settled && (settled_before || iteration == most)) return find_excess() ? Outcome::overflow : Outcome::solved;
        settled_before = settled;
        for (std::size_t i = 0; i < junctions_.size(); ++i) junctions_[i].voltage = tangent_points[i];
    }
    return junctions_.empty() ? Outcome::solved : Outcome::not_converged;
}

// An ideal diode directly across a source of many volts takes a current for which there is no number.
bool Solver::find_excess() {
    for (std::size_t i = 0; i < junctions_.size(); ++i) {
        const Junction& junction = network_.junctions[i];
        const double most = largest_exponent * junction.slope_voltage;
        const double v = junctions_[i].voltage;
        if (v <= most && (junction.breakdown_voltage <= 0 || v >= -junction.breakdown_voltage - most)) continue;
        excess_ = static_cast<int>(i);
        return true;
    }
    return false;
}

Solver::Outcome Solver::settle() {
    method_ = junctions_.empty() ? OperatingPoint::Method::direct : OperatingPoint::Method::newton;
    iterations_ = 0;
    Outcome outcome = solve();
    if (outcome == Outcome::solved || junctions_.empty()) return outcome;

    // Bridge the junctions with a conductance that makes them harmless, and take it away bit by bit.
    const double normal_shunt = shunt_;
    method_ = OperatingPoint::Method::conductance_stepping;
    forget();
    for (double shunt = 1e-2;; shunt /= 10) {
        const bool last = shunt <= normal_shunt || shunt < 1e-16;
        shunt_ = last ? normal_shunt : shunt;
        outcome = solve();
        if (outcome != Outcome::solved || last) break;
    }
    shunt_ = normal_shunt;
    if (outcome == Outcome::solved) return outcome;

    // Turn all sources up from 0.
    method_ = OperatingPoint::Method::source_stepping;
    forget();
    double reached = 0;
    double step = 0.1;
    Snapshot good = save();
    while (reached < 1) {
        source_scale_ = std::min(1.0, reached + step);
        outcome = solve();
        if (outcome == Outcome::solved) {
            reached = source_scale_;
            good = save();
            step *= 2;
        } else {
            restore(good);
            step /= 4;
            if (step < 1e-5) break;
        }
    }
    source_scale_ = 1;
    return outcome;
}

int Solver::undetermined() {
    std::vector<Sensitive<Wide>> sensitive;
    for (std::size_t i = 0; i < places_.size(); ++i) {
        const Element& e = network_.elements[i];
        const Places& places = places_[i];
        const int part = static_cast<int>(i);
        const Wide& value = value_[i];
        switch (e.kind) {
            case PartKind::resistor:
                if (value.hi > 0) break;
                [[fallthrough]];
            case PartKind::voltage_controlled_current:
                sensitive.insert(sensitive.end(), {{part, places.through.ac, value},
                                                   {part, places.through.ad, -value},
                                                   {part, places.through.bc, -value},
                                                   {part, places.through.bd, value}});
                break;
            case PartKind::voltage_controlled_voltage:
            case PartKind::current_controlled_current:
                sensitive.insert(sensitive.end(),
                                 {{part, places.first_control, value}, {part, places.second_control, -value}});
                break;
            case PartKind::current_controlled_voltage: sensitive.push_back({part, places.first_control, value}); break;
            default: break;
        }
    }
    return find_undetermined(equations_, sensitive, network_.voltages);
}

void Solver::fail(Outcome outcome, const std::string& when) const {
    if (outcome == Outcome::overflow && excess_ != none) {
        const std::string& name = network_.elements[static_cast<std::size_t>(network_.junctions[static_cast<std::size_t>(excess_)].element)].part->name;
        throw Error(ErrorKind::overflow, "the current of " + name + " is too large to be calculated" + when, {name});
    }
    const std::string what = worst_unknown_ == none ? "the solution" : network_.describe_unknown(worst_unknown_);
    const std::vector<std::string> names =
        worst_unknown_ == none ? std::vector<std::string>() : std::vector<std::string>{network_.unknown_name(worst_unknown_)};
    switch (outcome) {
        case Outcome::singular:
            throw Error(ErrorKind::singular, "the circuit has no unique solution" + when + ": nothing determines " + what, names);
        case Outcome::overflow:
            throw Error(ErrorKind::overflow, what + " is too large for a floating point number" + when, names);
        default: break;
    }
    throw Error(ErrorKind::no_convergence,
                "no solution was found" + when + ": after " + std::to_string(network_.circuit.options().iteration_limit) +
                    " iterations " + what + " still changes by " + format_engineering(worst_change_, "V", 3),
                names);
}

void Solver::solve_or_throw(const std::string& when) {
    const Outcome outcome = settle();
    if (outcome != Outcome::solved) fail(outcome, when);
    const int unknown = undetermined();
    if (unknown == none) return;
    worst_unknown_ = unknown;
    fail(Outcome::singular, when);
}

// ---- results -----------------------------------------------------------------------------------------------------

Wide Solver::voltage(int a, int b) const {
    const auto at = [this](int node) { return node == none ? Wide() : solution_[static_cast<std::size_t>(node)]; };
    return difference_without_noise(at(a), at(b));
}

Wide Solver::storage_state(std::size_t index) const {
    const Storage& storage = network_.storages[index];
    return storage.is_inductor ? solution_[static_cast<std::size_t>(storage.current)] : voltage(storage.a, storage.b);
}

Wide Solver::storage_flow(std::size_t index) const {
    const StorageState& state = storages_[index];
    return state.driven ? difference_without_noise(state.coupling * storage_state(index), state.memory) : Wide();
}

Wide Solver::current(std::size_t index) const {
    const Element& e = network_.elements[index];
    if (e.current != none) return solution_[static_cast<std::size_t>(e.current)];
    switch (e.kind) {
        case PartKind::resistor: return value_[index] * voltage(e.a, e.b);
        case PartKind::capacitor: return storage_flow(static_cast<std::size_t>(e.storage));
        case PartKind::current_source: return Wide(source_scale_) * source_[index];
        case PartKind::voltage_controlled_current: return value_[index] * voltage(e.sense_a, e.sense_b);
        case PartKind::current_controlled_current:
            return e.control == none ? Wide() : value_[index] * solution_[static_cast<std::size_t>(e.control)];
        case PartKind::diode: {
            // On the tangent, not on the characteristic: these are the currents that add up at the nodes.
            const Junction& junction = network_.junctions[static_cast<std::size_t>(e.junction)];
            const JunctionState& state = junctions_[static_cast<std::size_t>(e.junction)];
            Wide sum = Wide(state.current) + Wide(state.conductance) * (voltage(junction.a, junction.b) - Wide(state.voltage));
            if (junction.storage != none) sum += storage_flow(static_cast<std::size_t>(junction.storage));
            return magnitude(sum) <= noise_level * least_current_ ? Wide() : sum;
        }
        default: return {};  // a part between a node and itself
    }
}

Solver::Snapshot Solver::save() const { return {solution_, junctions_}; }

void Solver::restore(const Snapshot& snapshot) {
    solution_ = snapshot.solution;
    junctions_ = snapshot.junctions;
    if (!junctions_.empty()) matrix_is_current_ = false;
}

// ---- probes ------------------------------------------------------------------------------------------------------

ProbeList make_probes(const Network& network, const std::vector<Quantity>& outputs) {
    ProbeList list;
    const auto add_voltage = [&](const std::string& text, int a, int b) {
        list.columns.push_back({text, "V"});
        list.probes.push_back({Quantity::Kind::voltage, a, b, 0});
    };
    if (outputs.empty()) {
        for (std::size_t i = 0; i < network.nodes.size(); ++i)
            add_voltage(Quantity::voltage(network.nodes[i]).text(), static_cast<int>(i), none);
        return list;
    }
    for (const Quantity& quantity : outputs) {
        if (const auto fault = check_output(network.circuit, quantity)) raise(*fault);
        if (quantity.kind == Quantity::Kind::voltage) {
            const auto node = [&](const std::string& name) { return is_reference(name) ? none : network.node(name); };
            add_voltage(quantity.text(), node(quantity.first), quantity.second.empty() ? none : node(quantity.second));
            continue;
        }
        const Element& element = network.element(quantity.first);
        const bool is_current = quantity.kind == Quantity::Kind::current;
        list.columns.push_back({quantity.text(), is_current ? "A" : "W"});
        list.probes.push_back({quantity.kind, element.a, element.b, static_cast<std::size_t>(&element - network.elements.data())});
    }
    return list;
}

void read_probes(const Solver& solver, const ProbeList& list, std::vector<double>& row) {
    for (std::size_t i = 0; i < list.probes.size(); ++i) {
        const Probe& probe = list.probes[i];
        Wide value = 1;
        if (probe.kind != Quantity::Kind::current) value = solver.voltage(probe.a, probe.b);
        if (probe.kind != Quantity::Kind::voltage) value = value * solver.current(probe.element);
        if (!std::isfinite(value.hi)) fail_too_large(list.columns[i].name);
        row.push_back(value.hi);
    }
}

void fail_too_large(const std::string& what) {
    throw Error(ErrorKind::overflow, what + " is too large for a floating point number");
}

}  // namespace nodewise::detail
