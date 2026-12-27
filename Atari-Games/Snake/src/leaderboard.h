#pragma once

#include <optional>
#include <string>
#include <vector>

namespace snake {

struct Record {
    long long points = 0;
    int length = 0;
    std::string settings; ///< for example "40x40 normal deadly"
    std::string date;     ///< 2026-12-27T18:30:00Z
    std::string name;
};

/// The ten best results, the best one first, equal ones in the order of their date.
class Leaderboard {
public:
    static constexpr std::size_t length = 10;

    /// Returns the place from 0, or nothing if the record is not among the best.
    std::optional<std::size_t> insert(const Record& record);

    const std::vector<Record>& records() const { return records_; }
    long long best_points() const { return records_.empty() ? 0 : records_.front().points; }

    std::string to_text() const;
    /// Empty if any line is damaged.
    static std::optional<Leaderboard> from_text(const std::string& text);

private:
    std::vector<Record> records_;
};

/// Removes control characters and broken UTF-8 and cuts at 32 characters. "player" if nothing is left.
std::string clean_name(const std::string& raw);

std::string date_now();

} // namespace snake
