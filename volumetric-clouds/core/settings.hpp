// The settings: everything that decides how the picture looks.
#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace nimbus {

enum class Id {
#define GROUP(name)
#define NUMBER(id, key, name, unit, smallest, largest, start, help) id,
#define COUNT NUMBER
#include "settings.def"
#undef GROUP
#undef NUMBER
#undef COUNT
    Count_
};
inline constexpr std::size_t settingCount = static_cast<std::size_t>(Id::Count_);

struct Setting {
    Id id;
    const char* group;
    const char* key;
    const char* name;
    const char* unit;
    double smallest;
    double largest;
    double start;
    const char* help;
    bool whole;

    bool allows(double value) const { return value >= smallest && value <= largest && (!whole || value == static_cast<double>(static_cast<long long>(value))); }
    // The nearest value that is allowed.
    double fit(double value) const;
};
std::span<const Setting> allSettings();
const Setting& settingOf(Id id);
const Setting* findSetting(std::string_view key);

class Settings {
public:
    Settings();  // the start values

    double operator[](Id id) const { return values_[static_cast<std::size_t>(id)]; }
    int whole(Id id) const { return static_cast<int>((*this)[id]); }
    // Values outside the range become the nearest allowed one.
    void set(Id id, double value);

    // A picture of heights that replaces the hills; empty if there is none.
    std::string terrainFile;

    friend bool operator==(const Settings&, const Settings&) = default;

private:
    std::array<double, settingCount> values_{};
};

// A finite decimal number and nothing else, with a point. Independent of the locale.
std::optional<double> readNumber(std::string_view text);
// The shortest text that readNumber() turns into the same number.
std::string writeNumber(double value);
// The value for a setting, or std::invalid_argument with a message that names the key, the text and the range.
double readValue(const Setting& setting, std::string_view text);

}  // namespace nimbus
