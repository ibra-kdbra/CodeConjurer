#include "settings.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>

namespace nimbus {
namespace {

constexpr auto makeTable() {
    std::array<Setting, settingCount> table{};
    std::size_t next = 0;
    const char* group = "";
#define GROUP(name) group = name;
#define NUMBER(id, key, name, unit, smallest, largest, start, help) table[next++] = {Id::id, group, key, name, unit, smallest, largest, start, help, false};
#define COUNT(id, key, name, unit, smallest, largest, start, help) table[next++] = {Id::id, group, key, name, unit, smallest, largest, start, help, true};
#include "settings.def"
#undef GROUP
#undef NUMBER
#undef COUNT
    return table;
}
constexpr std::array<Setting, settingCount> table = makeTable();

}  // namespace

double Setting::fit(double value) const {
    if (std::isnan(value)) return start;
    value = std::clamp(value, smallest, largest);
    return whole ? std::round(value) : value;
}

std::span<const Setting> allSettings() { return table; }
const Setting& settingOf(Id id) { return table[static_cast<std::size_t>(id)]; }

const Setting* findSetting(std::string_view key) {
    const auto found = std::find_if(table.begin(), table.end(), [&](const Setting& s) { return key == s.key; });
    return found == table.end() ? nullptr : &*found;
}

Settings::Settings() {
    for (const Setting& s : table) values_[static_cast<std::size_t>(s.id)] = s.start;
}

void Settings::set(Id id, double value) { values_[static_cast<std::size_t>(id)] = settingOf(id).fit(value); }

std::optional<double> readNumber(std::string_view text) {
    if (!text.empty() && text.front() == '+') text.remove_prefix(1);
    if (text.empty() || text.front() == '+') return std::nullopt;
    double value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(value)) return std::nullopt;
    return value + 0.0;  // no negative zero
}

std::string writeNumber(double value) {
    char text[32];
    const auto [end, error] = std::to_chars(text, text + sizeof text, value);
    return {text, error == std::errc{} ? end : text};
}

double readValue(const Setting& setting, std::string_view text) {
    const auto value = readNumber(text);
    if (value && setting.allows(*value)) return *value;
    throw std::invalid_argument(std::string(setting.key) + " must be " + (setting.whole ? "a whole number" : "a number") + " from " + writeNumber(setting.smallest) + " to " +
                                writeNumber(setting.largest) + ", not '" + std::string(text) + "'");
}

}  // namespace nimbus
