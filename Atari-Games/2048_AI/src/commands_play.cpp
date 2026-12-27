#include "arguments.h"
#include "command_list.h"
#include "console.h"
#include "failure.h"
#include "files.h"
#include "human_game.h"
#include "interrupt.h"
#include "numbers.h"
#include "player_text.h"
#include "record.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>

namespace ai2048 {

namespace {

/// Two lines of text for each row of the board; with colours each tile has its own.
std::string picture(Board board, bool colours)
{
    // The usual colour of the text for 2 and 4: white signs would be invisible in a white window.
    static constexpr const char* styles[] = {"90", "39", "1", "33", "93", "31", "91", "35",
                                             "95", "34", "94", "36", "96", "32", "92", "1;7"};
    const std::string line = "+------+------+------+------+\n";
    std::string text = line;
    for (int cell = cell_count - 1; cell >= 0; --cell) {
        const int power = power_at(board, cell);
        const std::string value = power == 0 ? "" : std::to_string(tile_value(power));
        const std::string padded = std::string(5 - value.size(), ' ') + value + " ";
        text += "|" + (colours ? "\033[" + std::string(styles[power]) + "m" + padded + "\033[0m" : padded);
        if (cell % 4 == 0)
            text += "|\n" + line;
    }
    return text;
}

bool wants_colours(const Console& console)
{
    const char* const no = std::getenv("NO_COLOR");
    return console.draws() && (no == nullptr || *no == '\0');
}

std::string counted(std::uint64_t count, const std::string& what)
{
    return std::to_string(count) + " " + what + (count == 1 ? "" : "s");
}

PlayerChoice chosen_player(const Arguments& arguments)
{
    return choose_player(arguments.text("--player").value_or(default_player));
}

} // namespace

int play_command(const Words& words)
{
    const Arguments arguments(words, {"--player", "--seed"}, {});
    arguments.expect_words(0, 0, "");
    const PlayerChoice choice = chosen_player(arguments);
    const std::unique_ptr<Player> adviser = choice.make();
    std::uint64_t seed = arguments.seed(accidental_seed());
    adviser->begin_game(seed);
    adviser->set_stop(&interrupted);
    watch_interrupts();

    HumanGame game(seed);
    KeyReader keys;
    std::string message;
    {
        Console console(true);
        const bool colours = wants_colours(console);
        bool fresh = true;
        while (!interrupted) {
            if (fresh) {
                std::string text = counted(game.points(), "point") + ", " + counted(game.moves(), "move") + "\n"
                                   + picture(game.board(), colours);
                text += game.over() ? "The game is over: no move is possible. u takes a move back, n begins a new game.\n"
                                    : "arrows or w a s d move  h advice  u back  n new game  q end\n";
                console.show(console.draws() || !message.empty() ? text + message + "\n" : text);
                message.clear();
            }
            const std::optional<unsigned char> byte = console.read(-1);
            if (console.at_end())
                break;
            fresh = !byte.has_value();
            const std::optional<Key> key = byte ? keys.feed(*byte) : std::nullopt;
            if (!key || *key == Key::other)
                continue;
            fresh = true;
            if (*key == Key::quit)
                break;
            switch (*key) {
            case Key::left:
            case Key::up:
            case Key::right:
            case Key::down: {
                const Move move = *key == Key::left ? Move::left
                                  : *key == Key::up ? Move::up
                                  : *key == Key::right ? Move::right
                                                       : Move::down;
                if (!game.move(move) && !game.over())
                    message = std::string(name_of(move)) + " changes nothing, so it is not possible";
                break;
            }
            case Key::advice:
                try {
                    if (const std::optional<Move> move = adviser->choose(game.board()))
                        message = choice.name + " would move " + name_of(*move);
                } catch (const Cancelled&) {
                    // The loop ends because of the same signal.
                }
                break;
            case Key::back:
                if (!game.take_back())
                    message = "this is the beginning of the game";
                break;
            case Key::again:
                seed = Random::mix(seed + 1);
                game = HumanGame(seed);
                break;
            default:
                break;
            }
        }
        if (!console.draws())
            return interrupted ? interrupted_status() : 0;
    }
    std::cout << drawn(game.board()) << counted(game.points(), "point") << ", " << counted(game.moves(), "move")
              << "\n";
    return interrupted ? interrupted_status() : 0;
}

int watch_command(const Words& words)
{
    const Arguments arguments(words, {"--player", "--delay", "--seed"}, {});
    arguments.expect_words(0, 0, "");
    const PlayerChoice choice = chosen_player(arguments);
    const auto delay = static_cast<int>(arguments.whole("--delay", 100, 0, 60000));
    const std::uint64_t seed = arguments.seed(accidental_seed());
    const std::unique_ptr<Player> player = choice.make();
    player->set_stop(&interrupted);
    player->begin_game(Random::combine(seed, 1));
    watch_interrupts();

    Random random(Random::combine(seed, 0));
    Board board = new_game(random);
    std::uint64_t points = 0, moves = 0;
    bool ended = false;
    {
        Console console(false);
        const bool colours = wants_colours(console);
        const auto show = [&] {
            if (console.draws())
                console.show(choice.name + ", " + counted(points, "point") + ", " + counted(moves, "move") + "\n"
                             + picture(board, colours) + "q end\n");
        };
        KeyReader keys;
        // Returns false if the user does not want to see more.
        const auto pause = [&](int milliseconds) {
            using Clock = std::chrono::steady_clock;
            const Clock::time_point end = Clock::now() + std::chrono::milliseconds(milliseconds);
            show();
            for (;;) {
                const auto rest = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
                const std::optional<unsigned char> byte = console.read(static_cast<int>(std::max<long long>(0, rest)));
                if (interrupted || (byte && keys.feed(*byte) == Key::quit))
                    return false;
                if (byte)
                    continue; // other keys do not make the pause longer
                if (Clock::now() >= end)
                    return true;
                show(); // the window has changed
            }
        };
        try {
            while (!ended && pause(console.draws() ? delay : 0)) {
                const std::optional<Move> move = player->choose(board);
                if (move) {
                    const Moved next = moved(board, *move);
                    points += next.points;
                    ++moves;
                    board = with_random_tile(next.board, random);
                } else {
                    ended = true;
                }
            }
        } catch (const Cancelled&) {
            // interrupted is set
        }
    }
    std::cout << choice.name << "\n"
              << drawn(board) << counted(points, "point") << ", " << counted(moves, "move")
              << (ended ? "" : ", not finished") << "\n";
    return interrupted ? interrupted_status() : 0;
}

int move_command(const Words& words)
{
    const Arguments arguments(words, {"--player", "--seed"}, {"--explain"});
    arguments.expect_words(1, 1, "the board");
    std::string problem;
    const std::optional<Board> board = board_from_text(arguments.words()[0], problem);
    if (!board)
        throw WrongUse(problem);
    const std::uint64_t seed = arguments.seed(1);
    const PlayerChoice choice = chosen_player(arguments);
    if (finished(*board))
        throw InvalidData("no move is possible on the board " + to_hex(*board));
    const std::unique_ptr<Player> player = choice.make();
    player->begin_game(seed);
    const std::optional<Move> move = player->choose(*board);
    std::cout << name_of(*move) << "\n";
    if (!arguments.has("--explain"))
        return 0;
    std::cout << "\n" << drawn(*board) << "\n" << choice.name << "\n";
    player->begin_game(seed); // the same random numbers again, so the same values
    const std::optional<MoveValues> values = player->values(*board);
    if (!values) {
        std::cout << "This player does not calculate values.\n";
        return 0;
    }
    for (const Move each : all_moves) {
        const std::string name = name_of(each);
        const std::optional<double>& value = (*values)[static_cast<std::size_t>(each)];
        const std::string number = value ? fixed_number(*value, 2) : "not possible";
        std::cout << "  " << name << std::string(7 - name.size(), ' ')
                  << std::string(number.size() < 16 ? 16 - number.size() : 0, ' ') << number
                  << (each == *move ? "  best" : "") << "\n";
    }
    return 0;
}

int replay_command(const Words& words)
{
    const Arguments arguments(words, {"--file"}, {});
    const std::optional<std::string> file = arguments.text("--file");
    if (!file) {
        arguments.expect_words(1, 1, "the record, or --file FILE,");
        const Replayed game = replay(arguments.words()[0]);
        std::cout << drawn(game.board) << to_hex(game.board) << "\n"
                  << counted(game.points, "point") << ", " << counted(game.moves, "move") << "\n";
        return 0;
    }
    arguments.expect_words(0, 0, "");
    const std::vector<RecordLine> lines = record_lines(read_text(*file));
    std::string problems;
    std::uint64_t good = 0, points = 0, moves = 0;
    std::cout << "  line     points   moves  largest  final board\n";
    const auto column = [](const std::string& text, std::size_t width) {
        return std::string(text.size() < width ? width - text.size() : 0, ' ') + text;
    };
    for (const RecordLine& line : lines) {
        try {
            const Replayed game = replay(line.record);
            std::cout << column(std::to_string(line.number), 6) << column(std::to_string(game.points), 11)
                      << column(std::to_string(game.moves), 8)
                      << column(std::to_string(tile_value(largest_tile(game.board))), 9) << "  " << to_hex(game.board)
                      << "\n";
            ++good;
            points += game.points;
            moves += game.moves;
        } catch (const InvalidData& error) {
            problems += (problems.empty() ? "" : "\n") + *file + ", line " + std::to_string(line.number) + ": " + error.what();
        }
    }
    std::cout << counted(good, "valid record") << ", " << counted(points, "point") << ", " << counted(moves, "move")
              << "\n";
    if (lines.empty())
        problems = *file + ": there is no record";
    if (!problems.empty())
        throw InvalidData(problems);
    return 0;
}

int list_command(const Words& words)
{
    Arguments(words, {}, {}).expect_words(0, 0, "");
    std::cout << player_list();
    return 0;
}

} // namespace ai2048
