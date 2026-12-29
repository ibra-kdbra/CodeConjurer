#include <iostream>

#include "chess3d/engine/search.hpp"
#include "chess3d/rules/pgn.hpp"

int main() {
    chess::Game game;
    std::string error;
    game.play(chess::parseMove(game.position(), "e4", error));
    chess::Search search(1);
    chess::Limits limits;
    limits.depth = 2;
    const chess::Report report = search.run(game.positions(), limits);
    game.play(report.move);
    std::cout << chess::writePgn(game);
    return game.plyCount() == 2 ? 0 : 1;
}
