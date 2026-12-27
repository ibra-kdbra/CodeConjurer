// Which processes are shown and in which order.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "model/snapshot.hpp"

namespace model {

enum class Column { cpu, memory, time, age, number, user, command };

struct Order {
    Column column = Column::memory;
    bool reversed = false;  // against the usual direction: large values first, names from A to Z, small numbers first
};

// The names that the option --sort knows: cpu, mem, time, age, pid, user, command.
std::string_view name_of(Column column);
std::optional<Order> parse_order(std::string_view text);  // with a leading '-' reversed
// True if the smallest value comes first.
bool is_ascending(const Order& order);

struct Selection {
    std::optional<std::uint32_t> user;
    std::string text;  // has to be part of the command, without regard to case
};

// The positions of the chosen processes in snapshot.processes. Missing values come last in both directions, equal ones
// in the order of their numbers.
std::vector<std::size_t> arrange(const Snapshot& snapshot, const Order& order, const Selection& selection);

}  // namespace model
