#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "nodewise/circuit.hpp"

// The rules that a circuit has to follow, as functions that describe a violation instead of throwing it. Circuit turns
// the first one into an Error; the netlist reader turns all of them into messages that point at the word concerned.
namespace nodewise::detail {

struct Violation {
    ErrorKind kind;
    std::string text;
    std::vector<std::string> names;
};

// The word of a part's description that a violation is about.
enum class PartField {
    name,
    first,
    second,
    sense_first,
    sense_second,
    control,
    model,
    value,
    initial,
    dc,
    ac_magnitude,
    ac_phase,
    waveform  // the element `index` of its argument list
};

struct PartViolation : Violation {
    PartField field;
    std::size_t index = 0;
};

std::optional<std::string> name_fault(const std::string& name);  // the reason why a name is not legal
std::optional<PartViolation> check_part(const Part& part, bool allow_negative_resistance);
std::optional<Violation> check_model(const DiodeModel& model);
std::optional<Violation> check_options(const SolverOptions& options);
std::optional<Violation> check_temperature(double celsius);
std::optional<Violation> check_title(const std::string& title);

// Things that several parts of the circuit decide together.
std::optional<Violation> check_references(const Circuit& circuit, const Part& part);
std::optional<Violation> check_analysis(const Circuit& circuit, const Analysis& analysis);
std::optional<Violation> check_output(const Circuit& circuit, const Quantity& quantity);

// "Both ends of R1 are on node 'a'": legal, but worth a warning. Empty when there is nothing to say.
std::string idle_part_warning(const Part& part);

[[noreturn]] void raise(const Violation& violation);

}  // namespace nodewise::detail
