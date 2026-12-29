// Commands for the searches: in lists, in a matrix, through a grid and through combinations.
#include <algorithm>

#include "console/problem.hpp"
#include "core/number.hpp"
#include "core/utf8.hpp"
#include "methods/grids.hpp"
#include "methods/lists.hpp"
#include "methods/wheels.hpp"

namespace algo {
namespace {

using Search = std::optional<std::size_t> (*)(const List&, std::int64_t, const Steps&);

void runSearch(Call& call, Search search, bool needsOrder) {
    List list = call.input.list("numbers", {}, 1);
    const std::int64_t value = call.input.number("the value to search for");
    call.input.finish();
    if (needsOrder && !std::is_sorted(list.begin(), list.end())) {
        call.note("the list is not sorted; it is sorted first, and the position is the one in the sorted list");
        std::sort(list.begin(), list.end());
    }
    const std::optional<std::size_t> position = search(list, value, call.steps);
    if (!position) return call.answer.none();
    call.answer.result(static_cast<std::uint64_t>(*position));
}

void runLinearSearch(Call& call) { runSearch(call, linearSearch, false); }
void runBinarySearch(Call& call) { runSearch(call, binarySearch, true); }
void runJumpSearch(Call& call) { runSearch(call, jumpSearch, true); }

void runFindAll(Call& call) {
    const List list = call.input.list("numbers", {}, 1);
    const std::int64_t value = call.input.number("the value to search for");
    call.input.finish();
    const std::vector<std::size_t> positions = findAll(list, value, call.steps);
    if (positions.empty()) return call.answer.none();
    call.answer.result(std::vector<std::uint64_t>(positions.begin(), positions.end()));
}

void runMatrixSearch(Call& call) {
    Matrix matrix;
    const Limits side{0, 2147483647};
    matrix.rows = static_cast<std::size_t>(call.input.number("the number of rows", side));
    matrix.columns = static_cast<std::size_t>(call.input.number("the number of columns", side));
    matrix.cells = call.input.groups(static_cast<std::int64_t>(matrix.rows * matrix.columns), 1, "cells", {Limits{}}, 1);
    const std::int64_t value = call.input.number("the value to search for");
    call.input.finish();
    if (const auto cell = firstUnsortedCell(matrix))
        throw InputError("rows and columns must be ascending, but row " + std::to_string(cell->row) + ", column " +
                         std::to_string(cell->column) + " (" + std::to_string(matrix.at(cell->row, cell->column)) +
                         ") is smaller than its " +
                         (cell->column > 0 && matrix.at(cell->row, cell->column) < matrix.at(cell->row, cell->column - 1)
                              ? "left"
                              : "upper") +
                         " neighbour");
    const auto cell = searchMatrix(matrix, value, call.steps);
    if (!cell) return call.answer.none();
    call.answer.result(std::vector<std::uint64_t>{std::uint64_t{cell->row}, std::uint64_t{cell->column}});
}

// -- Way through a grid ------------------------------------------------------------------

// Rows of numbers separated by commas; 0 is free, all other numbers are blocked.
Board readBoard(const Input& input, const std::vector<std::string>& lines) {
    std::size_t count = lines.size();
    const auto isBlank = [](const std::string& line) { return line.find_first_not_of(" \t") == std::string::npos; };
    while (count > 0 && isBlank(lines[count - 1])) --count;
    if (count == 0) throw InputError("the grid is empty");

    Board board;
    board.rows = count;
    for (std::size_t r = 0; r < count; ++r) {
        const std::string& line = lines[r];
        const std::size_t end = line.find_last_not_of(" \t") + 1; // 0 for a blank line
        std::size_t columns = 0;
        std::size_t at = 0;
        do {
            const std::size_t comma = std::min(line.find(',', at), end);
            std::size_t first = std::min(line.find_first_not_of(" \t", at), comma);
            std::size_t last = comma;
            while (last > first && (line[last - 1] == ' ' || line[last - 1] == '\t')) --last;
            std::int64_t value = 0;
            const std::string text = line.substr(first, last - first);
            if (text.empty()) input.failAt(r + 1, comma + 1, "a number is missing");
            const NumberState state = parseNumber(text, value);
            if (state == NumberState::NotANumber)
                input.failAt(r + 1, first + 1, quoted(text) + " is not a whole number");
            // A number of more than 64 bits is no error here: it is not 0, and that is all that matters.
            board.cells.push_back(state == NumberState::Good && value == 0 ? 0 : 1);
            ++columns;
            at = comma + 1;
        } while (at < end);
        if (r == 0) board.columns = columns;
        if (columns != board.columns)
            input.failAt(r + 1, end + 1,
                         "this row has " + amountOf(columns, "columns") + ", the first one has " +
                             std::to_string(board.columns));
    }
    return board;
}

Place readPlace(const Call& call, const std::string& option, Place otherwise, const Board& board) {
    Place place = otherwise;
    if (call.has(option)) {
        const std::string& text = call.options.at(option);
        const std::size_t comma = text.find(',');
        std::int64_t row = 0;
        std::int64_t column = 0;
        if (comma == std::string::npos || parseNumber(text.substr(0, comma), row) != NumberState::Good ||
            parseNumber(text.substr(comma + 1), column) != NumberState::Good)
            throw InputError(option + " needs ROW,COLUMN, for example 0,3, not " + quoted(text));
        if (row < 0 || column < 0 || static_cast<std::uint64_t>(row) >= board.rows ||
            static_cast<std::uint64_t>(column) >= board.columns)
            throw InputError(option + " " + quoted(text) + " is outside of the grid with " +
                             std::to_string(board.rows) + " rows and " + std::to_string(board.columns) + " columns");
        place = {static_cast<std::size_t>(row), static_cast<std::size_t>(column)};
    }
    if (board.cells[board.index(place)] != 0)
        throw InputError(std::string(option == "--from" ? "the start " : "the goal ") + std::to_string(place.row) +
                         "," + std::to_string(place.column) + " is blocked");
    return place;
}

void runGridPath(Call& call) {
    const std::string symbols = call.has("--symbols") ? call.options.at("--symbols") : "ascii";
    if (symbols != "ascii" && symbols != "unicode")
        throw InputError("--symbols must be ascii or unicode, not " + quoted(symbols));

    const Board board = readBoard(call.input, call.input.lines("the rows of the grid (end with Ctrl+D)"));
    const Place start = readPlace(call, "--from", {0, 0}, board);
    const Place goal = readPlace(call, "--to", {board.rows - 1, board.columns - 1}, board);
    const GridWay found = shortestWay(board, start, goal, call.steps);
    if (found.way.empty()) return call.answer.none();
    call.answer.result(static_cast<std::uint64_t>(found.way.size() - 1));
    if (call.answer.quiet()) return;

    enum Sign : char { Free, Wall, Way, Looked, Goal, Start };
    std::vector<char> signs(board.cells.size());
    for (std::size_t i = 0; i < signs.size(); ++i)
        signs[i] = board.cells[i] != 0 ? Wall : call.has("--visited") && found.looked[i] != 0 ? Looked : Free;
    for (const Place place : found.way) signs[board.index(place)] = Way;
    signs[board.index(goal)] = Goal;
    signs[board.index(start)] = Start;

    static const char* const ascii[] = {".", "#", "*", "+", "G", "S"};
    static const char* const unicode[] = {"\u00B7", "\u2588", "\u2022", "\u2218", "\u25C6", "\u25CB"};
    std::vector<std::string> picture(board.rows);
    for (std::size_t i = 0; i < signs.size(); ++i)
        picture[i / board.columns] += (symbols == "unicode" ? unicode : ascii)[static_cast<std::size_t>(signs[i])];
    if (call.answer.json()) {
        std::vector<std::vector<std::uint64_t>> way;
        for (const Place place : found.way) way.push_back({std::uint64_t{place.row}, std::uint64_t{place.column}});
        call.answer.detail("way", way);
        call.answer.detail("picture", picture);
        return;
    }
    for (const std::string& line : picture) call.answer.detail("", line);
}

// -- Four wheels -------------------------------------------------------------------------

// Four digits together or apart; false if there is no value left.
bool readCombination(Input& input, const std::string& what, Combination& result) {
    std::string digits;
    std::string part;
    while (digits.size() < 4) {
        if (!input.word(digits.empty() ? what : "the next digit", part)) {
            if (digits.empty()) return false;
            throw InputError(what + " has only " + std::to_string(digits.size()) + " digits");
        }
        // Either one value with four digits, or four values with one digit each.
        if (part.size() != 1 && !(digits.empty() && part.size() == 4))
            input.fail(quoted(part) + " is no combination: " + what + " needs four digits, together or apart");
        for (const char c : part)
            if (c < '0' || c > '9') input.fail(quoted(part) + " is no combination: only digits are allowed");
        digits += part;
    }
    return parseCombination(digits, result);
}

WheelsPuzzle readPuzzle(Input& input) {
    WheelsPuzzle puzzle;
    if (!readCombination(input, "the start", puzzle.start)) throw InputError("the start is missing");
    if (!readCombination(input, "the target", puzzle.target)) throw InputError("the target is missing");
    Combination forbidden = 0;
    if (input.fromCommandLine()) {
        while (readCombination(input, "a forbidden combination", forbidden))
            puzzle.forbidden.set(static_cast<std::size_t>(forbidden));
        return puzzle;
    }
    const std::int64_t count = input.number("the number of forbidden combinations", kNotNegative);
    for (std::int64_t i = 0; i < count; ++i) {
        if (!readCombination(input, "a forbidden combination", forbidden))
            throw InputError(amountOf(static_cast<std::uint64_t>(count), "forbidden combinations") + " announced, " +
                             std::to_string(i) + " found");
        puzzle.forbidden.set(static_cast<std::size_t>(forbidden));
    }
    return puzzle;
}

std::vector<std::string> combinationTexts(const std::vector<Combination>& way) {
    std::vector<std::string> texts;
    for (const Combination combination : way) texts.push_back(combinationText(combination));
    return texts;
}

std::vector<Combination> solve(Call& call, const WheelsPuzzle& puzzle) {
    if (!call.steps) return solveWheels(puzzle);
    return solveWheels(puzzle, [&](const WheelsProgress& now) {
        call.steps("look at " + combinationText(now.combination) + " after " + std::to_string(now.presses) +
                   " presses, " + std::to_string(now.waiting) + " waiting, " + std::to_string(now.done) + " done");
    });
}

void runWheels(Call& call) {
    if (call.has("--many")) {
        if (call.input.fromCommandLine()) throw InputError("--many needs its puzzles from a file or standard input");
        const std::int64_t count = call.input.number("the number of puzzles", kNotNegative);
        std::vector<std::vector<Combination>> ways;
        for (std::int64_t i = 0; i < count; ++i) ways.push_back(solve(call, readPuzzle(call.input)));
        call.input.finish();
        std::vector<std::optional<std::uint64_t>> presses;
        bool allSolved = true;
        for (const auto& way : ways) {
            presses.push_back(way.empty() ? std::nullopt : std::optional<std::uint64_t>(way.size() - 1));
            allSolved = allSolved && !way.empty();
        }
        call.answer.many(presses, "none");
        if (call.has("--path")) {
            std::vector<std::vector<std::string>> texts;
            for (const auto& way : ways) texts.push_back(combinationTexts(way));
            call.answer.detail("ways", texts);
        }
        if (!allSolved) call.answer.markUnsolved();
        return;
    }
    const WheelsPuzzle puzzle = readPuzzle(call.input);
    call.input.finish();
    const std::vector<Combination> way = solve(call, puzzle);
    if (way.empty()) return call.answer.none();
    call.answer.result(static_cast<std::uint64_t>(way.size() - 1));
    if (!call.has("--path")) return;
    if (call.answer.json()) call.answer.detail("way", combinationTexts(way));
    else
        for (const std::string& text : combinationTexts(way)) call.answer.detail("", text);
}

} // namespace

std::vector<Problem> searchProblems() {
    const std::string group = "Searching";
    return {
        {"linear-search", group, "first position of a value in any list", true, {}, runLinearSearch},
        {"binary-search", group, "first position of a value in a sorted list, by halving", true, {}, runBinarySearch},
        {"jump-search", group, "first position of a value in a sorted list, by blocks", true, {}, runJumpSearch},
        {"find-all", group, "all positions of a value", true, {}, runFindAll},
        {"matrix-search", group, "a value in a matrix with ascending rows and columns", false, {}, runMatrixSearch},
        {"grid-path", group, "shortest way through a grid", false,
         {{"--from", "ROW,COLUMN", "the start (default: 0,0)"},
          {"--to", "ROW,COLUMN", "the goal (default: the lower right corner)"},
          {"--visited", "", "mark the other cells that the search looked at with +"},
          {"--symbols", "SET", "ascii (default) or unicode"}},
         runGridPath},
        {"wheels", group, "fewest presses to set four number wheels", false,
         {{"--path", "", "print the combinations from the start to the target"},
          {"--many", "", "the input holds several puzzles, with their number in front"}},
         runWheels},
    };
}

} // namespace algo
