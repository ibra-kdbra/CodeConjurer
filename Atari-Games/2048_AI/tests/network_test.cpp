#include "failure.h"
#include "games.h"
#include "network.h"
#include "player_text.h"
#include "temporary.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>

using namespace ai2048;

namespace {

class Models : public WithDirectory {
protected:
    Network read(const std::string& name, int memory = 64)
    {
        return Network::read(path(name), memory);
    }
    std::string problem(const std::string& bytes)
    {
        write(path("bad"), bytes);
        try {
            read("bad");
        } catch (const InvalidData& error) {
            return error.what();
        }
        return "";
    }
};

void fill(Network& network, std::uint64_t seed)
{
    Random random(seed);
    for (float& weight : network.weights())
        if (random.below(3) != 0)
            weight = static_cast<float>(static_cast<int>(random.below(20001)) - 10000) / 16.0F;
}

/// The weights that make up the value of a board as the format defines it, cell by cell, and how often each one counts.
std::map<std::size_t, int> plain_places(const NetworkShape& shape, Board board)
{
    std::map<std::size_t, int> places;
    for (const Board view : views(board)) {
        for (std::size_t t = 0; t < shape.tuples.size(); ++t) {
            std::size_t place = 0;
            for (std::size_t i = shape.tuples[t].size(); i-- > 0;)
                place = place * static_cast<std::size_t>(shape.tile_values)
                        + static_cast<std::size_t>(std::min(power_at(view, shape.tuples[t][i]), shape.tile_values - 1));
            ++places[t * static_cast<std::size_t>(shape.weights_per_tuple()) + place];
        }
    }
    return places;
}

double plain_value(const Network& network, Board board)
{
    double sum = 0;
    for (const auto& [place, times] : plain_places(network.shape(), board))
        sum += times * static_cast<double>(network.weights()[place]);
    return sum;
}

/// The file as the format describes it, written by the test. Bit 1 or bit 0 marks a weight that is stored.
std::string file_bytes(const NetworkShape& shape, const std::vector<float>& weights, bool inverted)
{
    std::string bytes = "qp2048TD0";
    bytes += static_cast<char>(shape.tuples.size());
    bytes += static_cast<char>(shape.tuples[0].size());
    bytes += static_cast<char>(shape.tile_values);
    for (const auto& tuple : shape.tuples)
        for (const int cell : tuple)
            bytes += static_cast<char>(4 * cell);
    for (std::size_t i = 0; i < weights.size(); i += 8) {
        unsigned byte = 0;
        for (std::size_t bit = 0; bit < 8 && i + bit < weights.size(); ++bit)
            if ((weights[i + bit] != 0) != inverted)
                byte |= 1u << bit;
        bytes += static_cast<char>(byte);
    }
    for (const float weight : weights) {
        if (weight == 0)
            continue;
        std::uint32_t bits;
        std::memcpy(&bits, &weight, 4);
        for (int shift = 0; shift < 32; shift += 8)
            bytes += static_cast<char>(bits >> shift & 0xFF);
    }
    return bytes;
}

} // namespace

TEST(Networks, Shapes)
{
    const NetworkShape shape = shape_of("ponm,ahpb", 12);
    EXPECT_EQ(shape.weights_per_tuple(), 12u * 12 * 12 * 12);
    EXPECT_EQ(shape.weight_count(), 2u * 12 * 12 * 12 * 12);
    EXPECT_EQ(shape.tuples[0], (std::vector<int>{15, 14, 13, 12}));
    EXPECT_EQ(shape.tuples_text(), "ponm,ahpb");
    EXPECT_EQ(shape_of("abcdefgh", 16).weight_count(), std::uint64_t{1} << 32);
    for (const char* wrong : {"", ",", "ab,", "ab,c", "abq", "aa", "AB", "abcdefghi", "a b"})
        EXPECT_THROW(shape_of(wrong, 12), WrongUse) << wrong;
    EXPECT_THROW(shape_of("ab", 1), WrongUse);
    EXPECT_THROW(shape_of("ab", 17), WrongUse);
    std::string many = "a";
    for (int i = 0; i < 255; ++i)
        many += ",a";
    EXPECT_THROW(shape_of(many, 2), WrongUse);
    EXPECT_THROW(Network(shape_of("abcdefgh", 16), 64), WrongUse) << "16 GB";
    EXPECT_NO_THROW(Network(shape_of("abcd", 16), 1));
    EXPECT_THROW(Network(shape_of("abcde", 16), 1), WrongUse);
}

TEST(Networks, ValuesLikeTheDefinition)
{
    for (const auto& [tuples, values] : {std::pair{"ponm,abfe,pkfa", 5}, {"p,o", 16}, {"ponmlk,ihgfed", 6}, {"pa", 2}}) {
        Network network(shape_of(tuples, values), 64);
        fill(network, 1);
        for (Board board : played_positions(500, 1)) {
            const float value = network.value(board);
            ASSERT_NEAR(value, plain_value(network, board), 0.01) << tuples;
            for (const Board view : views(board))
                ASSERT_NEAR(network.value(view), value, 0.01) << "all views share the weights";
        }
    }
}

TEST(Networks, TuplesHaveTheirOwnWeights)
{
    Network network(shape_of("ponm,lkji", 8), 64);
    const std::size_t half = network.weights().size() / 2;
    for (std::size_t i = 0; i < half; ++i) {
        network.weights()[i] = 1;
        network.weights()[half + i] = 10;
    }
    EXPECT_EQ(network.value(0x1234000000000000), 8 * 1 + 8 * 10);
    network.weights()[0] = 5; // four free cells in the outer row
    EXPECT_NE(network.value(0x1234000000000000), 8 * 1 + 8 * 10);
    network.weights()[0] = 1;
    network.weights()[half] = 50; // the same for the inner row
    EXPECT_EQ(network.value(0x1234000000000000), 8 * 1 + 4 * 10 + 4 * 50) << "both inner rows are free in half of the views";
}

TEST(Networks, RaiseChangesTheValueByThisNumber)
{
    for (const auto& [tuples, values] : {std::pair{"ponm,lkji", 8}, {"a", 2}, {"ponmlk,lkjihg,pokjgf", 5}, {"pa,ol", 16}}) {
        Network network(shape_of(tuples, values), 64);
        // No two views are the same; two are the same; all are the same.
        for (const Board board : {Board{0x1234567012345670}, Board{0x1221344356657887}, Board{0x1221233223321221}, Board{0}}) {
            const float before = network.value(board);
            network.raise(board, 48);
            EXPECT_NEAR(network.value(board), before + 48, 0.01) << tuples << " " << to_hex(board);
            EXPECT_NEAR(plain_value(network, board), before + 48, 0.01) << tuples << " " << to_hex(board);
        }
    }
    Network network(shape_of("ponm,lkji", 8), 64);
    network.raise(0x1234567012345670, 16);
    EXPECT_EQ(network.value(0x7777777777777777), 0) << "other weights stay as they are";
}

TEST_F(Models, WrittenAndReadBack)
{
    for (const auto& [tuples, values] : {std::pair{"ponm,lkji,pkfa", 7}, {"ab", 3}, {"p", 2}, {"ponmlk", 8}}) {
        Network network(shape_of(tuples, values), 64);
        fill(network, 2);
        network.write(path("model"));
        EXPECT_EQ(text_of(path("model")), file_bytes(network.shape(), network.weights(), false)) << tuples;
        const Network again = read("model");
        EXPECT_EQ(again.weights(), network.weights());
        EXPECT_EQ(again.shape().tuples, network.shape().tuples);
        EXPECT_EQ(again.shape().tile_values, values);
        again.write(path("again"));
        EXPECT_EQ(text_of(path("again")), text_of(path("model")));
    }
    Network(shape_of("ponm", 4), 64).write(path("empty"));
    EXPECT_EQ(read("empty").weights(), std::vector<float>(256));
}

TEST_F(Models, InvertedMarksAreRefused)
{
    // Who writes a 1 for each weight that is 0 usually has another order of the weights as well. Nothing is guessed.
    Network network(shape_of("ponm,lkji", 7), 64);
    fill(network, 3);
    const std::string inverted = file_bytes(network.shape(), network.weights(), true);
    EXPECT_NE(problem(inverted).find("weights are marked"), std::string::npos);
    write(path("inverted"), inverted);
    EXPECT_THROW(choose_player("model:" + path("inverted")), InvalidData);
}

TEST_F(Models, DamagedFiles)
{
    Network network(shape_of("ponm,lkji", 7), 64);
    fill(network, 4);
    const std::string good = file_bytes(network.shape(), network.weights(), false);
    const auto changed = [&](std::size_t place, int byte) {
        std::string bytes = good;
        bytes[place] = static_cast<char>(byte);
        return bytes;
    };
    EXPECT_NE(problem("").find("cut off"), std::string::npos);
    EXPECT_NE(problem("qp2048TD").find("cut off"), std::string::npos);
    EXPECT_NE(problem(changed(0, 'x')).find("does not begin with"), std::string::npos);
    EXPECT_NE(problem(changed(8, '1')).find("does not begin with"), std::string::npos);
    EXPECT_NE(problem(changed(9, 0)).find("impossible sizes"), std::string::npos);
    EXPECT_NE(problem(changed(10, 0)).find("impossible sizes"), std::string::npos);
    EXPECT_NE(problem(changed(10, 9)).find("impossible sizes"), std::string::npos);
    EXPECT_NE(problem(changed(11, 1)).find("impossible sizes"), std::string::npos);
    EXPECT_NE(problem(changed(11, 17)).find("impossible sizes"), std::string::npos);
    EXPECT_NE(problem(changed(12, 61)).find("bit 61"), std::string::npos);
    EXPECT_NE(problem(changed(12, 64)).find("bit 64"), std::string::npos);
    EXPECT_NE(problem(changed(12, 56)).find("twice"), std::string::npos);
    // 255 tuples of 8 cells with 16 values are 4 TB. The file is much too small for that, and nothing is allocated.
    std::string huge("qp2048TD0\xFF\x08\x10", 12);
    for (int t = 0; t < 255; ++t)
        for (int cell = 0; cell < 8; ++cell)
            huge += static_cast<char>(4 * cell);
    EXPECT_NE(problem(huge + std::string(3000, '\0')).find("cut off"), std::string::npos);
    // Every shorter file is refused.
    for (std::size_t size = 0; size < good.size(); size += size < 40 ? 1 : 97)
        EXPECT_NE(problem(good.substr(0, size)), "") << size;
    EXPECT_NE(problem(good + "x"), "");
    EXPECT_NE(problem(good + "xxxx"), "");
    std::string not_a_number = good;
    not_a_number.replace(good.size() - 4, 4, std::string("\0\0\xC0\x7F", 4));
    EXPECT_NE(problem(not_a_number).find("not a number"), std::string::npos);
    EXPECT_EQ(problem(good), "");
    EXPECT_THROW(read("missing"), FileFailure);
    EXPECT_THROW(Network::read(directory, 64), FileFailure);
    write(path("good"), good);
    EXPECT_NO_THROW(read("good"));

    Network large(shape_of("ponml", 16), 64);
    large.write(path("large"));
    EXPECT_THROW(read("large", 3), WrongUse);
    EXPECT_NO_THROW(read("large", 4));
    EXPECT_THROW(choose_player("model:" + path("large") + ",memory=3"), WrongUse);
    EXPECT_NO_THROW(choose_player("model:" + path("large") + ",memory=4"));
}

TEST_F(Models, RandomBytes)
{
    Network network(shape_of("po,lk", 5), 64);
    fill(network, 5);
    const std::string good = file_bytes(network.shape(), network.weights(), false);
    Random random(6);
    for (int i = 0; i < 200; ++i) {
        std::string bytes = good;
        for (std::uint32_t changes = 1 + random.below(3); changes > 0; --changes)
            bytes[random.below(static_cast<std::uint32_t>(bytes.size()))] = static_cast<char>(random.below(256));
        if (random.below(3) == 0)
            bytes.resize(random.below(static_cast<std::uint32_t>(bytes.size())));
        write(path("random"), bytes);
        try {
            read("random");
        } catch (const Failure&) {
        }
    }
}

TEST(Learning, AShortTrainingHelps)
{
    Network network(shape_of("ponmlk,lkjihg", 10), 64);
    Trainer trainer(network, 0.5, 1);
    double first = 0, last = 0;
    for (int game = 0; game < 2000; ++game) {
        const Trainer::Game result = trainer.play();
        if (game < 200)
            first += static_cast<double>(result.points) / 200;
        if (game >= 1800)
            last += static_cast<double>(result.points) / 200;
    }
    EXPECT_GT(last, 2 * first);
    EXPECT_GT(last, 2 * 2322) << "much better than the best player without calculation";

    // The two groups of cells have learned different things.
    const std::size_t half = network.weights().size() / 2;
    EXPECT_FALSE(std::equal(network.weights().begin(), network.weights().begin() + static_cast<std::ptrdiff_t>(half),
                            network.weights().begin() + static_cast<std::ptrdiff_t>(half)));

    // And as a player.
    NetworkPlayer player("model:test", std::make_shared<const Network>(network));
    Random random(1);
    double sum = 0;
    for (int game = 0; game < 50; ++game) {
        Board board = new_game(random);
        while (const auto move = player.choose(board)) {
            ASSERT_TRUE(possible(board, *move));
            sum += moved(board, *move).points / 50.0;
            board = with_random_tile(moved(board, *move).board, random);
        }
    }
    EXPECT_GT(sum, 2 * 2322);
}

TEST(Learning, TheSeedDecides)
{
    const auto weights_after = [](std::uint64_t seed, int games) {
        Network network(shape_of("ponm,lkji", 8), 64);
        Trainer trainer(network, 0.25, seed);
        for (int i = 0; i < games; ++i)
            trainer.play();
        return network.weights();
    };
    EXPECT_EQ(weights_after(1, 20), weights_after(1, 20)) << "the same seed gives the same model";
    EXPECT_NE(weights_after(1, 20), weights_after(2, 20));
    Network network(shape_of("ponm,lkji", 8), 64);
    EXPECT_THROW(Trainer(network, 0, 1), WrongUse);
    EXPECT_THROW(Trainer(network, 1.5, 1), WrongUse);
}

TEST(Learning, FollowsTheRuleOfTemporalDifferences)
{
    // The same calculation again with a simple table of weights and double steps, for the first games.
    const NetworkShape shape = shape_of("ponm,lkji", 6);
    Network network(shape, 64), copy(shape, 64);
    Trainer trainer(network, 0.5, 7);
    for (std::uint64_t number = 0; number < 5; ++number) {
        const Trainer::Game game = trainer.play();
        Random random(Random::combine(7, number));
        Board board = new_game(random), before = 0;
        std::uint64_t points = 0;
        bool first = true;
        for (;;) {
            std::optional<Move> choice;
            float best = 0;
            for (const Move move : all_moves) {
                if (!possible(board, move))
                    continue;
                const float value = static_cast<float>(moved(board, move).points) + copy.value(moved(board, move).board);
                if (!choice || value > best) {
                    choice = move;
                    best = value;
                }
            }
            if (!first) {
                const float change = 0.5F * ((choice ? best : 0) - copy.value(before));
                const std::map<std::size_t, int> places = plain_places(shape, before);
                int squares = 0;
                for (const auto& [place, times] : places)
                    squares += times * times;
                for (const auto& [place, times] : places)
                    for (int i = 0; i < times; ++i)
                        copy.weights()[place] += change / static_cast<float>(squares);
            }
            if (!choice)
                break;
            points += moved(board, *choice).points;
            before = moved(board, *choice).board;
            first = false;
            board = with_random_tile(before, random);
        }
        ASSERT_EQ(points, game.points);
        ASSERT_EQ(network.weights(), copy.weights()) << number;
    }
}

TEST(Learning, TheLargestRateStaysWithinLimits)
{
    // With few and small tuples many views lead to the same weight. Correcting too much then makes every error larger.
    for (const auto& [tuples, values] : {std::pair{"a", 2}, {"p", 16}, {"pa,ol", 16}, {"ponm", 3}}) {
        Network network(shape_of(tuples, values), 64);
        Trainer trainer(network, 1, 1);
        for (int game = 0; game < 1000; ++game)
            trainer.play();
        const float largest = *std::max_element(network.weights().begin(), network.weights().end());
        EXPECT_GT(largest, 0) << tuples;
        EXPECT_LT(largest, 1e6F) << tuples << ": no game of 2048 has more than four million points";
    }
}

TEST_F(Models, WeightsThatAreNotNumbersAreNotWritten)
{
    Network network(shape_of("ponm", 4), 64);
    network.write(path("model"));
    const std::string before = text_of(path("model"));
    for (const float wrong : {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        network.weights()[7] = wrong;
        EXPECT_THROW(network.write(path("model")), InvalidData);
        EXPECT_EQ(text_of(path("model")), before) << "the old file stays";
    }
    std::fill(network.weights().begin(), network.weights().end(), std::numeric_limits<float>::max());
    EXPECT_THROW(Trainer(network, 1, 1).play(), InvalidData);
}
