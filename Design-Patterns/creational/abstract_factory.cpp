#include "abstract_factory.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <ostream>
#include <stdexcept>

namespace patterns::abstract_factory {

using train::Block;

namespace {

/// Roles: concrete products. Nobody but the works in this file knows them.
class ExpressEngine : public Engine {
public:
    ExpressEngine() : Engine("express", {"engine", 20, 88, 4, 0}) {}
    Block look() const override {
        return {"  .-----.",  //
                " / ###  |",  //
                "<-------'",  //
                "  oo oo  "};
    }
};
class Coach : public Wagon {
public:
    Coach() : Wagon("express", {"coach", 26, 44, 4, 8}) {}
    Block look() const override {
        return {".-------.",  //
                "|: ### :|",  //
                "'-------'",  //
                "  oo oo  "};
    }
};
class ExpressCoupling : public Coupling {
public:
    ExpressCoupling() : Coupling("express") {}
    Block look() const override { return {"  ", "  ", "==", "  "}; }
};

class ToyEngine : public Engine {
public:
    ToyEngine() : Engine("toy", {"engine", 3, 2, 2, 0}) {}
    Block look() const override {
        return {" _[]__ ",  //
                "| ### |",  //
                "(_____)",  //
                " o   o "};
    }
};
class Tub : public Wagon {
public:
    Tub() : Wagon("toy", {"tub", 2, 1, 2, 1}) {}
    Block look() const override {
        return {"       ",   //
                "\\ ### /",  //
                " \\___/ ",  //
                " o   o "};
    }
};
class ToyCoupling : public Coupling {
public:
    ToyCoupling() : Coupling("toy") {}
    Block look() const override { return {"  ", "  ", "~~", "  "}; }
};

}  // namespace

std::unique_ptr<const Engine> ExpressWorks::make_engine() const {
    trace::say("the express works makes a fast engine");
    return std::make_unique<ExpressEngine>();
}
std::unique_ptr<const Wagon> ExpressWorks::make_wagon() const {
    trace::say("the express works makes a coach");
    return std::make_unique<Coach>();
}
std::unique_ptr<const Coupling> ExpressWorks::make_coupling() const {
    trace::say("the express works makes a tight coupling");
    return std::make_unique<ExpressCoupling>();
}

std::unique_ptr<const Engine> GoodsWorks::make_engine() const {
    trace::say("the goods works makes a strong engine");
    return std::make_unique<train::GoodsEngine>();
}
std::unique_ptr<const Wagon> GoodsWorks::make_wagon() const {
    trace::say("the goods works makes a wagon");
    return std::make_unique<train::GoodsWagon>();
}
std::unique_ptr<const Coupling> GoodsWorks::make_coupling() const {
    trace::say("the goods works makes a coupling with a hook");
    return std::make_unique<train::GoodsCoupling>();
}

std::unique_ptr<const Engine> ToyWorks::make_engine() const {
    trace::say("the toy works makes a little engine");
    return std::make_unique<ToyEngine>();
}
std::unique_ptr<const Wagon> ToyWorks::make_wagon() const {
    trace::say("the toy works makes a tub");
    return std::make_unique<Tub>();
}
std::unique_ptr<const Coupling> ToyWorks::make_coupling() const {
    trace::say("the toy works makes a coupling of rope");
    return std::make_unique<ToyCoupling>();
}

Train assemble(const Works& works, int wagons) {
    Train train;
    train.set_engine(works.make_engine());
    for (int i = 0; i < wagons; ++i) train.append(works.make_coupling(), works.make_wagon());
    return train;
}

std::unique_ptr<const Works> works_for(const std::string& family) {
    if (family == "express") return std::make_unique<ExpressWorks>();
    if (family == "goods") return std::make_unique<GoodsWorks>();
    if (family == "toy") return std::make_unique<ToyWorks>();
    throw InputError("unknown family " + text::quoted(family) + "; known are express, goods, toy");
}

std::vector<Option> options() {
    return {Option::text("family", "NAME", "express, goods or toy; without it all three, and a mixture that fails"),
            Option::number("wagons", "how many wagons follow the engine", {0, 100}).with_default("2")};
}

void run(const Options& options, Console& console) {
    const auto wagons = static_cast<int>(options.number("wagons"));
    const auto show = [&](const std::string& family) {
        const Train train = assemble(*works_for(family), wagons);
        console.out << family << ": " << text::counted(train.size(), "vehicle") << ", " << train.length() << " m, "
                    << train.mass() << " t\n";
        train.draw(console.out);
    };
    if (options.given("family")) {
        show(options.text("family"));
        return;
    }
    for (const char* family : {"express", "goods", "toy"}) show(family);

    console.out << "parts of two works, taken by hand:\n";
    Train mixed = assemble(ExpressWorks(), 1);
    try {
        mixed.append(ToyWorks().make_coupling(), ExpressWorks().make_wagon());
    } catch (const std::invalid_argument& refusal) {
        console.out << "  " << refusal.what() << '\n';
    }
}

}  // namespace patterns::abstract_factory
