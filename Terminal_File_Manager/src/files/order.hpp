// The order of a list.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "files/entry.hpp"

namespace files {

enum class SortBy { name, bytes, size, time, type };

struct Order {
    SortBy by = SortBy::name;
    bool reversed = false;
    bool directories_first = false;
};

std::string_view name_of(SortBy by);
std::optional<SortBy> parse_sort(std::string_view name);

// A text whose bytes are ordered like names should be: without regard to case, and numbers by their value.
std::string natural_key(std::string_view name);

// Sorts by name (a2, a10, B), by the bytes of the name, by size (largest first), by time (newest first) or by type. Entries
// that begin with a dot always come last. The result does not depend on the order before.
void arrange(std::vector<Entry>& entries, const Order& order);

}  // namespace files
