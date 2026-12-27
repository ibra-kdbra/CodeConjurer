#include "scan_tables.hpp"

#include <algorithm>

namespace hailstone::detail {

ScanTables::ScanTables(Rule rule, std::uint64_t starts, std::size_t max_bytes) {
    // Small scans get small tables, because building them would take longer than the scan. Beyond 2^21 entries the
    // table outgrows the processor cache and gains nothing.
    bits_ = starts < 100'000 ? 10 : 14;
    const std::size_t for_tails = (max_bytes - (sizeof(Jump) << bits_)) / sizeof(Tail);
    table_size_ = std::uint64_t{1} << bits_;
    while (table_size_ < largest_table && table_size_ < starts / 4 && 2 * table_size_ <= for_tails)
        table_size_ *= 2;
    mask_ = (std::size_t{1} << bits_) - 1;
    build_jumps(rule);
    build_tails(rule);
}

void ScanTables::build_jumps(Rule rule) {
    jumps_.resize(mask_ + 1);
    std::uint64_t largest_factor = 1;
    std::uint64_t largest_addend = 0;
    for (std::size_t b = 0; b <= mask_; ++b) {
        // The same bookkeeping as for the blocks in trajectory.cpp: a * m + c, starting with a * 2^bits + b.
        std::uint64_t m = mask_ + 1;
        std::uint64_t c = b;
        std::uint64_t top_m = 0;
        std::uint64_t top_c = 0;
        std::uint32_t steps = 0;
        const auto visit = [&] {
            top_m = std::max(top_m, m);
            top_c = std::max(top_c, c);
            ++steps;
        };
        for (unsigned halvings = 0; halvings < bits_; ++halvings) {
            if (c & 1) {
                m *= 3;
                c = 3 * c + 1;
                if (rule == Rule::standard) visit();
            }
            m >>= 1;
            c >>= 1;
            visit();
        }
        jumps_[b] = {static_cast<std::uint32_t>(m), static_cast<std::uint32_t>(c), static_cast<std::uint32_t>(top_m),
                     static_cast<std::uint32_t>(top_c), steps};
        largest_factor = std::max(largest_factor, top_m);
        largest_addend = std::max(largest_addend, top_c);
    }
    narrow_limit_ = ((UINT64_MAX - largest_addend) / largest_factor) << bits_;
    wide_limit_ = ((~u128{0} - largest_addend) / largest_factor) << bits_;
}

void ScanTables::build_tails(Rule rule) {
    tails_.resize(static_cast<std::size_t>(table_size_));
    tails_[0] = {0, 0};
    tails_[1] = {0, 1};
    for (std::uint64_t start = 2; start < table_size_; ++start) {
        // Follow the sequence down to a smaller start, whose entry is already there.
        std::uint64_t value = start;
        std::uint64_t peak = start;
        std::uint32_t steps = 0;
        while (value >= start) {
            if (value & 1) {
                // No start below 2^21, the largest table, climbs above 2^38. A test verifies this.
                value = 3 * value + 1;
                if (rule == Rule::shortcut) value >>= 1;
                peak = std::max(peak, value);
            } else {
                value >>= 1;
            }
            ++steps;
        }
        const Tail& known = tails_[static_cast<std::size_t>(value)];
        const u128 known_peak = decode_peak(known.peak_code);
        std::uint16_t code = encode_peak(peak);
        if (known_peak > decode_peak(code)) code = known.peak_code;
        tails_[static_cast<std::size_t>(start)] = {static_cast<std::uint16_t>(steps + known.steps), code};
    }
}

std::uint16_t ScanTables::encode_peak(std::uint64_t peak) {
    unsigned shift = bit_length(peak) > 10 ? bit_length(peak) - 10 : 0;
    std::uint64_t mantissa = peak >> shift;
    if ((mantissa << shift) != peak) ++mantissa;  // round up: the code must never be below the peak
    if (mantissa == 1024) {
        mantissa = 512;
        ++shift;
    }
    return static_cast<std::uint16_t>(shift << 10 | mantissa);
}

}  // namespace hailstone::detail
