#pragma once

#include <complex>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nodewise/circuit.hpp"
#include "nodewise/error.hpp"

namespace nodewise {

struct RunLimits {
    std::uint64_t rows = 10'000'000;    // more output rows are refused before the calculation starts
    std::uint64_t steps = 100'000'000;  // the same for the internal time steps of a transient analysis
};

struct PartResult {
    std::string name;
    double voltage = 0;  // v(first) - v(second)
    double current = 0;  // from first through the part to second
    double power = 0;    // absorbed; negative for a part that delivers energy
};
struct NodeResult {
    std::string name;
    double voltage = 0;
    double remainder = 0;  // what the rounded voltage lacks, for differences between almost equal voltages
};

// The state of a circuit in which nothing changes any more.
class OperatingPoint {
public:
    // How the solution was found. The later ones are only tried when the earlier ones fail.
    enum class Method { direct, newton, conductance_stepping, source_stepping };

    OperatingPoint(std::vector<NodeResult> nodes, std::vector<PartResult> parts, Method method, int iterations);

    const std::vector<NodeResult>& nodes() const noexcept { return nodes_; }  // without the reference
    const std::vector<PartResult>& parts() const noexcept { return parts_; }  // in the order of the circuit

    // These throw unknown_name.
    double voltage(std::string_view node) const;
    double voltage(std::string_view node, std::string_view against) const;
    double current(std::string_view part) const { return part_result(part).current; }
    double power(std::string_view part) const { return part_result(part).power; }
    const PartResult& part_result(std::string_view part) const;
    double value(const Quantity& quantity) const;

    double delivered_power() const;  // sum over the parts that deliver energy, as a positive number
    double absorbed_power() const;   // sum over all others

    Method method() const noexcept { return method_; }
    int iterations() const noexcept { return iterations_; }

private:
    const NodeResult& node_result(std::string_view node) const;

    std::vector<NodeResult> nodes_;
    std::vector<PartResult> parts_;
    std::unordered_map<std::string, std::size_t> node_index_;
    std::unordered_map<std::string, std::size_t> part_index_;
    Method method_;
    int iterations_;
};

struct Column {
    std::string name;  // "time", "frequency", the name of a swept part, or a quantity such as "v(out)"
    std::string unit;  // "s", "Hz", "V", "A", "W", "ohm"
};

// Rows of numbers; the independent variables come first.
template <class Number>
struct BasicTable {
    std::vector<Column> columns;
    std::vector<std::vector<Number>> rows;

    std::size_t index_of(std::string_view column) const;            // throws unknown_name
    std::vector<Number> column(std::string_view name) const;        // throws unknown_name
};
using Table = BasicTable<double>;
using AcTable = BasicTable<std::complex<double>>;  // the frequency has no imaginary part

// Receives a table piece by piece, for results that should not be kept in memory.
template <class Number>
struct BasicReceiver {
    std::function<void(const std::vector<Column>&)> begin;  // once, before the first row
    std::function<void(const std::vector<Number>&)> row;
};
using Receiver = BasicReceiver<double>;
using AcReceiver = BasicReceiver<std::complex<double>>;

// All of these leave the circuit alone and keep no state between calls, so that threads may share a constant circuit.
// `outputs` chooses the columns; without any, all node voltages are given. They throw Error.
OperatingPoint operating_point(const Circuit& circuit);

Table dc_sweep(const Circuit& circuit, const DcSweep& sweep, const std::vector<Quantity>& outputs = {},
               const RunLimits& limits = {});
void dc_sweep(const Circuit& circuit, const DcSweep& sweep, const std::vector<Quantity>& outputs,
              const Receiver& receiver, const RunLimits& limits = {});

// Small signals around the operating point. power() is not defined here and refused.
AcTable ac_sweep(const Circuit& circuit, const AcSweep& sweep, const std::vector<Quantity>& outputs = {},
                 const RunLimits& limits = {});
void ac_sweep(const Circuit& circuit, const AcSweep& sweep, const std::vector<Quantity>& outputs,
              const AcReceiver& receiver, const RunLimits& limits = {});

Table transient(const Circuit& circuit, const TransientRun& run, const std::vector<Quantity>& outputs = {},
                const RunLimits& limits = {});
void transient(const Circuit& circuit, const TransientRun& run, const std::vector<Quantity>& outputs,
               const Receiver& receiver, const RunLimits& limits = {});

// Looks for the faults that show without calculating: no part, no reference, floating nodes, source loops. The
// analyses do this themselves. Throws like they do.
void check_structure(const Circuit& circuit, const Analysis& analysis = OperatingPointRequest{});

// Phase in degrees, -180 < phase <= 180, and 20 log10 |value|, which is minus infinity for 0.
double phase_degrees(std::complex<double> value);
double decibel(std::complex<double> value);

}  // namespace nodewise
