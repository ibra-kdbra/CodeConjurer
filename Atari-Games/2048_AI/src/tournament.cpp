#include "tournament.h"

#include "numbers.h"
#include "record.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <exception>
#include <iterator>
#include <mutex>
#include <optional>
#include <system_error>
#include <thread>
#include <utility>

namespace ai2048 {

namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start)
{
    return std::chrono::duration<double>(Clock::now() - start).count();
}

double median(std::vector<std::uint64_t> numbers)
{
    if (numbers.empty())
        return 0;
    std::sort(numbers.begin(), numbers.end());
    const std::size_t middle = numbers.size() / 2;
    const auto upper = static_cast<double>(numbers[middle]);
    return numbers.size() % 2 == 1 ? upper : (static_cast<double>(numbers[middle - 1]) + upper) / 2;
}

template <typename Value>
std::vector<std::uint64_t> column(const std::vector<FinishedGame>& games, Value value)
{
    std::vector<std::uint64_t> numbers;
    numbers.reserve(games.size());
    for (const FinishedGame& game : games)
        numbers.push_back(game.*value);
    return numbers;
}

std::string left(const std::string& text, std::size_t width)
{
    return text + std::string(text.size() < width ? width - text.size() : 0, ' ');
}

std::string right(const std::string& text, std::size_t width)
{
    return std::string(text.size() < width ? width - text.size() : 0, ' ') + text;
}

} // namespace

FinishedGame play_game(Player& player, std::uint64_t seed, bool with_record)
{
    // Two independent rows of random numbers: the new tiles do not depend on how many numbers the player uses.
    Random random(Random::combine(seed, 0));
    player.begin_game(Random::combine(seed, 1));
    FinishedGame game;
    RecordWriter record;
    Board board = new_game(random);
    if (with_record)
        record.begin(board);
    while (const std::optional<Move> move = player.choose(board)) {
        const Moved next = moved(board, *move);
        game.score += next.points;
        ++game.moves;
        board = with_random_tile(next.board, random);
        if (with_record) {
            record.move(*move);
            record.new_tile(next.board, board);
        }
    }
    game.largest = largest_tile(board);
    if (with_record)
        game.record = record.text();
    return game;
}

TournamentResult run_tournament(const PlayerChoice& player, const Tournament& options)
{
    const Clock::time_point start = Clock::now();
    using Numbered = std::pair<std::uint64_t, FinishedGame>;
    std::atomic<std::uint64_t> next{0}, finished{0};
    std::atomic<bool> failed{false};
    std::mutex mutex; // protects the four below
    std::condition_variable ended;
    std::vector<Numbered> games;
    int running = 0;
    double thread_seconds = 0;
    std::exception_ptr problem;

    const auto stopped = [&] { return failed || (options.stop != nullptr && *options.stop); };
    const auto work = [&] {
        const Clock::time_point thread_start = Clock::now();
        std::vector<Numbered> own_games;
        std::exception_ptr own_problem;
        try {
            const std::unique_ptr<Player> own = player.make();
            own->set_stop(options.stop);
            while (!stopped()) {
                const std::uint64_t number = next++;
                if (number >= options.games)
                    break;
                own_games.emplace_back(number,
                                       play_game(*own, Random::combine(options.seed, number), options.records));
                ++finished;
            }
        } catch (const Cancelled&) {
            // The game is dropped.
        } catch (...) {
            own_problem = std::current_exception();
            failed = true;
        }
        const std::lock_guard<std::mutex> lock(mutex);
        thread_seconds += seconds_since(thread_start);
        try {
            games.insert(games.end(), std::make_move_iterator(own_games.begin()),
                         std::make_move_iterator(own_games.end()));
        } catch (...) {
            own_problem = std::current_exception();
        }
        if (own_problem && !problem)
            problem = own_problem;
        --running;
        ended.notify_all();
    };

    std::vector<std::thread> threads;
    const auto wanted = std::min(static_cast<std::uint64_t>(std::max(1, options.threads)), std::max<std::uint64_t>(1, options.games));
    try {
        for (std::uint64_t i = 0; i < wanted; ++i) {
            {
                const std::lock_guard<std::mutex> lock(mutex);
                ++running;
            }
            threads.emplace_back(work);
        }
    } catch (const std::system_error&) {
        // The system does not give more threads. The ones that run do the work, only slower.
        const std::lock_guard<std::mutex> lock(mutex);
        --running;
        if (threads.empty())
            throw;
    }
    {
        std::unique_lock<std::mutex> lock(mutex);
        while (running > 0) {
            ended.wait_for(lock, std::chrono::milliseconds(100));
            if (options.progress && running > 0) {
                lock.unlock();
                options.progress(finished);
                lock.lock();
            }
        }
    }
    for (std::thread& thread : threads)
        thread.join();
    if (problem)
        std::rethrow_exception(problem);

    TournamentResult result;
    result.name = player.name;
    result.games_asked = options.games;
    result.seconds = seconds_since(start);
    result.thread_seconds = thread_seconds;
    // The order must not depend on the threads.
    std::sort(games.begin(), games.end(), [](const Numbered& a, const Numbered& b) { return a.first < b.first; });
    result.games.reserve(games.size());
    for (Numbered& game : games)
        result.games.push_back(std::move(game.second));
    return result;
}

std::string TournamentResult::full_name() const
{
    if (complete())
        return name;
    return name + " (incomplete: " + std::to_string(games.size()) + " of " + std::to_string(games_asked) + ")";
}

ResultLine TournamentResult::line() const
{
    ResultLine line;
    line.name = full_name();
    line.games = games.size();
    line.seconds = seconds;
    line.thread_seconds = thread_seconds;
    for (const FinishedGame& game : games) {
        for (std::size_t i = 0; i < tile_columns; ++i)
            line.reached[i] += game.largest >= first_tile_power + static_cast<int>(i);
        line.total_score += game.score;
        line.total_moves += game.moves;
    }
    line.median_score = median(column(games, &FinishedGame::score));
    line.median_moves = median(column(games, &FinishedGame::moves));
    return line;
}

Interval share_interval(std::uint64_t count, std::uint64_t total)
{
    if (total == 0)
        return {0, 1};
    constexpr double z = 1.959964;
    const auto n = static_cast<double>(total);
    const double share = static_cast<double>(count) / n;
    const double middle = share + z * z / (2 * n);
    const double width = z * std::sqrt(share * (1 - share) / n + z * z / (4 * n * n));
    const double divisor = 1 + z * z / n;
    return {count == 0 ? 0 : (middle - width) / divisor, count == total ? 1 : (middle + width) / divisor};
}

std::string summary(const TournamentResult& result)
{
    const ResultLine line = result.line();
    std::string text = result.full_name() + "\n";
    if (line.games == 0)
        return text + "  no finished game\n";
    const auto games = static_cast<double>(line.games);
    const double mean = static_cast<double>(line.total_score) / games;
    double squares = 0;
    for (const FinishedGame& game : result.games) {
        const double difference = static_cast<double>(game.score) - mean;
        squares += difference * difference;
    }
    const double per_move = 1000 * line.thread_seconds / static_cast<double>(std::max<std::uint64_t>(1, line.total_moves));
    text += "  games   " + std::to_string(line.games) + " in " + fixed_number(line.seconds, line.seconds < 10 ? 2 : 0) + " s, "
            + (per_move >= 0.01 ? fixed_number(per_move, 3) + " ms" : fixed_number(1000 * per_move, 3) + " microseconds")
            + " per move\n";
    text += "  score   mean " + fixed_number(mean, 0);
    if (line.games > 1)
        text += ", standard error " + fixed_number(std::sqrt(squares / (games - 1) / games), 0);
    text += ", median " + short_number(line.median_score, 1) + "\n";
    text += "  moves   mean " + fixed_number(static_cast<double>(line.total_moves) / games, 0) + ", median "
            + short_number(line.median_moves, 1) + "\n";
    text += "  tile    games   share   95 % interval\n";
    // From the largest tile that every game reached to the largest one of all.
    for (std::size_t i = 0; i < tile_columns; ++i) {
        const bool next_is_full = i + 1 < tile_columns && line.reached[i + 1] == line.games;
        if (line.reached[i] == 0 || next_is_full)
            continue;
        const Interval interval = share_interval(line.reached[i], line.games);
        text += "  " + left(std::to_string(std::uint64_t{1} << (first_tile_power + i)), 6)
                + right(std::to_string(line.reached[i]), 7)
                + right(fixed_number(100 * static_cast<double>(line.reached[i]) / games, 1) + " %", 9)
                + right(fixed_number(100 * interval.low, 1) + " to " + fixed_number(100 * interval.high, 1) + " %", 18)
                + "\n";
    }
    return text;
}

} // namespace ai2048
