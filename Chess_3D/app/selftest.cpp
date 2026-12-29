#include "chess3d/engine/search.hpp"
#include "chess3d/rules/pgn.hpp"
#include "chess3d/scene/picking.hpp"
#include "commands.hpp"

#include <sstream>

namespace app {

namespace {

chess::Position position(const char* fen) {
    std::string error;
    return chess::Position::fromFen(fen, error).value_or(chess::Position{});
}

bool rulesWork() {
    const auto count = [](const char* fen, int depth, std::uint64_t expected) { return chess::perft(position(fen), depth) == expected; };
    return chess::perft(chess::Position{}, 4) == 197281 &&
           count("r3k2r/1ppq1ppp/p1n1bn2/3pp3/1b1PP3/P1N1BN2/1PPQ1PPP/R3K2R w KQkq - 2 9", 3, 61247) &&
           count("8/P2k4/8/2pP4/8/1K6/5p2/8 w - c6 0 41", 4, 17546) && count("4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 1", 3, 640) &&
           count("n1b5/1P4k1/8/8/8/8/1K4p1/5B1N w - - 0 1", 3, 17309);
}

bool notationWorks() {
    std::istringstream file("1. f4 e5 2. fxe5 d6 3. exd6 Bxd6 4. Nc3 Qh4+ 5. g3 Bxg3+ 6. hxg3 Qxg3# 0-1");
    chess::PgnReader reader(file);
    chess::Game game;
    if (reader.next(game) != chess::PgnReader::Status::Game || game.ending() != chess::Ending::Checkmate) return false;
    if (game.position().fen() != "rnb1k1nr/ppp2ppp/8/8/8/2N3q1/PPPPP3/R1BQKBNR w KQkq - 0 7") return false;
    std::istringstream again(chess::writePgn(game));
    chess::PgnReader second(again);
    chess::Game copy;
    return second.next(copy) == chess::PgnReader::Status::Game && copy.position() == game.position();
}

bool geometryWorks() {
    for (double turn : {0.0, 1.0, scene::pi, -2.0}) {
        for (double zoom : {0.5, 1.0, scene::farthestZoom}) {
            const scene::View view({turn, scene::standardAngle, zoom}, {10, 20, 900, 700});
            for (chess::Square s = 0; s < 64; ++s) {
                const auto place = view.project(scene::centreOf(s));
                if (!place) return false;
                if (view.area().contains(place->first, place->second) && scene::Picker::surfaceAt(view, place->first, place->second) != s) return false;
            }
        }
    }
    return true;
}

bool searchWorks() {
    chess::Search search(4);
    const auto best = [&](const char* fen, int depth) {
        chess::Limits limits;
        limits.depth = depth;
        const chess::Position p = position(fen);
        const chess::Report report = search.run({p}, limits);
        return report.move ? chess::toSan(p, report.move) + " " + chess::scoreText(report.score) : std::string("none");
    };
    return best("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1", 1) == "Rd8# mate 1" && best("7k/8/5K2/8/8/8/8/6R1 w - - 0 1", 4) == "Kf7 mate 2" &&
           best("K7/2k5/8/8/8/8/6p1/8 b - - 0 1", 4) == "g1=R mate 2" && best("7k/5Q2/8/8/8/8/8/K7 b - - 0 1", 2) == "none";
}

}  // namespace

int selfTest(Output& output) {
    int status = 0;
    const auto part = [&](const char* name, bool good) {
        output.print(std::string(name) + (good ? " ok\n" : " FAILED\n"));
        if (!good) status = 1;
    };
    part("rules", rulesWork());
    part("notation", notationWorks());
    part("geometry", geometryWorks());
    part("search", searchWorks());
    return status;
}

}  // namespace app
