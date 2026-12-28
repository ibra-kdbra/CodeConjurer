#include "prototype.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"

#include <ostream>
#include <stdexcept>
#include <typeinfo>

namespace patterns::prototype {

using train::Block;

std::unique_ptr<CatalogueWagon> CatalogueWagon::clone(Serials& serials) const {
    std::unique_ptr<CatalogueWagon> result = duplicate();
    if (result == nullptr) throw std::logic_error("a wagon has not made a copy of itself");
    const CatalogueWagon& copy = *result;
    if (typeid(copy) != typeid(*this)) throw std::logic_error("a wagon has made a copy that is not complete");
    result->serial_ = serials.next();
    return result;
}

TankWagon::TankWagon(const std::string& content, int tonnes) : CatalogueWagon({"tank wagon", 16, 22, 4, 60}) {
    fill(content, tonnes);
}

void TankWagon::fill(const std::string& content, int tonnes) {
    std::string new_content = content;
    set_load(tonnes);
    content_.swap(new_content);  // cannot fail, so content and load always belong together
}

std::string TankWagon::describe() const { return "tank wagon with " + std::to_string(load()) + " t of " + content_; }

Block TankWagon::look() const {
    return {" _______ ",  //
            "(  ###  )",  //
            "(_______)",  //
            "  oo oo  "};
}

DiningCar::DiningCar(std::vector<std::string> dishes)
    : CatalogueWagon({"dining car", 26, 50, 4, 0}), dishes_(std::move(dishes)) {}

std::string DiningCar::describe() const {
    return "dining car with " + (dishes_.empty() ? "an empty kitchen" : text::joined(dishes_));
}

Block DiningCar::look() const {
    return {" _______ ",  //
            "|= ### =|",  //
            "|_______|",  //
            "  oo oo  "};
}

Transporter::Transporter() : CatalogueWagon({"transporter", 28, 20, 8, 90}) {}

Transporter::Transporter(const Transporter& other) : CatalogueWagon(other), life_(other.life_) {
    // The serial number of the copy on top is taken from a counter that nobody else sees: it was not ordered from
    // the catalogue.
    Serials own;
    if (other.carried_ != nullptr) carried_ = other.carried_->clone(own);
}

void Transporter::carry(std::unique_ptr<const CatalogueWagon> wagon) {
    set_load(wagon == nullptr ? 0 : wagon->mass());
    carried_ = std::move(wagon);
}

std::string Transporter::describe() const {
    if (carried_ == nullptr) return "empty transporter";
    const std::string load = carried_->describe();
    const bool vowel = std::string("aeiou").find(load.front()) != std::string::npos;
    return "transporter that carries " + std::string(vowel ? "an " : "a ") + load;
}

Block Transporter::look() const {
    return {carried_ == nullptr ? "         " : "  _____  ",  //
            carried_ == nullptr ? "   ###   " : " [ ### ] ",  //
            "=========",                                      //
            " ooo ooo "};
}

void WagonCatalogue::add(const std::string& name, std::unique_ptr<const CatalogueWagon> wagon) {
    if (wagon == nullptr) throw std::invalid_argument("a wagon for the catalogue is missing");
    if (!wagons_.emplace(name, std::move(wagon)).second) {
        throw std::invalid_argument("the catalogue has a wagon " + text::quoted(name) + " already");
    }
}

std::unique_ptr<CatalogueWagon> WagonCatalogue::order(const std::string& name) {
    const auto found = wagons_.find(name);
    if (found != wagons_.end()) return found->second->clone(serials_);
    std::vector<std::string> names;
    for (const auto& entry : wagons_) names.push_back(entry.first);
    throw InputError("the catalogue has no wagon " + text::quoted(name) + "; known are " + text::joined(names));
}

WagonCatalogue example_catalogue() {
    WagonCatalogue catalogue;
    catalogue.add("tank", std::make_unique<TankWagon>("milk", 40));
    catalogue.add("diner", std::make_unique<DiningCar>(std::vector<std::string>{"soup", "bread"}));
    auto transporter = std::make_unique<Transporter>();
    transporter->carry(std::make_unique<TankWagon>("oil", 9));
    catalogue.add("transporter", std::move(transporter));
    return catalogue;
}

std::vector<Option> options() {
    return {Option::text("wagon", "NAME", "append a copy of tank, diner or transporter; without it a short story")
                .repeated()};
}

void run(const Options& options, Console& console) {
    WagonCatalogue catalogue = example_catalogue();
    std::vector<std::unique_ptr<CatalogueWagon>> wagons;
    if (options.given("wagon")) {
        for (const std::string& name : options.all("wagon")) wagons.push_back(catalogue.order(name));
    } else {
        wagons.push_back(catalogue.order("tank"));
        std::unique_ptr<CatalogueWagon> changed = catalogue.order("tank");
        dynamic_cast<TankWagon&>(*changed).fill("water", 55);   // reaches neither the catalogue nor other copies
        wagons.push_back(changed->clone(catalogue.serials()));  // a copy of a copy, made without its class
        wagons.push_back(std::move(changed));
        wagons.push_back(catalogue.order("transporter"));
    }

    train::Train train;
    std::vector<std::string> lines;
    train.set_engine(std::make_unique<train::GoodsEngine>());
    for (std::unique_ptr<CatalogueWagon>& wagon : wagons) {
        lines.push_back("wagon " + std::to_string(train.size()) + ": serial number " + std::to_string(wagon->serial()) +
                        ", " + wagon->describe());
        train.append(std::make_unique<train::GoodsCoupling>(), std::move(wagon));
    }
    train.draw(console.out);
    for (const std::string& line : lines) console.out << line << '\n';
}

}  // namespace patterns::prototype
