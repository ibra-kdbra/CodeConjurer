#include "human_game.h"

namespace ai2048 {

bool HumanGame::move(Move move)
{
    const Moved next = moved(now_.board, move);
    if (next.board == now_.board)
        return false;
    before_.push_back(now_);
    now_.board = with_random_tile(next.board, now_.random);
    now_.points += next.points;
    return true;
}

bool HumanGame::take_back()
{
    if (before_.empty())
        return false;
    now_ = before_.back();
    before_.pop_back();
    return true;
}

std::optional<Key> KeyReader::feed(unsigned char byte)
{
    const State before = state_;
    state_ = State::plain;
    if (before == State::escape && (byte == '[' || byte == 'O')) {
        state_ = State::sequence;
        return std::nullopt;
    }
    // After anything else a single Escape does not swallow the key after it.
    if (before == State::one_byte_more && byte >= 0x20 && byte < 0x7F)
        return Key::other;
    if (before == State::sequence && byte >= 0x20 && byte < 0x7F) {
        if (byte < 0x40) {
            state_ = State::sequence; // numbers in longer sequences
            return std::nullopt;
        }
        switch (byte) {
        case '[':
            state_ = State::one_byte_more; // F1 to F5 of the Linux console: Escape [ [ and a letter
            return std::nullopt;
        case 'A':
            return Key::up;
        case 'B':
            return Key::down;
        case 'C':
            return Key::right;
        case 'D':
            return Key::left;
        default:
            return Key::other;
        }
    }
    switch (byte) {
    case 0x1B:
        state_ = State::escape;
        return std::nullopt;
    case 'w':
    case 'W':
        return Key::up;
    case 'a':
    case 'A':
        return Key::left;
    case 's':
    case 'S':
        return Key::down;
    case 'd':
    case 'D':
        return Key::right;
    case 'h':
    case 'H':
        return Key::advice;
    case 'u':
    case 'U':
        return Key::back;
    case 'n':
    case 'N':
        return Key::again;
    case 'q':
    case 'Q':
    case 0x03: // Ctrl-C and Ctrl-D, if they arrive as bytes
    case 0x04:
        return Key::quit;
    default:
        return Key::other;
    }
}

} // namespace ai2048
