#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

/// Tables of results as CSV files. One line for each player: name, games, elapsed seconds, seconds of all threads
/// together, for each tile from 8 to 65536 the number of games that reached it or a larger one, total score, median
/// score, total moves, median moves.
namespace ai2048 {

constexpr int first_tile_power = 3;       // 8
constexpr std::size_t tile_columns = 14;  // up to 65536

struct ResultLine {
    std::string name;
    std::uint64_t games = 0;
    double seconds = 0;
    double thread_seconds = 0;
    std::array<std::uint64_t, tile_columns> reached = {};
    std::uint64_t total_score = 0;
    double median_score = 0;
    std::uint64_t total_moves = 0;
    double median_moves = 0;
};

/// The first line of a file of results.
std::string results_heading();
std::string to_csv(const ResultLine& line);

/// Reads the text of a file. `source` is its name in messages. All problems are collected in one InvalidData: missing
/// or additional columns, numbers that are none, the same name twice.
std::vector<ResultLine> read_results(const std::string& text, const std::string& source);

/// All files in one table, with percentages in place of numbers of games and averages in place of totals.
/// Throws InvalidData if a name occurs twice.
std::string joined_table(const std::vector<std::vector<ResultLine>>& files, const std::vector<std::string>& sources);

} // namespace ai2048
