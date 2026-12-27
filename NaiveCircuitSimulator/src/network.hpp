#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "nodewise/circuit.hpp"
#include "wide.hpp"

namespace nodewise::detail {

// Unknowns are numbered: first the voltages of all nodes except the reference, then the voltages of nodes inside of
// diodes, then the currents of the parts that need one. This stands for "the reference" and for "none".
inline constexpr int none = -1;

struct Element {
    const Part* part = nullptr;
    PartKind kind = PartKind::resistor;
    int a = none;         // node voltages
    int b = none;
    int sense_a = none;   // E, G
    int sense_b = none;
    int current = none;   // V, E, H, W, L: the unknown that holds the current
    int control = none;   // F, H: the unknown that holds the controlling current
    int junction = none;  // D: index into Network::junctions
    int storage = none;   // C, L: index into Network::storages
};

struct Junction {
    int element = 0;
    int a = none;  // behind the series resistance, if there is one
    int b = none;
    int storage = none;          // the junction capacitance
    double saturation = 0;       // A
    double slope_voltage = 0;    // n k T / q
    double critical_voltage = 0; // above it, the exponential is too steep for full Newton steps
    double breakdown_voltage = 0;  // 0: none
    double breakdown_current = 0;
    double series_resistance = 0;
};

// A capacitance (its state is the voltage) or an inductance (its state is the current).
struct Storage {
    bool is_inductor = false;
    int a = none;
    int b = none;
    int current = none;  // of an inductor
    double value = 0;    // F or H
    double initial = 0;
};

// A circuit with numbers in place of names. It refers to the circuit, which must outlive it.
struct Network {
    explicit Network(const Circuit& circuit);  // throws when a part refers to something that is missing

    const Circuit& circuit;
    std::vector<std::string> nodes;  // the voltages that have a name
    std::vector<Element> elements;   // one for each part, in the same order
    std::vector<Junction> junctions;
    std::vector<Storage> storages;
    int voltages = 0;  // unknowns below this number are voltages, the others currents
    int unknowns = 0;

    int node(const std::string& name) const;  // none for the reference; the name must exist
    const Element& element(const std::string& name) const;

    std::string unknown_name(int unknown) const;       // of the node or part
    std::string describe_unknown(int unknown) const;   // "the voltage of node 'x'"

private:
    std::unordered_map<std::string, int> node_index_;
    std::unordered_map<std::string, int> element_index_;
    std::vector<int> owner_;  // element of each unknown from nodes.size() on
};

// Finds the faults that need no calculation and throws them as Error. `at_rest`: inductors are wires and capacitors
// are open; otherwise both are in motion, as at the start of a transient analysis with given initial values.
void check_structure(const Network& network, bool at_rest);

}  // namespace nodewise::detail
