#include "player.h"

#include <chrono>
#include <cmath>
#include <random>
#include <stdexcept>

namespace ai2048 {

namespace {

/// All 24 orders of the four moves, two bits for each.
constexpr std::array<std::uint8_t, 24> make_orders()
{
    std::array<std::uint8_t, 24> orders = {};
    std::size_t count = 0;
    for (int a = 0; a < 4; ++a)
        for (int b = 0; b < 4; ++b)
            for (int c = 0; c < 4; ++c)
                if (a != b && b != c && a != c)
                    orders[count++] = static_cast<std::uint8_t>(a | b << 2 | c << 4 | (6 - a - b - c) << 6);
    return orders;
}
constexpr std::array<std::uint8_t, 24> orders = make_orders();

/// Makes a random possible move. The first possible one in a random order is as likely as every other possible one.
bool random_move(Board& board, std::uint64_t& points, Random& random)
{
    for (unsigned order = orders[random.below(24)], i = 0; i < 4; ++i, order >>= 2) {
        const Moved result = moved(board, static_cast<Move>(order & 3));
        if (result.board != board) {
            board = result.board;
            points += result.points;
            return true;
        }
    }
    return false;
}

void check_range(const std::string& what, long long value, long long from, long long to)
{
    if (value < from || value > to)
        throw std::invalid_argument(what + " must be " + std::to_string(from) + " to " + std::to_string(to) + ", not "
                                    + std::to_string(value));
}

std::string number_text(int number) { return std::to_string(number); }

} // namespace

std::uint64_t accidental_seed()
{
    static std::atomic<std::uint64_t> count = [] {
        std::random_device device;
        const auto clock = std::chrono::system_clock::now().time_since_epoch().count();
        return (static_cast<std::uint64_t>(device()) << 32 | device()) ^ static_cast<std::uint64_t>(clock);
    }();
    return Random::mix(count.fetch_add(0x9E3779B97F4A7C15u));
}

std::optional<Move> best_of(const MoveValues& values)
{
    std::optional<Move> best;
    for (const Move move : all_moves) {
        const std::optional<double>& value = values[static_cast<std::size_t>(move)];
        if (value && (!best || *value > *values[static_cast<std::size_t>(*best)]))
            best = move;
    }
    return best;
}

std::optional<Move> OrderedPlayer::choose(Board board)
{
    for (const Move move : all_moves)
        if (possible(board, move))
            return move;
    return std::nullopt;
}

std::optional<Move> RotatingPlayer::choose(Board board)
{
    static constexpr std::array<Move, 4> turn = {Move::up, Move::right, Move::down, Move::left};
    for (std::size_t i = 0; i < 4; ++i) {
        const Move move = turn[(next_ + i) % 4];
        if (possible(board, move)) {
            next_ = (next_ + i + 1) % 4;
            return move;
        }
    }
    return std::nullopt;
}

std::optional<Move> RandomPlayer::choose(Board board)
{
    for (unsigned order = orders[random_.below(24)], i = 0; i < 4; ++i, order >>= 2)
        if (possible(board, static_cast<Move>(order & 3)))
            return static_cast<Move>(order & 3);
    return std::nullopt;
}

std::optional<Move> SpamCornerPlayer::choose(Board board)
{
    const std::uint32_t number = random_.below(4);
    const Move first = static_cast<Move>(number & 1), second = static_cast<Move>((number & 1) ^ 1);
    const Move third = static_cast<Move>(2 + (number >> 1)), fourth = static_cast<Move>(2 + ((number >> 1) ^ 1));
    for (const Move move : {first, second, third, fourth})
        if (possible(board, move))
            return move;
    return std::nullopt;
}

// ---- Monte Carlo ----

MonteCarloPlayer::MonteCarloPlayer(int trials) : trials_(trials)
{
    check_range("trials", trials, 1, largest_trials);
}

std::string MonteCarloPlayer::name() const
{
    return "monte_carlo (t=" + number_text(trials_) + ")";
}

std::optional<MoveValues> MonteCarloPlayer::values(Board board)
{
    MoveValues values;
    for (const Move move : all_moves) {
        const Moved first = moved(board, move);
        if (first.board == board)
            continue;
        // A million games of a few million points each are far below the limit of 64 bits.
        std::uint64_t points = 0;
        for (int trial = 0; trial < trials_; ++trial) {
            if (trial % 64 == 0)
                check_stop();
            Board game = first.board;
            do
                game = with_random_tile(game, random_);
            while (random_move(game, points, random_));
        }
        values[static_cast<std::size_t>(move)] = first.points + static_cast<double>(points) / trials_;
    }
    return values;
}

std::optional<Move> MonteCarloPlayer::choose(Board board)
{
    return best_of(*values(board));
}

// ---- random trials ----

RandomTrialsPlayer::RandomTrialsPlayer(int depth, int trials, RatingKind rating)
    : depth_(depth), trials_(trials), rating_(rating)
{
    check_range("depth", depth, 1, largest_depth);
    check_range("trials", trials, 1, largest_trials);
    if (4 * std::pow(4.0 * trials, depth - 1) > most_positions)
        throw std::invalid_argument("depth " + number_text(depth) + " with " + number_text(trials)
                                    + " trials would rate more than 1000000000 positions for one move; "
                                      "allowed are fewer trials or a smaller depth");
}

std::string RandomTrialsPlayer::name() const
{
    return std::string(name_of(rating_.kind())) + "-rnd_t(d=" + number_text(depth_) + " t=" + number_text(trials_) + ")";
}

double RandomTrialsPlayer::after_move(Board board, int depth)
{
    if (depth == 1)
        return static_cast<double>(rating_(board));
    check_stop();
    double sum = 0;
    for (int trial = 0; trial < trials_; ++trial)
        sum += before_move(with_random_tile(board, random_), depth - 1);
    return sum / trials_;
}

double RandomTrialsPlayer::before_move(Board board, int depth)
{
    std::optional<double> best;
    for (const Move move : all_moves) {
        const Board next = moved(board, move).board;
        if (next == board)
            continue;
        const double value = after_move(next, depth);
        if (!best || value > *best)
            best = value;
    }
    return best ? *best : static_cast<double>(rating_(board) - finished_penalty);
}

std::optional<MoveValues> RandomTrialsPlayer::values(Board board)
{
    MoveValues values;
    for (const Move move : all_moves) {
        const Board next = moved(board, move).board;
        if (next != board)
            values[static_cast<std::size_t>(move)] = after_move(next, depth_);
    }
    return values;
}

std::optional<Move> RandomTrialsPlayer::choose(Board board)
{
    return best_of(*values(board));
}

} // namespace ai2048
