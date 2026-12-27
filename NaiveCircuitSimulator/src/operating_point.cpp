#include <cmath>

#include "nodewise/simulate.hpp"
#include "solver.hpp"

namespace nodewise {

OperatingPoint operating_point(const Circuit& circuit) {
    const detail::Network network(circuit);
    detail::check_structure(network, true);
    detail::Solver solver(network);
    solver.solve_or_throw("");

    std::vector<NodeResult> nodes;
    nodes.reserve(network.nodes.size());
    for (std::size_t i = 0; i < network.nodes.size(); ++i) {
        const detail::Wide voltage = solver.voltage(static_cast<int>(i), detail::none);
        nodes.push_back({network.nodes[i], voltage.hi, voltage.lo});
    }
    std::vector<PartResult> parts;
    parts.reserve(network.elements.size());
    for (std::size_t i = 0; i < network.elements.size(); ++i) {
        const detail::Element& element = network.elements[i];
        const detail::Wide voltage = solver.voltage(element.a, element.b);
        const detail::Wide current = solver.current(i);
        const detail::Wide power = voltage * current;
        if (!std::isfinite(voltage.hi)) detail::fail_too_large("the voltage of " + element.part->name);
        if (!std::isfinite(current.hi)) detail::fail_too_large("the current of " + element.part->name);
        if (!std::isfinite(power.hi)) detail::fail_too_large("the power of " + element.part->name);
        parts.push_back({element.part->name, voltage.hi, current.hi, power.hi});
    }
    OperatingPoint point(std::move(nodes), std::move(parts), solver.method(), solver.iterations());
    if (!std::isfinite(point.absorbed_power()) || !std::isfinite(point.delivered_power()))
        detail::fail_too_large("the power of all parts together");
    return point;
}

}  // namespace nodewise
