#include "mediator.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"

#include <algorithm>
#include <ostream>
#include <stdexcept>

namespace patterns::mediator {

Appliance::Appliance(std::string name, int watts, bool can_wait, PowerControl& control)
    : name_(std::move(name)), watts_(watts), can_wait_(can_wait), control_(control), life_("the " + name_) {}

void Appliance::turn(bool on) {
    if (on == on_) return;
    on_ = on;
    const trace::Step step("the ", name_, " reports that it was switched ", on ? "on" : "off");
    control_.switched(*this);
}

void Appliance::give_power(bool power) {
    if (power == running_) return;
    running_ = power;
    trace::say("the ", name_, power ? " runs" : " stops");
}

House::House(int limit) : limit_(limit) {}

Appliance& House::add(const std::string& name, int watts, bool can_wait) {
    if (watts < 1 || watts > limit_) {
        throw std::invalid_argument("the " + name + " needs " + std::to_string(watts) + " W, but the connection has " +
                                    std::to_string(limit_) + " W");
    }
    const auto same = [&name](const auto& appliance) { return appliance->name() == name; };
    if (std::any_of(appliances_.begin(), appliances_.end(), same)) {
        throw std::invalid_argument("there is another " + name + " in the house");
    }
    PowerControl& control = *this;  // the appliance does not learn that it belongs to a house
    appliances_.push_back(std::make_unique<Appliance>(name, watts, can_wait, control));
    return *appliances_.back();
}

Appliance& House::find(const std::string& name) const {
    for (const auto& appliance : appliances_) {
        if (appliance->name() == name) return *appliance;
    }
    throw std::out_of_range("there is no " + text::quoted(name) + " in the house");
}

void House::remove(const std::string& name) {
    const Appliance* const gone = &find(name);
    switched_on_.erase(std::remove(switched_on_.begin(), switched_on_.end(), gone), switched_on_.end());
    appliances_.erase(std::find_if(appliances_.begin(), appliances_.end(),
                                   [gone](const auto& appliance) { return appliance.get() == gone; }));
    share_out();
}

int House::used() const {
    int sum = 0;
    for (const auto& appliance : appliances_) sum += appliance->is_running() ? appliance->watts() : 0;
    return sum;
}

void House::switched(Appliance& appliance) {
    ++reports_;
    if (appliance.is_on()) {
        switched_on_.push_back(&appliance);
    } else {
        switched_on_.erase(std::remove(switched_on_.begin(), switched_on_.end(), &appliance), switched_on_.end());
        appliance.give_power(false);
    }
    share_out();
}

void House::share_out() {
    std::vector<Appliance*> order = switched_on_;
    const auto rank = [](const Appliance* appliance) {
        if (appliance->can_wait()) return 3;
        return appliance->is_running() ? 1 : 2;
    };
    std::stable_sort(order.begin(), order.end(),
                     [rank](const Appliance* one, const Appliance* other) { return rank(one) < rank(other); });

    int left = limit_;
    std::vector<Appliance*> winners;
    for (Appliance* appliance : order) {
        if (appliance->watts() <= left) {
            left -= appliance->watts();
            winners.push_back(appliance);
        } else {
            trace::say("the house lets the ", appliance->name(), " wait");
            appliance->give_power(false);
        }
    }
    // Only now, when all others have stopped; otherwise too many would run for a moment.
    for (Appliance* appliance : winners) appliance->give_power(true);
}

std::vector<Option> options() {
    return {
        Option::number("limit", "how many watts the connection of the house has", {3500, 20'000}).with_default("6000"),
        Option::text("switch", "LIST", "what is switched, one after another: oven, kettle, car or boiler, on or off")
            .with_default("car on, boiler on, oven on, kettle on, kettle off, car off, oven off")};
}

namespace {

struct Action {
    std::string text;
    Appliance* appliance;
    bool on;
};

/// Reads "oven on, car off".
std::vector<Action> read_actions(const std::string& list, const House& house) {
    std::vector<Action> actions;
    for (std::string part : text::split(list, ',')) {
        part.erase(0, part.find_first_not_of(' '));
        part.erase(part.find_last_not_of(' ') + 1);
        const std::size_t space = part.rfind(' ');
        const std::string position = space == std::string::npos ? "" : part.substr(space + 1);
        if (position != "on" && position != "off") {
            throw InputError("action " + std::to_string(actions.size() + 1) + ": " + text::quoted(part) +
                             " is not of the form \"oven on\" or \"oven off\"");
        }
        try {
            actions.push_back({part, &house.find(part.substr(0, space)), position == "on"});
        } catch (const std::out_of_range& error) {
            throw InputError("action " + std::to_string(actions.size() + 1) + ": " + error.what());
        }
    }
    return actions;
}

const char* state_of(const Appliance& appliance) {
    if (!appliance.is_on()) return "-";
    return appliance.is_running() ? "runs" : "waits";
}

}  // namespace

void run(const Options& options, Console& console) {
    House house(static_cast<int>(options.number("limit")));
    house.add("oven", 2500, false);
    house.add("kettle", 2000, false);
    house.add("car", 3500, true);
    house.add("boiler", 2000, true);
    const std::vector<Action> actions = read_actions(options.text("switch"), house);

    console.out << "limit " << house.limit() << " W\n";
    for (const auto& appliance : house.appliances()) {
        console.out << text::padded(appliance->name(), 8) << appliance->watts() << " W"
                    << (appliance->can_wait() ? ", can wait\n" : "\n");
    }
    std::string heading = text::padded("", 12) + "  used";
    for (const auto& appliance : house.appliances()) heading += "  " + text::padded(appliance->name(), 6);
    console.out << '\n' << heading.substr(0, heading.find_last_not_of(' ') + 1) << '\n';

    for (const Action& action : actions) {
        action.appliance->turn(action.on);
        const std::string used = std::to_string(house.used());
        std::string line = text::padded(action.text, 12) + std::string(6 - used.size(), ' ') + used;
        for (const auto& appliance : house.appliances()) line += "  " + text::padded(state_of(*appliance), 6);
        console.out << line.substr(0, line.find_last_not_of(' ') + 1) << '\n';
    }
}

}  // namespace patterns::mediator
