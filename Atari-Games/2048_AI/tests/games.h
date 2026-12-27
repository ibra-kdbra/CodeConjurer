#pragma once

#include "board.h"
#include "player.h"

#include <vector>

/// Positions for tests: from games in which most moves are good, so that all kinds of boards occur.
inline std::vector<ai2048::Board> played_positions(std::size_t count, std::uint64_t seed)
{
    ai2048::Random random(seed);
    ai2048::RandomTrialsPlayer good(2, 2, ai2048::RatingKind::corner);
    good.begin_game(seed);
    ai2048::RandomPlayer wild;
    wild.begin_game(seed);
    std::vector<ai2048::Board> positions;
    while (positions.size() < count) {
        ai2048::Board board = ai2048::new_game(random);
        const std::uint32_t wildness = random.below(100);
        for (;;) {
            ai2048::Player& player = random.below(400) < wildness ? static_cast<ai2048::Player&>(wild) : good;
            const auto move = player.choose(board);
            if (!move)
                break;
            board = ai2048::with_random_tile(ai2048::moved(board, *move).board, random);
            if (random.below(10) == 0)
                positions.push_back(board);
        }
    }
    positions.resize(count);
    return positions;
}

/// Any 64 bits, with some free cells: also boards that no game reaches.
inline ai2048::Board any_board(ai2048::Random& random)
{
    ai2048::Board board = random.next();
    const std::uint64_t free = random.next();
    for (int cell = 0; cell < 16; ++cell)
        if ((free >> 2 * cell & 3) == 0)
            board &= ~(std::uint64_t{15} << (4 * cell));
    return board;
}
