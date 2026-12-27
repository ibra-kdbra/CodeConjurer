#pragma once

#include "board.h"

#include <optional>
#include <vector>

namespace ai2048 {

/// A game with moves that can be taken back. After that everything is as before, also the random numbers: the same move
/// brings the same new tile again.
class HumanGame {
public:
    explicit HumanGame(std::uint64_t seed) : now_{0, 0, Random(seed)} { now_.board = new_game(now_.random); }

    Board board() const { return now_.board; }
    std::uint64_t points() const { return now_.points; }
    std::size_t moves() const { return before_.size(); }
    bool over() const { return finished(now_.board); }

    /// False if the move is not possible.
    bool move(Move move);
    /// False at the beginning of the game.
    bool take_back();

private:
    struct State {
        Board board;
        std::uint64_t points;
        Random random;
    };
    State now_;
    std::vector<State> before_;
};

enum class Key { left, up, right, down, advice, back, again, quit, other };

/// Puts keys together from single bytes; an arrow key is a row of three.
class KeyReader {
public:
    std::optional<Key> feed(unsigned char byte);

private:
    enum class State { plain, escape, sequence, one_byte_more };
    State state_ = State::plain;
};

} // namespace ai2048
