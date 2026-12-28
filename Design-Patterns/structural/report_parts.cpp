#include "report_parts.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_map>

namespace patterns::facade {

namespace {

[[noreturn]] void fail(std::size_t line, const std::string& what) {
    throw InputError("line " + std::to_string(line) + ": " + what);
}

std::string trimmed(std::string_view value) {
    constexpr const char* blank = " \t\r";
    const std::size_t first = value.find_first_not_of(blank);
    if (first == std::string_view::npos) return "";
    return std::string(value.substr(first, value.find_last_not_of(blank) - first + 1));
}

}  // namespace

std::vector<Line> read_lines(const std::string& data) {
    std::vector<Line> lines;
    std::size_t number = 0;
    for (std::size_t start = 0; start <= data.size(); ++number) {
        const std::size_t end = std::min(data.find_first_of(";\n", start), data.size());
        const std::string line = trimmed(std::string_view(data).substr(start, end - start));
        start = end + 1;
        if (line.empty()) continue;
        const std::size_t comma = line.find(',');
        if (comma == std::string::npos)
            fail(number + 1, "a comma between place and value is missing in " + text::quoted(line));
        if (line.find(',', comma + 1) != std::string::npos)
            fail(number + 1, "there is more than one comma in " + text::quoted(line));
        lines.push_back({number + 1, trimmed(line.substr(0, comma)), trimmed(line.substr(comma + 1))});
    }
    return lines;
}

std::vector<Measurement> check_lines(const std::vector<Line>& lines) {
    constexpr std::size_t longest_name = 60;
    constexpr double largest_value =
        1e15;  // the gap between two doubles is 0.125 there; beyond, one decimal place is worth nothing
    std::vector<Measurement> measurements;
    for (const Line& line : lines) {
        if (line.place.empty()) fail(line.number, "the place has no name");
        const text::Decoded name = text::decode(line.place);
        const auto is_control = [](char32_t c) { return c < 0x20 || (c >= 0x7f && c < 0xa0); };
        if (name.replaced > 0 || std::any_of(name.characters.begin(), name.characters.end(), is_control)) {
            fail(line.number, "the name of the place cannot be printed: " + text::quoted(line.place));
        }
        if (name.characters.size() > longest_name) {
            fail(line.number, "the name of the place has more than " + std::to_string(longest_name) + " characters");
        }
        const auto value = text::real_number(line.value);
        if (!value || !std::isfinite(*value)) fail(line.number, text::quoted(line.value) + " is not a number");
        if (std::abs(*value) > largest_value)
            fail(line.number, "the value " + text::quoted(line.value) + " is not between -1e15 and 1e15");
        measurements.push_back({line.place, *value});
    }
    return measurements;
}

namespace {

/// Adds numbers and remembers, separately, what is lost by rounding at each step (the method of Neumaier).
/// Simply added, 1e15 + 0.3 - 1e15 would be 0.25.
class ExactSum {
public:
    void add(double value) {
        const double next = sum_ + value;
        lost_ += std::abs(sum_) >= std::abs(value) ? (sum_ - next) + value : (value - next) + sum_;
        sum_ = next;
    }
    double value() const { return sum_ + lost_; }

private:
    double sum_ = 0;
    double lost_ = 0;
};

}  // namespace

std::vector<Summary> summarize(const std::vector<Measurement>& measurements) {
    std::vector<Summary> summaries;
    std::vector<ExactSum> sums;
    std::unordered_map<std::string, std::size_t> numbers;
    for (const Measurement& one : measurements) {
        const auto [entry, is_new] = numbers.emplace(one.place, summaries.size());
        if (is_new) {
            summaries.push_back({one.place, 0, one.value, one.value, 0});
            sums.emplace_back();
        }
        Summary& summary = summaries[entry->second];
        ++summary.values;
        summary.smallest = std::min(summary.smallest, one.value);
        summary.largest = std::max(summary.largest, one.value);
        sums[entry->second].add(one.value);
    }
    for (std::size_t i = 0; i < summaries.size(); ++i) {
        summaries[i].mean = sums[i].value() / static_cast<double>(summaries[i].values);
    }
    return summaries;
}

std::string as_text(const std::vector<Summary>& summaries) {
    if (summaries.empty()) return "no values\n";
    std::vector<std::vector<std::string>> rows;
    std::vector<std::size_t> widths(3, 0);
    for (const Summary& summary : summaries) {
        rows.push_back({summary.place, text::counted(summary.values, "value"),
                        text::one_decimal(summary.smallest) + " to " + text::one_decimal(summary.largest),
                        "mean " + text::one_decimal(summary.mean)});
        for (std::size_t i = 0; i < widths.size(); ++i) widths[i] = std::max(widths[i], text::length(rows.back()[i]));
    }
    std::string result;
    for (const std::vector<std::string>& row : rows) {
        for (std::size_t i = 0; i < widths.size(); ++i) result += text::padded(row[i], widths[i] + 2);
        result += row.back() + '\n';
    }
    return result;
}

std::string as_markdown(const std::vector<Summary>& summaries) {
    std::string result = "| place | values | smallest | largest | mean |\n| --- | ---: | ---: | ---: | ---: |\n";
    for (const Summary& summary : summaries) {
        result += "| ";
        for (const char c : summary.place) {
            // These would divide the table or change the look of the name.
            if (std::string_view("\\|*_`<>[]~&").find(c) != std::string_view::npos) result += '\\';
            result += c;
        }
        result += " | " + std::to_string(summary.values) + " | " + text::one_decimal(summary.smallest) + " | " +
                  text::one_decimal(summary.largest) + " | " + text::one_decimal(summary.mean) + " |\n";
    }
    return result;
}

}  // namespace patterns::facade
