#include "decorator.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <algorithm>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace patterns::decorator {

namespace {

long long checked(const char* what, long long number, long long smallest = -largest) {
    if (number < smallest || number > largest) {
        throw std::invalid_argument(std::string(what) + " has to lie between " + std::to_string(smallest) + " and " +
                                    std::to_string(largest) + ", not at " + std::to_string(number));
    }
    return number;
}

/// The whole number nearest to dividend / divisor; a half goes up, also below zero. The division of C++ alone would
/// round towards zero and so treat levels below and above zero differently.
long long rounded(long long dividend, long long divisor) {
    const long long above = 2 * dividend + divisor;
    const long long below = 2 * divisor;
    return above / below - (above % below < 0 ? 1 : 0);
}

std::string to_text(const std::optional<long long>& level) { return level ? std::to_string(*level) : "-"; }

}  // namespace

Gauge::Gauge(std::vector<std::optional<long long>> levels) : levels_(std::move(levels)) {
    for (const auto& level : levels_) {
        if (level) checked("a level", *level);
    }
}

std::optional<Reading> Gauge::next() {
    if (next_ == levels_.size()) return std::nullopt;
    const Reading reading{static_cast<int>(next_), levels_[next_]};
    ++next_;
    trace::say("the gauge reports ", to_text(reading.level));
    return reading;
}

Stage::Stage(SeriesPtr inside) : inside_(std::move(inside)) {
    if (inside_ == nullptr) throw std::invalid_argument("there is no series to put a stage around");
}

std::optional<Reading> Stage::from_inside(const char* name) {
    const trace::Step step(name, " asks the series inside");
    return inside_->next();
}

Shift::Shift(SeriesPtr inside, long long by) : Stage(std::move(inside)), by_(checked("the number of shift", by)) {}

std::optional<Reading> Shift::next() {
    std::optional<Reading> reading = from_inside("shift");
    if (reading && reading->level) *reading->level += by_;
    return reading;
}

Clamp::Clamp(SeriesPtr inside, long long low, long long high)
    : Stage(std::move(inside)), low_(checked("a limit of clamp", low)), high_(checked("a limit of clamp", high)) {
    if (low > high) {
        throw std::invalid_argument("clamp needs the lower limit first, not " + std::to_string(low) + ".." +
                                    std::to_string(high));
    }
}

std::optional<Reading> Clamp::next() {
    std::optional<Reading> reading = from_inside("clamp");
    if (reading && reading->level) reading->level = std::clamp(*reading->level, low_, high_);
    return reading;
}

Smooth::Smooth(SeriesPtr inside, long long count)
    : Stage(std::move(inside)), count_(static_cast<std::size_t>(checked("the number of smooth", count, 1))) {}

std::optional<Reading> Smooth::next() {
    std::optional<Reading> reading = from_inside("smooth");
    if (!reading) return reading;
    last_.push_back(reading->level);
    if (reading->level) {
        sum_ += *reading->level;
        ++levels_;
    }
    if (last_.size() > count_) {
        if (last_.front()) {
            sum_ -= *last_.front();
            --levels_;
        }
        last_.pop_front();
    }
    if (reading->level) reading->level = rounded(sum_, levels_);
    return reading;
}

Round::Round(SeriesPtr inside, long long step)
    : Stage(std::move(inside)), step_(checked("the number of round", step, 1)) {}

std::optional<Reading> Round::next() {
    std::optional<Reading> reading = from_inside("round");
    if (reading && reading->level) reading->level = rounded(*reading->level, step_) * step_;
    return reading;
}

std::optional<Reading> Changes::next() {
    // A stage may ask more than once for each of its own readings; nobody outside notices it.
    while (std::optional<Reading> reading = from_inside("changes")) {
        if (passed_ && passed_->level == reading->level) continue;
        passed_ = reading;
        return reading;
    }
    return std::nullopt;
}

namespace {

std::string trimmed(const std::string& text) {
    const std::size_t begin = text.find_first_not_of(' ');
    return begin == std::string::npos ? "" : text.substr(begin, text.find_last_not_of(' ') + 1 - begin);
}

}  // namespace

SeriesPtr around(SeriesPtr series, const std::string& description) {
    const std::string stage = trimmed(description);
    const std::string name = stage.substr(0, stage.find(' '));
    const std::string rest = trimmed(stage.substr(name.size()));
    trace::say("\"", stage, "\" is put around the series");
    try {
        if (name == "changes" && rest.empty()) return std::make_unique<Changes>(std::move(series));
        if (name == "clamp") {
            const std::size_t dots = rest.find("..");
            const auto low = text::whole_number(rest.substr(0, dots));
            const auto high = text::whole_number(dots == std::string::npos ? "" : rest.substr(dots + 2));
            if (low && high) return std::make_unique<Clamp>(std::move(series), *low, *high);
        } else if (const auto number = text::whole_number(rest)) {
            if (name == "shift") return std::make_unique<Shift>(std::move(series), *number);
            if (name == "smooth") return std::make_unique<Smooth>(std::move(series), *number);
            if (name == "round") return std::make_unique<Round>(std::move(series), *number);
        }
    } catch (const std::invalid_argument& error) {
        throw InputError(error.what());
    }
    throw InputError(text::quoted(stage) +
                     " is no stage; there are \"changes\" and, with numbers of your choice, \"shift 5\", "
                     "\"clamp 0..300\", \"smooth 3\" and \"round 10\"");
}

std::vector<Reading> all_of(Series& series) {
    std::vector<Reading> readings;
    while (const auto reading = series.next()) readings.push_back(*reading);
    return readings;
}

std::vector<Option> options() {
    return {Option::text("levels", "LIST", "what the gauge reports, in centimetres; - is a gap")
                .with_default("212,218,225,999,-,231,236,238,238"),
            Option::text("stages", "LIST",
                         "up to 20 stages with commas between them, the one next to the gauge first: shift 5, "
                         "clamp 0..300, smooth 3, round 10, changes; without it some examples")};
}

namespace {

std::vector<std::optional<long long>> read_levels(const std::string& list) {
    std::vector<std::optional<long long>> levels;
    if (trimmed(list).empty()) return levels;
    for (const std::string& part : text::split(list, ',')) {
        const std::string word = trimmed(part);
        const auto level = text::whole_number(word);
        if (word != "-" && (!level || *level < -largest || *level > largest)) {
            throw InputError("level " + std::to_string(levels.size() + 1) + ": " + text::quoted(word) +
                             " is neither - nor a whole number from " + std::to_string(-largest) + " to " +
                             std::to_string(largest));
        }
        levels.push_back(level);
    }
    return levels;
}

struct Row {
    std::string title;
    std::vector<Reading> readings;
};

/// One column for each hour. If a series has no reading for an hour, the place remains empty.
void print(const std::vector<Row>& rows, std::size_t hours, std::ostream& out) {
    std::size_t title_width = 0;
    std::size_t width = hours == 0 ? 0 : std::to_string(hours - 1).size();
    for (const Row& row : rows) {
        title_width = std::max(title_width, row.title.size());
        for (const Reading& reading : row.readings) width = std::max(width, to_text(reading.level).size());
    }
    const auto print_line = [&](const std::string& title, const std::vector<std::string>& cells) {
        std::string line = text::padded(title, title_width);
        for (const std::string& cell : cells) line += std::string(width + 2 - cell.size(), ' ') + cell;
        line.erase(line.find_last_not_of(' ') + 1);
        out << line << '\n';
    };

    std::vector<std::string> cells;
    for (std::size_t hour = 0; hour < hours; ++hour) cells.push_back(std::to_string(hour));
    print_line("hour", cells);
    for (const Row& row : rows) {
        cells.assign(hours, "");
        for (const Reading& reading : row.readings) {
            cells[static_cast<std::size_t>(reading.hour)] = to_text(reading.level);
        }
        print_line(row.title, cells);
    }
}

}  // namespace

void run(const Options& options, Console& console) {
    const auto levels = read_levels(options.text("levels"));
    std::vector<std::string> lists = {"shift 5",
                                      "round 10, smooth 3",
                                      "smooth 3, round 10",
                                      "clamp 0..300, smooth 3",
                                      "smooth 3, clamp 0..300",
                                      "clamp 0..300, round 10, changes"};
    if (options.given("stages")) lists = {options.text("stages")};

    std::vector<Row> rows = {{"gauge", all_of(*std::make_unique<Gauge>(levels))}};
    for (const std::string& list : lists) {
        if (trimmed(list).empty()) continue;  // only the gauge
        SeriesPtr series = std::make_unique<Gauge>(levels);
        std::vector<std::string> stages = text::split(list, ',');
        if (stages.size() > 20) throw InputError("more than 20 stages: " + std::to_string(stages.size()));
        for (std::string& stage : stages) {
            series = around(std::move(series), stage);
            stage = trimmed(stage);
        }
        rows.push_back({text::joined(stages), all_of(*series)});
    }
    print(rows, levels.size(), console.out);
}

}  // namespace patterns::decorator
