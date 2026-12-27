#include "arguments.h"
#include "failure.h"
#include "files.h"
#include "numbers.h"
#include "player_text.h"
#include "record.h"
#include "results.h"
#include "temporary.h"
#include "tournament.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <set>

using namespace ai2048;

namespace {

class Files : public WithDirectory {};

/// The message of the exception that `action` throws, or "" if there is none.
template <typename Exception, typename Action>
std::string message_of(Action action)
{
    try {
        action();
    } catch (const Exception& error) {
        return error.what();
    }
    return "";
}

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

ResultLine sample_line(const std::string& name)
{
    ResultLine line;
    line.name = name;
    line.games = 8;
    line.seconds = 1.5;
    line.thread_seconds = 2.25;
    line.reached = {8, 8, 8, 8, 8, 7, 5, 3, 1, 0, 0, 0, 0, 0};
    line.total_score = 100001;
    line.median_score = 12000.5;
    line.total_moves = 6000;
    line.median_moves = 700;
    return line;
}

const std::string heading = "player,games,seconds,thread_seconds,8,16,32,64,128,256,512,1024,2048,4096,8192,16384,32768,"
                            "65536,total_score,median_score,total_moves,median_moves\n";

} // namespace

TEST(Records, TheExampleOfTheFormat)
{
    RecordWriter writer;
    writer.begin(0x1100000000000000);
    writer.move(Move::left);
    EXPECT_EQ(writer.text(), "pol");
    const Replayed game = replay("pol");
    EXPECT_EQ(game.board, 0x2000000000000000u);
    EXPECT_EQ(game.points, 4u);
    EXPECT_EQ(game.moves, 1u);
    EXPECT_EQ(replay("ab").moves, 0u);
    EXPECT_EQ(replay("ab").board, 0x11u);
    EXPECT_EQ(replay("polA").board, 0x2000000000000002u) << "a tile after the last move is accepted";
}

TEST(Records, LettersThatAreCellsAndMoves)
{
    // l is a cell and left, d is a cell and down: the place in the record decides.
    const Replayed game = replay("lDdPd");
    EXPECT_EQ(game.moves, 2u);
    Board board = Board{1} << 44 | Board{2} << 12;
    board = moved(board, Move::down).board;
    board |= Board{2} << 60;
    board = moved(board, Move::down).board;
    EXPECT_EQ(game.board, board);
    EXPECT_EQ(game.board, Board{2} << 44 | Board{1} << 28 | Board{2} << 12);
}

TEST(Records, HundredGames)
{
    const PlayerChoice choice = choose_player("spamcorner");
    Tournament options;
    options.games = 100;
    options.records = true;
    const TournamentResult result = run_tournament(choice, options);
    ASSERT_EQ(result.games.size(), 100u);
    for (const FinishedGame& game : result.games) {
        const Replayed again = replay(game.record);
        ASSERT_EQ(again.points, game.score);
        ASSERT_EQ(again.moves, game.moves);
        ASSERT_EQ(game.record.size(), 2 * game.moves + 1) << "it ends with the last move";
        // The tile that ended the game is missing.
        ASSERT_EQ(free_cells(again.board), 1);
    }
}

TEST(Records, Mistakes)
{
    const struct {
        const char* record;
        const char* message;
    } wrong[] = {
        {"", "two new tiles"},
        {"p", "two new tiles"},
        {"pp", "sign 2 \"p\": there already is a tile"},
        {"pP", "there already is a tile"},
        {"pq", "sign 2 \"q\": a new tile is one of"},
        {"pol ", "sign 4 \" \": a new tile"},
        {"pox", "sign 3 \"x\": a move is one of"},
        {"poL", "a move is one of"},
        {"pou", "sign 3 \"u\": this move is not possible"},
        {"polpd", "sign 4 \"p\": there already is a tile"},
        {"po\xFF", "sign 3 \"?\""},
        {"p1l", "a new tile"},
    };
    for (const auto& line : wrong)
        EXPECT_TRUE(contains(message_of<InvalidData>([&] { replay(line.record); }), line.message))
            << line.record << ": " << message_of<InvalidData>([&] { replay(line.record); });
}

TEST(Records, Lines)
{
    const auto lines = record_lines("# a comment\npol\r\n\nab\n#x\nabr");
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0].record, "pol");
    EXPECT_EQ(lines[0].number, 2u);
    EXPECT_EQ(lines[1].number, 4u);
    EXPECT_EQ(lines[2].record, "abr");
    EXPECT_TRUE(record_lines("").empty());
}

TEST(Results, WrittenAndReadBack)
{
    EXPECT_EQ(results_heading(), heading);
    EXPECT_EQ(to_csv(sample_line("a(d=1)")), "a(d=1),8,1.5,2.25,8,8,8,8,8,7,5,3,1,0,0,0,0,0,100001,12000.5,6000,700\n");
    const ResultLine odd = sample_line("model:a, \"b\".model");
    const auto lines = read_results(heading + to_csv(sample_line("a(d=1)")) + to_csv(odd), "test");
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[1].name, odd.name);
    EXPECT_EQ(lines[1].reached, odd.reached);
    EXPECT_EQ(lines[1].median_score, 12000.5);
    EXPECT_EQ(to_csv(lines[0]), to_csv(sample_line("a(d=1)")));
    // Other words in the heading, Windows lines, spaces after the commas.
    const std::string other = "Strategy, Games Played, Time, CPU Time, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, "
                              "16384, 32768, 65536, Score, Median, Moves, Median Moves\r\n"
                              "monte_carlo (t=500), 8, 1.5, 2.25, 8, 8, 8, 8, 8, 7, 5, 3, 1, 0, 0, 0, 0, 0, 100001, 12000, "
                              "6000, 700\r\n";
    ASSERT_EQ(read_results(other, "test").size(), 1u);
    EXPECT_EQ(read_results(other, "test")[0].name, "monte_carlo (t=500)");
    EXPECT_TRUE(read_results(heading, "test").empty());
}

TEST(Results, TableWithPercentages)
{
    ResultLine third = sample_line("third");
    third.games = 3;
    third.reached = {3, 3, 3, 3, 3, 3, 3, 2, 1, 0, 0, 0, 0, 0};
    const std::string table = joined_table({{sample_line("first"), sample_line("second")}, {third}}, {"x", "y"});
    EXPECT_EQ(table, "player,games,seconds,thread_seconds,8,16,32,64,128,256,512,1024,2048,4096,8192,16384,32768,65536,"
                     "average_score,median_score,average_moves,median_moves\n"
                     "first,8,1.5,2.25,100,100,100,100,100,87.5,62.5,37.5,12.5,0,0,0,0,0,12500.125,12000.5,750,700\n"
                     "second,8,1.5,2.25,100,100,100,100,100,87.5,62.5,37.5,12.5,0,0,0,0,0,12500.125,12000.5,750,700\n"
                     "third,3,1.5,2.25,100,100,100,100,100,100,100,66.6667,33.3333,0,0,0,0,0,33333.6667,12000.5,2000,700\n");
    const std::string problem = message_of<InvalidData>(
        [&] { joined_table({{sample_line("Corner-expmx(d=2)")}, {sample_line("corner_expmx(d=2)")}}, {"x", "y"}); });
    EXPECT_EQ(problem, "y: \"corner_expmx(d=2)\" is already in x");
}

TEST(Results, ProblemsAreReported)
{
    const std::string good = to_csv(sample_line("a"));
    const struct {
        std::string text;
        const char* message;
    } wrong[] = {
        {"", "t, line 1: the heading is missing"},
        {"a,b\n", "line 1: the heading has 2 columns, there should be 22"},
        {good, "column 6 of the heading should be the tile 16"},
        {heading + "a,8,1.5\n", "line 2: 3 columns, there should be 22"},
        {heading + good.substr(0, good.size() - 5) + "\n", "line 2: 21 columns"},
        {heading + "a,8,1.5,2.25,8,8,8,8,8,7,5,3,x,0,0,0,0,0,100001,12000,6000,700\n", "column 13, \"x\", is not a usable number"},
        {heading + "a,8,1.5,2.25,8,8,8,8,8,7,5,3,,0,0,0,0,0,100001,12000,6000,700\n", "column 13, \"\", is not"},
        {heading + "a,8,1.5,2.25,8,8,8,8,8,7,5,3,-1,0,0,0,0,0,100001,12000,6000,700\n", "column 13, \"-1\", is not"},
        {heading + "a,8,1.5,2.25,8,8,8,8,8,7,5,3,1.5,0,0,0,0,0,100001,12000,6000,700\n", "column 13, \"1.5\", is not"},
        {heading + "a,8,inf,2.25,8,8,8,8,8,7,5,3,1,0,0,0,0,0,100001,12000,6000,700\n", "column 3, \"inf\", is not"},
        {heading + "a,8,1.5,2.25,8,8,8,8,8,7,5,6,1,0,0,0,0,0,100001,12000,6000,700\n", "column 12: more games than"},
        {heading + "a,8,1.5,2.25,9,8,8,8,8,7,5,3,1,0,0,0,0,0,100001,12000,6000,700\n", "column 5: more games than"},
        {heading + "a,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0\n", "at least one game"},
        {heading + good + good, "line 3: \"a\" is already in line 2"},
        {heading + "\"a" + good.substr(1), "line 2: a quote is not closed"},
        {heading + good.substr(1), "the name is missing"},
    };
    for (const auto& line : wrong) {
        const std::string message = message_of<InvalidData>([&] { read_results(line.text, "t"); });
        EXPECT_TRUE(contains(message, line.message)) << message << "\n" << line.text;
    }
    // All of them at once.
    const std::string many = message_of<InvalidData>([&] { read_results(heading + "a,1\nb,2\n" + good + good, "t"); });
    EXPECT_EQ(std::count(many.begin(), many.end(), '\n'), 2);
}

TEST(Results, ComparedWithACalculationOfTheTest)
{
    const PlayerChoice choice = choose_player("random");
    Tournament options;
    options.games = 101;
    options.seed = 9;
    options.records = true;
    const TournamentResult result = run_tournament(choice, options);
    const ResultLine line = result.line();
    std::vector<std::uint64_t> scores;
    std::uint64_t total = 0;
    std::map<std::size_t, std::uint64_t> reached;
    for (const FinishedGame& game : result.games) {
        const Replayed again = replay(game.record);
        scores.push_back(again.points);
        total += again.points;
        for (std::size_t i = 0; i < tile_columns; ++i)
            for (int cell = 0; cell < 16; ++cell)
                if (power_at(again.board, cell) >= static_cast<int>(3 + i)) {
                    ++reached[i];
                    break;
                }
    }
    std::sort(scores.begin(), scores.end());
    EXPECT_EQ(line.total_score, total);
    EXPECT_EQ(line.median_score, static_cast<double>(scores[50]));
    for (std::size_t i = 0; i < tile_columns; ++i)
        EXPECT_EQ(line.reached[i], reached[i]) << i;
}

TEST_F(Files, CompleteOrNotAtAll)
{
    const std::string name = path("table");
    {
        NewFile file(name);
        file.write("half");
        EXPECT_FALSE(std::filesystem::exists(name));
    }
    EXPECT_EQ(file_count(), 0u) << "without commit() nothing remains";
    {
        NewFile file(name);
        file.write("one\n");
        file.commit();
    }
    EXPECT_EQ(text_of(name), "one\n");
    {
        NewFile file(name);
        file.write("two\n");
        EXPECT_EQ(text_of(name), "one\n");
        file.commit();
    }
    EXPECT_EQ(text_of(name), "two\n");
    EXPECT_EQ(file_count(), 1u);
    EXPECT_EQ(read_text(name), "two\n");
    EXPECT_THROW(read_text(name, 3), FileFailure);
    EXPECT_THROW(read_text(path("missing")), FileFailure);
    EXPECT_THROW(read_text(directory.string()), FileFailure);
    EXPECT_THROW(NewFile{directory.string()}, FileFailure);
    EXPECT_THROW(NewFile{path("missing/file")}, FileFailure);
#if defined(__linux__)
    NewFile full("/dev/full");
    full.write("x");
    EXPECT_THROW(full.commit(), FileFailure);
    std::filesystem::create_symlink("table", directory / "link");
    NewFile link(path("link"));
    link.write("three");
    link.commit();
    EXPECT_TRUE(std::filesystem::is_symlink(directory / "link"));
    EXPECT_EQ(text_of(name), "three");
#endif
}

TEST(Numbers, OnlyWholeTexts)
{
    EXPECT_EQ(whole_number("12"), 12);
    EXPECT_EQ(whole_number("-12"), -12);
    for (const char* wrong : {"", "-", "+1", "1 ", " 1", "1.0", "0x1", "9223372036854775808"})
        EXPECT_FALSE(whole_number(wrong)) << wrong;
    EXPECT_EQ(real_number("0.005"), 0.005);
    EXPECT_EQ(real_number("1e-3"), 0.001);
    for (const char* wrong : {"", ".", "1,5", "nan", "inf", "1e999", "1x", "0x1p3", "1 2"})
        EXPECT_FALSE(real_number(wrong)) << wrong;
    EXPECT_EQ(short_number(12.5, 4), "12.5");
    EXPECT_EQ(short_number(100, 4), "100");
    EXPECT_EQ(short_number(66.66666, 4), "66.6667");
    EXPECT_EQ(short_number(0.00001, 4), "0");
    EXPECT_EQ(fixed_number(1, 2), "1.00");
}

TEST(CommandLines, Options)
{
    const Arguments good({"--player", "a", "word", "--player=b", "--force", "--seed", "18446744073709551615", "--rate=0.5"},
                         {"--player", "--seed", "--rate"}, {"--force"});
    EXPECT_EQ(good.all("--player"), (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(good.words(), (std::vector<std::string>{"word"}));
    EXPECT_TRUE(good.has("--force"));
    EXPECT_EQ(good.seed(1), UINT64_MAX);
    EXPECT_EQ(good.real("--rate", 1, 0, 1), 0.5);
    EXPECT_EQ(good.whole("--games", 7, 1, 10), 7);
    EXPECT_THROW(good.text("--player"), WrongUse) << "twice";
    EXPECT_THROW(good.expect_words(0, 0, "x"), WrongUse);
    EXPECT_THROW(good.expect_words(2, 2, "x"), WrongUse);
    EXPECT_THROW(Arguments({"--games"}, {"--games"}, {}), WrongUse);
    EXPECT_THROW(Arguments({"--game", "3"}, {"--games"}, {}), WrongUse);
    EXPECT_THROW(Arguments({"--force=1"}, {}, {"--force"}), WrongUse);
    for (const char* wrong : {"0", "11", "x", "", "1.5", "-3"})
        EXPECT_THROW(Arguments({"--games", wrong}, {"--games"}, {}).whole("--games", 7, 1, 10), WrongUse) << wrong;
    for (const char* wrong : {"-1", "18446744073709551616", "1 ", ""})
        EXPECT_THROW(Arguments({"--seed", wrong}, {"--seed"}, {}).seed(1), WrongUse) << wrong;
}

TEST(RandomBytes, NeverMoreThanAMessage)
{
    // One second of records, tables, boards and players that are damaged or nonsense.
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    Random random(77);
    const std::vector<std::string> samples = {"polAdBrClPuD", heading + to_csv(sample_line("a")), "0x1200000000000030",
                                              "2,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0", "corner-expmx(d=2)",
                                              "randomtrials:depth=2,trials=2,rating=merge"};
    std::uint64_t rounds = 0;
    while (std::chrono::steady_clock::now() < end) {
        std::string text = samples[random.below(static_cast<std::uint32_t>(samples.size()))];
        const std::uint32_t changes = random.below(6);
        for (std::uint32_t i = 0; i < changes; ++i) {
            const auto byte = static_cast<char>(random.below(3) == 0 ? random.below(256) : 32 + random.below(95));
            const auto place = random.below(static_cast<std::uint32_t>(text.size() + 1));
            if (random.below(2) == 0)
                text.insert(place, 1, byte);
            else if (place < text.size())
                text[place] = byte;
        }
        if (random.below(4) == 0)
            text.resize(random.below(static_cast<std::uint32_t>(text.size() + 1)));
        std::string problem;
        board_from_text(text, problem);
        try {
            replay(text);
        } catch (const InvalidData&) {
        }
        try {
            read_results(text, "t");
        } catch (const InvalidData&) {
        }
        if (text.find("model") == std::string::npos) {
            try {
                choose_player(text);
            } catch (const WrongUse&) {
            }
        }
        ++rounds;
    }
    EXPECT_GT(rounds, 100u);
}
