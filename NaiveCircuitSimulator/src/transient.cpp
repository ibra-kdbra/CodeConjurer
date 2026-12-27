#include <algorithm>
#include <cmath>

#include "analyses.hpp"
#include "nodewise/quantity.hpp"
#include "solver.hpp"
#include "waveform.hpp"

namespace nodewise {

using detail::Element;
using detail::Network;
using detail::Solver;
using detail::Wide;

namespace {

// How a time step works. For a capacitance, flow = value * d(state)/dt with the voltage as state and the current as
// flow; an inductance is the same with current and voltage exchanged. A step of length h replaces the derivative:
//
//     backward Euler    flow' = value/h * (state' - state)
//     trapezoidal rule  flow' = 2 value/h * (state' - state) - flow
//
// Both have the form flow' = coupling * state' - memory, a resistance with a source, which Solver understands.
//
// Everything that has a slope is smooth between two corners of the source waveforms. At a corner the slopes jump, and
// the old flow says nothing about the new one. There the analysis makes two backward Euler steps of negligible length:
// the first absorbs what does not fit together (initial values that contradict a source, for example), the second
// finds the flow just after the corner. From there on the trapezoidal rule has what it needs. During these two steps
// the sources follow their analytical slope: the difference of two values so close together would be mostly rounding.
class Run {
public:
    Run(const Network& network, const TransientRun& run, const detail::ProbeList& probes, const Receiver& receiver,
        const RunLimits& limits)
        : network_(network),
          run_(run),
          probes_(probes),
          receiver_(receiver),
          limits_(limits),
          solver_(network),
          shortest_(run.stop * 1e-12),
          state_(network.storages.size()),
          euler_(network.circuit.options().integration == Integration::backward_euler) {
        const std::optional<double>& wanted = network.circuit.options().largest_step;
        longest_ = std::min({run.step, run.stop / 50, wanted.value_or(run.step)});
        if (longest_ < shortest_)
            throw Error(ErrorKind::invalid_value, "maxstep is shorter than a trillionth of the stop time");
        next_row_ = static_cast<std::uint64_t>(std::ceil(run.start / run.step - 1e-9));
        last_row_ = static_cast<std::uint64_t>(detail::count_points(run.stop, run.step)) - 1;
    }

    void run() {
        begin();
        while (time_ < run_.stop) {
            const double corner = next_corner();
            pass_corner();
            follow_until(corner);
        }
    }

private:
    struct State {
        Wide value;            // voltage of a capacitance, current of an inductance
        Wide flow;
        double slope = 0;      // d(value)/dt at the end of the last step
        double old_slope = 0;  // and one step before
        double peak = 0;       // largest size so far
    };
    struct Point {
        double time;
        std::vector<double> values;
    };

    // ---- start ---------------------------------------------------------------------------------------------------

    void begin() {
        if (run_.use_initial) {
            for (std::size_t i = 0; i < state_.size(); ++i) state_[i].value = network_.storages[i].initial;
            // Capacitors and inductors with their initial values act as sources, which the two short steps connect
            // with the rest of the circuit.
            std::vector<Wide> halfway(state_.size());
            for (const int steps_left : {1, 0}) {
                set_sources_before(0, steps_left * shortest_);
                prepare(shortest_, true);
                solver_.solve_or_throw(" at the start");
                take_over();
                for (std::size_t i = 0; i < state_.size() && steps_left > 0; ++i) halfway[i] = state_[i].value;
            }
            // Initial values that fit the circuit have drifted during these steps, about as far in the second as in the
            // first. Others have jumped in the first. The former are restored; then the flows are adjusted until they
            // keep all states where they are.
            for (std::size_t i = 0; i < state_.size(); ++i) {
                const Wide initial = network_.storages[i].initial;
                if (magnitude(halfway[i] - initial) <= 100 * magnitude(state_[i].value - halfway[i])) state_[i].value = initial;
            }
            for (int round = 0; round < 3; ++round) {
                prepare(shortest_, true, true);
                solver_.solve_or_throw(" at the start");
                for (std::size_t i = 0; i < state_.size(); ++i) state_[i].flow = solver_.storage_flow(i);
            }
        } else {
            set_sources(0);
            solver_.hold_storages();
            solver_.solve_or_throw(" at the start");
            for (std::size_t i = 0; i < state_.size(); ++i) state_[i].value = solver_.storage_state(i);
        }
        points_ = {{0, read()}};
        write_rows();
    }

    void pass_corner() {
        points_.erase(points_.begin(), points_.end() - 1);
        const double end = time_ + 2 * shortest_;
        for (const int steps_left : {1, 0}) {
            set_sources_before(end, steps_left * shortest_);
            prepare(shortest_, true);
            if (solver_.solve() != Solver::Outcome::solved) give_up();
            take_over();
            time_ = steps_left > 0 ? time_ + shortest_ : end;
            count_step();
            points_.push_back({time_, read()});
            write_rows();
        }
        points_.erase(points_.begin(), points_.end() - 1);
        previous_step_ = 0;
        patience_ = shortest_patience;
        restrained_steps_ = 0;
        damping_left_ = 0;
    }

    // ---- steps ---------------------------------------------------------------------------------------------------

    void follow_until(double corner) {
        double step = std::min(longest_step(), corner - time_) / 16;
        // Some things happen faster than the shortest step can resolve. A few backward Euler steps of that length,
        // accepted as they are, lead past them: the method damps whatever is too fast for it.
        bool blind = false;
        int blind_steps = 0;
        while (time_ < corner) {
            step = std::min(step, longest_step());
            const double rest = corner - time_;
            double target = time_ + step;
            if (step >= rest * (1 - 1e-9)) target = corner;
            else if (step > rest / 2) target = time_ + rest / 2;  // rather two equal steps than a long and a tiny one
            const double tried = target - time_;

            const Solver::Snapshot before = solver_.save();
            set_sources(target);
            prepare(tried, euler_ || blind);
            if (solver_.solve() != Solver::Outcome::solved) {
                solver_.restore(before);
                step = tried / 8;
                if (step < shortest_) give_up();
                continue;
            }
            const double excess = estimated_error(tried);
            const double order = euler_ || previous_step_ == 0 ? 2 : 3;
            const double factor = excess > 0 ? 0.9 * std::pow(excess, -1 / order) : 2;
            if (excess > 1 && !blind) {
                solver_.restore(before);
                step = tried * std::max(0.1, factor);
                if (step < shortest_) {
                    if (++blind_steps > 1000) give_up();
                    blind = true;
                    step = shortest_;
                }
                continue;
            }
            const bool restrained = factor < 1.2 && tried < 0.9 * longest_step();
            const bool damped = !euler_ && !blind && previous_step_ > 0 && is_ringing(restrained) && damp(tried);
            solve_rows(target, euler_ || blind || damped);
            take_over();
            previous_step_ = blind || damped ? 0 : tried;
            time_ = target;
            count_step();
            points_.push_back({time_, read()});
            write_rows();
            if (points_.size() > 2) points_.erase(points_.begin());
            // Small changes are not worth it: with an unchanged step, a linear circuit keeps its factored matrix.
            if (damped) step = tried;
            else if (blind || factor > 1.2) step = tried * (blind ? 2 : std::min(factor, 2.0));
            else step = tried;
            blind = false;
        }
    }

    // The trapezoidal rule never settles where a time constant is much shorter than the step: the solution jumps from
    // one side of the right value to the other. The jumps are within the tolerance, but the flows that belong to them
    // are large and keep the step short. Two backward Euler steps end that. They are tried now and then when the step
    // does not grow, and used if they agree with the trapezoidal rule within the tolerance.
    bool is_ringing(bool restrained) {
        if (damping_left_ > 0) return true;
        if (!restrained || ++restrained_steps_ < patience_) return false;
        restrained_steps_ = 0;
        damping_left_ = 2;
        return true;
    }

    // Replaces the solution of the trapezoidal rule for this step by that of backward Euler. False if they differ.
    bool damp(double step) {
        const Solver::Snapshot trapezoidal = solver_.save();
        std::vector<double> values(state_.size());
        for (std::size_t i = 0; i < values.size(); ++i) values[i] = solver_.storage_state(i).hi;
        prepare(step, true);
        bool agrees = solver_.solve() == Solver::Outcome::solved;
        for (std::size_t i = 0; i < values.size() && agrees; ++i)
            agrees = std::fabs(solver_.storage_state(i).hi - values[i]) <= tolerated_error(i, values[i]);
        if (agrees) {
            if (--damping_left_ == 0) patience_ = shortest_patience;
            return true;
        }
        damping_left_ = 0;
        patience_ = std::min(2 * patience_, 1000);
        solver_.restore(trapezoidal);
        prepare(step, false);
        return false;
    }

    [[noreturn]] void give_up() const {
        throw Error(ErrorKind::time_step, "the calculation stopped at " + format_engineering(time_, "s", 6) + " of " +
                                              format_engineering(run_.stop, "s", 6) +
                                              ", because even the shortest time step gave no usable result");
    }

    void count_step() {
        if (++steps_ > limits_.steps)
            throw Error(ErrorKind::limit_exceeded, "more than " + std::to_string(limits_.steps) +
                                                       " time steps are needed, the limit; reached was " +
                                                       format_engineering(time_, "s", 6));
    }

    void set_sources(double time) { set_sources_before(time, 0); }

    // The values a very short while before `time`, on the tangent that holds at `time`.
    void set_sources_before(double time, double while_before) {
        for (std::size_t i = 0; i < network_.elements.size(); ++i) {
            const Element& element = network_.elements[i];
            if (element.kind != PartKind::voltage_source && element.kind != PartKind::current_source) continue;
            Wide value = detail::running_value(element.part->source, time, run_.step);
            if (while_before > 0)
                value -= Wide(detail::running_slope(element.part->source, time, run_.step)) * Wide(while_before);
            solver_.set_source(i, value);
        }
    }

    void prepare(double step, bool euler, bool hold = false) {
        for (std::size_t i = 0; i < state_.size(); ++i) {
            const Wide coupling = Wide(euler ? 1 : 2) * Wide(network_.storages[i].value) / Wide(step);
            const Wide flow = hold ? -state_[i].flow : (euler ? Wide() : state_[i].flow);
            const Wide memory = coupling * state_[i].value + flow;
            solver_.drive_storage(i, coupling, memory);
        }
    }

    // Accepts the solution as the new state.
    void take_over() {
        for (std::size_t i = 0; i < state_.size(); ++i) {
            State& state = state_[i];
            state.value = solver_.storage_state(i);
            state.flow = solver_.storage_flow(i);
            state.old_slope = state.slope;
            state.slope = (state.flow / Wide(network_.storages[i].value)).hi;
            state.peak = std::max(state.peak, std::fabs(state.value.hi));
        }
    }

    // The local error of the step just solved in relation to what is tolerated; above 1 it has to be repeated.
    //
    // It comes from the difference between the solution and a prediction by an explicit formula of the same order. The
    // leading error terms of both are known multiples of the same derivative, which gives the factor (Milne's device).
    double estimated_error(double step) const {
        double worst = 0;
        for (std::size_t i = 0; i < state_.size(); ++i) {
            const State& state = state_[i];
            const double before = state.value.hi;
            const double after = solver_.storage_state(i).hi;
            double predicted = before + step * state.slope;
            double share = 0.5;
            if (!euler_ && previous_step_ > 0) {
                const double ratio = step / previous_step_;
                predicted += step * ratio / 2 * (state.slope - state.old_slope);
                share = ratio / (3 * (1 + ratio));
            }
            worst = std::max(worst, share * std::fabs(after - predicted) / tolerated_error(i, after));
        }
        return worst;
    }

    double tolerated_error(std::size_t storage, double value) const {
        const SolverOptions& options = network_.circuit.options();
        const State& state = state_[storage];
        const double size = std::max({std::fabs(state.value.hi), std::fabs(value), 0.01 * state.peak});
        const double smallest = network_.storages[storage].is_inductor ? options.current_tolerance : options.voltage_tolerance;
        // The errors of many steps add up, so a single one gets a tenth of the tolerance.
        return 0.1 * (options.relative_tolerance * size + smallest);
    }

    double next_corner() const {
        // Corners that are closer than this cannot be told apart; the two short steps would lead beyond them.
        const double from = time_ + 4 * shortest_;
        double corner = run_.stop;
        for (const Element& element : network_.elements)
            corner = std::min(corner, detail::next_corner(element.part->source.waveform, from, run_.step));
        return run_.stop - corner < 4 * shortest_ ? run_.stop : corner;
    }

    double longest_step() const {
        double longest = longest_;
        for (const Element& element : network_.elements)
            longest = std::min(longest, detail::longest_smooth_step(element.part->source.waveform, time_, run_.step));
        return std::max(longest, shortest_);
    }

    // ---- output --------------------------------------------------------------------------------------------------

    std::vector<double> read() const {
        std::vector<double> values;
        values.reserve(probes_.probes.size());
        detail::read_probes(solver_, probes_, values);
        return values;
    }

    double time_of(std::uint64_t row) const { return std::min(static_cast<double>(row) * run_.step, run_.stop); }

    // With diodes, a voltage without a capacitance can go from one end of its range to the other within a step, which no
    // interpolation follows. The rows inside of the step from the last state to `target`, which has just been solved, are
    // therefore solved as well, each by a shorter step from the same state.
    void solve_rows(double target, bool euler) {
        if (network_.junctions.empty() || next_row_ > last_row_ || time_of(next_row_) >= target) return;
        const Solver::Snapshot accepted = solver_.save();
        for (std::uint64_t row = next_row_; row <= last_row_ && time_of(row) < target; ++row) {
            const double at = time_of(row);
            solved_rows_.emplace_back();  // empty: interpolate after all
            if (at - time_ < shortest_) continue;
            set_sources(at);
            prepare(at - time_, euler);
            if (solver_.solve() == Solver::Outcome::solved) solved_rows_.back() = read();
            solver_.restore(accepted);
        }
        set_sources(target);
        prepare(target - time_, euler);
    }

    // Writes all rows up to the present time. Between the calculated points they are those of solve_rows(), or lie on a
    // parabola through the last three points (trapezoidal rule) or a straight line through two (backward Euler), which
    // is as exact as the steps themselves.
    void write_rows() {
        std::vector<double> row;
        const std::vector<std::vector<double>> solved = std::move(solved_rows_);
        solved_rows_.clear();
        for (std::size_t index = 0; next_row_ <= last_row_; ++next_row_, ++index) {
            const double at = time_of(next_row_);
            if (at > time_) return;
            row.assign(1, at);
            const Point& last = points_.back();
            if (index < solved.size() && !solved[index].empty()) {
                row.insert(row.end(), solved[index].begin(), solved[index].end());
            } else if (points_.size() == 1 || at == last.time) {
                row.insert(row.end(), last.values.begin(), last.values.end());
            } else {
                const Point& one = points_[points_.size() - 2];
                const double x = at - last.time;
                const double x1 = one.time - last.time;
                const bool parabola = points_.size() > 2 && !euler_ && points_[points_.size() - 3].time < one.time;
                const double x2 = parabola ? points_[points_.size() - 3].time - last.time : 0;
                for (std::size_t i = 0; i < last.values.size(); ++i) {
                    const double slope = (one.values[i] - last.values[i]) / x1;
                    double value = last.values[i] + x * slope;
                    if (parabola) {
                        const double far_slope = (points_[points_.size() - 3].values[i] - last.values[i]) / x2;
                        value += x * (x - x1) * (far_slope - slope) / (x2 - x1);
                    }
                    if (!std::isfinite(value)) detail::fail_too_large(probes_.columns[i].name);
                    row.push_back(value);
                }
            }
            receiver_.row(row);
        }
    }

    const Network& network_;
    const TransientRun& run_;
    const detail::ProbeList& probes_;
    const Receiver& receiver_;
    const RunLimits& limits_;
    Solver solver_;
    const double shortest_;
    double longest_ = 0;
    std::vector<State> state_;
    const bool euler_;

    double time_ = 0;
    double previous_step_ = 0;  // 0 directly after a corner
    static constexpr int shortest_patience = 8;
    int patience_ = shortest_patience;  // steps without growth before damping is tried
    int restrained_steps_ = 0;
    int damping_left_ = 0;
    std::vector<Point> points_;  // the last calculated ones since the corner, at most three
    std::vector<std::vector<double>> solved_rows_;  // from next_row_ on
    std::uint64_t steps_ = 0;
    std::uint64_t next_row_ = 0;
    std::uint64_t last_row_ = 0;
};

void check_pulses(const Circuit& circuit, const TransientRun& run) {
    for (const Part& part : circuit.parts()) {
        const auto* pulse = std::get_if<PulseWave>(&part.source.waveform);
        if (pulse == nullptr || !pulse->period) continue;
        const double needed = (pulse->rise > 0 ? pulse->rise : run.step) + pulse->width.value_or(0) +
                              (pulse->fall > 0 ? pulse->fall : run.step);
        if (needed > *pulse->period * (1 + 1e-12))
            throw Error(ErrorKind::invalid_value,
                        "the pulse of " + part.name + " takes " + format_engineering(needed, "s", 6) +
                            " with the print step as rise or fall time, longer than its period of " +
                            format_engineering(*pulse->period, "s", 6),
                        {part.name});
    }
}

}  // namespace

void transient(const Circuit& circuit, const TransientRun& run, const std::vector<Quantity>& outputs,
               const Receiver& receiver, const RunLimits& limits) {
    detail::require_valid(circuit, run);
    check_pulses(circuit, run);
    const Network network(circuit);
    detail::check_structure(network, !run.use_initial);
    const detail::ProbeList probes = detail::make_probes(network, outputs);
    detail::check_row_count(detail::count_points(run.stop, run.step) - std::ceil(run.start / run.step - 1e-9), limits);
    const auto check_steps = [&](double steps, const char* why) {
        if (steps > static_cast<double>(limits.steps))
            throw Error(ErrorKind::limit_exceeded, std::string(why) + " that more than " + std::to_string(limits.steps) +
                                                       " time steps would be needed, the limit");
    };
    for (const Part& part : circuit.parts())
        check_steps(detail::forced_steps(part.source.waveform, run.stop), "the sources change so often");
    if (circuit.options().largest_step) check_steps(run.stop / *circuit.options().largest_step, "maxstep is so short");

    std::vector<Column> columns = {{"time", "s"}};
    columns.insert(columns.end(), probes.columns.begin(), probes.columns.end());
    receiver.begin(columns);
    Run(network, run, probes, receiver, limits).run();
}

Table transient(const Circuit& circuit, const TransientRun& run, const std::vector<Quantity>& outputs, const RunLimits& limits) {
    Table table;
    transient(circuit, run, outputs, detail::collect_into(table), limits);
    return table;
}

}  // namespace nodewise
