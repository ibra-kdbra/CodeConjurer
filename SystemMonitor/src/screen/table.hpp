// The columns of the process table.
#pragma once

#include <string>
#include <vector>

#include "model/arrangement.hpp"
#include "model/snapshot.hpp"

namespace screen {

enum class Field { number, user, state, cpu, memory, memory_share, time, age, command };

struct TableColumn {
    Field field;
    int start = 0;  // relative to the left edge of the table
    int width = 0;
};

// Chooses the columns for a width. In narrow tables AGE, TIME, MEM%, S and USER disappear in this order, then CPU% or,
// if the table is sorted by CPU use, MEM. Between two columns there is always an empty one.
std::vector<TableColumn> choose_columns(const model::Snapshot& snapshot, const std::vector<std::size_t>& shown,
                                        const model::Order& order, int width);

std::string title_of(Field field);
std::string text_of(Field field, const model::Process& process);
bool is_right_aligned(Field field);
// The field by which the table can be sorted, or nothing.
bool is_sorted_by(Field field, model::Column column);

}  // namespace screen
