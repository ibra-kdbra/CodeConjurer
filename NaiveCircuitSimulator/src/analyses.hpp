#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "network.hpp"
#include "nodewise/simulate.hpp"
#include "rules.hpp"

// Helpers that the analyses share.
namespace nodewise::detail {

// Refuses an analysis that would give too much output. `rows` may be larger than any integer.
inline void check_row_count(double rows, const RunLimits& limits) {
    if (rows <= static_cast<double>(limits.rows)) return;
    std::string count = "more than " + std::to_string(limits.rows);
    if (rows < 1e18) count = std::to_string(static_cast<std::uint64_t>(rows));
    throw Error(ErrorKind::limit_exceeded,
                "the analysis would give " + count + " rows of output, the limit is " + std::to_string(limits.rows));
}

// Number of points from `start` to `stop`. The last one counts although a step such as 0.1 is not exact.
inline double count_points(double distance, double step) { return std::floor(distance / step * (1 + 1e-14) + 1e-9) + 1; }

inline void require_valid(const Circuit& circuit, const Analysis& analysis) {
    if (const auto fault = check_analysis(circuit, analysis)) raise(*fault);
}

template <class Number>
BasicReceiver<Number> collect_into(BasicTable<Number>& table) {
    return {[&table](const std::vector<Column>& columns) { table.columns = columns; },
            [&table](const std::vector<Number>& row) { table.rows.push_back(row); }};
}

}  // namespace nodewise::detail
