#include "model/arrangement.hpp"

#include <algorithm>
#include <utility>

#include "term/text.hpp"

namespace model {
namespace {

constexpr std::pair<Column, std::string_view> column_names[] = {
    {Column::cpu, "cpu"},     {Column::memory, "mem"}, {Column::time, "time"},       {Column::age, "age"},
    {Column::number, "pid"}, {Column::user, "user"},  {Column::command, "command"},
};

bool usually_ascending(Column column) {
    return column == Column::number || column == Column::user || column == Column::command;
}

std::optional<double> number_for(const Process& process, Column column) {
    switch (column) {
        case Column::cpu: return process.cpu_percent;
        case Column::memory:
            return process.resident ? std::optional(static_cast<double>(*process.resident)) : std::nullopt;
        case Column::time: return process.cpu_seconds;
        case Column::age: return process.age_seconds;
        default: return static_cast<double>(process.identity.number);
    }
}

struct Entry {
    std::size_t position;
    std::uint64_t number;
    bool known;
    double value;
    std::string text;
};

}  // namespace

std::string_view name_of(Column column) {
    for (const auto& [candidate, name] : column_names) {
        if (candidate == column) return name;
    }
    return {};
}

std::optional<Order> parse_order(std::string_view text) {
    Order order;
    order.reversed = !text.empty() && text.front() == '-';
    if (order.reversed) text.remove_prefix(1);
    for (const auto& [column, name] : column_names) {
        if (name != text) continue;
        order.column = column;
        return order;
    }
    return std::nullopt;
}

bool is_ascending(const Order& order) { return usually_ascending(order.column) != order.reversed; }

std::vector<std::size_t> arrange(const Snapshot& snapshot, const Order& order, const Selection& selection) {
    const std::string wanted = term::fold_case(selection.text);
    const bool by_text = order.column == Column::user || order.column == Column::command;

    // The values are taken out once. They cannot change while the list is sorted, and texts are folded only once.
    std::vector<Entry> entries;
    entries.reserve(snapshot.processes.size());
    for (std::size_t position = 0; position < snapshot.processes.size(); ++position) {
        const Process& process = snapshot.processes[position];
        if (selection.user && process.user_number != selection.user) continue;
        if (!wanted.empty() && term::fold_case(process.command).find(wanted) == std::string::npos) continue;

        Entry entry{position, process.identity.number, true, 0, {}};
        if (by_text) {
            entry.text = order.column == Column::user ? process.user : term::fold_case(process.command);
            entry.known = !entry.text.empty();
        } else {
            const auto value = number_for(process, order.column);
            entry.known = value.has_value();
            entry.value = value.value_or(0);
        }
        entries.push_back(std::move(entry));
    }

    const bool ascending = is_ascending(order);
    std::sort(entries.begin(), entries.end(), [&](const Entry& a, const Entry& b) {
        if (a.known != b.known) return a.known;
        const int comparison = by_text ? a.text.compare(b.text) : a.value < b.value ? -1 : a.value > b.value ? 1 : 0;
        if (comparison != 0) return ascending ? comparison < 0 : comparison > 0;
        return a.number < b.number;
    });

    std::vector<std::size_t> positions;
    positions.reserve(entries.size());
    for (const Entry& entry : entries) positions.push_back(entry.position);
    return positions;
}

}  // namespace model
