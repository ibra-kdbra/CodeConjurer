#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "hailstone/trajectory.hpp"
#include "wide.hpp"

namespace hailstone::detail {

// Lookup tables that let a scan follow a sequence quickly. They give the exact number of steps, and for the peak an
// upper bound: enough to tell that a start cannot be a record. Starts that might be one are examined again exactly.
class ScanTables {
public:
    static constexpr std::uint64_t largest_table = std::uint64_t{1} << 21;

    ScanTables(Rule rule, std::uint64_t starts, std::size_t max_bytes);

    struct Estimate {
        bool known;           // false: the value left the machine type, or the steps exceed the limit
        std::uint64_t steps;  // exact
        u128 peak_bound;      // no visited value is larger
    };

    Estimate follow(u128 start, std::uint64_t max_steps) const {
        std::uint64_t steps = 0;
        u128 wide = start;
        u128 wide_top = start;
        std::uint64_t small_top = 0;
        for (;;) {
            while (wide > narrow_limit_) {
                if (wide > wide_limit_ || steps > max_steps) return {false, 0, 0};
                advance(wide, wide_top, steps);
            }
            // This loop needs no step limit: every start in the 64-bit range is known to reach 1 (T. Oliveira e Silva,
            // D. Barina), so it ends or leaves the range.
            auto small = low_word(wide);
            while (small >= table_size_ && small <= narrow_limit_) advance(small, small_top, steps);
            if (small < table_size_) {
                const Tail tail = tails_[static_cast<std::size_t>(small)];
                steps += tail.steps;
                const u128 top = std::max({wide_top, u128{small_top}, decode_peak(tail.peak_code)});
                return {steps <= max_steps, steps, top};
            }
            wide = small;
        }
    }

    std::size_t bytes() const { return jumps_.size() * sizeof(Jump) + tails_.size() * sizeof(Tail); }

private:
    // Effect of the next `bits_` halvings on a * 2^bits_ + b, for one b: the value becomes a * factor + addend, and
    // no value on the way exceeds a * top_factor + top_addend.
    struct Jump {
        std::uint32_t factor;
        std::uint32_t addend;
        std::uint32_t top_factor;
        std::uint32_t top_addend;
        std::uint32_t steps;
    };

    // The rest of the way from a small value: exact steps, and the peak rounded up to a short floating form.
    struct Tail {
        std::uint16_t steps;
        std::uint16_t peak_code;
    };

    template <class Word>
    void advance(Word& value, Word& top, std::uint64_t& steps) const {
        const Jump& jump = jumps_[static_cast<std::size_t>(value) & mask_];
        const Word a = value >> bits_;
        const Word highest = a * jump.top_factor + jump.top_addend;
        if (highest > top) top = highest;
        value = a * jump.factor + jump.addend;
        steps += jump.steps;
    }

    static std::uint16_t encode_peak(std::uint64_t peak);
    static u128 decode_peak(std::uint16_t code) { return u128{code & 0x3ffU} << (code >> 10); }

    void build_jumps(Rule rule);
    void build_tails(Rule rule);

    unsigned bits_;
    std::size_t mask_;
    std::uint64_t table_size_;    // tails_ covers the values below; at least 2^bits_, so that a is never 0 in advance()
    std::uint64_t narrow_limit_;  // largest value for which advance() cannot overflow 64 bits
    u128 wide_limit_;             // the same for 128 bits
    std::vector<Jump> jumps_;
    std::vector<Tail> tails_;
};

}  // namespace hailstone::detail
