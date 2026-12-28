#pragma once

#include <cstddef>
#include <string>
#include <vector>

/// The four parts behind the facade: reader, checker, calculator and writer. Each one can be used alone.
/// Mistakes in the data are reported as InputError with the number of the line, counted from 1.
namespace patterns::facade {

struct Line {
    std::size_t number;
    std::string place;
    std::string value;
};

/// Reader: divides the data into lines, which end with a line end or a semicolon, and each line at its only comma.
/// Spaces around both halves are left out. Blank lines are skipped, but they count.
std::vector<Line> read_lines(const std::string& data);

struct Measurement {
    std::string place;
    double value;
};

/// Checker: a place has a name of 1 to 60 printable characters, a value is a number from -1e15 to 1e15.
std::vector<Measurement> check_lines(const std::vector<Line>& lines);

struct Summary {
    std::string place;
    std::size_t values;
    double smallest;
    double largest;
    double mean;
};

/// Calculator: one summary for each place, in the order in which the places appear for the first time.
/// The mean is right also if large values cancel each other out and only small ones remain.
std::vector<Summary> summarize(const std::vector<Measurement>& measurements);

/// Writers: columns for people, and a table in Markdown.
std::string as_text(const std::vector<Summary>& summaries);
std::string as_markdown(const std::vector<Summary>& summaries);

}  // namespace patterns::facade
