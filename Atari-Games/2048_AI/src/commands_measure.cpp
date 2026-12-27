#include "arguments.h"
#include "command_list.h"
#include "failure.h"
#include "files.h"
#include "interrupt.h"
#include "numbers.h"
#include "player_text.h"
#include "rating.h"
#include "record.h"
#include "results.h"
#include "tournament.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <set>
#include <thread>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace ai2048 {

namespace {

bool progress_is_visible()
{
#if defined(__unix__) || defined(__APPLE__)
    return isatty(STDERR_FILENO) != 0;
#else
    return false;
#endif
}

enum class Existing { refuse, replace, append };

/// A text file that is written again, completely, whenever something is added.
class GrowingFile {
public:
    /// Finds out at once whether the file can be written, and not after hours of games.
    GrowingFile(std::string path, Existing existing) : path_(std::move(path))
    {
        std::error_code error;
        if (std::filesystem::is_regular_file(path_, error)) {
            if (existing == Existing::refuse)
                throw FileFailure(path_ + " is already there; --force replaces it, --append adds to it");
            if (existing == Existing::append)
                text_ = read_text(path_);
        }
        NewFile test(path_);
    }

    const std::string& text() const { return text_; }
    void add(const std::string& text) { text_ += text; }
    void write() const
    {
        NewFile file(path_);
        file.write(text_);
        file.commit();
    }

private:
    std::string path_, text_;
};

/// Also true for two names of one file, for example with a link. Devices such as /dev/null can be used twice.
bool same_file(const std::string& a, const std::string& b)
{
    std::error_code error;
    const std::filesystem::path first = std::filesystem::weakly_canonical(std::filesystem::absolute(a), error);
    const std::filesystem::path second = std::filesystem::weakly_canonical(std::filesystem::absolute(b), error);
    return first == second && (std::filesystem::is_regular_file(first, error) || !std::filesystem::exists(first, error));
}

/// Checks that new lines can be added to a table, and writes the heading of a new one.
void prepare_table(GrowingFile& file, const std::string& path, const std::vector<PlayerChoice>& players)
{
    if (file.text().empty()) {
        file.add(results_heading());
        return;
    }
    if (file.text().compare(0, results_heading().size(), results_heading()) != 0)
        throw InvalidData(path + " has another heading, so nothing can be added");
    std::set<std::string> names;
    for (const ResultLine& line : read_results(file.text(), path))
        names.insert(plain_word(line.name));
    for (const PlayerChoice& player : players)
        if (names.count(plain_word(player.name)) != 0)
            throw InvalidData(path + " already has a line for \"" + player.name + "\"");
    if (file.text().back() != '\n')
        file.add("\n");
}

/// Checks that there are only records in the file that gets more of them.
void prepare_records(GrowingFile& file, const std::string& path)
{
    for (const RecordLine& line : record_lines(file.text())) {
        try {
            replay(line.record);
        } catch (const InvalidData& error) {
            throw InvalidData(path + ", line " + std::to_string(line.number) + ": " + error.what()
                              + "; nothing was added");
        }
    }
    if (!file.text().empty() && file.text().back() != '\n')
        file.add("\n");
}

} // namespace

int evaluate_command(const Words& words)
{
    const Arguments arguments(words, {"--player", "--games", "--threads", "--seed", "--csv", "--records"},
                              {"--force", "--append"});
    arguments.expect_words(0, 0, "");
    if (!arguments.has("--player"))
        throw WrongUse("--player is missing; \"ai2048 list\" shows the players");
    if (arguments.has("--force") && arguments.has("--append"))
        throw WrongUse("--force and --append exclude each other");
    Tournament options;
    options.games = static_cast<std::uint64_t>(arguments.whole("--games", 100, 1, 100000000));
    const auto cores = static_cast<long long>(std::max(1u, std::thread::hardware_concurrency()));
    options.threads = static_cast<int>(arguments.whole("--threads", cores, 1, 1024));
    options.seed = arguments.seed(1);
    options.stop = &interrupted;
    std::vector<PlayerChoice> players;
    std::set<std::string> names;
    for (const std::string& text : arguments.all("--player")) {
        players.push_back(choose_player(text));
        if (!names.insert(plain_word(players.back().name)).second)
            throw WrongUse("the player \"" + players.back().name + "\" is there twice");
    }

    const Existing existing = arguments.has("--force")    ? Existing::replace
                              : arguments.has("--append") ? Existing::append
                                                          : Existing::refuse;
    const std::optional<std::string> table_path = arguments.text("--csv"), records_path = arguments.text("--records");
    if (table_path && records_path && same_file(*table_path, *records_path))
        throw WrongUse("--csv and --records need two different files");
    std::optional<GrowingFile> table, records;
    if (table_path) {
        table.emplace(*table_path, existing);
        prepare_table(*table, *table_path, players);
    }
    if (records_path) {
        records.emplace(*records_path, existing);
        prepare_records(*records, *records_path);
    }
    options.records = records.has_value();

    std::cout << "seed " << options.seed << ", " << options.games << " games for each player, " << options.threads
              << (options.threads == 1 ? " thread" : " threads") << "\n";
    watch_interrupts();
    const bool visible = progress_is_visible();
    for (const PlayerChoice& player : players) {
        if (visible)
            options.progress = [&](std::uint64_t finished) {
                std::cerr << "\r" << player.name << ": " << finished << " of " << options.games << " games " << std::flush;
            };
        const TournamentResult result = run_tournament(player, options);
        if (visible)
            std::cerr << "\r\033[K" << std::flush;
        std::cout << "\n" << summary(result) << std::flush;
        // Written after every player, so that a problem with the next one does not cost these results.
        if (table && !result.games.empty()) {
            table->add(to_csv(result.line()));
            table->write();
        }
        if (records && !result.games.empty()) {
            std::string text = "# " + result.full_name() + ", seed " + std::to_string(options.seed) + "\n";
            for (const FinishedGame& game : result.games)
                text += game.record + "\n";
            records->add(text);
            records->write();
        }
        if (interrupted)
            return interrupted_status();
    }
    return 0;
}

int collate_command(const Words& words)
{
    const Arguments arguments(words, {"--out"}, {"--force"});
    arguments.expect_words(1, 100000, "the name of a file");
    std::vector<std::vector<ResultLine>> files;
    std::string problems;
    for (const std::string& name : arguments.words()) {
        const std::string text = read_text(name);
        try {
            files.push_back(read_results(text, name));
        } catch (const InvalidData& error) {
            problems += (problems.empty() ? "" : "\n") + std::string(error.what());
        }
    }
    if (!problems.empty())
        throw InvalidData(problems);
    const std::string table = joined_table(files, arguments.words());
    if (const std::optional<std::string> path = arguments.text("--out")) {
        std::error_code error;
        if (std::filesystem::is_regular_file(*path, error) && !arguments.has("--force"))
            throw FileFailure(*path + " is already there; --force replaces it");
        NewFile file(*path);
        file.write(table);
        file.commit();
    } else {
        std::cout << table;
    }
    return 0;
}

namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start)
{
    return std::chrono::duration<double>(Clock::now() - start).count();
}

/// Positions from all parts of games that a good and quick player made.
std::vector<Board> sample_positions(std::size_t count)
{
    const std::unique_ptr<Player> player = choose_player("expectimax:depth=2,rating=monotonicity").make();
    Random random(2048);
    std::vector<Board> positions;
    while (positions.size() < count) {
        Board board = new_game(random);
        const std::uint32_t distance = 20 + random.below(100);
        std::uint32_t moves = 0;
        while (const std::optional<Move> move = player->choose(board)) {
            if (++moves % distance == 0 && positions.size() < count)
                positions.push_back(board);
            board = with_random_tile(moved(board, *move).board, random);
        }
    }
    return positions;
}

} // namespace

int bench_command(const Words& words)
{
    const Arguments arguments(words, {"--player", "--positions"}, {});
    arguments.expect_words(0, 0, "");
    const auto count = static_cast<std::size_t>(arguments.whole("--positions", 300, 1, 100000));
    std::vector<std::string> names = arguments.all("--player");
    if (names.empty())
        names = {"expectimax:depth=1,rating=corner", "expectimax:depth=2,rating=corner",
                 "expectimax:depth=3,rating=corner", "minimax:depth=3,rating=corner",
                 "montecarlo:trials=100",            default_player};
    std::vector<PlayerChoice> players;
    for (const std::string& name : names)
        players.push_back(choose_player(name));
    watch_interrupts();

    // Whole games of random moves: possible moves, new tiles, points and the end of the game.
    {
        const std::unique_ptr<Player> player = choose_player("random").make();
        std::uint64_t moves = 0;
        const Clock::time_point start = Clock::now();
        for (std::uint64_t game = 0; seconds_since(start) < 1 && !interrupted; ++game)
            moves += play_game(*player, game, false).moves;
        std::cout << "rules, random games: " << fixed_number(static_cast<double>(moves) / seconds_since(start) / 1e6, 1)
                  << " million moves per second\n\n";
    }

    const std::vector<Board> positions = sample_positions(count);
    std::cout << "milliseconds per move, " << positions.size() << " positions\n" << std::flush;
    for (const PlayerChoice& choice : players) {
        std::uint64_t moves = 0;
        const Clock::time_point start = Clock::now();
        try {
            do {
                // A new object each time: some players remember what they calculated before.
                const std::unique_ptr<Player> player = choice.make();
                player->set_stop(&interrupted);
                player->begin_game(1);
                for (const Board board : positions)
                    if (player->choose(board))
                        ++moves;
            } while (seconds_since(start) < 0.5 && !interrupted);
        } catch (const Cancelled&) {
            // interrupted is set
        }
        if (interrupted)
            return interrupted_status();
        const std::string number = fixed_number(1000 * seconds_since(start) / static_cast<double>(moves), 4);
        std::cout << std::string(number.size() < 12 ? 12 - number.size() : 0, ' ') << number << "  " << choice.name
                  << "\n" << std::flush;
    }
    return interrupted ? interrupted_status() : 0;
}

} // namespace ai2048
