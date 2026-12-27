#include "sparse_lu.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <set>

namespace nodewise::detail {

namespace {

// An entry that would be 0 without rounding must become 0, or it could be taken for a pivot. The margin is smaller than
// noise_level: conductances 28 orders of magnitude apart can meet in one entry before anything is lost.
constexpr double elimination_noise = 0x1p-96;

}  // namespace

template <class Number>
SparseLu<Number>::SparseLu(int size, std::vector<Position> positions)
    : size_(size),
      positions_(std::move(positions)),
      work_(static_cast<std::size_t>(size)),
      largest_(static_cast<std::size_t>(size)) {}

template <class Number>
bool SparseLu<Number>::factor(const std::vector<Number>& values) {
    if (has_order_ && eliminate(values, false)) return true;
    has_order_ = false;
    if (!choose_order(values)) return false;
    find_fill();
    has_order_ = true;
    return eliminate(values, true);
}

template <class Number>
bool SparseLu<Number>::choose_order(const std::vector<Number>& values) {
    // A pivot has to reach this part of the largest entry in its row. The arithmetic has digits to spare, so the
    // threshold can favour sparsity.
    constexpr double threshold = 1e-3;
    constexpr int rows_to_try = 6;

    const auto count = static_cast<std::size_t>(size_);
    std::vector<std::vector<Entry>> rows(count);  // sorted by column
    std::vector<std::vector<int>> columns(count);  // rows with an entry, unordered
    for (std::size_t i = 0; i < positions_.size(); ++i)
        rows[static_cast<std::size_t>(positions_[i].first)].push_back({positions_[i].second, values[i], magnitude(values[i])});
    for (std::size_t row = 0; row < count; ++row) {
        std::sort(rows[row].begin(), rows[row].end(), [](const Entry& a, const Entry& b) { return a.column < b.column; });
        for (const Entry& entry : rows[row]) columns[static_cast<std::size_t>(entry.column)].push_back(static_cast<int>(row));
    }

    std::set<std::pair<std::size_t, int>> rows_by_length;
    for (int row = 0; row < size_; ++row) rows_by_length.emplace(rows[static_cast<std::size_t>(row)].size(), row);
    std::vector<int> single_columns;  // may contain columns that have been used in the meantime
    for (int column = 0; column < size_; ++column) {
        if (columns[static_cast<std::size_t>(column)].size() == 1) single_columns.push_back(column);
    }
    std::vector<char> column_used(count, 0);
    pivot_row_.clear();
    pivot_column_.clear();
    std::vector<Entry> merged;

    const auto entry_in = [&](int row, int column) -> Entry* {
        auto& entries = rows[static_cast<std::size_t>(row)];
        const auto found = std::lower_bound(entries.begin(), entries.end(), column,
                                            [](const Entry& entry, int wanted) { return entry.column < wanted; });
        return found != entries.end() && found->column == column ? &*found : nullptr;
    };

    for (int step = 0; step < size_; ++step) {
        int best_row = -1;
        int best_column = -1;
        // A column with a single entry needs no elimination, so even a small pivot there does no harm.
        while (!single_columns.empty() && best_row < 0) {
            const int column = single_columns.back();
            single_columns.pop_back();
            const auto& members = columns[static_cast<std::size_t>(column)];
            if (column_used[static_cast<std::size_t>(column)] != 0 || members.size() != 1) continue;
            if (is_zero(entry_in(members[0], column)->value)) continue;
            best_row = members[0];
            best_column = column;
        }
        if (best_row < 0) {
            double best_cost = std::numeric_limits<double>::infinity();
            int tried = 0;
            for (auto candidate = rows_by_length.begin(); candidate != rows_by_length.end(); ++candidate) {
                const double others = static_cast<double>(candidate->first) - 1;
                if (best_cost <= others * others || (tried >= rows_to_try && best_row >= 0)) break;
                const auto& entries = rows[static_cast<std::size_t>(candidate->second)];
                double largest = 0;
                for (const Entry& entry : entries) largest = std::max(largest, magnitude(entry.value));
                if (largest == 0) continue;
                ++tried;
                for (const Entry& entry : entries) {
                    const double size = magnitude(entry.value);
                    if (size == 0 || size < threshold * largest) continue;
                    const double cost =
                        others * (static_cast<double>(columns[static_cast<std::size_t>(entry.column)].size()) - 1);
                    if (cost < best_cost) {
                        best_cost = cost;
                        best_row = candidate->second;
                        best_column = entry.column;
                    }
                }
            }
        }
        if (best_row < 0) {
            // Only zeros are left: no equation says anything about the remaining unknowns.
            failed_column_ = static_cast<int>(std::find(column_used.begin(), column_used.end(), 0) - column_used.begin());
            return false;
        }

        pivot_row_.push_back(best_row);
        pivot_column_.push_back(best_column);
        column_used[static_cast<std::size_t>(best_column)] = 1;
        auto& pivot_entries = rows[static_cast<std::size_t>(best_row)];
        rows_by_length.erase({pivot_entries.size(), best_row});
        const auto leave_column = [&](int column, int row) {
            auto& members = columns[static_cast<std::size_t>(column)];
            const auto found = std::find(members.begin(), members.end(), row);
            *found = members.back();
            members.pop_back();
            if (members.size() == 1) single_columns.push_back(column);
        };
        for (const Entry& entry : pivot_entries) leave_column(entry.column, best_row);

        const Number pivot = entry_in(best_row, best_column)->value;
        const std::vector<int> affected = columns[static_cast<std::size_t>(best_column)];
        for (const int row : affected) {
            auto& entries = rows[static_cast<std::size_t>(row)];
            rows_by_length.erase({entries.size(), row});
            const Number factor = entry_in(row, best_column)->value / pivot;
            merged.clear();
            auto mine = entries.begin();
            auto other = pivot_entries.begin();
            while (mine != entries.end() || other != pivot_entries.end()) {
                if (other == pivot_entries.end() || (mine != entries.end() && mine->column < other->column)) {
                    merged.push_back(*mine++);
                } else if (mine == entries.end() || other->column < mine->column) {
                    const Number value = -(factor * other->value);
                    merged.push_back({other->column, value, magnitude(value)});
                    columns[static_cast<std::size_t>(other->column)].push_back(row);
                    ++other;
                } else {
                    if (mine->column != best_column) {
                        const Number term = factor * other->value;
                        const Number value = mine->value - term;
                        const double largest = std::max(mine->largest, magnitude(term));
                        const bool nothing_left = magnitude(value) <= elimination_noise * largest;
                        merged.push_back({mine->column, nothing_left ? Number() : value, largest});
                    }
                    ++mine;
                    ++other;
                }
            }
            entries.swap(merged);
            rows_by_length.emplace(entries.size(), row);
        }
        columns[static_cast<std::size_t>(best_column)].clear();
        pivot_entries.clear();
    }
    return true;
}

template <class Number>
void SparseLu<Number>::find_fill() {
    const auto count = static_cast<std::size_t>(size_);
    std::vector<int> step_of_row(count);
    std::vector<int> step_of_column(count);
    for (int step = 0; step < size_; ++step) {
        step_of_row[static_cast<std::size_t>(pivot_row_[static_cast<std::size_t>(step)])] = step;
        step_of_column[static_cast<std::size_t>(pivot_column_[static_cast<std::size_t>(step)])] = step;
    }
    sources_.assign(count, {});
    for (std::size_t i = 0; i < positions_.size(); ++i) {
        const int row = step_of_row[static_cast<std::size_t>(positions_[i].first)];
        const int column = step_of_column[static_cast<std::size_t>(positions_[i].second)];
        sources_[static_cast<std::size_t>(row)].emplace_back(column, static_cast<int>(i));
    }

    lower_begin_.clear();
    upper_begin_.clear();
    column_.clear();
    eliminates_.assign(count, 0);
    std::vector<int> seen_in(count, -1);
    std::vector<int> upper;
    std::priority_queue<int, std::vector<int>, std::greater<>> lower;
    for (int row = 0; row < size_; ++row) {
        const auto add = [&](int column) {
            if (seen_in[static_cast<std::size_t>(column)] == row) return;
            seen_in[static_cast<std::size_t>(column)] = row;
            if (column < row) lower.push(column);
            else if (column > row) upper.push_back(column);
        };
        upper.clear();
        lower_begin_.push_back(static_cast<int>(column_.size()));
        for (const auto& [column, index] : sources_[static_cast<std::size_t>(row)]) add(column);
        while (!lower.empty()) {
            const int above = lower.top();
            lower.pop();
            column_.push_back(above);
            eliminates_[static_cast<std::size_t>(above)] = 1;
            for (int i = upper_begin_[static_cast<std::size_t>(above)]; i < lower_begin_[static_cast<std::size_t>(above) + 1]; ++i)
                add(column_[static_cast<std::size_t>(i)]);
        }
        std::sort(upper.begin(), upper.end());
        upper_begin_.push_back(static_cast<int>(column_.size()));
        column_.insert(column_.end(), upper.begin(), upper.end());
    }
    lower_begin_.push_back(static_cast<int>(column_.size()));
    value_.assign(column_.size(), Number());
    inverse_pivot_.assign(count, Number());
}

template <class Number>
bool SparseLu<Number>::eliminate(const std::vector<Number>& values, bool order_is_fresh) {
    constexpr double smallest_pivot = 1e-4;  // relative to its row, before the order is given up
    for (int row = 0; row < size_; ++row) {
        const auto k = static_cast<std::size_t>(row);
        const auto begin = static_cast<std::size_t>(lower_begin_[k]);
        const auto middle = static_cast<std::size_t>(upper_begin_[k]);
        const auto end = static_cast<std::size_t>(lower_begin_[k + 1]);
        const auto set = [&](int column, const Number& value) {
            work_[static_cast<std::size_t>(column)] = value;
            largest_[static_cast<std::size_t>(column)] = magnitude(value);
        };
        const auto without_noise = [&](std::size_t column) {
            return magnitude(work_[column]) <= elimination_noise * largest_[column] ? Number() : work_[column];
        };
        for (std::size_t i = begin; i < end; ++i) set(column_[i], Number());
        set(row, Number());
        for (const auto& [column, index] : sources_[k]) set(column, values[static_cast<std::size_t>(index)]);

        for (std::size_t i = begin; i < middle; ++i) {
            const auto above = static_cast<std::size_t>(column_[i]);
            const Number factor = without_noise(above) * inverse_pivot_[above];
            value_[i] = factor;
            if (is_zero(factor)) continue;
            const auto last = static_cast<std::size_t>(lower_begin_[above + 1]);
            for (auto j = static_cast<std::size_t>(upper_begin_[above]); j < last; ++j) {
                const auto column = static_cast<std::size_t>(column_[j]);
                const Number term = factor * value_[j];
                largest_[column] = std::max(largest_[column], magnitude(term));
                work_[column] -= term;
            }
        }
        double largest = 0;
        for (std::size_t i = middle; i < end; ++i) {
            value_[i] = without_noise(static_cast<std::size_t>(column_[i]));
            largest = std::max(largest, magnitude(value_[i]));
        }
        work_[k] = without_noise(k);
        const double pivot = magnitude(work_[k]);
        const bool large_enough = order_is_fresh || eliminates_[k] == 0 || pivot >= smallest_pivot * largest;
        const bool usable = pivot > 0 && std::isfinite(pivot) && large_enough;
        if (!usable) {
            failed_column_ = pivot_column_[k];
            return false;
        }
        inverse_pivot_[k] = Number(1.0) / work_[k];
    }
    return true;
}

// value - sum of the products in a range of row entries, and 0 when nothing but rounding is left of it.
template <class Number>
Number SparseLu<Number>::reduced(Number value, int begin, int end) const {
    double largest = magnitude(value);
    for (auto i = static_cast<std::size_t>(begin); i < static_cast<std::size_t>(end); ++i) {
        const Number term = value_[i] * work_[static_cast<std::size_t>(column_[i])];
        largest = std::max(largest, magnitude(term));
        value -= term;
    }
    return magnitude(value) <= noise_level * largest ? Number() : value;
}

template <class Number>
void SparseLu<Number>::solve(std::vector<Number>& vector) {
    for (std::size_t k = 0; k < work_.size(); ++k)
        work_[k] = reduced(vector[static_cast<std::size_t>(pivot_row_[k])], lower_begin_[k], upper_begin_[k]);
    for (std::size_t k = work_.size(); k-- > 0;)
        work_[k] = reduced(work_[k], upper_begin_[k], lower_begin_[k + 1]) * inverse_pivot_[k];
    for (std::size_t k = 0; k < work_.size(); ++k) vector[static_cast<std::size_t>(pivot_column_[k])] = work_[k];
}

// The computed x solves (A + E) x = b exactly, with |E| <= unit |L| |U| (N. J. Higham, "Accuracy and Stability of
// Numerical Algorithms", chapter 9). So the error is at most unit |U^-1| |L^-1| |L| |U| |x|, which is evaluated here from
// right to left. In contrast to a fraction of the largest entry, this bound is small for an unknown that is small itself
// and depends on small ones only: behind an attenuator, or in a separate part of the circuit.
template <class Number>
std::vector<double> SparseLu<Number>::rounding_errors(const std::vector<Number>& solution) const {
    constexpr double unit = elimination_noise;
    const std::size_t count = pivot_column_.size();
    // The sum of |factor| * numbers over a range of row entries.
    const auto sum = [this](const std::vector<double>& numbers, int begin, int end) {
        double total = 0;
        for (auto i = static_cast<std::size_t>(begin); i < static_cast<std::size_t>(end); ++i)
            total += magnitude(value_[i]) * numbers[static_cast<std::size_t>(column_[i])];
        return total;
    };
    std::vector<double> size(count);
    for (std::size_t k = 0; k < count; ++k) size[k] = magnitude(solution[static_cast<std::size_t>(pivot_column_[k])]);
    std::vector<double> upper(count);  // |U| |x|
    for (std::size_t k = 0; k < count; ++k)
        upper[k] = size[k] / magnitude(inverse_pivot_[k]) + sum(size, upper_begin_[k], lower_begin_[k + 1]);
    std::vector<double> error(count);
    for (std::size_t k = 0; k < count; ++k)
        error[k] = unit * (upper[k] + sum(upper, lower_begin_[k], upper_begin_[k])) + sum(error, lower_begin_[k], upper_begin_[k]);
    for (std::size_t k = count; k-- > 0;)
        error[k] = (error[k] + sum(error, upper_begin_[k], lower_begin_[k + 1])) * magnitude(inverse_pivot_[k]);
    std::vector<double> result(count);
    for (std::size_t k = 0; k < count; ++k) result[static_cast<std::size_t>(pivot_column_[k])] = error[k];
    return result;
}

template class SparseLu<Wide>;
template class SparseLu<WideComplex>;

}  // namespace nodewise::detail
