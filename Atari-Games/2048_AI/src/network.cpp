#include "network.h"

#include "failure.h"
#include "files.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <utility>

namespace ai2048 {

namespace {

constexpr char identifier[] = {'q', 'p', '2', '0', '4', '8', 'T', 'D', '0'};
constexpr std::size_t header_size = sizeof identifier + 3;
constexpr std::size_t most_tuples = 255, most_cells = 8;
constexpr int fewest_values = 2, most_values = 16;

std::string size_text(std::uint64_t bytes)
{
    return std::to_string((bytes + (1 << 20) - 1) >> 20) + " MB";
}

bool fits(const NetworkShape& shape, int megabytes)
{
    return shape.bytes() <= static_cast<std::uint64_t>(megabytes) << 20;
}

int bits_in(unsigned byte)
{
    int count = 0;
    for (; byte != 0; byte &= byte - 1)
        ++count;
    return count;
}

// The file is little endian on every computer.

std::array<unsigned char, 4> bytes_of(float number)
{
    static_assert(sizeof(float) == 4, "weights are 32-bit floating point numbers");
    std::uint32_t bits;
    std::memcpy(&bits, &number, sizeof bits);
    return {static_cast<unsigned char>(bits), static_cast<unsigned char>(bits >> 8),
            static_cast<unsigned char>(bits >> 16), static_cast<unsigned char>(bits >> 24)};
}

float float_of(const unsigned char* bytes)
{
    const std::uint32_t bits = bytes[0] | static_cast<std::uint32_t>(bytes[1]) << 8
                               | static_cast<std::uint32_t>(bytes[2]) << 16 | static_cast<std::uint32_t>(bytes[3]) << 24;
    float number;
    std::memcpy(&number, &bits, sizeof number);
    return number;
}

} // namespace

std::uint64_t NetworkShape::weights_per_tuple() const
{
    std::uint64_t count = 1;
    for (std::size_t i = 0; i < tuples.front().size(); ++i)
        count *= static_cast<std::uint64_t>(tile_values);
    return count;
}

std::string NetworkShape::tuples_text() const
{
    std::string text;
    for (const std::vector<int>& tuple : tuples) {
        if (!text.empty())
            text += ',';
        for (const int cell : tuple)
            text += static_cast<char>('a' + cell);
    }
    return text;
}

NetworkShape shape_of(const std::string& tuples, int tile_values)
{
    if (tile_values < fewest_values || tile_values > most_values)
        throw WrongUse("the number of tile values must be 2 to 16, not " + std::to_string(tile_values));
    NetworkShape shape;
    shape.tile_values = tile_values;
    for (std::size_t from = 0; from <= tuples.size();) {
        const std::size_t to = std::min(tuples.find(',', from), tuples.size());
        const std::string word = tuples.substr(from, to - from);
        if (word.empty() || word.size() > most_cells)
            throw WrongUse("\"" + word + "\" is not a tuple: a tuple has 1 to 8 cells");
        std::vector<int> cells;
        for (const char letter : word) {
            if (letter < 'a' || letter > 'p')
                throw WrongUse("\"" + word + "\" is not a tuple: the cells are the letters a (lower right) to p (upper left)");
            if (std::count(cells.begin(), cells.end(), letter - 'a') != 0)
                throw WrongUse("\"" + word + "\" is not a tuple: it has a cell twice");
            cells.push_back(letter - 'a');
        }
        if (!shape.tuples.empty() && cells.size() != shape.tuples.front().size())
            throw WrongUse("all tuples must have the same number of cells");
        shape.tuples.push_back(cells);
        from = to + 1;
    }
    if (shape.tuples.size() > most_tuples)
        throw WrongUse("there can be at most 255 tuples");
    return shape;
}

Network::Network(NetworkShape shape, int megabytes) : shape_(std::move(shape))
{
    if (!fits(shape_, megabytes))
        throw WrongUse("this network needs " + size_text(shape_.bytes()) + ", the limit is " + std::to_string(megabytes)
                       + " MB");
    const auto values = static_cast<std::uint32_t>(shape_.tile_values);
    for (std::size_t t = 0; t < shape_.tuples.size(); ++t) {
        const std::vector<int>& cells = shape_.tuples[t];
        Tuple tuple = {t * static_cast<std::size_t>(shape_.weights_per_tuple()), parts_.size(), 0};
        for (int pair = 0; pair < cell_count / 2; ++pair) {
            // The first cell of a tuple is the lowest digit of the number.
            std::uint32_t digit_values[2] = {0, 0};
            std::uint32_t digit_value = 1;
            for (const int cell : cells) {
                if (cell / 2 == pair)
                    digit_values[cell % 2] = digit_value;
                digit_value *= values;
            }
            if (digit_values[0] == 0 && digit_values[1] == 0)
                continue;
            Part part;
            part.shift = 8 * pair;
            for (std::uint32_t tiles = 0; tiles < 256; ++tiles)
                part.share[tiles] = std::min(tiles & 15, values - 1) * digit_values[0]
                                    + std::min(tiles >> 4, values - 1) * digit_values[1];
            parts_.push_back(part);
        }
        tuple.last_part = parts_.size();
        tuples_.push_back(tuple);
    }
    weights_.assign(static_cast<std::size_t>(shape_.weight_count()), 0.0F);
}

void Network::raise(Board board, float change)
{
    std::array<std::size_t, 8 * most_tuples> places;
    std::size_t count = 0;
    visit(board, [&](std::size_t place) { places[count++] = place; });
    // Two views of a board can lead to the same weight, for example if the board is its own mirror image. Such a weight
    // is k times in the sum and also gets the number k times, so it raises the value by k * k times this number.
    const std::size_t tuples = tuples_.size();
    std::size_t times = count;
    for (std::size_t first = 0; first < count; ++first)
        for (std::size_t other = first + tuples; other < count; other += tuples)
            times += places[first] == places[other] ? 2 : 0;
    const float part = change / static_cast<float>(times);
    for (std::size_t i = 0; i < count; ++i)
        weights_[places[i]] += part;
}

Network Network::read(const std::filesystem::path& path, int megabytes)
{
    const std::string name = path.u8string();
    const auto invalid = [&](const std::string& reason) { throw InvalidData(name + " is not a usable model: " + reason); };
    std::error_code error;
    if (std::filesystem::exists(path, error) && !std::filesystem::is_regular_file(path, error))
        throw FileFailure("cannot read " + name + ": it is not a regular file");
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(std::fopen(path.string().c_str(), "rb"), std::fclose);
    if (!file)
        throw FileFailure("cannot read " + name + ": " + std::strerror(errno));
    const std::uint64_t size = std::filesystem::file_size(path, error);
    if (error)
        throw FileFailure("cannot read " + name + ": " + error.message());
    const auto get = [&](void* bytes, std::size_t count) {
        if (std::fread(bytes, 1, count, file.get()) == count)
            return;
        if (std::ferror(file.get()))
            throw FileFailure("cannot read " + name + ": " + std::strerror(errno));
        invalid("it is cut off");
    };

    unsigned char header[header_size];
    get(header, sizeof header);
    if (std::memcmp(header, identifier, sizeof identifier) != 0)
        invalid("it does not begin with \"qp2048TD0\"");
    const std::size_t count = header[sizeof identifier], cells = header[sizeof identifier + 1];
    NetworkShape shape;
    shape.tile_values = header[sizeof identifier + 2];
    if (count == 0 || cells == 0 || cells > most_cells || shape.tile_values < fewest_values
        || shape.tile_values > most_values)
        invalid("impossible sizes: " + std::to_string(count) + " tuples of " + std::to_string(cells) + " cells with "
                + std::to_string(shape.tile_values) + " tile values");
    for (std::size_t t = 0; t < count; ++t) {
        std::vector<int> tuple;
        for (std::size_t i = 0; i < cells; ++i) {
            unsigned char position;
            get(&position, 1);
            if (position >= 64 || position % 4 != 0)
                invalid("bit " + std::to_string(position) + " is not the position of a cell");
            if (std::count(tuple.begin(), tuple.end(), position / 4) != 0)
                invalid("a tuple has a cell twice");
            tuple.push_back(position / 4);
        }
        shape.tuples.push_back(tuple);
    }

    // Everything that the sizes promise has to be in the file before memory is taken for it.
    const std::uint64_t weights = shape.weight_count(), bit_bytes = (weights + 7) / 8;
    const std::uint64_t before_weights = header_size + count * cells + bit_bytes;
    if (size < before_weights)
        invalid("it is cut off");
    if ((size - before_weights) % sizeof(float) != 0)
        invalid("its size does not fit to its beginning");
    const std::uint64_t stored = (size - before_weights) / sizeof(float);
    if (!fits(shape, megabytes))
        throw WrongUse(name + " needs " + size_text(shape.bytes()) + ", the limit is " + std::to_string(megabytes) + " MB");
    std::vector<unsigned char> bits(static_cast<std::size_t>(bit_bytes));
    get(bits.data(), bits.size());
    if (weights % 8 != 0)
        bits.back() = static_cast<unsigned char>(bits.back() & ((1u << weights % 8) - 1));
    std::uint64_t set = 0;
    for (const unsigned char byte : bits)
        set += static_cast<std::uint64_t>(bits_in(byte));
    if (set != stored)
        invalid(std::to_string(set) + " of " + std::to_string(weights) + " weights are marked, but there are "
                + std::to_string(stored));

    Network network(shape, megabytes);
    for (std::size_t i = 0; i < network.weights_.size(); ++i) {
        if ((bits[i / 8] >> i % 8 & 1) == 0)
            continue;
        unsigned char bytes[4];
        get(bytes, sizeof bytes);
        network.weights_[i] = float_of(bytes);
        if (!std::isfinite(network.weights_[i]))
            invalid("a weight is not a number");
    }
    return network;
}

void Network::write(const std::filesystem::path& path) const
{
    if (!std::all_of(weights_.begin(), weights_.end(), [](float weight) { return std::isfinite(weight); }))
        throw InvalidData("the network has weights that are not numbers, so it is not written");
    NewFile file(path);
    std::string head(identifier, sizeof identifier);
    head += static_cast<char>(shape_.tuples.size());
    head += static_cast<char>(shape_.tuples.front().size());
    head += static_cast<char>(shape_.tile_values);
    for (const std::vector<int>& tuple : shape_.tuples)
        for (const int cell : tuple)
            head += static_cast<char>(4 * cell);
    file.write(head);
    std::string bits((weights_.size() + 7) / 8, '\0');
    for (std::size_t i = 0; i < weights_.size(); ++i)
        if (weights_[i] != 0)
            bits[i / 8] = static_cast<char>(static_cast<unsigned char>(bits[i / 8]) | 1u << i % 8);
    file.write(bits);
    for (const float weight : weights_) {
        if (weight != 0) {
            const std::array<unsigned char, 4> bytes = bytes_of(weight);
            file.write(bytes.data(), bytes.size());
        }
    }
    file.commit();
}

// ---- playing and learning ----

NetworkPlayer::NetworkPlayer(std::string name, std::shared_ptr<const Network> network)
    : name_(std::move(name)), network_(std::move(network))
{
}

std::optional<MoveValues> NetworkPlayer::values(Board board)
{
    MoveValues values;
    for (const Move move : all_moves) {
        const Moved next = moved(board, move);
        if (next.board != board)
            values[static_cast<std::size_t>(move)] = static_cast<double>(next.points) + network_->value(next.board);
    }
    return values;
}

Trainer::Trainer(Network& network, double rate, std::uint64_t seed)
    : network_(network), rate_(static_cast<float>(rate)), seed_(seed)
{
    if (!(rate > 0 && rate <= 1))
        throw WrongUse("the rate must be more than 0 and at most 1");
}

Trainer::Game Trainer::play()
{
    Random random(Random::combine(seed_, games_++));
    Game game = {0, 0, 0};
    Board board = new_game(random);
    std::optional<Board> before; // the position after the last move
    for (;;) {
        Moved best = {board, 0};
        float best_value = 0;
        for (const Move move : all_moves) {
            const Moved next = moved(board, move);
            if (next.board == board)
                continue;
            const float value = static_cast<float>(next.points) + network_.value(next.board);
            if (best.board == board || value > best_value) {
                best = next;
                best_value = value;
            }
        }
        // After the last move there is nothing left to win: the target is 0.
        if (before) {
            const float difference = best_value - network_.value(*before);
            if (!std::isfinite(difference))
                throw InvalidData("the weights of the network grow without limit; a smaller rate helps");
            network_.raise(*before, rate_ * difference);
        }
        if (best.board == board)
            break;
        game.points += best.points;
        ++game.moves;
        before = best.board;
        board = with_random_tile(best.board, random);
    }
    game.largest = largest_tile(board);
    return game;
}

} // namespace ai2048
