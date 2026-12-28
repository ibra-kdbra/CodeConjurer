#pragma once

#include "common/lesson.hpp"
#include "common/trace.hpp"
#include "train.hpp"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

/// Prototype: wagons are ordered from a catalogue, and each one is a copy of a prepared wagon.
namespace patterns::prototype {

/// Gives out the serial numbers 1, 2, 3 ...
class Serials {
public:
    int next() { return ++last_; }

private:
    int last_ = 0;
};

/// Role: prototype.
class CatalogueWagon : public train::Wagon {
public:
    /// A complete copy with all data of the derived class, but with a serial number of its own.
    /// Throws std::logic_error if a derived class has forgotten to override duplicate(), because the copy would be
    /// without a part then.
    std::unique_ptr<CatalogueWagon> clone(Serials& serials) const;

    int serial() const { return serial_; }  ///< 0 for a wagon that has not been made by clone()
    virtual std::string describe() const = 0;

protected:
    /// With the coupling of goods trains.
    explicit CatalogueWagon(train::Model model) : Wagon("goods", std::move(model)) {}
    /// The serial number stays with the original.
    CatalogueWagon(const CatalogueWagon& other) : Wagon(other) {}

private:
    virtual std::unique_ptr<CatalogueWagon> duplicate() const = 0;

    int serial_ = 0;
};

/// Role: concrete prototype.
class TankWagon : public CatalogueWagon {
public:
    TankWagon(const std::string& content, int tonnes);
    void fill(const std::string& content, int tonnes);
    std::string describe() const override;
    train::Block look() const override;

private:
    std::unique_ptr<CatalogueWagon> duplicate() const override { return std::make_unique<TankWagon>(*this); }

    std::string content_;
    trace::Life life_{"a tank wagon"};
};

/// Role: concrete prototype.
class DiningCar : public CatalogueWagon {
public:
    explicit DiningCar(std::vector<std::string> dishes);
    void offer(const std::string& dish) { dishes_.push_back(dish); }
    std::string describe() const override;
    train::Block look() const override;

private:
    std::unique_ptr<CatalogueWagon> duplicate() const override { return std::make_unique<DiningCar>(*this); }

    std::vector<std::string> dishes_;
    trace::Life life_{"a dining car"};
};

/// Role: concrete prototype. Carries another wagon, whose mass is its load. A copy carries a copy of that one.
class Transporter : public CatalogueWagon {
public:
    Transporter();
    Transporter(const Transporter& other);
    void carry(std::unique_ptr<const CatalogueWagon> wagon);  ///< null to unload
    std::string describe() const override;
    train::Block look() const override;

private:
    std::unique_ptr<CatalogueWagon> duplicate() const override { return std::make_unique<Transporter>(*this); }

    std::unique_ptr<const CatalogueWagon> carried_;
    trace::Life life_{"a transporter"};
};

/// Role: client. Makes wagons whose classes it does not know.
class WagonCatalogue {
public:
    /// Throws std::invalid_argument if the wagon is null or the name is taken.
    void add(const std::string& name, std::unique_ptr<const CatalogueWagon> wagon);
    /// A copy. Throws InputError with the known names for any other one.
    std::unique_ptr<CatalogueWagon> order(const std::string& name);
    Serials& serials() { return serials_; }

private:
    std::map<std::string, std::unique_ptr<const CatalogueWagon>> wagons_;
    Serials serials_;
};

/// diner, tank and transporter
WagonCatalogue example_catalogue();

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::prototype
