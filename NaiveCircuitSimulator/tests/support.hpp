#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "nodewise/netlist.hpp"
#include "nodewise/simulate.hpp"

namespace nodewise {

// Shown by GoogleTest when a comparison fails.
inline void PrintTo(ErrorKind kind, std::ostream* out) { *out << "ErrorKind " << static_cast<int>(kind); }
inline void PrintTo(const Circuit& circuit, std::ostream* out) { *out << "\n" << write_netlist(circuit); }

namespace test {

// The circuit of a netlist that must not contain an error.
inline Circuit read(std::string_view text) {
    ReadResult result = read_netlist(text);
    std::string messages;
    for (const Message& message : result.messages) messages += format_message(message, "test") + "\n";
    if (!result.circuit) throw std::runtime_error("the netlist of a test is wrong:\n" + messages);
    return std::move(*result.circuit);
}

// All messages of a netlist without the lines of the excerpt.
inline std::vector<std::string> messages_of(std::string_view text, const ReadLimits& limits = {}) {
    std::vector<std::string> lines;
    for (const Message& message : read_netlist(text, limits).messages) {
        const std::string formatted = format_message(message, "t");
        lines.push_back(formatted.substr(0, formatted.find('\n')));
    }
    return lines;
}

// Runs something that has to throw Error and returns the error.
inline Error error_of(const std::function<void()>& action) {
    try {
        action();
    } catch (const Error& error) {
        return error;
    }
    ADD_FAILURE() << "no error was reported";
    return {ErrorKind::syntax, "", {}};
}
inline Error error_of(std::string_view netlist) {
    const Circuit circuit = read(netlist);
    return error_of([&] { operating_point(circuit); });
}

inline void expect_close(double actual, double expected, double relative, const std::string& what = "") {
    EXPECT_NEAR(actual, expected, relative * std::fabs(expected)) << what;
}

// Kirchhoff's laws: the currents at every node add up to 0, and so do the powers.
inline void expect_balance(const Circuit& circuit, const OperatingPoint& point, double relative = 1e-12) {
    std::map<std::string, double> sum;
    std::map<std::string, double> largest;
    for (const Part& part : circuit.parts()) {
        const double current = point.current(part.name);
        for (const auto& [node, sign] : {std::pair(fold_node(part.first), 1.0), std::pair(fold_node(part.second), -1.0)}) {
            sum[node] += sign * current;
            largest[node] = std::max(largest[node], std::fabs(current));
        }
    }
    for (const auto& [node, total] : sum) EXPECT_NEAR(total, 0, relative * largest[node]) << "currents at node " << node;
    EXPECT_NEAR(point.absorbed_power(), point.delivered_power(), relative * point.delivered_power());
}

}  // namespace test
}  // namespace nodewise
