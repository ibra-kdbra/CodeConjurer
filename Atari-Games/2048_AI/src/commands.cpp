#include "commands.h"

#include "command_list.h"
#include "failure.h"

#include <csignal>
#include <iostream>
#include <new>

namespace ai2048 {

const char* const version = "2.0.0";

namespace {

struct Command {
    const char* name;
    int (*run)(const Words&);
    const char* line;
    const char* help;
};

const Command commands[] = {
    {"play", play_command, "play in the terminal",
     "Usage: ai2048 play [--player P] [--seed N]\n"
     "\n"
     "Arrow keys or w a s d move, h asks the player P for advice, u takes a move back,\n"
     "n begins a new game, q ends.\n"
     "\n"
     "  --player P        who gives advice\n"
     "  --seed N          the same new tiles for the same moves\n"},
    {"watch", watch_command, "show a game of a computer player",
     "Usage: ai2048 watch [--player P] [--delay MS] [--seed N]\n"
     "\n"
     "  --player P        who plays\n"
     "  --delay MS        pause after each move, 0 to 60000 milliseconds, usually 100\n"
     "  --seed N          the same game again\n"
     "\n"
     "q ends. If the output is not a terminal, only the end of the game is printed.\n"},
    {"move", move_command, "print the best move for a board",
     "Usage: ai2048 move BOARD [--player P] [--explain] [--seed N]\n"
     "\n"
     "BOARD is a number with up to 16 hexadecimal digits, one for each cell from the upper\n"
     "left one, row by row: 0 free, 1 for 2, 2 for 4, up to f for 32768. Or 16 tile values\n"
     "with commas: 2,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0\n"
     "\n"
     "  --player P        who decides\n"
     "  --explain         also the value of every move\n"
     "  --seed N          random numbers of the player, usually 1\n"},
    {"evaluate", evaluate_command, "play many games and print the results",
     "Usage: ai2048 evaluate --player P [--player Q ...] [options]\n"
     "\n"
     "  --player P        may be repeated; \"ai2048 list\" shows the players\n"
     "  --games N         games for each player, usually 100\n"
     "  --threads N       usually one for each core\n"
     "  --seed N          usually 1; the same seed gives the same games\n"
     "  --csv FILE        results as a table, one line for each player\n"
     "  --records FILE    all moves of all games, for \"ai2048 replay --file FILE\"\n"
     "  --force           replace files that are already there\n"
     "  --append          add to files that are already there\n"
     "\n"
     "Ctrl-C ends early: finished games are counted, and the name in the table gets the\n"
     "addition \"(incomplete: 37 of 100)\".\n"},
    {"collate", collate_command, "join files of results into a table with percentages",
     "Usage: ai2048 collate FILE... [--out FILE [--force]]\n"
     "\n"
     "Counts become percentages, totals become averages.\n"},
    {"replay", replay_command, "check a record and show the final board",
     "Usage: ai2048 replay RECORD\n"
     "       ai2048 replay --file FILE\n"
     "\n"
     "A record has two new tiles, then a move (l u r d) and a new tile in turn, and the last\n"
     "move at the end. A new tile is the letter of its cell, a (lower right) to p (upper\n"
     "left), small for a 2 and capital for a 4. In a file every line is a record; lines\n"
     "with # are left out.\n"},
    {"bench", bench_command, "measure the speed of the rules and the players",
     "Usage: ai2048 bench [--player P ...] [--positions N]\n"
     "\n"
     "  --player P        may be repeated; usually a selection of players\n"
     "  --positions N     from games with a fixed seed, 1 to 100000, usually 300\n"},
    {"train", train_command, "train a network",
     "Usage: ai2048 train --out FILE [options]\n"
     "\n"
     "  --games N         games to learn from, usually 30000\n"
     "  --rate R          part of every error that is corrected at once, usually 0.25\n"
     "  --tuples LIST     groups of cells, letters as in records: ponlkg,pokjie\n"
     "  --values N        2 to 16; tiles from 2^(N-1) on count as the same, usually 12\n"
     "  --memory MB       limit for the weights, usually 64\n"
     "  --resume FILE     go on with this model\n"
     "  --save-every N    write the file after every N games as well\n"
     "  --seed N          usually 1; go on with another seed than before\n"
     "  --force           replace a file that is already there\n"
     "\n"
     "Ctrl-C ends early and writes the model.\n"},
    {"model", model_command, "show what is in a model file",
     "Usage: ai2048 model info FILE [--memory MB]\n"},
    {"list", list_command, "all players and ratings", "Usage: ai2048 list\n"},
};

void print_help(std::ostream& out)
{
    out << "ai2048 - the game 2048, computer players for it and their results\n\nUsage: ai2048 COMMAND ...\n\n";
    for (const Command& command : commands)
        out << "  " << command.name << std::string(10 - std::string(command.name).size(), ' ') << command.line << "\n";
    out << "\n\"ai2048 help COMMAND\" explains a command, \"ai2048 --version\" prints the version.\n"
           "\n"
           "Status: 0 success, 1 a file could not be read or written, 2 wrong use, 3 invalid data,\n"
           "130 after Ctrl-C.\n";
}

const Command& find(const std::string& name)
{
    for (const Command& command : commands)
        if (name == command.name)
            return command;
    throw WrongUse("there is no command \"" + name + "\"; \"ai2048 help\" shows all of them");
}

bool asks_for_help(const Words& words)
{
    for (const std::string& word : words)
        if (word == "--help" || word == "-h")
            return true;
    return false;
}

int dispatch(const Words& words)
{
    if (words.empty()) {
        print_help(std::cerr);
        return 2;
    }
    const std::string& name = words[0];
    const Words rest(words.begin() + 1, words.end());
    if (name == "--version") {
        std::cout << "ai2048 " << version << "\n";
        return 0;
    }
    if (name == "help" || name == "--help" || name == "-h") {
        if (rest.empty())
            print_help(std::cout);
        else
            std::cout << find(rest[0]).help;
        return 0;
    }
    const Command& command = find(name);
    if (asks_for_help(rest)) {
        std::cout << command.help;
        return 0;
    }
    return command.run(rest);
}

} // namespace

int run(const Words& words)
{
#ifdef SIGXFSZ
    std::signal(SIGXFSZ, SIG_IGN); // a limit for the size of files is an error of writing, not the end of the program
#endif
    int status;
    try {
        status = dispatch(words);
    } catch (const Failure& failure) {
        std::cout.flush();
        std::cerr << "ai2048: " << failure.what() << "\n";
        return failure.status();
    } catch (const std::bad_alloc&) {
        std::cerr << "ai2048: there is not enough memory\n";
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "ai2048: " << error.what() << "\n";
        return 1;
    }
    if (!std::cout.flush()) {
        std::cerr << "ai2048: cannot write to standard output\n";
        return 1;
    }
    return status;
}

} // namespace ai2048
