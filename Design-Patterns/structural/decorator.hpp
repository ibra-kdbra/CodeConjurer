#pragma once

#include "common/lesson.hpp"

#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// Decorator: the hourly readings of a river gauge pass through corrections, limits, averages and so on, which can be
/// put around the gauge and around each other in any order and number.
namespace patterns::decorator {

/// What the gauge reports once an hour.
struct Reading {
    int hour;                        ///< 0 for the first one
    std::optional<long long> level;  ///< whole centimetres, may be negative; empty for a gap: nothing was measured
};

/// Limit for the levels of the gauge and for the numbers of all stages. No level can become too large for a
/// long long, as long as there are less than a million stages.
constexpr long long largest = 1'000'000;

/// Role: component. Hands out one reading after the other. Can be neither copied nor moved: a stage keeps the
/// series inside for its whole life.
class Series {
public:
    Series() = default;
    Series(const Series&) = delete;
    Series& operator=(const Series&) = delete;
    virtual ~Series() = default;

    /// The next reading; nothing at the end and after it.
    virtual std::optional<Reading> next() = 0;
};

using SeriesPtr = std::unique_ptr<Series>;

/// Role: concrete component. One level or gap for each hour.
class Gauge : public Series {
public:
    explicit Gauge(std::vector<std::optional<long long>> levels);
    std::optional<Reading> next() override;

private:
    std::vector<std::optional<long long>> levels_;
    std::size_t next_ = 0;
};

/// Role: decorator. A series that stands around another series. Whoever asks it for readings need not know that.
class Stage : public Series {
public:
    /// Throws std::invalid_argument for null.
    explicit Stage(SeriesPtr inside);

protected:
    std::optional<Reading> from_inside(const char* name);

private:
    SeriesPtr inside_;
};

// Roles: concrete decorators. Their constructors throw std::invalid_argument for numbers outside the limits. A gap
// passes through all of them as a gap: nobody invents a level that was not measured.

/// Adds the same number to each level, because the gauge hangs too low or too high.
class Shift : public Stage {
public:
    Shift(SeriesPtr inside, long long by);
    std::optional<Reading> next() override;

private:
    long long by_;
};

/// A level below `low` becomes `low`, one above `high` becomes `high`.
class Clamp : public Stage {
public:
    Clamp(SeriesPtr inside, long long low, long long high);
    std::optional<Reading> next() override;

private:
    long long low_;
    long long high_;
};

/// The moving average: the mean of the last `count` readings, the newest one included, in whole centimetres and
/// rounded like Round does. The first readings are averaged over those that there are. A gap takes a place among the
/// last readings but does not count for the mean.
class Smooth : public Stage {
public:
    Smooth(SeriesPtr inside, long long count);
    std::optional<Reading> next() override;

private:
    std::size_t count_;
    std::deque<std::optional<long long>> last_;
    long long sum_ = 0;     // of the levels in last_
    long long levels_ = 0;  // how many of last_ are no gaps
};

/// The nearest multiple of `step`. A level exactly in the middle goes up: with 10, the level 5 becomes 10 and -5
/// becomes 0. So it makes no difference if a whole number of steps is added before or after the rounding.
class Round : public Stage {
public:
    Round(SeriesPtr inside, long long step);
    std::optional<Reading> next() override;

private:
    long long step_;
};

/// Lets a reading pass only if it differs from the one that passed before it. The first one always passes, and the
/// first gap of several ones.
class Changes : public Stage {
public:
    using Stage::Stage;
    std::optional<Reading> next() override;

private:
    std::optional<Reading> passed_;
};

/// Puts the stage that `description` names around the series: "shift 5", "clamp 0..300", "smooth 3", "round 10" or
/// "changes". Throws InputError.
SeriesPtr around(SeriesPtr series, const std::string& description);

/// Role: client. Reads a series to its end and does not know what it consists of.
std::vector<Reading> all_of(Series& series);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::decorator
