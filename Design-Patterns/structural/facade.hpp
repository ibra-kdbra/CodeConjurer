#pragma once

#include "common/lesson.hpp"

#include <string>
#include <vector>

/// Facade: one call turns measured values into a report.
/// The parts that do the work are in report_parts.hpp; whoever only wants a report does not have to know them.
namespace patterns::facade {

enum class Style { text, markdown };

/// Role: facade. `data` has a place and a value in each line, such as "north,3.5"; a semicolon ends a line as well.
/// Throws InputError with the number of the line for the first mistake, so there is never half a report.
std::string report(const std::string& data, Style style);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::facade
