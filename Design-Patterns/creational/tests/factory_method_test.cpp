#include "common/errors.hpp"
#include "creational/factory_method.hpp"
#include "creational/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <ostream>
#include <stdexcept>

namespace {

using namespace patterns::factory_method;
using patterns::InputError;
using patterns::train::example_train;
using support::contains;
using support::message_of;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "factory-method"});
    return support::run({patterns::creational_lessons()}, arguments);
}

template <class Publisher>
std::string published(Publisher&& publisher, const Train& train = example_train()) {
    std::ostringstream out;
    publisher.publish(train, out);
    return out.str();
}

const char* const table =
    "number,kind,length,mass,axles,load\n"
    "0,engine,19,64,4,0\n"
    "1,wagon,19,30,4,12\n"
    "2,wagon,19,84,4,66\n"
    "3,wagon,19,18,4,0\n";

TEST(FactoryMethodTest, FourWaysToTheSameTable) {
    EXPECT_EQ(published(TablePublisher()), table);
    EXPECT_EQ(published(NamedPublisher("csv")), table);
    EXPECT_EQ(published(PublisherOf<TableFormat>()), table);
    EXPECT_EQ(published(ThriftyPublisher([] { return std::make_unique<TableFormat>(); })), table);
    EXPECT_EQ(run({}).out, std::string(table) +
                               "a subclass decides:          this table twice, 2 formats created\n"
                               "a parameter decides:         this table twice, 2 formats created\n"
                               "a template argument decides: this table twice, 2 formats created\n"
                               "a function, once, decides:   this table twice, 1 format created\n");
}

TEST(FactoryMethodTest, EachNameGivesItsOwnFormat) {
    struct Open : NamedPublisher {
        using NamedPublisher::make;
        using NamedPublisher::NamedPublisher;
    };
    for (const std::string& name : Open("").known()) EXPECT_EQ(Open("").make(name)->name(), name);
    EXPECT_EQ(run({"--format", "text"}).out, example_train().drawing());
    EXPECT_EQ(run({"--format", "csv"}).out, table);
    EXPECT_TRUE(contains(run({"--format", "svg"}).out, "viewBox=\"0 0 79 4\""));
    EXPECT_TRUE(contains(run({"--format", "svg"}).out, "<rect x=\"60\" width=\"19\""));
    for (const char* wrong : {"pdf", "", "CSV"}) {
        const auto result = run({"--format", wrong});
        EXPECT_EQ(result.status, 1);
        EXPECT_EQ(result.out, "");
        EXPECT_TRUE(contains(result.err, "known are text, csv, svg")) << result.err;
    }
}

/// One format more, one that is replaced, and the others as they were.
class HousePublisher : public NamedPublisher {
public:
    using NamedPublisher::NamedPublisher;
    std::vector<std::string> known() const override {
        std::vector<std::string> names = NamedPublisher::known();
        names.push_back("mass");
        return names;
    }

private:
    struct Mass : TrainFormat {
        std::string name() const override { return "mass"; }
        void write(const Train& train, std::ostream& out) const override { out << train.mass() << " t"; }
    };
    struct ShortTable : TableFormat {
        void write(const Train& train, std::ostream& out) const override {
            out << "vehicles\n" << train.size() << '\n';
        }
    };
    std::unique_ptr<const TrainFormat> make(const std::string& name) const override {
        if (name == "mass") return std::make_unique<Mass>();
        if (name == "csv") return std::make_unique<ShortTable>();
        return NamedPublisher::make(name);
    }
};

TEST(FactoryMethodTest, DerivedClassesAddAndReplaceFormats) {
    EXPECT_EQ(published(HousePublisher("mass")), "196 t");
    EXPECT_EQ(published(HousePublisher("csv")), "vehicles\n4\n");
    EXPECT_EQ(published(HousePublisher("text")), example_train().drawing());
    EXPECT_EQ(message_of<InputError>([] { published(HousePublisher("pdf")); }),
              "unknown format \"pdf\"; known are text, csv, svg, mass");
}

struct NoPublisher : Publisher {
private:
    std::unique_ptr<const TrainFormat> make_format() const override { return nullptr; }
};

TEST(FactoryMethodTest, WhatIsCreatedIsCounted) {
    TablePublisher publisher;
    EXPECT_EQ(publisher.created(), 0);
    published(publisher);
    published(publisher);
    published(publisher);
    EXPECT_EQ(publisher.created(), 3);
    NoPublisher nothing;
    EXPECT_THROW(published(nothing), std::logic_error);
    EXPECT_EQ(nothing.created(), 0);
}

TEST(FactoryMethodTest, AFailedCreationIsTriedAgain) {
    int asked = 0;
    ThriftyPublisher publisher([&asked]() -> std::unique_ptr<const TrainFormat> {
        ++asked;
        if (asked == 1) throw std::runtime_error("not yet");
        if (asked == 2) return nullptr;
        return std::make_unique<TableFormat>();
    });
    EXPECT_EQ(asked, 0);  // nothing happens before it is needed
    EXPECT_THROW(published(publisher), std::runtime_error);
    EXPECT_THROW(published(publisher), std::logic_error);
    EXPECT_EQ(publisher.created(), 0);
    EXPECT_EQ(published(publisher), table);
    EXPECT_EQ(published(publisher), table);
    EXPECT_EQ(publisher.created(), 1);
    EXPECT_EQ(asked, 3);
}

TEST(FactoryMethodTest, UnusualTrains) {
    const Train empty;
    EXPECT_EQ(published(NamedPublisher("text"), empty), "");
    EXPECT_EQ(published(NamedPublisher("csv"), empty), "number,kind,length,mass,axles,load\n");
    EXPECT_TRUE(contains(published(NamedPublisher("svg"), empty), "viewBox=\"0 0 0 4\""));

    struct Odd : patterns::train::Engine {
        Odd() : Engine("odd", {"steam, \"coal\"", 7, 80, 3, 0}) {}
        patterns::train::Block look() const override { return {}; }
    };
    Train odd;
    odd.set_engine(std::make_unique<Odd>());
    EXPECT_TRUE(contains(published(NamedPublisher("csv"), odd), "\n0,\"steam, \"\"coal\"\"\",7,80,3,0\n"));
    EXPECT_EQ(published(NamedPublisher("svg"), odd),
              "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 7 4\" font-size=\"3\" text-anchor=\"middle\">\n"
              "  <rect x=\"0\" width=\"7\" height=\"4\" fill=\"tan\"/>\n"
              "  <text x=\"3.5\" y=\"3\">0</text>\n"
              "</svg>\n");
}

}  // namespace
