#pragma once

#include "common/lesson.hpp"
#include "common/trace.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

/// Memento: the state of a player in a game is saved and comes back, and nobody else learns what it consists of.
namespace patterns::memento {

/// Role: originator. The only class that can look into a saved state.
class Player {
public:
    /// Role: memento. Opaque: it can be copied and kept, but neither read, changed nor made by others.
    class Saved {
    private:
        friend class Player;
        Saved(int x, int y, int points, std::vector<std::string> bag)
            : x_(x), y_(y), points_(points), bag_(std::move(bag)) {}

        int x_;
        int y_;
        int points_;
        std::vector<std::string> bag_;  // a copy, so that the player can go on without changing it
        trace::Life life_{"a saved state"};
    };

    void walk(int right, int up);
    void take(const std::string& thing, int points);
    void lose_everything();
    std::string describe() const;

    Saved save() const { return {x_, y_, points_, bag_}; }
    void restore(const Saved& saved);

private:
    int x_ = 0;
    int y_ = 0;
    int points_ = 0;
    std::vector<std::string> bag_;
};

/// Role: caretaker. Keeps states under names without knowing what is in them.
class SaveList {
public:
    /// Throws std::invalid_argument for a limit of 0.
    explicit SaveList(std::size_t limit);

    /// A name that exists already gets the new state and becomes the newest. If the limit is
    /// exceeded, the oldest state goes.
    void store(const std::string& name, Player::Saved state);
    /// The state stays in the list. Throws std::out_of_range with the known names for an unknown one.
    const Player::Saved& find(const std::string& name) const;

    std::vector<std::string> names() const;  ///< oldest first

private:
    std::size_t limit_;
    std::vector<std::pair<std::string, Player::Saved>> states_;
};

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::memento
