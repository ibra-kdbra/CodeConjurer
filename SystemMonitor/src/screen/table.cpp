#include "screen/table.hpp"

#include <algorithm>
#include <initializer_list>

#include "model/units.hpp"
#include "term/text.hpp"

namespace screen {
namespace {

int width_of_text(const std::string& text) { return static_cast<int>(text.size()); }

}  // namespace

std::string title_of(Field field) {
    switch (field) {
        case Field::number: return "PID";
        case Field::user: return "USER";
        case Field::state: return "S";
        case Field::cpu: return "CPU%";
        case Field::memory: return "MEM";
        case Field::memory_share: return "MEM%";
        case Field::time: return "TIME";
        case Field::age: return "AGE";
        case Field::command: return "COMMAND";
    }
    return {};
}

std::string text_of(Field field, const model::Process& process) {
    switch (field) {
        case Field::number: return std::to_string(process.identity.number);
        case Field::user: return process.user.empty() ? model::unknown : process.user;
        case Field::state: return process.state ? std::string(1, *process.state) : model::unknown;
        case Field::cpu: return model::percent_text(process.cpu_percent);
        case Field::memory: return model::memory_text(process.resident);
        case Field::memory_share: return model::percent_text(process.memory_percent);
        case Field::time: return model::duration_text(process.cpu_seconds);
        case Field::age: return model::duration_text(process.age_seconds);
        case Field::command: return process.command;
    }
    return {};
}

bool is_right_aligned(Field field) {
    return field != Field::user && field != Field::state && field != Field::command;
}

bool is_sorted_by(Field field, model::Column column) {
    switch (column) {
        case model::Column::cpu: return field == Field::cpu;
        case model::Column::memory: return field == Field::memory;
        case model::Column::time: return field == Field::time;
        case model::Column::age: return field == Field::age;
        case model::Column::number: return field == Field::number;
        case model::Column::user: return field == Field::user;
        case model::Column::command: return field == Field::command;
    }
    return false;
}

std::vector<TableColumn> choose_columns(const model::Snapshot& snapshot, const std::vector<std::size_t>& shown,
                                        const model::Order& order, int width) {
    // The widths follow the largest values of the whole list, not of the visible part, so that the table stands still
    // while it is scrolled.
    std::uint64_t largest_number = 0;
    double most_cpu = 0;
    double most_time = 0;
    double most_age = 0;
    int longest_user = 0;
    for (const std::size_t position : shown) {
        const model::Process& process = snapshot.processes[position];
        largest_number = std::max(largest_number, process.identity.number);
        most_cpu = std::max(most_cpu, process.cpu_percent.value_or(0));
        most_time = std::max(most_time, process.cpu_seconds.value_or(0));
        most_age = std::max(most_age, process.age_seconds.value_or(0));
        longest_user = std::max(longest_user, term::width_of(process.user));
    }
    const bool narrow = width < 40;
    const bool wide = width >= 116;
    std::vector<TableColumn> columns = {
        {Field::number, 0, std::max(narrow ? 5 : 7, width_of_text(std::to_string(largest_number)))},
        {Field::user, 0, std::clamp(longest_user, 8, wide ? 32 : 12)},
        {Field::state, 0, 1},
        {Field::cpu, 0, std::max(5, width_of_text(model::percent_text(most_cpu)))},
        {Field::memory, 0, 5},
        {Field::memory_share, 0, 5},
        {Field::time, 0, std::max(8, width_of_text(model::duration_text(most_time)))},
        {Field::age, 0, std::max(8, width_of_text(model::duration_text(most_age)))},
    };

    const auto left_for_command = [&] {
        int used = 0;
        for (const TableColumn& column : columns) used += column.width + 1;
        return width - used;
    };
    const auto remove = [&](Field field) {
        columns.erase(std::remove_if(columns.begin(), columns.end(),
                                     [&](const TableColumn& column) { return column.field == field; }),
                      columns.end());
    };
    const int least_command = width >= 76 ? 8 : 16;  // 76: everything is visible in 80 columns
    for (const Field field : {Field::age, Field::time, Field::memory_share, Field::state, Field::user}) {
        if (left_for_command() < least_command) remove(field);
    }
    if (left_for_command() < 6) remove(order.column == model::Column::cpu ? Field::memory : Field::cpu);
    columns.push_back({Field::command, 0, std::max(left_for_command(), 0)});

    int start = 0;
    for (TableColumn& column : columns) {
        column.start = start;
        start += column.width + 1;
    }
    return columns;
}

}  // namespace screen
