#pragma once

#include <string>
#include <vector>

#include "equations.hpp"
#include "network.hpp"
#include "nodewise/simulate.hpp"

namespace nodewise::detail {

// Calculates the voltages and currents of a network at one moment. The operating point, the DC sweep and every step
// of a transient analysis are such calculations; they differ in how capacitors and inductors are treated.
class Solver {
public:
    explicit Solver(const Network& network);

    // ---- what is to be calculated ----
    void set_source(std::size_t element, const Wide& value) { source_[element] = value; }
    void set_resistance(std::size_t element, double ohms);

    // Capacitors open, inductors as wires.
    void hold_storages();
    // Every storage behaves like a resistance and a source together, which stand for one time step (see transient.cpp).
    // `coupling` relates flow and state: flow = coupling * state - memory.
    void drive_storage(std::size_t storage, const Wide& coupling, const Wide& memory);

    // ---- calculating ----
    enum class Outcome { solved, not_converged, singular, overflow };

    // From the present state on, with Newton's method if there are diodes.
    Outcome solve();
    // The same, and when it fails, by way of easier circuits.
    Outcome settle();
    // Back to a circuit without voltage and current.
    void forget();
    // Whether the last solution is unique; `none` or the unknown at fault.
    int undetermined();

    // Turns the last outcome into an exception.
    [[noreturn]] void fail(Outcome outcome, const std::string& when) const;
    // Solves by settle(), checks that the solution is unique, and throws when there is none.
    void solve_or_throw(const std::string& when);

    OperatingPoint::Method method() const { return method_; }
    int iterations() const { return iterations_; }

    // ---- results ----
    Wide voltage(int a, int b) const;  // between two nodes
    Wide current(std::size_t element) const;
    Wide storage_state(std::size_t storage) const;
    Wide storage_flow(std::size_t storage) const;
    double junction_conductance(std::size_t junction) const { return junctions_[junction].conductance; }

    struct Snapshot;
    Snapshot save() const;
    void restore(const Snapshot& snapshot);

private:
    struct Places {
        CurrentPlaces through;    // R, C, G and the series resistance of D
        BranchPlaces branch;      // V, E, H, W, L
        int first_control = none; // E: v(sense_a), F: at node a, H: the controlling current
        int second_control = none;
    };
    struct JunctionState {
        double voltage = 0;      // where the characteristic is replaced by its tangent
        double current = 0;      // on the characteristic, at `voltage`
        double conductance = 0;  // slope of the tangent
        CurrentPlaces places;
    };
    struct StorageState {
        bool driven = false;
        Wide coupling;
        Wide memory;
        CurrentPlaces places;  // of a capacitance
    };

    void build_matrix();
    void build_right_side();
    void linearize(std::size_t junction);
    double limited(std::size_t junction, double wanted) const;
    bool find_excess();

    const Network& network_;
    Equations<Wide> equations_;
    std::vector<Places> places_;
    std::vector<Wide> source_;  // V, I
    std::vector<Wide> value_;   // conductance of R, gain of E, F, G, H
    std::vector<JunctionState> junctions_;
    std::vector<StorageState> storages_;
    std::vector<Wide> solution_;
    std::vector<Wide> next_;

    // The scale on which a diode sees voltages and currents; 0 in a linear circuit, which has no scale of its own.
    double least_voltage_ = 0;
    double least_current_ = 0;
    bool matrix_is_current_ = false;
    double shunt_;             // conductance parallel to the junctions
    double source_scale_ = 1;
    OperatingPoint::Method method_ = OperatingPoint::Method::direct;
    int iterations_ = 0;
    int worst_unknown_ = none;  // of the last failure
    double worst_change_ = 0;
    int excess_ = none;  // the junction with a current beyond all numbers

public:
    struct Snapshot {
        std::vector<Wide> solution;
        std::vector<JunctionState> junctions;
    };
};

// A quantity in terms of unknowns, ready to be read from a solver again and again.
struct Probe {
    Quantity::Kind kind = Quantity::Kind::voltage;
    int a = none;
    int b = none;
    std::size_t element = 0;
};

struct ProbeList {
    std::vector<Column> columns;
    std::vector<Probe> probes;
};

// All node voltages when `outputs` is empty. Throws unknown_name.
ProbeList make_probes(const Network& network, const std::vector<Quantity>& outputs);

// Appends the present values. Throws when one of them, such as the square of a large voltage, exceeds the numbers.
void read_probes(const Solver& solver, const ProbeList& list, std::vector<double>& row);

[[noreturn]] void fail_too_large(const std::string& what);

}  // namespace nodewise::detail
