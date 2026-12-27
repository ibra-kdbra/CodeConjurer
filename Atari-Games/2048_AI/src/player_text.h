#pragma once

#include "player.h"

#include <functional>
#include <memory>
#include <string>

namespace ai2048 {

/// The player of play, watch and move, if no other one is named.
extern const char* const default_player;

/// A player that was described by a text. Every thread makes its own object; a model is only read once.
struct PlayerChoice {
    std::string name;
    std::function<std::unique_ptr<Player>()> make;
};

/// Reads texts such as "random", "montecarlo:trials=500", "expectimax:depth=3,rating=corner",
/// "expectimax:p=0.005,rating=corner" and "model:FILE", and the names in tables, such as "corner-expmx(d=2)".
/// Throws WrongUse with the allowed values, and for models also FileFailure and InvalidData.
PlayerChoice choose_player(const std::string& text);

/// Players, their parameters and ratings, for the command "list".
std::string player_list();

} // namespace ai2048
