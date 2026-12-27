#pragma once

#include <optional>
#include <stdexcept>
#include <vector>

#include "nodewise/circuit.hpp"

// A second way to calculate linear circuits, written for the tests: slow and simple, in exact fractions. Unlike the
// library it treats the current of every part as an unknown and does not look at the shape of the circuit. One choice
// is the same: a wire or source of 0 V with both ends on one node carries no current, although any would do.
namespace nodewise::test {

struct FractionOverflow : std::runtime_error {
    FractionOverflow() : std::runtime_error("the fractions got too long") {}
};

class Fraction {
public:
    using Integer = __int128;

    Fraction(long long value = 0) : top_(value) {}
    Fraction(Integer top, Integer bottom) : top_(top), bottom_(bottom) {
        const Integer divisor = common_divisor(top_, bottom_);
        top_ /= divisor;
        bottom_ /= divisor;
        if (bottom_ < 0) {
            top_ = -top_;
            bottom_ = -bottom_;
        }
    }

    bool is_zero() const { return top_ == 0; }
    double value() const { return static_cast<double>(static_cast<long double>(top_) / static_cast<long double>(bottom_)); }

    friend Fraction operator-(const Fraction& a, const Fraction& b) {
        const Integer divisor = common_divisor(a.bottom_, b.bottom_);
        const Integer a_part = b.bottom_ / divisor;
        const Integer b_part = a.bottom_ / divisor;
        Integer top = 0;
        if (__builtin_sub_overflow(times(a.top_, a_part), times(b.top_, b_part), &top)) throw FractionOverflow();
        return {top, times(a.bottom_, a_part)};
    }
    friend Fraction operator*(const Fraction& a, const Fraction& b) {
        const Integer first = common_divisor(a.top_, b.bottom_);
        const Integer second = common_divisor(b.top_, a.bottom_);
        return {times(a.top_ / first, b.top_ / second), times(a.bottom_ / second, b.bottom_ / first)};
    }
    friend Fraction operator/(const Fraction& a, const Fraction& b) { return a * Fraction(b.bottom_, b.top_); }

private:
    static Integer common_divisor(Integer a, Integer b) {
        while (b != 0) {
            const Integer rest = a % b;
            a = b;
            b = rest;
        }
        return a == 0 ? 1 : a < 0 ? -a : a;
    }
    static Integer times(Integer a, Integer b) {
        Integer result = 0;
        if (__builtin_mul_overflow(a, b, &result)) throw FractionOverflow();
        return result;
    }

    Integer top_ = 0;
    Integer bottom_ = 1;
};

struct ExactSolution {
    std::vector<std::string> nodes;
    std::vector<double> voltages;  // in the order of nodes
    std::vector<double> currents;  // in the order of the parts
};

// Nothing if there is not exactly one solution. All values of the circuit must be whole numbers. Parts: R W V I E G F H,
// and C and L at rest.
inline std::optional<ExactSolution> solve_exactly(const Circuit& circuit) {
    ExactSolution solution;
    for (const std::string& node : circuit.nodes()) {
        if (!is_reference(node)) solution.nodes.push_back(node);
    }
    const std::size_t nodes = solution.nodes.size();
    const std::size_t parts = circuit.parts().size();
    const std::size_t size = nodes + parts;
    std::vector<std::vector<Fraction>> rows(size, std::vector<Fraction>(size + 1));
    const auto node = [&](const std::string& name) -> std::optional<std::size_t> {
        for (std::size_t i = 0; i < nodes; ++i) {
            if (fold_node(solution.nodes[i]) == fold_node(name)) return i;
        }
        return std::nullopt;
    };
    const auto add = [](Fraction& entry, long long value) { entry = entry - Fraction(-value); };
    const auto add_voltage = [&](std::size_t row, const std::string& a, const std::string& b, long long factor) {
        if (const auto index = node(a)) add(rows[row][*index], factor);
        if (const auto index = node(b)) add(rows[row][*index], -factor);
    };
    const auto current_of = [&](const std::string& name) {
        return nodes + static_cast<std::size_t>(circuit.find(name) - circuit.parts().data());
    };
    for (std::size_t i = 0; i < parts; ++i) {
        const Part& part = circuit.parts()[i];
        const std::size_t row = nodes + i;
        const auto value = static_cast<long long>(part.value);
        if (const auto index = node(part.first)) add(rows[*index][row], 1);
        if (const auto index = node(part.second)) add(rows[*index][row], -1);
        const bool fixes_voltage = part.kind == PartKind::wire || part.kind == PartKind::voltage_source ||
                                   part.kind == PartKind::voltage_controlled_voltage;
        if (fixes_voltage && fold_node(part.first) == fold_node(part.second)) {
            add(rows[row][row], 1);
            continue;
        }
        switch (part.kind) {
            case PartKind::resistor:
                add_voltage(row, part.first, part.second, 1);
                add(rows[row][row], -value);
                break;
            case PartKind::wire:
            case PartKind::inductor: add_voltage(row, part.first, part.second, 1); break;
            case PartKind::capacitor: add(rows[row][row], 1); break;
            case PartKind::voltage_source:
                add_voltage(row, part.first, part.second, 1);
                add(rows[row][size], static_cast<long long>(part.source.dc.value_or(0)));
                break;
            case PartKind::current_source:
                add(rows[row][row], 1);
                add(rows[row][size], static_cast<long long>(part.source.dc.value_or(0)));
                break;
            case PartKind::voltage_controlled_voltage:
                add_voltage(row, part.first, part.second, 1);
                add_voltage(row, part.sense_first, part.sense_second, -value);
                break;
            case PartKind::voltage_controlled_current:
                add(rows[row][row], 1);
                add_voltage(row, part.sense_first, part.sense_second, -value);
                break;
            case PartKind::current_controlled_current:
                add(rows[row][row], 1);
                add(rows[row][current_of(part.control)], -value);
                break;
            case PartKind::current_controlled_voltage:
                add_voltage(row, part.first, part.second, 1);
                add(rows[row][current_of(part.control)], -value);
                break;
            case PartKind::diode: throw std::logic_error("not linear");
        }
    }
    for (std::size_t column = 0; column < size; ++column) {
        std::size_t pivot = column;
        while (pivot < size && rows[pivot][column].is_zero()) ++pivot;
        if (pivot == size) return std::nullopt;
        std::swap(rows[pivot], rows[column]);
        for (std::size_t row = 0; row < size; ++row) {
            if (row == column || rows[row][column].is_zero()) continue;
            const Fraction factor = rows[row][column] / rows[column][column];
            for (std::size_t i = column; i <= size; ++i) {
                if (!rows[column][i].is_zero()) rows[row][i] = rows[row][i] - factor * rows[column][i];
            }
        }
    }
    for (std::size_t i = 0; i < size; ++i)
        (i < nodes ? solution.voltages : solution.currents).push_back((rows[i][size] / rows[i][i]).value());
    return solution;
}

}  // namespace nodewise::test
