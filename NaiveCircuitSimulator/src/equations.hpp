#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "network.hpp"
#include "sparse_lu.hpp"

namespace nodewise::detail {

// The equations of a circuit: a matrix with a fixed set of places for numbers, and a right-hand side. Row n of the
// voltages says that the currents leaving node n add up to 0; the other rows belong to parts whose current is unknown.
template <class Number>
class Equations {
public:
    explicit Equations(int unknowns) : size_(unknowns), right(static_cast<std::size_t>(unknowns)) {}

    // The index of a place in the matrix, `none` when the row or column is that of the reference.
    int place(int row, int column) {
        if (row == none || column == none) return none;
        const std::int64_t key = static_cast<std::int64_t>(row) * size_ + column;
        const auto [entry, is_new] = index_.emplace(key, static_cast<int>(positions_.size()));
        if (is_new) positions_.emplace_back(row, column);
        return entry->second;
    }

    // After the last call of place().
    void finish() {
        values.assign(positions_.size(), Number());
        solver_ = std::make_unique<SparseLu<Number>>(size_, positions_);
        index_.clear();
    }

    void add(int place, const Number& value) {
        if (place != none) values[static_cast<std::size_t>(place)] += value;
    }
    void add_right(int row, const Number& value) {
        if (row != none) right[static_cast<std::size_t>(row)] += value;
    }

    bool factor() { return solver_->factor(values); }
    int failed_unknown() const { return solver_->failed_column(); }
    void solve(std::vector<Number>& vector) { solver_->solve(vector); }

    // Rounding leaves something like 1e-32 V where the exact result is 0. Such entries of a solution become 0: those far
    // below the largest of their kind that could be rounding alone, and all that are far below the given scales.
    void remove_noise(std::vector<Number>& solution, int voltages, double least_voltage = 0, double least_current = 0) const {
        std::vector<double> error;  // rarely needed
        const auto clean = [&](std::size_t begin, std::size_t end, double scale) {
            double largest = 0;
            for (std::size_t i = begin; i < end; ++i) largest = std::max(largest, magnitude(solution[i]));
            for (std::size_t i = begin; i < end; ++i) {
                const double size = magnitude(solution[i]);
                if (size == 0 || size > noise_level * std::max(largest, scale)) continue;
                if (error.empty()) error = solver_->rounding_errors(solution);
                if (size <= noise_level * scale || size <= error[i]) solution[i] = Number();
            }
        };
        clean(0, static_cast<std::size_t>(voltages), least_voltage);
        clean(static_cast<std::size_t>(voltages), solution.size(), least_current);
    }

    bool is_finite() const {
        return std::all_of(values.begin(), values.end(), [](const Number& v) { return std::isfinite(magnitude(v)); });
    }

    const std::vector<std::pair<int, int>>& positions() const { return positions_; }

private:
    int size_;
    std::unordered_map<std::int64_t, int> index_;
    std::vector<std::pair<int, int>> positions_;
    std::unique_ptr<SparseLu<Number>> solver_;

public:
    std::vector<Number> values;
    std::vector<Number> right;
};

// The places of a part whose current depends on a voltage: the current g * (v(c) - v(d)) leaves node a and enters b.
// There are none when a and b or c and d are the same node: g would be added and taken away again in one place, and the
// rounding of the two sums would remain there. A trace of a large g is enough to hide that a matrix is singular.
struct CurrentPlaces {
    int ac = none;
    int ad = none;
    int bc = none;
    int bd = none;

    template <class Number>
    static CurrentPlaces make(Equations<Number>& equations, int a, int b, int c, int d) {
        if (a == b || c == d) return {};
        return {equations.place(a, c), equations.place(a, d), equations.place(b, c), equations.place(b, d)};
    }
    template <class Number>
    void add(Equations<Number>& equations, const Number& conductance) const {
        equations.add(ac, conductance);
        equations.add(ad, -conductance);
        equations.add(bc, -conductance);
        equations.add(bd, conductance);
    }
};

// The places of a part with an unknown current i. It leaves node a and enters b, and row i holds an equation
// v(a) - v(b) - ... = ....
struct BranchPlaces {
    int a_i = none;
    int b_i = none;
    int i_a = none;
    int i_b = none;
    int i_i = none;

    template <class Number>
    static BranchPlaces make(Equations<Number>& equations, int a, int b, int i, bool with_diagonal) {
        return {equations.place(a, i), equations.place(b, i), equations.place(i, a), equations.place(i, b),
                with_diagonal ? equations.place(i, i) : none};
    }
    template <class Number>
    void add(Equations<Number>& equations) const {
        equations.add(a_i, Number(1.0));
        equations.add(b_i, Number(-1.0));
        equations.add(i_a, Number(1.0));
        equations.add(i_b, Number(-1.0));
    }
};

// An entry of the matrix whose rounding can make the difference between a solution and none: the gain of a controlled
// source, a negative resistance, and for alternating current also inductances and capacitances. All entries with the
// same `part` stand for one number of the netlist.
template <class Number>
struct Sensitive {
    int part;
    int place;
    Number value;
};

// Numbers from -2 to -1 and from 1 to 2 that look random and are the same in every run.
class Arbitrary {
public:
    double next() {
        state_ = state_ * 6364136223846793005U + 1442695040888963407U;  // D. E. Knuth's linear congruential generator
        const double size = 1 + static_cast<double>((state_ >> 12) & 0xffffffffffU) * 0x1p-40;
        return (state_ >> 63) != 0 ? size : -size;
    }

private:
    std::uint64_t state_ = 20;
};

// Decides whether the factored equations have a unique solution as far as the numbers of the circuit are known. A gain
// of 0.1 is not exactly 0.1 in the machine, so a matrix that should be singular usually comes out as nearly so, and
// solving it gives enormous voltages without any meaning. To find that out, the last digit of all sensitive numbers is
// changed and the change of the solution for an arbitrary right-hand side is estimated. If digit 16 of the input
// changes digit 3 of the result, there is no solution to speak of. Returns the unknown that reacts most, or `none`.
//
// Networks of positive resistances alone cannot get into this state, however different the resistances are.
template <class Number>
int find_undetermined(Equations<Number>& equations, const std::vector<Sensitive<Number>>& sensitive, int voltages) {
    constexpr double input_rounding = 0x1p-50;
    constexpr double internal_rounding = 0x1p-96;
    constexpr double tolerated = 1e-3;
    if (sensitive.empty()) return none;

    Arbitrary arbitrary;
    const auto& positions = equations.positions();
    const std::size_t size = equations.right.size();
    std::vector<double> row_size(size, 0);
    for (std::size_t i = 0; i < positions.size(); ++i) {
        double& largest = row_size[static_cast<std::size_t>(positions[i].first)];
        largest = std::max(largest, magnitude(equations.values[i]));
    }
    std::vector<Number> solution(size);
    for (std::size_t i = 0; i < size; ++i) solution[i] = Number(arbitrary.next() * row_size[i]);
    equations.solve(solution);

    std::vector<Number> change(size);
    const auto disturb = [&](std::size_t place, const Number& value) {
        const auto [row, column] = positions[place];
        change[static_cast<std::size_t>(row)] += value * solution[static_cast<std::size_t>(column)];
    };
    for (std::size_t i = 0; i < positions.size(); ++i)
        disturb(i, equations.values[i] * Number(arbitrary.next() * internal_rounding));
    int part = none;
    double factor = 1;
    for (const Sensitive<Number>& entry : sensitive) {
        if (entry.place == none) continue;
        if (entry.part != part) factor = arbitrary.next();
        part = entry.part;
        disturb(static_cast<std::size_t>(entry.place), entry.value * Number(factor * input_rounding));
    }
    equations.solve(change);

    // Voltages and currents have different units and are judged separately.
    const auto judge = [&](std::size_t begin, std::size_t end) {
        double most_change = 0;
        double most = 0;
        std::size_t place = begin;
        for (std::size_t i = begin; i < end; ++i) {
            const double value = magnitude(solution[i]);
            if (!(value <= most)) {
                most = value;
                place = i;
            }
            const double changed = magnitude(change[i]);
            if (!(changed <= most_change)) most_change = changed;
        }
        const bool certain = most_change <= tolerated * most;  // false also when something is not a number
        return certain ? none : static_cast<int>(place);
    };
    const int voltage = judge(0, static_cast<std::size_t>(voltages));
    return voltage != none ? voltage : judge(static_cast<std::size_t>(voltages), size);
}

inline Wide difference_without_noise(const Wide& a, const Wide& b) {
    const Wide difference = a - b;
    return magnitude(difference) <= noise_level * std::max(magnitude(a), magnitude(b)) ? Wide() : difference;
}

}  // namespace nodewise::detail
