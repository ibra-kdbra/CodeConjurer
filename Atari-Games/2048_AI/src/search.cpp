#include "search.h"

#include "numbers.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace ai2048 {

namespace {

constexpr double chance_of_2 = 0.9;
constexpr double chance_of_4 = 0.1;

void check_depth(int depth)
{
    if (depth < -1 || depth > largest_depth)
        throw std::invalid_argument("depth must be -1 to " + std::to_string(largest_depth) + ", not "
                                    + std::to_string(depth));
}

int different_tiles(Board board)
{
    unsigned seen = 0;
    for (; board != 0; board >>= 4)
        seen |= 1u << (board & 15);
    int count = 0;
    for (seen >>= 1; seen != 0; seen >>= 1)
        count += static_cast<int>(seen & 1);
    return count;
}

/// The shortest text that stands for exactly this number: "0.005". Names of players are used as texts again.
std::string number_text(double number)
{
    char text[32];
    for (int digits = 6; digits <= 17; ++digits) {
        std::snprintf(text, sizeof text, "%.*g", digits, number);
        if (real_number(text) == number)
            break;
    }
    return text;
}

} // namespace

int depth_for(Board board, int depth)
{
    if (depth > 0)
        return depth;
    const int free = free_cells(board);
    const int tiles = different_tiles(board);
    int result = free >= 8 ? 2 : free >= 4 ? 3 : 4;
    if (tiles >= 9 && free < 6)
        ++result;
    return depth == 0 ? result : result + 1;
}

// ---- cache ----

ValueCache::ValueCache(int megabytes)
{
    if (megabytes < smallest_memory || megabytes > largest_memory)
        throw std::invalid_argument("memory must be " + std::to_string(smallest_memory) + " to "
                                    + std::to_string(largest_memory) + " megabytes, not " + std::to_string(megabytes));
    const std::uint64_t bytes = static_cast<std::uint64_t>(megabytes) * 1024 * 1024;
    while ((sizeof(Entry) << (most_bits_ + 1)) <= bytes)
        ++most_bits_;
}

void ValueCache::use_bits(int bits)
{
    bits = std::min(bits, most_bits_);
    // The memory is only taken when a search needs it.
    if (entries_.size() < std::size_t{1} << bits)
        entries_.resize(std::size_t{1} << bits);
    mask_ = (std::uint64_t{1} << bits) - 1;
}

namespace {

int cache_bits(int depth)
{
    return depth <= 3 ? 12 : depth == 4 ? 15 : depth == 5 ? 18 : 40;
}

} // namespace

// ---- minimax ----

MinimaxPlayer::MinimaxPlayer(int depth, RatingKind rating) : depth_(depth), rating_(rating)
{
    check_depth(depth);
}

std::string MinimaxPlayer::name() const
{
    return std::string(name_of(rating_.kind())) + "-mnmx(d=" + std::to_string(depth_) + ")";
}

/// Alpha-beta: a value of `low` or less, or `high` or more, only has to be on the right side.
std::int64_t MinimaxPlayer::after_move(Board board, int depth, std::int64_t low, std::int64_t high)
{
    if (depth == 1)
        return rating_(board);
    if (depth > 3)
        check_stop();
    std::int64_t worst = INT64_MAX;
    for (Board bits = free_bits(board); bits != 0; bits &= bits - 1) {
        const Board lowest = bits & (~bits + 1);
        for (const Board tile : {lowest, 2 * lowest}) {
            worst = std::min(worst, before_move(board | tile, depth - 1, low, std::min(high, worst)));
            if (worst <= low)
                return worst;
        }
    }
    return worst;
}

std::int64_t MinimaxPlayer::before_move(Board board, int depth, std::int64_t low, std::int64_t high)
{
    // Good moves first: then the others need less time.
    std::array<std::pair<std::int64_t, Board>, 4> next;
    std::size_t count = 0;
    for (const Move move : all_moves) {
        const Board result = moved(board, move).board;
        if (result == board)
            continue;
        const std::int64_t value = rating_(result);
        std::size_t place = count++;
        for (; place > 0 && next[place - 1].first < value; --place)
            next[place] = next[place - 1];
        next[place] = {value, result};
    }
    if (count == 0)
        return rating_(board) - finished_penalty;
    if (depth == 1)
        return next[0].first;
    std::int64_t best = INT64_MIN;
    for (std::size_t i = 0; i < count; ++i) {
        best = std::max(best, after_move(next[i].second, depth, std::max(low, best), high));
        if (best >= high)
            break;
    }
    return best;
}

std::optional<Move> MinimaxPlayer::choose(Board board)
{
    const int depth = depth_for(board, depth_);
    std::optional<Move> choice;
    std::int64_t best = INT64_MIN;
    for (const Move move : all_moves) {
        const Board next = moved(board, move).board;
        if (next == board)
            continue;
        const std::int64_t value = after_move(next, depth, best, INT64_MAX);
        if (!choice || value > best) {
            choice = move;
            best = value;
        }
    }
    return choice;
}

std::optional<MoveValues> MinimaxPlayer::values(Board board)
{
    const int depth = depth_for(board, depth_);
    MoveValues values;
    for (const Move move : all_moves) {
        const Board next = moved(board, move).board;
        if (next != board)
            values[static_cast<std::size_t>(move)] =
                static_cast<double>(after_move(next, depth, INT64_MIN, INT64_MAX));
    }
    return values;
}

// ---- expectimax by depth ----

ExpectimaxPlayer::ExpectimaxPlayer(int depth, RatingKind rating, int memory)
    : depth_(depth), rating_(rating), cache_(memory)
{
    check_depth(depth);
}

std::string ExpectimaxPlayer::name() const
{
    return std::string(name_of(rating_.kind())) + "-expmx(d=" + std::to_string(depth_) + ")";
}

double ExpectimaxPlayer::after_move(Board board, int depth)
{
    if (depth == 1)
        return static_cast<double>(rating_(board));
    const auto rest = static_cast<std::uint64_t>(depth);
    if (depth > 2) {
        const ValueCache::Entry& known = cache_.place(board, rest);
        if (known.board == board && known.rest == rest)
            return known.value;
        check_stop();
    }
    double sum = 0;
    int cells = 0;
    for (Board bits = free_bits(board); bits != 0; bits &= bits - 1, ++cells) {
        const Board lowest = bits & (~bits + 1);
        sum += chance_of_2 * before_move(board | lowest, depth - 1);
        sum += chance_of_4 * before_move(board | 2 * lowest, depth - 1);
    }
    const double value = sum / cells;
    if (depth > 2)
        cache_.place(board, rest) = {board, rest, value};
    return value;
}

double ExpectimaxPlayer::before_move(Board board, int depth)
{
    double best = -INFINITY;
    for (const Move move : all_moves) {
        const Board next = moved(board, move).board;
        if (next != board)
            best = std::max(best, after_move(next, depth));
    }
    return best > -INFINITY ? best : static_cast<double>(rating_(board) - finished_penalty);
}

std::optional<MoveValues> ExpectimaxPlayer::values(Board board)
{
    const int depth = depth_for(board, depth_);
    if (depth > 2)
        cache_.use_bits(cache_bits(depth));
    MoveValues values;
    for (const Move move : all_moves) {
        const Board next = moved(board, move).board;
        if (next != board)
            values[static_cast<std::size_t>(move)] = after_move(next, depth);
    }
    return values;
}

// ---- expectimax by probability ----

LikelyExpectimaxPlayer::LikelyExpectimaxPlayer(double probability, RatingKind rating, int memory)
    : limit_(probability), rating_(rating), cache_(memory)
{
    if (!(probability >= smallest_probability && probability <= 1))
        throw std::invalid_argument("the probability must be " + number_text(smallest_probability) + " to 1, not "
                                    + number_text(probability));
}

std::string LikelyExpectimaxPlayer::name() const
{
    return std::string(name_of(rating_.kind())) + "-expmx(p=" + number_text(limit_) + ")";
}

double LikelyExpectimaxPlayer::after_move(Board board, float probability, int depth)
{
    if (depth == 1 || probability < limit_)
        return static_cast<double>(rating_(board));
    // The way to a position decides how much further it is looked at, so its probability is a part of the key.
    // Two new tiles in the other order lead to the same board; float instead of double makes the products equal then.
    std::uint32_t probability_bits;
    std::memcpy(&probability_bits, &probability, sizeof probability_bits);
    const std::uint64_t rest = std::uint64_t{probability_bits} << 4 | static_cast<std::uint64_t>(depth);
    const ValueCache::Entry& known = cache_.place(board, rest);
    if (known.board == board && known.rest == rest)
        return known.value;
    check_stop();
    const double share = static_cast<double>(probability) / free_cells(board);
    double sum = 0;
    int cells = 0;
    for (Board bits = free_bits(board); bits != 0; bits &= bits - 1, ++cells) {
        const Board lowest = bits & (~bits + 1);
        sum += chance_of_2 * before_move(board | lowest, static_cast<float>(chance_of_2 * share), depth - 1);
        sum += chance_of_4 * before_move(board | 2 * lowest, static_cast<float>(chance_of_4 * share), depth - 1);
    }
    const double value = sum / cells;
    cache_.place(board, rest) = {board, rest, value};
    return value;
}

double LikelyExpectimaxPlayer::before_move(Board board, float probability, int depth)
{
    double best = -INFINITY;
    for (const Move move : all_moves) {
        const Board next = moved(board, move).board;
        if (next != board)
            best = std::max(best, after_move(next, probability, depth));
    }
    return best > -INFINITY ? best : static_cast<double>(rating_(board) - finished_penalty);
}

std::optional<MoveValues> LikelyExpectimaxPlayer::values(Board board)
{
    cache_.use_bits(limit_ >= 1e-3 ? 12 : limit_ >= 1e-4 ? 15 : limit_ >= 1e-5 ? 18 : 40);
    MoveValues values;
    for (const Move move : all_moves) {
        const Board next = moved(board, move).board;
        if (next != board)
            values[static_cast<std::size_t>(move)] = after_move(next, 1, largest_depth);
    }
    return values;
}

} // namespace ai2048
