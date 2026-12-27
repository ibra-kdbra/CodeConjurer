#pragma once

#include "player_text.h"
#include "results.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace ai2048 {

struct FinishedGame {
    std::uint64_t score = 0;
    std::uint64_t moves = 0;
    int largest = 0; // power
    std::string record; // only if asked for
};

/// Plays one game to its end. `seed` decides about the new tiles and the random numbers of the player.
FinishedGame play_game(Player& player, std::uint64_t seed, bool with_record);

struct Tournament {
    std::uint64_t games = 100;
    int threads = 1;
    std::uint64_t seed = 1;
    bool records = false;
    const std::atomic<bool>* stop = nullptr;              // when it becomes true, games that are not finished are dropped
    std::function<void(std::uint64_t finished)> progress; // called about ten times a second from the calling thread
};

struct TournamentResult {
    std::string name;
    std::uint64_t games_asked = 0;
    std::vector<FinishedGame> games; // in the order of their numbers, whichever thread played them
    double seconds = 0;
    double thread_seconds = 0;

    bool complete() const { return games.size() == games_asked; }
    /// The name, and "(incomplete: 37 of 100)" if games are missing.
    std::string full_name() const;
    ResultLine line() const;
};

/// Every game has its own random numbers that depend on the seed and the number of the game, so the games are the same
/// for any number of threads.
TournamentResult run_tournament(const PlayerChoice& player, const Tournament& options);

struct Interval {
    double low, high; // 0 to 1
};
/// The 95 % interval of a share by Wilson's formula.
Interval share_interval(std::uint64_t count, std::uint64_t total);

/// For people: scores with the standard error of the mean, shares of the tiles with their intervals.
std::string summary(const TournamentResult& result);

} // namespace ai2048
