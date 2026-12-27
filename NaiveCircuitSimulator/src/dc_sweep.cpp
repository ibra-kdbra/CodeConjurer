#include <cmath>

#include "analyses.hpp"
#include "nodewise/quantity.hpp"
#include "solver.hpp"

namespace nodewise {

namespace {

// The values of one swept part.
class Axis {
public:
    Axis(const detail::Network& network, const DcSweep::Axis& axis)
        : axis_(axis),
          element_(static_cast<std::size_t>(&network.element(axis.part) - network.elements.data())),
          is_resistor_(network.elements[element_].kind == PartKind::resistor),
          points_(detail::count_points(axis.stop - axis.start, axis.step)) {
        const Part& part = *network.elements[element_].part;
        const bool is_voltage = part.kind == PartKind::voltage_source;
        column = {part.name, is_resistor_ ? "ohm" : (is_voltage ? "V" : "A")};
    }

    double points() const { return points_; }

    // Multiples of the step instead of repeated sums, and `stop` itself where the last point is meant to be there.
    double value(std::uint64_t index) const {
        const double value = axis_.start + static_cast<double>(index) * axis_.step;
        return std::fabs(value - axis_.stop) <= 1e-6 * std::fabs(axis_.step) ? axis_.stop : value;
    }

    void apply(detail::Solver& solver, double value) const {
        if (is_resistor_) solver.set_resistance(element_, value);
        else solver.set_source(element_, value);
    }

    Column column;

private:
    const DcSweep::Axis& axis_;
    std::size_t element_;
    bool is_resistor_;
    double points_;
};

}  // namespace

void dc_sweep(const Circuit& circuit, const DcSweep& sweep, const std::vector<Quantity>& outputs,
              const Receiver& receiver, const RunLimits& limits) {
    detail::require_valid(circuit, sweep);
    const detail::Network network(circuit);
    detail::check_structure(network, true);
    const detail::ProbeList probes = detail::make_probes(network, outputs);
    const Axis inner(network, sweep.inner);
    const std::optional<Axis> outer = sweep.outer ? std::optional<Axis>(Axis(network, *sweep.outer)) : std::nullopt;
    detail::check_row_count(inner.points() * (outer ? outer->points() : 1), limits);

    std::vector<Column> columns = {inner.column};
    if (outer) columns.push_back(outer->column);
    columns.insert(columns.end(), probes.columns.begin(), probes.columns.end());
    receiver.begin(columns);

    detail::Solver solver(network);
    std::vector<double> row;
    const auto outer_points = static_cast<std::uint64_t>(outer ? outer->points() : 1);
    const auto inner_points = static_cast<std::uint64_t>(inner.points());
    for (std::uint64_t i = 0; i < outer_points; ++i) {
        std::string where;
        if (outer) {
            outer->apply(solver, outer->value(i));
            where = " and " + outer->column.name + " = " + format_engineering(outer->value(i), outer->column.unit, 6);
        }
        for (std::uint64_t j = 0; j < inner_points; ++j) {
            const double value = inner.value(j);
            inner.apply(solver, value);
            solver.solve_or_throw(" for " + inner.column.name + " = " + format_engineering(value, inner.column.unit, 6) + where);
            row.assign(1, value);
            if (outer) row.push_back(outer->value(i));
            detail::read_probes(solver, probes, row);
            receiver.row(row);
        }
    }
}

Table dc_sweep(const Circuit& circuit, const DcSweep& sweep, const std::vector<Quantity>& outputs, const RunLimits& limits) {
    Table table;
    dc_sweep(circuit, sweep, outputs, detail::collect_into(table), limits);
    return table;
}

}  // namespace nodewise
