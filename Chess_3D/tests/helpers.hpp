// Small tools shared by the tests.
#pragma once

#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "check.hpp"
#include "chess3d/rules/game.hpp"

inline chess::Position fromFen(const std::string& text) {
    std::string error;
    const auto position = chess::Position::fromFen(text, error);
    if (!position) check::report(__FILE__, __LINE__, text + ": " + error);
    return position.value_or(chess::Position{});
}

/// Plays moves in SAN, separated by spaces. Stops with a failure at the first one that is not possible.
inline void playAll(chess::Game& game, const std::string& moves) {
    std::istringstream words(moves);
    std::string word;
    while (words >> word) {
        std::string error;
        const chess::Move move = chess::parseMove(game.position(), word, error);
        if (!move || !game.play(move)) {
            check::report(__FILE__, __LINE__, word + ": " + error);
            return;
        }
    }
}

inline chess::Move moveOf(const chess::Position& position, const std::string& text) {
    std::string error;
    return chess::parseMove(position, text, error);
}

/// The same numbers with every library: the standard distributions are not fixed by the standard.
class Dice {
public:
    explicit Dice(unsigned seed) : engine_(seed) {}
    int below(int n) { return static_cast<int>(engine_() % static_cast<unsigned>(n)); }
    double between(double low, double high) { return low + (high - low) * (static_cast<double>(engine_()) / 4294967296.0); }

private:
    std::mt19937 engine_;
};

/// A position after some random moves from the start; never the end of a game.
inline chess::Position randomPosition(Dice& dice, int plies) {
    for (;;) {
        chess::Position position;
        bool good = true;
        for (int i = 0; i < plies && good; ++i) {
            chess::MoveList moves;
            position.legalMoves(moves);
            good = !moves.empty();
            if (good) position.play(moves[dice.below(moves.size())]);
        }
        if (good && position.hasLegalMove()) return position;
    }
}

/// An empty directory that disappears again.
class TemporaryDirectory {
public:
    TemporaryDirectory() {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("chess3d-test-" + std::to_string(random()) + "-" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};
