#pragma once

#include "options.hpp"

#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

namespace patterns {

/// Where an example reads and writes. Tests use streams in the memory.
struct Console {
    std::istream& in;
    std::ostream& out;
};

/// The parts of the text that `patterns show NAME` prints. Prose; the program breaks the lines.
struct Explanation {
    std::string intent;
    std::string problem;                                      ///< the same task without the pattern
    std::vector<std::pair<std::string, std::string>> roles;  ///< class in the example, role in the pattern
    std::string use;
    std::string avoid;
    std::string modern;  ///< what C++ offers instead
    std::string related;
};

/// One pattern with its example.
struct Lesson {
    std::string name;     ///< small letters with hyphens
    std::string title;
    std::string summary;  ///< one line
    Explanation explanation;
    std::vector<Option> options;
    void (*run)(const Options&, Console&);
};

struct Category {
    std::string name;
    std::vector<Lesson> lessons;
};

using Catalogue = std::vector<Category>;

/// The text of `patterns show NAME`.
std::string explain(const Category& category, const Lesson& lesson);

}  // namespace patterns
