#pragma once

#include "common/lesson.hpp"
#include "train.hpp"

#include <memory>
#include <string>
#include <vector>

/// Abstract Factory: engines, wagons and couplings from several works. Only parts of the same works fit together.
namespace patterns::abstract_factory {

using train::Coupling;
using train::Engine;
using train::Train;
using train::Wagon;

/// Role: abstract factory. One function for each kind of part.
class Works {
public:
    virtual ~Works() = default;
    virtual std::unique_ptr<const Engine> make_engine() const = 0;
    virtual std::unique_ptr<const Wagon> make_wagon() const = 0;
    virtual std::unique_ptr<const Coupling> make_coupling() const = 0;
};

/// Role: concrete factory. Long and light, for passengers.
class ExpressWorks : public Works {
public:
    std::unique_ptr<const Engine> make_engine() const override;
    std::unique_ptr<const Wagon> make_wagon() const override;
    std::unique_ptr<const Coupling> make_coupling() const override;
};

/// Role: concrete factory. Makes the ordinary parts of train.hpp.
class GoodsWorks : public Works {
public:
    std::unique_ptr<const Engine> make_engine() const override;
    std::unique_ptr<const Wagon> make_wagon() const override;
    std::unique_ptr<const Coupling> make_coupling() const override;
};

/// Role: concrete factory. For the small railway in a park.
class ToyWorks : public Works {
public:
    std::unique_ptr<const Engine> make_engine() const override;
    std::unique_ptr<const Wagon> make_wagon() const override;
    std::unique_ptr<const Coupling> make_coupling() const override;
};

/// Role: client. Names no concrete part, so a new family changes nothing here. And because all parts come from the
/// same works, there is no way to get a coupling that does not fit.
Train assemble(const Works& works, int wagons);

/// "express", "goods" or "toy". Throws InputError with these names for any other one.
std::unique_ptr<const Works> works_for(const std::string& family);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::abstract_factory
