#include "files/order.hpp"

#include <algorithm>
#include <utility>

#include "term/text.hpp"

namespace files {
namespace {

constexpr std::pair<SortBy, std::string_view> sort_names[] = {
    {SortBy::name, "name"}, {SortBy::bytes, "bytes"}, {SortBy::size, "size"}, {SortBy::time, "time"}, {SortBy::type, "type"}};

bool is_digit(char c) { return c >= '0' && c <= '9'; }

struct Keyed {
    Entry entry;
    int group = 0;            // not affected by the direction
    unsigned long long number = 0;  // larger ones first
    long nanoseconds = 0;
    std::string text;
};

std::string type_key(const Entry& entry) {
    if (entry.leads_to_directory()) return "0";
    const std::size_t dot = entry.name.rfind('.');
    const bool has_ending = dot != std::string::npos && dot > 0;
    return std::string("1") + static_cast<char>('0' + static_cast<int>(entry.kind)) +
           (has_ending ? natural_key(entry.name.substr(dot)) : std::string()) + '\0';
}

}  // namespace

std::string_view name_of(SortBy by) {
    for (const auto& [value, name] : sort_names) {
        if (value == by) return name;
    }
    return {};
}

std::optional<SortBy> parse_sort(std::string_view name) {
    for (const auto& [value, known] : sort_names) {
        if (known == name) return value;
    }
    return std::nullopt;
}

std::string natural_key(std::string_view name) {
    const std::string folded = term::fold_case(name);
    std::string key;
    key.reserve(folded.size() + 8);
    for (std::size_t at = 0; at < folded.size();) {
        if (!is_digit(folded[at])) {
            key += folded[at++];
            continue;
        }
        std::size_t end = at;
        while (end < folded.size() && is_digit(folded[end])) ++end;
        while (at + 1 < end && folded[at] == '0') ++at;
        // A number with more digits is larger. The length stands before the digits, behind a digit that keeps the place
        // of numbers among the other characters. Names have at most 255 bytes, but the function takes any text.
        const std::size_t length = std::min<std::size_t>(end - at, 0xFFFF);
        key += '0';
        key += static_cast<char>(length >> 8);
        key += static_cast<char>(length & 0xFF);
        key.append(folded, at, end - at);
        at = end;
    }
    return key;
}

void arrange(std::vector<Entry>& entries, const Order& order) {
    std::vector<Keyed> keyed;
    keyed.reserve(entries.size());
    for (Entry& entry : entries) {
        Keyed key;
        const bool directory_later = order.directories_first && !entry.leads_to_directory();
        key.group = (directory_later ? 2 : 0) + (entry.is_hidden() ? 1 : 0);
        switch (order.by) {
            case SortBy::bytes: break;
            case SortBy::name: key.text = natural_key(entry.name); break;
            case SortBy::type: key.text = type_key(entry) + natural_key(entry.name); break;
            case SortBy::size:
                key.number = entry.size;
                key.text = natural_key(entry.name);
                break;
            case SortBy::time:
                // Shifted so that times before 1970 stay in order.
                key.number = static_cast<unsigned long long>(entry.changed.tv_sec) + (1ULL << 63);
                key.nanoseconds = entry.changed.tv_nsec;
                key.text = natural_key(entry.name);
                break;
        }
        key.entry = std::move(entry);
        keyed.push_back(std::move(key));
    }
    std::sort(keyed.begin(), keyed.end(), [&](const Keyed& a, const Keyed& b) {
        if (a.group != b.group) return a.group < b.group;
        const Keyed& first = order.reversed ? b : a;
        const Keyed& second = order.reversed ? a : b;
        if (first.number != second.number) return first.number > second.number;
        if (first.nanoseconds != second.nanoseconds) return first.nanoseconds > second.nanoseconds;
        const int comparison = first.text.compare(second.text);
        return comparison != 0 ? comparison < 0 : first.entry.name < second.entry.name;
    });
    for (std::size_t index = 0; index < keyed.size(); ++index) entries[index] = std::move(keyed[index].entry);
}

}  // namespace files
