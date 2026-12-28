#include "memento.hpp"

#include "common/text.hpp"

#include <algorithm>
#include <ostream>
#include <stdexcept>

namespace patterns::memento {

void Player::walk(int right, int up) {
    x_ += right;
    y_ += up;
}

void Player::take(const std::string& thing, int points) {
    bag_.push_back(thing);
    points_ += points;
}

void Player::lose_everything() {
    bag_.clear();
    points_ = 0;
}

std::string Player::describe() const {
    return "at (" + std::to_string(x_) + ", " + std::to_string(y_) + "), " + std::to_string(points_) + " points, bag: " +
           (bag_.empty() ? "empty" : text::joined(bag_));
}

void Player::restore(const Saved& saved) {
    trace::say("the player takes back a saved state");
    std::vector<std::string> bag = saved.bag_;  // the only step that can fail comes first
    x_ = saved.x_;
    y_ = saved.y_;
    points_ = saved.points_;
    bag_ = std::move(bag);
}

SaveList::SaveList(std::size_t limit) : limit_(limit) {
    if (limit == 0) throw std::invalid_argument("a list of saved states needs room for at least one");
}

void SaveList::store(const std::string& name, Player::Saved state) {
    states_.emplace_back(name, std::move(state));
    const auto has_name = [&name](const auto& entry) { return entry.first == name; };
    const auto older = std::find_if(states_.begin(), states_.end() - 1, has_name);
    if (older != states_.end() - 1) {
        states_.erase(older);
    } else if (states_.size() > limit_) {
        states_.erase(states_.begin());
    }
}

const Player::Saved& SaveList::find(const std::string& name) const {
    for (const auto& [known, state] : states_) {
        if (known == name) return state;
    }
    throw std::out_of_range("no saved state is called " + text::quoted(name) + "; known are " +
                            (states_.empty() ? "none" : text::joined(names())));
}

std::vector<std::string> SaveList::names() const {
    std::vector<std::string> result;
    for (const auto& entry : states_) result.push_back(entry.first);
    return result;
}

std::vector<Option> options() {
    return {Option::number("limit", "how many states are kept; the oldest one goes first", {1, 100}).with_default("2"),
            Option::text("restore", "NAME", "the saved state to go back to: start, bridge or cave")
                .with_default("bridge")};
}

void run(const Options& options, Console& console) {
    Player player;
    SaveList saves(static_cast<std::size_t>(options.number("limit")));
    const auto print = [&](const char* step) { console.out << step << ": " << player.describe() << '\n'; };
    const auto save = [&](const char* name) {
        saves.store(name, player.save());
        console.out << "saved as " << name << "; kept: " << text::joined(saves.names()) << '\n';
    };

    save("start");
    player.walk(3, 1);
    player.take("rope", 10);
    print("at the bridge");
    save("bridge");
    player.walk(2, -4);
    player.take("lamp", 25);
    print("in the cave");
    save("cave");
    player.lose_everything();
    print("a bat steals the bag");

    const std::string& name = options.text("restore");
    player.restore(saves.find(name));
    print("restored");
    player.take("coin", 5);
    print("goes on");
    player.restore(saves.find(name));
    print("restored again");
}

}  // namespace patterns::memento
