// Lets two levels of the computer play against each other. Started by hand:
//
//   level_match LEVEL_A LEVEL_B GAMES [FACTOR]
//
// Every opening of four random moves is played twice with exchanged colours. FACTOR shortens or stretches
// the time limits of both levels.
#include <cstdio>
#include <cstdlib>

#include "chess3d/base/numbers.hpp"
#include "chess3d/engine/search.hpp"
#include "helpers.hpp"

namespace {

chess::Result playGame(const chess::Position& opening, const chess::Limits (&limits)[2], chess::Search (&search)[2], std::uint64_t seed) {
    chess::Game game(opening);
    while (!game.over() && game.plyCount() < 300) {
        const int side = chess::index(game.position().turn());
        chess::Limits now = limits[side];
        now.seed = seed * 1000 + static_cast<std::uint64_t>(game.plyCount());
        const chess::Report report = search[side].run(game.positions(), now);
        game.play(report.move);
        if (game.claimable() != chess::Ending::None) game.claimDraw();
    }
    return game.over() ? game.result() : chess::Result::Draw;
}

}  // namespace

int main(int argc, char** argv) {
    const auto number = [&](int i) { return argc > i ? base::parseInteger(argv[i]) : std::nullopt; };
    const auto a = number(1), b = number(2), games = number(3);
    const auto factor = argc > 4 ? base::parseDecimal(argv[4]) : std::optional<double>(1);
    if (!a || !b || !games || !factor || *factor <= 0 || *a < 1 || *a > 10 || *b < 1 || *b > 10 || *games < 1 || argc > 5) {
        std::fprintf(stderr, "usage: level_match LEVEL_A LEVEL_B GAMES [FACTOR]\n");
        return 2;
    }
    Dice dice(2024);
    double points = 0;
    chess::Position opening;
    for (int i = 0; i < *games; ++i) {
        const bool exchanged = i % 2 == 1;
        if (!exchanged) opening = randomPosition(dice, 4);
        chess::Limits limits[2] = {chess::levelLimits(static_cast<int>(exchanged ? *b : *a)), chess::levelLimits(static_cast<int>(exchanged ? *a : *b))};
        for (chess::Limits& l : limits) l.seconds *= *factor;
        chess::Search search[2] = {chess::Search(16), chess::Search(16)};
        const chess::Result result = playGame(opening, limits, search, static_cast<std::uint64_t>(i) + 1);
        if (result == chess::Result::Draw) points += 0.5;
        if (result == (exchanged ? chess::Result::BlackWins : chess::Result::WhiteWins)) points += 1;
        std::printf("%s", result == chess::Result::Draw ? "=" : result == (exchanged ? chess::Result::BlackWins : chess::Result::WhiteWins) ? "+" : "-");
        std::fflush(stdout);
    }
    std::printf("\nlevel %d against level %d: %.1f of %d points\n", static_cast<int>(*a), static_cast<int>(*b), points, static_cast<int>(*games));
    return 0;
}
