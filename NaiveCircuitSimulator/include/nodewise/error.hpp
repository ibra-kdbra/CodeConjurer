#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace nodewise {

// What went wrong, for callers that want to react instead of only showing the text.
enum class ErrorKind {
    // The description of the circuit is wrong.
    syntax,             // text that does not follow the netlist grammar
    invalid_name,       // a name with characters that are not allowed, or too long
    duplicate_name,     // two parts, models or parameters with the same name
    invalid_value,      // a number outside of the range that makes sense for its purpose
    unknown_name,       // a part, node, model or parameter that does not exist
    unsuitable_part,    // a part that exists but cannot be used in this place
    limit_exceeded,     // more nodes, parts, rows or bytes than allowed

    // The circuit is described correctly but has no solution.
    empty_circuit,
    no_reference,       // there is no node 0
    floating_nodes,     // nodes without any connection to node 0
    no_current_path,    // nodes that only get current pushed into them
    source_loop,        // a loop in which nothing determines the current
    wire_loop,          // the same, made of ideal wires alone
    singular,           // the equations have no unique solution
    no_convergence,     // the iteration for the diodes did not settle
    time_step,          // the transient analysis could not advance
    overflow            // a result does not fit into a floating point number
};

// True for the second group: a circuit without a solution, as opposed to a wrong description.
bool is_circuit_fault(ErrorKind kind) noexcept;

// Every failure of the library. names() lists the parts or nodes concerned, also when text() shows only the first few.
class Error : public std::runtime_error {
public:
    Error(ErrorKind kind, const std::string& text, std::vector<std::string> names = {})
        : std::runtime_error(text), kind_(kind), names_(std::move(names)) {}

    ErrorKind kind() const noexcept { return kind_; }
    const std::vector<std::string>& names() const noexcept { return names_; }

private:
    ErrorKind kind_;
    std::vector<std::string> names_;
};

}  // namespace nodewise
