#include "commands.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>

#include "chess3d/base/files.hpp"
#include "chess3d/base/numbers.hpp"
#include "chess3d/rules/pgn.hpp"
#include "chess3d/scene/shapes.hpp"

namespace app {

using chess::Color;
using chess::Game;
using chess::Move;
using chess::Position;

bool Output::print(const std::string& text) {
    if (good_ && (std::fwrite(text.data(), 1, text.size(), stdout) != text.size() || std::fflush(stdout) != 0)) good_ = false;
    return good_;
}

void complain(const std::string& text) { std::fprintf(stderr, "chess-3d: %s\n", text.c_str()); }

namespace {

int finish(const Output& output, int status = 0) {
    if (output.good()) return status;
    complain("standard output cannot be written");
    return 1;
}

int perftCommand(const Options& options, Output& output) {
    const Position position = options.position.value_or(Position{});
    const int depth = *options.depth;
    if (!options.divide || depth == 0) {
        output.print(std::to_string(chess::perft(position, depth)) + "\n");
        return finish(output);
    }
    chess::MoveList moves;
    position.legalMoves(moves);
    std::vector<std::string> names;
    for (Move m : moves) names.push_back(chess::toCoordinates(m));
    std::sort(names.begin(), names.end());
    std::uint64_t total = 0;
    for (const std::string& name : names) {
        std::string error;
        Position next = position;
        next.play(chess::parseMove(position, name, error));
        const std::uint64_t count = chess::perft(next, depth - 1);
        total += count;
        if (!output.print(name + " " + std::to_string(count) + "\n")) return finish(output);
    }
    output.print(std::to_string(total) + "\n");
    return finish(output);
}

int movesCommand(const Options& options, Output& output) {
    const Position position = options.position.value_or(Position{});
    chess::MoveList moves;
    position.legalMoves(moves);
    std::vector<std::string> names;
    for (Move m : moves) names.push_back(chess::toSan(position, m));
    std::sort(names.begin(), names.end());
    std::string text;
    for (const std::string& name : names) text += name + "\n";
    output.print(text);
    return finish(output);
}

chess::Limits limitsFor(const Options& options) {
    chess::Limits limits = chess::levelLimits(options.level.value_or(chess::usualLevel));
    if (options.depth) {
        // A fixed depth means a fixed answer: everything is looked at, and no clock interferes.
        limits.depth = *options.depth;
        limits.complete = true;
        limits.seconds = 0;
    }
    if (options.seconds) limits.seconds = *options.seconds;
    limits.seed = options.seed.value_or(1);
    return limits;
}

int bestMoveCommand(const Options& options, Output& output) {
    const Position position = options.position.value_or(Position{});
    chess::Search search;
    const chess::Report report = search.run({position}, limitsFor(options));
    if (!report.move) {
        output.print(std::string("move none\nreason ") + (position.inCheck() ? "checkmate" : "draw by stalemate") + "\n");
        return finish(output);
    }
    output.print("move " + chess::toSan(position, report.move) + "\ncoordinates " + chess::toCoordinates(report.move) + "\nscore " +
                 chess::scoreText(report.score) + "\ndepth " + std::to_string(report.depth) + "\nnodes " + std::to_string(report.nodes) +
                 "\ntime " + base::formatDecimal(report.seconds, 3) + "\n");
    return finish(output);
}

std::string boardText(const Position& position, bool fromBlack) {
    std::string text;
    for (int row = 0; row < 8; ++row) {
        const int rank = fromBlack ? row : 7 - row;
        text += static_cast<char>('1' + rank);
        for (int column = 0; column < 8; ++column) {
            const chess::Piece piece = position.at(chess::makeSquare(fromBlack ? 7 - column : column, rank));
            const char letter = piece ? letterOf(piece.kind) : '.';
            text += ' ';
            text += piece && piece.color == Color::Black ? static_cast<char>(letter - 'A' + 'a') : letter;
        }
        text += '\n';
    }
    return text + (fromBlack ? "  h g f e d c b a\n" : "  a b c d e f g h\n");
}

/// A line without line end and surrounding spaces. Very long lines are cut: nothing that long is a move.
bool readLine(std::istream& input, std::string& line) {
    line.clear();
    char c = 0;
    bool any = false;
    while (input.get(c)) {
        any = true;
        if (c == '\n') break;
        if (line.size() < 4096) line += c;
    }
    const std::size_t start = line.find_first_not_of(" \t\r");
    line = start == std::string::npos ? "" : line.substr(start, line.find_last_not_of(" \t\r") - start + 1);
    return any;
}

std::string shortened(std::string line) {
    for (char& c : line)
        if (static_cast<unsigned char>(c) < 32) c = '?';
    return line.size() > 40 ? line.substr(0, 40) + "..." : line;
}

constexpr const char* playHelp =
    "Write a move as Nf3 or g1f3, or one of: board, moves, undo, draw, resign, save FILE, help, quit\n";

int playCommand(const Options& options, std::istream& input, Output& output) {
    Game game(options.position.value_or(Position{}));
    chess::Search search;
    chess::Limits limits = limitsFor(options);
    Color person = game.position().turn();
    if (options.side == play::Side::White) person = Color::White;
    if (options.side == play::Side::Black) person = Color::Black;
    if (options.side == play::Side::Random) person = ((options.seed.value_or(1) * 0x9e3779b97f4a7c15ULL) >> 40) & 1 ? Color::White : Color::Black;
    game.setTag("White", person == Color::White ? "Player" : "Computer");
    game.setTag("Black", person == Color::White ? "Computer" : "Player");
    const auto show = [&] { return output.print(boardText(game.position(), person == Color::Black)); };
    output.print(playHelp);
    show();

    std::string line;
    while (output.good()) {
        if (game.over()) {
            output.print("result " + std::string(chess::resultText(game.result())) + " " + game.verdict() + "\n");
            return finish(output);
        }
        if (game.position().turn() != person) {
            const chess::Report report = search.run(game.positions(), limits);
            if (game.claimable() != chess::Ending::None && report.score <= 0) {
                game.claimDraw();
                continue;
            }
            const std::string san = chess::toSan(game.position(), report.move);
            if (!game.play(report.move)) {
                output.print("The game is too long to go on.\n");
                return finish(output);
            }
            output.print("computer " + san + "\n");
            show();
            if (game.claimable() != chess::Ending::None && report.score <= 0) game.claimDraw();
            continue;
        }
        output.print(person == Color::White ? "your move, White\n" : "your move, Black\n");
        if (!readLine(input, line)) return finish(output);
        if (line.empty()) continue;
        if (line == "quit") return finish(output);
        if (line == "help") {
            output.print(playHelp);
        } else if (line == "board") {
            show();
        } else if (line == "moves") {
            chess::MoveList moves;
            game.position().legalMoves(moves);
            std::string text;
            for (Move m : moves) text += (text.empty() ? "" : " ") + chess::toSan(game.position(), m);
            output.print(text + "\n");
        } else if (line == "undo") {
            if (game.plyCount() < 2) {
                output.print("error there is no move of yours to take back\n");
            } else {
                game.undo();
                game.undo();
                show();
            }
        } else if (line == "draw") {
            if (game.claimDraw()) continue;
            chess::Limits quick;
            quick.depth = 6;
            quick.nodes = 30000;
            if (search.run(game.positions(), quick).score >= 0)
                game.agreeDraw();
            else
                output.print("The computer declines the draw.\n");
        } else if (line == "resign") {
            game.resign(person);
        } else if (line.rfind("save ", 0) == 0) {
            const std::string name = line.substr(line.find_first_not_of(' ', 5));
            std::string error;
            std::error_code ignored;
            if (base::fs::exists(base::fs::u8path(name), ignored))
                output.print("error " + name + " exists already\n");
            else if (base::writeFile(base::fs::u8path(name), chess::writePgn(game), error))
                output.print("saved " + name + "\n");
            else
                output.print("error " + name + " cannot be written: " + error + "\n");
        } else {
            std::string error;
            const Move move = chess::parseMove(game.position(), line, error);
            if (!move)
                output.print("error " + shortened(line) + ": " + error + "\n");
            else if (!game.play(move))
                output.print("error the game is too long to go on\n");
        }
    }
    return finish(output);
}

int checkCommand(const Options& options, Output& output) {
    const base::fs::path path = base::fs::u8path(options.argument);
    std::error_code ignored;
    std::ifstream file(path, std::ios::binary);
    if (base::fs::is_directory(path, ignored) || !file) {
        complain(options.argument + " cannot be read");
        return 1;
    }
    chess::PgnReader reader(file, false);
    for (;;) {
        Game game;
        const auto status = reader.next(game);
        if (status == chess::PgnReader::Status::Error) {
            complain(options.argument + ": " + reader.error().text());
            return 1;
        }
        if (status == chess::PgnReader::Status::End) break;
    }
    output.print("ok " + std::to_string(reader.games()) + (reader.games() == 1 ? " game\n" : " games\n"));
    return finish(output);
}

/// The outline of a pawn on two squares of a board.
int iconCommand(const Options& options) {
    const auto number = [](double value) { return base::formatDecimal(value, 2); };
    std::string text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 128 128\">\n";
    text += "<rect width=\"128\" height=\"128\" rx=\"20\" fill=\"#46614f\"/>\n<path d=\"M64 0H108A20 20 0 0 1 128 20V64H64Z\" fill=\"#a98560\"/>\n";
    text += "<path d=\"M64 64H0V108A20 20 0 0 0 20 128H64Z\" fill=\"#a98560\"/>\n<path d=\"";
    const auto profile = scene::pawnProfile();
    const auto point = [&](double side, const scene::ProfilePoint& p) { return number(64 + side * p.radius * 118) + " " + number(116 - p.height * 112); };
    for (std::size_t i = 0; i < profile.size(); ++i) text += (i ? "L" : "M") + point(1, profile[i]);
    for (std::size_t i = profile.size(); i-- > 0;) text += "L" + point(-1, profile[i]);
    text += "Z\" fill=\"#f3e4c3\" stroke=\"#20242a\" stroke-width=\"4\" stroke-linejoin=\"round\"/>\n</svg>\n";
    std::string error;
    if (base::writeFile(base::fs::u8path(options.argument), text, error)) return 0;
    complain(options.argument + " cannot be written: " + error);
    return 1;
}

}  // namespace

int runCommand(const Options& options, std::istream& input) {
    Output output;
    if (options.command == "perft") return perftCommand(options, output);
    if (options.command == "moves") return movesCommand(options, output);
    if (options.command == "bestmove") return bestMoveCommand(options, output);
    if (options.command == "play") return playCommand(options, input, output);
    if (options.command == "check") return checkCommand(options, output);
    if (options.command == "icon") return iconCommand(options);
    const int status = selfTest(output);
    return finish(output, status);
}

}  // namespace app
