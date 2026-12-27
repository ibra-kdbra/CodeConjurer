// The picture of the full-screen monitor. Drawing is a function of the state and the size, and nothing else.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "model/arrangement.hpp"
#include "model/snapshot.hpp"
#include "term/canvas.hpp"
#include "term/line_editor.hpp"

namespace screen {

enum class Mode { browse, filter, question, help };

struct State {
    model::Snapshot snapshot;
    std::vector<std::size_t> shown;  // positions in snapshot.processes, in the order of the table
    model::Order order;
    std::string filter;
    std::string user;  // the user whose processes are shown, empty for all

    std::optional<std::size_t> selected;  // line in `shown`
    std::size_t top = 0;                  // the first visible line
    int shift = 0;                        // by how many columns commands are moved to the left

    Mode mode = Mode::browse;
    term::LineEditor filter_line;
    std::optional<model::Process> asked_about;  // for Mode::question
    std::size_t help_top = 0;
    std::string message;

    double interval = 1;
    bool paused = false;
    bool per_core = false;
    bool ascii = false;
};

inline constexpr int least_rows = 5;
inline constexpr int least_columns = 20;

// Where the parts of the picture are for a certain size.
struct Layout {
    bool too_small = false;
    bool compact = false;    // one line instead of the upper part, no frames
    bool pairs = false;      // two values next to each other in the upper part
    int value_rows = 0;      // lines with values above the bars
    int core_rows = 0;       // lines with one bar per core
    int core_columns = 0;
    int table_row = 0;       // the line with the names of the columns
    int process_rows = 0;    // lines for processes below it
};
Layout lay_out(const State& state, int rows, int columns);

// The number of full marks in a bar.
int marks_of(int width, double percent);

const std::vector<std::string>& help_lines();

term::Canvas draw(const State& state, int rows, int columns);

}  // namespace screen
