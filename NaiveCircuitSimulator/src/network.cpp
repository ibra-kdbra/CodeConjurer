#include "network.hpp"

#include <algorithm>
#include <cmath>

#include "rules.hpp"
#include "text.hpp"

namespace nodewise::detail {

namespace {

// Boltzmann constant divided by the elementary charge, both exact in the SI since 2019.
constexpr double volt_per_kelvin = 1.380649e-23 / 1.602176634e-19;

// A part between a node and itself whose voltage is 0 anyway has no influence, and its current is taken as 0.
bool is_idle(const Element& element) {
    return element.a == element.b &&
           (element.kind == PartKind::wire || element.kind == PartKind::voltage_source ||
            element.kind == PartKind::voltage_controlled_voltage);
}

}  // namespace

Network::Network(const Circuit& source) : circuit(source) {
    // The other analyses and the outputs of the circuit are not this one's concern: checking all of them every time
    // would make a file with many analyses slow.
    for (const Part& part : circuit.parts()) {
        if (const auto fault = check_references(circuit, part)) raise(*fault);
    }
    for (std::string& name : circuit.nodes()) {
        if (name == "0") continue;
        node_index_.emplace(fold_node(name), static_cast<int>(nodes.size()));
        nodes.push_back(std::move(name));
    }
    node_index_.emplace("0", none);
    voltages = static_cast<int>(nodes.size());

    const double kelvin = circuit.temperature() + 273.15;
    const std::vector<Part>& parts = circuit.parts();
    elements.reserve(parts.size());
    for (const Part& part : parts) {
        Element element;
        element.part = &part;
        element.kind = part.kind;
        element.a = node(part.first);
        element.b = node(part.second);
        if (!part.sense_first.empty()) {
            element.sense_a = node(part.sense_first);
            element.sense_b = node(part.sense_second);
        }
        const int index = static_cast<int>(elements.size());
        if (part.kind == PartKind::diode) {
            const DiodeModel* named = circuit.find_model(part.model);
            const DiodeModel model = named != nullptr ? *named : DiodeModel{};
            Junction junction;
            junction.element = index;
            junction.a = element.a;
            junction.b = element.b;
            junction.saturation = model.saturation_current;
            junction.slope_voltage = model.emission * kelvin * volt_per_kelvin;
            junction.critical_voltage =
                junction.slope_voltage * std::log(junction.slope_voltage / (std::sqrt(2.0) * junction.saturation));
            junction.breakdown_voltage = model.breakdown_voltage.value_or(0);
            junction.breakdown_current = model.breakdown_current;
            junction.series_resistance = model.series_resistance;
            if (model.series_resistance > 0) {
                junction.a = voltages++;
                owner_.push_back(index);
            }
            if (model.capacitance > 0) {
                junction.storage = static_cast<int>(storages.size());
                storages.push_back({false, junction.a, junction.b, none, model.capacitance, 0});
            }
            element.junction = static_cast<int>(junctions.size());
            junctions.push_back(junction);
        }
        element_index_.emplace(fold_name(part.name), index);
        elements.push_back(element);
    }

    unknowns = voltages;
    for (std::size_t i = 0; i < elements.size(); ++i) {
        Element& element = elements[i];
        const bool has_current = element.kind == PartKind::voltage_source || element.kind == PartKind::wire ||
                                 element.kind == PartKind::inductor ||
                                 element.kind == PartKind::voltage_controlled_voltage ||
                                 element.kind == PartKind::current_controlled_voltage;
        if (has_current && !is_idle(element)) {
            element.current = unknowns++;
            owner_.push_back(static_cast<int>(i));
        }
        if (element.kind == PartKind::capacitor || element.kind == PartKind::inductor) {
            element.storage = static_cast<int>(storages.size());
            storages.push_back({element.kind == PartKind::inductor, element.a, element.b, element.current,
                                element.part->value, element.part->initial.value_or(0)});
        }
    }
    for (Element& element : elements) {
        if (!element.part->control.empty()) element.control = this->element(element.part->control).current;
    }
}

int Network::node(const std::string& name) const { return node_index_.at(fold_node(name)); }

const Element& Network::element(const std::string& name) const {
    return elements[static_cast<std::size_t>(element_index_.at(fold_name(name)))];
}

std::string Network::unknown_name(int unknown) const {
    const auto index = static_cast<std::size_t>(unknown);
    if (index < nodes.size()) return nodes[index];
    return elements[static_cast<std::size_t>(owner_[index - nodes.size()])].part->name;
}

std::string Network::describe_unknown(int unknown) const {
    const std::string name = quote(unknown_name(unknown));
    if (static_cast<std::size_t>(unknown) < nodes.size()) return "the voltage of node " + name;
    return (unknown < voltages ? "the voltage inside of " : "the current of ") + name;
}

}  // namespace nodewise::detail
