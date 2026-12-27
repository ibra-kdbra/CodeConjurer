#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "hailstone/trajectory.hpp"

namespace hailstone {

inline constexpr unsigned max_scan_threads = 256;
inline constexpr std::size_t max_scan_top = 10'000;
inline constexpr std::uint64_t max_scan_starts = INT64_MAX;

struct ScanOptions {
    Rule rule = Rule::standard;
    Limits limits;              // for every single start; Limits::stop ends the whole scan
    bool steps_records = true;  // starts with more steps than every earlier start of the range
    bool peak_records = true;   // the same for the peak
    std::size_t top = 0;        // also collect this many starts with most steps, at most max_scan_top
    unsigned threads = 0;       // 1 to max_scan_threads, 0: number of processors
    std::size_t table_bytes = std::size_t{64} << 20;  // upper limit for the lookup tables, at least 1 MiB

    // Called now and then with the number of finished starts, counted from the beginning of the range without gaps.
    // The calls come one at a time, but from any of the scanning threads. It must not start or wait for a scan.
    std::function<void(std::uint64_t finished, std::uint64_t total)> on_progress;
};

struct ScanRow {
    Natural n;
    std::uint64_t steps = 0;
    Natural peak;
};

struct ScanResult {
    Natural from;
    Natural to;
    std::uint64_t total = 0;     // number of starts in the range
    std::uint64_t finished = 0;  // the results cover the first `finished` starts, and nothing else
    // complete: the whole range. step_limit, digit_limit: start number `finished` (counted from 0) hit that limit.
    // interrupted: Limits::stop was set.
    Status status = Status::complete;
    std::vector<ScanRow> steps_records;  // in order of n
    std::vector<ScanRow> peak_records;   // in order of n
    std::vector<ScanRow> top;            // most steps first, the smaller start first among equals
};

// Looks at every start from `from` to `to`, both included. The result does not depend on the number of threads.
// Throws Error for from = 0, from > to, more than max_scan_starts starts, or options outside of their range.
ScanResult scan(const Natural& from, const Natural& to, const ScanOptions& options = {});

}  // namespace hailstone
