#include "leaderboard.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <sstream>

namespace snake {

namespace {

constexpr const char* heading = "snake leaderboard 1";
constexpr long long largest_number = 1000000000000;

std::optional<long long> parse_number(const std::string& text)
{
    if (text.empty() || text.size() > 13 || text.find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;
    const long long value = std::stoll(text);
    return value <= largest_number ? std::optional<long long>(value) : std::nullopt;
}

bool is_date(const std::string& text)
{
    static const std::string pattern = "0000-00-00T00:00:00Z";
    if (text.size() != pattern.size())
        return false;
    for (std::size_t i = 0; i < text.size(); ++i)
        if (pattern[i] == '0' ? text[i] < '0' || text[i] > '9' : text[i] != pattern[i])
            return false;
    return true;
}

/// Bytes of the UTF-8 character at `at`; 0 if it is broken, a control character or invisible.
std::size_t printable_length(const std::string& text, std::size_t at)
{
    const auto byte = [&](std::size_t i) { return i < text.size() ? static_cast<unsigned char>(text[i]) : 0u; };
    const unsigned first = byte(at);
    if (first < 0x80)
        return first >= 0x20 && first != 0x7F ? 1 : 0;
    const std::size_t length = first >= 0xF0 && first < 0xF8 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 0;
    if (length == 0 || first >= 0xF8)
        return 0;
    std::uint32_t code = first & (0x7Fu >> length);
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(at + i) & 0xC0u) != 0x80u)
            return 0;
        code = code << 6 | (byte(at + i) & 0x3Fu);
    }
    const std::uint32_t smallest = length == 2 ? 0xA0 : length == 3 ? 0x800 : 0x10000;
    const bool surrogate = code >= 0xD800 && code <= 0xDFFF;
    const bool invisible = (code >= 0x200B && code <= 0x200F) || (code >= 0x2028 && code <= 0x202E)
                           || (code >= 0x2060 && code <= 0x206F) || code == 0xFEFF;
    return code < smallest || code > 0x10FFFF || surrogate || invisible ? 0 : length;
}

} // namespace

std::optional<std::size_t> Leaderboard::insert(const Record& record)
{
    const auto place = std::find_if(records_.begin(), records_.end(), [&](const Record& other) {
        return other.points < record.points || (other.points == record.points && other.date > record.date);
    });
    const auto index = static_cast<std::size_t>(place - records_.begin());
    if (index == length)
        return std::nullopt;
    records_.insert(place, record);
    if (records_.size() > length)
        records_.pop_back();
    return index;
}

std::string Leaderboard::to_text() const
{
    std::ostringstream text;
    text << heading << '\n';
    for (const Record& record : records_)
        text << record.points << '\t' << record.length << '\t' << record.settings << '\t' << record.date << '\t'
             << record.name << '\n';
    return text.str();
}

std::optional<Leaderboard> Leaderboard::from_text(const std::string& text)
{
    if (text.empty() || text.back() != '\n')
        return std::nullopt; // cut off
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line) || line != heading)
        return std::nullopt;
    Leaderboard board;
    while (std::getline(lines, line)) {
        std::istringstream parts(line);
        std::string points, snake_length, settings, date, name;
        std::getline(parts, points, '\t');
        std::getline(parts, snake_length, '\t');
        std::getline(parts, settings, '\t');
        std::getline(parts, date, '\t');
        std::getline(parts, name);
        const std::optional<long long> number = parse_number(points), cells = parse_number(snake_length);
        if (!number || !cells || *cells > 40000 || !is_date(date) || settings.empty() || settings != clean_name(settings)
            || name.empty() || name != clean_name(name))
            return std::nullopt;
        board.insert({*number, static_cast<int>(*cells), settings, date, name});
    }
    return board;
}

std::string clean_name(const std::string& raw)
{
    std::string name;
    std::size_t characters = 0;
    for (std::size_t at = 0; at < raw.size() && characters < 32;) {
        const std::size_t bytes = printable_length(raw, at);
        if (bytes == 0 || (raw[at] == ' ' && name.empty())) {
            ++at;
            continue;
        }
        name.append(raw, at, bytes);
        at += bytes;
        ++characters;
    }
    while (!name.empty() && name.back() == ' ')
        name.pop_back();
    return name.empty() ? "player" : name;
}

std::string date_now()
{
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm parts{};
#ifdef _WIN32
    const bool good = gmtime_s(&parts, &now) == 0;
#else
    const bool good = gmtime_r(&now, &parts) != nullptr;
#endif
    char text[32];
    if (!good || std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", &parts) == 0)
        return "1970-01-01T00:00:00Z";
    return text;
}

} // namespace snake
