#pragma once

#include <array>
#include <cstddef>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

/// The scene that the creational examples share: a train with one engine and any number of wagons, and a coupling
/// between two vehicles. The examples differ only in who creates the parts, and how.
namespace patterns::train {

/// What all vehicles of one kind have in common, in whole metres and tonnes.
struct Model {
    std::string kind;
    int length;
    int mass;  ///< without load
    int axles;
    int capacity;  ///< the largest load that is allowed
};

/// A part of the drawing: four lines of the same width.
using Block = std::array<std::string, 4>;

/// Every part belongs to a family, and only parts of the same family can be joined.
class Part {
public:
    virtual ~Part() = default;
    Part& operator=(const Part&) = delete;

    const std::string& family() const { return family_; }
    virtual Block look() const = 0;

protected:
    explicit Part(std::string family) : family_(std::move(family)) {}
    Part(const Part&) = default;  // for derived classes only: a copy of the base alone would be no part

private:
    std::string family_;
};

class Coupling : public Part {
protected:
    using Part::Part;
};

/// look() has "###" at the place for the number of the vehicle.
class Vehicle : public Part {
public:
    const Model& model() const { return model_; }
    int load() const { return load_; }
    int mass() const { return model_.mass + load_; }

protected:
    /// Throws std::invalid_argument unless length and axles are from 1 to 1000, mass and capacity from 0 to 1000.
    Vehicle(std::string family, Model model);
    /// Throws std::invalid_argument unless `tonnes` is from 0 to 1000. Whether this is too much for the vehicle
    /// is asked when it is put into a train.
    void set_load(int tonnes);

private:
    Model model_;
    int load_ = 0;
};

class Engine : public Vehicle {
protected:
    using Vehicle::Vehicle;
};

class Wagon : public Vehicle {
protected:
    using Vehicle::Vehicle;
};

/// The rules for the vehicle with this number, counted from 0 for the engine: the first one is an engine, all others
/// are wagons, there are at most 999 of them, and none is overloaded. They stand here alone because not everybody who
/// needs them has a train. Both throw std::invalid_argument with the number of the vehicle.
void check_place(std::size_t number, bool is_engine);
void check_load(std::size_t number, const Model& model, int load);

/// Owns its parts. It can be moved, and what is left behind is a train without vehicles.
class Train {
public:
    Train() = default;
    Train(Train&&) = default;
    Train& operator=(Train&&) = default;

    /// These throw std::invalid_argument if a part is missing (null), if a rule is broken, or if two parts of
    /// different families meet. The train stays as it was then.
    void set_engine(std::unique_ptr<const Engine> engine);
    void append(std::unique_ptr<const Coupling> coupling, std::unique_ptr<const Wagon> wagon);

    std::size_t size() const { return links_.size(); }  ///< number of vehicles, the engine included
    const Vehicle& vehicle(std::size_t number) const;   ///< throws std::out_of_range
    int length() const;
    int mass() const;  ///< loads included

    /// Four lines, whatever the length; nothing for a train without vehicles.
    void draw(std::ostream& out) const;
    std::string drawing() const;

private:
    struct Link {
        std::unique_ptr<const Coupling> coupling;  // to the vehicle before; null for the engine
        std::unique_ptr<const Vehicle> vehicle;
    };
    std::vector<Link> links_;
};

// --- Ordinary parts of the family "goods", for the examples in which the parts do not matter. ---

class GoodsEngine : public Engine {
public:
    GoodsEngine() : Engine("goods", data()) {}
    Block look() const override;
    static const Model& data();
};

class GoodsWagon : public Wagon {
public:
    explicit GoodsWagon(int load = 0) : Wagon("goods", data()) { set_load(load); }
    Block look() const override;
    static const Model& data();
};

class GoodsCoupling : public Coupling {
public:
    GoodsCoupling() : Coupling("goods") {}
    Block look() const override;
};

/// An engine and three wagons with loads of 12, 66 and 0 tonnes.
Train example_train();

}  // namespace patterns::train
