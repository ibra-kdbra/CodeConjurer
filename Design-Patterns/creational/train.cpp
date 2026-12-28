#include "train.hpp"

#include "common/text.hpp"

#include <ostream>
#include <sstream>
#include <stdexcept>

namespace patterns::train {

namespace {

constexpr std::size_t most_wagons = 999;  // their numbers have three places in the drawing

std::string numbered(std::size_t number) { return "vehicle " + std::to_string(number); }

void check_size(const char* what, int value, int smallest) {
    if (value < smallest || value > 1000) {
        throw std::invalid_argument(std::string("the ") + what + " of a vehicle is from " + std::to_string(smallest) +
                                    " to 1000, not " + std::to_string(value));
    }
}

}  // namespace

Vehicle::Vehicle(std::string family, Model model) : Part(std::move(family)), model_(std::move(model)) {
    check_size("length", model_.length, 1);
    check_size("mass", model_.mass, 0);
    check_size("number of axles", model_.axles, 1);
    check_size("capacity", model_.capacity, 0);
}

void Vehicle::set_load(int tonnes) {
    check_size("load", tonnes, 0);
    load_ = tonnes;
}

void check_place(std::size_t number, bool is_engine) {
    if (number == 0 && !is_engine) throw std::invalid_argument(numbered(number) + " has to be an engine, not a wagon");
    if (number > 0 && is_engine) {
        throw std::invalid_argument(numbered(number) + " cannot be an engine: the train has one already");
    }
    if (number > most_wagons) {
        throw std::invalid_argument(numbered(number) + " is too many: a train has at most " +
                                    std::to_string(most_wagons) + " wagons");
    }
}

void check_load(std::size_t number, const Model& model, int load) {
    if (load >= 0 && load <= model.capacity) return;
    throw std::invalid_argument(numbered(number) + " has a load of " + std::to_string(load) + " t; 0 to " +
                                std::to_string(model.capacity) + " t are allowed for this " + model.kind);
}

void Train::set_engine(std::unique_ptr<const Engine> engine) {
    if (engine == nullptr) throw std::invalid_argument(numbered(size()) + " is missing");
    check_place(size(), true);
    check_load(size(), engine->model(), engine->load());
    links_.push_back({nullptr, std::move(engine)});
}

void Train::append(std::unique_ptr<const Coupling> coupling, std::unique_ptr<const Wagon> wagon) {
    const std::size_t number = size();
    if (wagon == nullptr) throw std::invalid_argument(numbered(number) + " is missing");
    check_place(number, false);
    check_load(number, wagon->model(), wagon->load());
    if (coupling == nullptr) throw std::invalid_argument(numbered(number) + " has no coupling");
    for (const std::size_t end : {number - 1, number}) {
        const Vehicle& vehicle = end == number ? *wagon : *links_[end].vehicle;
        if (vehicle.family() == coupling->family()) continue;
        throw std::invalid_argument(numbered(end) + " is of the family " + text::quoted(vehicle.family()) +
                                    "; a coupling of the family " + text::quoted(coupling->family()) +
                                    " does not fit it");
    }
    links_.push_back({std::move(coupling), std::move(wagon)});
}

const Vehicle& Train::vehicle(std::size_t number) const {
    if (number >= size()) throw std::out_of_range("the train has no " + numbered(number));
    return *links_[number].vehicle;
}

int Train::length() const {
    int sum = 0;
    for (const Link& link : links_) sum += link.vehicle->model().length;
    return sum;
}

int Train::mass() const {
    int sum = 0;
    for (const Link& link : links_) sum += link.vehicle->mass();
    return sum;
}

void Train::draw(std::ostream& out) const {
    if (links_.empty()) return;
    Block lines;
    for (std::size_t number = 0; number < size(); ++number) {
        const Link& link = links_[number];
        if (link.coupling != nullptr) {
            const Block joint = link.coupling->look();
            for (std::size_t i = 0; i < lines.size(); ++i) lines[i] += joint[i];
        }
        // In the middle of three places; with two digits the space is on the right.
        std::string digits = std::to_string(number);
        if (digits.size() == 1) digits.insert(0, 1, ' ');
        const Block body = link.vehicle->look();
        for (std::size_t i = 0; i < lines.size(); ++i) {
            std::string line = body[i];
            const std::size_t place = line.find("###");
            if (place != std::string::npos) line.replace(place, 3, text::padded(digits, 3));
            lines[i] += line;
        }
    }
    for (std::string& line : lines) {
        line.erase(line.find_last_not_of(' ') + 1);  // no spaces at the end; erases all if there is nothing else
        out << line << '\n';
    }
}

std::string Train::drawing() const {
    std::ostringstream out;
    draw(out);
    return out.str();
}

const Model& GoodsEngine::data() {
    static const Model model{"engine", 19, 64, 4, 0};
    return model;
}

Block GoodsEngine::look() const {
    return {"  _______",  //
            " / ###  |",  //
            "<_______|",  //
            "  oo oo  "};
}

const Model& GoodsWagon::data() {
    static const Model model{"wagon", 19, 18, 4, 66};
    return model;
}

Block GoodsWagon::look() const {
    return {" _______ ",  //
            "|  ###  |",  //
            "|_______|",  //
            "  oo oo  "};
}

Block GoodsCoupling::look() const { return {"  ", "  ", "--", "  "}; }

Train example_train() {
    Train train;
    train.set_engine(std::make_unique<GoodsEngine>());
    for (const int load : {12, 66, 0}) {
        train.append(std::make_unique<GoodsCoupling>(), std::make_unique<GoodsWagon>(load));
    }
    return train;
}

}  // namespace patterns::train
