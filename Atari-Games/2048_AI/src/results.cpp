#include "results.h"

#include "failure.h"
#include "numbers.h"
#include "rating.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace ai2048 {

namespace {

constexpr std::size_t columns = 4 + tile_columns + 4;

std::array<std::string, columns> heading_words(const char* score, const char* moves)
{
    std::array<std::string, columns> words = {"player", "games", "seconds", "thread_seconds"};
    for (std::size_t i = 0; i < tile_columns; ++i)
        words[4 + i] = std::to_string(std::uint64_t{1} << (first_tile_power + i));
    words[columns - 4] = score;
    words[columns - 3] = "median_score";
    words[columns - 2] = moves;
    words[columns - 1] = "median_moves";
    return words;
}

/// Quotes only where the format needs them.
std::string cell_text(const std::string& text)
{
    if (text.find_first_of(",\"\r\n") == std::string::npos)
        return text;
    std::string quoted = "\"";
    for (const char sign : text)
        quoted += sign == '"' ? "\"\"" : std::string(1, sign);
    return quoted + "\"";
}

std::string line_text(const std::array<std::string, columns>& cells)
{
    std::string text;
    for (const std::string& cell : cells)
        text += (text.empty() ? "" : ",") + cell_text(cell);
    return text + "\n";
}

/// The cells of one line, or nothing if a quote is not closed.
std::optional<std::vector<std::string>> cells_of(const std::string& line)
{
    std::vector<std::string> cells(1);
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char sign = line[i];
        if (quoted) {
            if (sign != '"')
                cells.back() += sign;
            else if (i + 1 < line.size() && line[i + 1] == '"')
                cells.back() += line[++i];
            else
                quoted = false;
        } else if (sign == '"' && cells.back().empty()) {
            quoted = true;
        } else if (sign == ',') {
            cells.emplace_back();
        } else {
            cells.back() += sign;
        }
    }
    if (quoted)
        return std::nullopt;
    for (std::string& cell : cells) {
        const std::size_t from = cell.find_first_not_of(" \t");
        cell = from == std::string::npos ? "" : cell.substr(from, cell.find_last_not_of(" \t") - from + 1);
    }
    return cells;
}

std::vector<std::string> lines_of(const std::string& text)
{
    std::vector<std::string> lines;
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t to = std::min(text.find('\n', from), text.size());
        std::string line = text.substr(from, to - from);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(line);
        from = to + 1;
    }
    return lines;
}

/// The words may differ from file to file, the numbers of the tiles must be in their places.
std::string heading_problem(const std::vector<std::string>& cells)
{
    if (cells.size() != columns)
        return "the heading has " + std::to_string(cells.size()) + " columns, there should be " + std::to_string(columns);
    const auto words = heading_words("", "");
    for (std::size_t i = 4; i < 4 + tile_columns; ++i) {
        std::string digits;
        for (const char sign : cells[i])
            if (sign >= '0' && sign <= '9')
                digits += sign;
        if (digits != words[i])
            return "column " + std::to_string(i + 1) + " of the heading should be the tile " + words[i] + ", not \""
                   + cells[i] + "\"";
    }
    return "";
}

} // namespace

std::string results_heading()
{
    return line_text(heading_words("total_score", "total_moves"));
}

std::string to_csv(const ResultLine& line)
{
    std::array<std::string, columns> cells = {line.name, std::to_string(line.games), short_number(line.seconds, 3),
                                              short_number(line.thread_seconds, 3)};
    for (std::size_t i = 0; i < tile_columns; ++i)
        cells[4 + i] = std::to_string(line.reached[i]);
    cells[columns - 4] = std::to_string(line.total_score);
    cells[columns - 3] = short_number(line.median_score, 1);
    cells[columns - 2] = std::to_string(line.total_moves);
    cells[columns - 1] = short_number(line.median_moves, 1);
    return line_text(cells);
}

std::vector<ResultLine> read_results(const std::string& text, const std::string& source)
{
    std::string problems;
    std::size_t number = 0;
    const auto report = [&](const std::string& what) {
        problems += (problems.empty() ? "" : "\n") + source + ", line " + std::to_string(number) + ": " + what;
    };
    std::vector<ResultLine> result;
    std::map<std::string, std::size_t> names;
    bool heading = false;
    for (const std::string& line : lines_of(text)) {
        ++number;
        if (line.empty())
            continue;
        const std::optional<std::vector<std::string>> cells = cells_of(line);
        if (!heading) {
            heading = true;
            const std::string problem = cells ? heading_problem(*cells) : "a quote is not closed";
            if (!problem.empty()) {
                report(problem);
                break; // the other lines would only repeat it
            }
            continue;
        }
        if (!cells) {
            report("a quote is not closed");
            continue;
        }
        if (cells->size() != columns) {
            report(std::to_string(cells->size()) + " columns, there should be " + std::to_string(columns));
            continue;
        }
        bool good = true;
        const auto bad_number = [&](std::size_t column) {
            good = false;
            report("column " + std::to_string(column + 1) + ", \"" + (*cells)[column] + "\", is not a usable number");
        };
        const auto whole = [&](std::size_t column) -> std::uint64_t {
            const std::optional<long long> value = whole_number((*cells)[column]);
            if (value && *value >= 0)
                return static_cast<std::uint64_t>(*value);
            bad_number(column);
            return 0;
        };
        const auto real = [&](std::size_t column) {
            const std::optional<double> value = real_number((*cells)[column]);
            if (value && *value >= 0)
                return *value;
            bad_number(column);
            return 0.0;
        };
        ResultLine entry;
        entry.name = (*cells)[0];
        entry.games = whole(1);
        entry.seconds = real(2);
        entry.thread_seconds = real(3);
        for (std::size_t i = 0; i < tile_columns; ++i) {
            entry.reached[i] = whole(4 + i);
            if (good && entry.reached[i] > (i == 0 ? entry.games : entry.reached[i - 1])) {
                good = false;
                report("column " + std::to_string(5 + i) + ": more games than in the column before");
            }
        }
        entry.total_score = whole(columns - 4);
        entry.median_score = real(columns - 3);
        entry.total_moves = whole(columns - 2);
        entry.median_moves = real(columns - 1);
        if (good && entry.games == 0) {
            good = false;
            report("a result needs at least one game");
        }
        if (entry.name.empty()) {
            good = false;
            report("the name is missing");
        }
        const auto [place, is_new] = names.emplace(plain_word(entry.name), number);
        if (!is_new) {
            good = false;
            report("\"" + entry.name + "\" is already in line " + std::to_string(place->second));
        }
        if (good)
            result.push_back(entry);
    }
    if (!heading) {
        number = 1;
        report("the heading is missing");
    }
    if (!problems.empty())
        throw InvalidData(problems);
    return result;
}

std::string joined_table(const std::vector<std::vector<ResultLine>>& files, const std::vector<std::string>& sources)
{
    std::map<std::string, std::string> names;
    std::string problems;
    std::string table = line_text(heading_words("average_score", "average_moves"));
    for (std::size_t f = 0; f < files.size(); ++f) {
        for (const ResultLine& line : files[f]) {
            const auto [place, is_new] = names.emplace(plain_word(line.name), sources[f]);
            if (!is_new)
                problems += (problems.empty() ? "" : "\n") + sources[f] + ": \"" + line.name + "\" is already in "
                            + place->second;
            const auto games = static_cast<double>(line.games);
            std::array<std::string, columns> cells = {line.name, std::to_string(line.games),
                                                      short_number(line.seconds, 3), short_number(line.thread_seconds, 3)};
            for (std::size_t i = 0; i < tile_columns; ++i)
                cells[4 + i] = short_number(100.0 * static_cast<double>(line.reached[i]) / games, 4);
            cells[columns - 4] = short_number(static_cast<double>(line.total_score) / games, 4);
            cells[columns - 3] = short_number(line.median_score, 1);
            cells[columns - 2] = short_number(static_cast<double>(line.total_moves) / games, 4);
            cells[columns - 1] = short_number(line.median_moves, 1);
            table += line_text(cells);
        }
    }
    if (!problems.empty())
        throw InvalidData(problems);
    return table;
}

} // namespace ai2048
