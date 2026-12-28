// The explanations of the creational patterns. The README of this folder shows the same texts; a test compares them.

#include "lessons.hpp"

#include "abstract_factory.hpp"
#include "builder.hpp"
#include "factory_method.hpp"
#include "prototype.hpp"
#include "singleton.hpp"

namespace patterns {

Category creational_lessons() {
    Category category{"creational", {}};
    std::vector<Lesson>& lessons = category.lessons;

    lessons.push_back(
        {"abstract-factory",
         "Abstract Factory",
         "creates parts that belong together, from one family at a time",
         {"An object creates all parts of a family; whoever uses it gets parts that fit together and does not learn "
          "their classes.",
          "The code that puts a train together chooses each engine, wagon and coupling by itself. One wrong choice, and "
          "two vehicles cannot be coupled; this is noticed only when the train is put together.",
          {{"Works", "abstract factory: one function for each kind of part"},
           {"ExpressWorks, GoodsWorks, ToyWorks", "concrete factories: one for each family"},
           {"Engine, Wagon, Coupling", "abstract products"},
           {"Coach, Tub, GoodsWagon",
            "some of the concrete products; those of express and toy are hidden in the source file"},
           {"assemble()", "client: knows only the abstract types"}},
          "A program has several families of parts that must not be mixed, such as the drivers of different databases or "
          "the controls of different operating systems.",
          "With one family there is nothing to choose. If new kinds of parts are added often, every factory has to "
          "change each time.",
          "A struct of std::function, one for each part, can be put together at run time. If the family is known when "
          "the program is compiled, a template parameter with the types of the parts needs no virtual call.",
          "Factory Method, Prototype, Singleton"},
         abstract_factory::options(),
         abstract_factory::run});

    lessons.push_back(
        {"builder",
         "Builder",
         "one list of vehicles becomes a train or a sheet of figures",
         {"One function goes through the vehicles and says what comes next. What is made of it, a train or only a sheet "
          "of figures, is decided by the object that it talks to.",
          "The function that reads the list of vehicles creates engine and wagons itself. For a brake sheet without a "
          "train, all of it has to be written a second time.",
          {{"Yardmaster", "director: knows the vehicles and their order"},
           {"TrainBuilder", "builder: start, add_engine, add_wagon"},
           {"RealTrainBuilder", "concrete builder: its product is a train that can be drawn"},
           {"BrakeSheetBuilder", "concrete builder: its product is a sheet with sums, no vehicle is created"}},
          "Something is built in many steps and there are several kinds of results, or an object must not be visible "
          "before it is complete.",
          "If a constructor with a few parameters is enough, a builder only adds words. Its results have no common type, "
          "so the client has to know which one it uses.",
          "For objects with many optional settings a struct with defaults is the shorter form; C++20 can name the "
          "members when it is created: {.width = 80, .colour = red}.",
          "Abstract Factory, Composite, Template Method"},
         builder::options(),
         builder::run});

    lessons.push_back(
        {"factory-method",
         "Factory Method",
         "the class of a new object is decided somewhere else",
         {"A class knows when it needs an object but leaves the decision which one it is to a function that others can "
          "define.",
          "The code that publishes a train creates the CSV table by its class name. Whoever wants another format copies "
          "all of it, or adds one more if to a list in the middle.",
          {{"TrainFormat", "product: writes a train"},
           {"DrawnFormat, TableFormat, SvgFormat", "concrete products"},
           {"Publisher", "creator: calls the factory method make_format()"},
           {"TablePublisher", "concrete creator: a subclass decides"},
           {"NamedPublisher", "a parameter decides; derived classes add and replace formats"},
           {"PublisherOf, ThriftyPublisher",
            "a template argument decides; a function decides, once, at the first use"}},
          "A class of a library has to create objects whose types only the user of the library knows.",
          "If the type is known, create the object. A whole class hierarchy only to choose a type is too much.",
          "Hand over a std::function that creates the object, or use a table of such functions under names: see the "
          "block patternkit/factory_registry.hpp. std::unique_ptr says who owns the result.",
          "Abstract Factory, Template Method, Prototype"},
         factory_method::options(),
         factory_method::run});

    lessons.push_back(
        {"prototype",
         "Prototype",
         "new objects are made by copying a prepared one",
         {"New objects are created by copying a prepared one, without the copying code having to know its class.",
          "The catalogue has to know the class and all settings of each wagon in order to make one. A tank wagon that is "
          "already filled with milk needs a class of its own or a special case.",
          {{"CatalogueWagon", "prototype: clone() returns a complete copy with a new serial number"},
           {"TankWagon, DiningCar", "concrete prototypes: copy themselves with all their data"},
           {"Transporter", "concrete prototype that owns another wagon, which is copied with it"},
           {"WagonCatalogue", "client: copies wagons that it knows only by name"}},
          "The kinds of objects are data and not classes, creating an object is expensive but copying is not, or an "
          "object has to be copied whose type is only known at run time.",
          "If the type is known, use the copy constructor. Copying is difficult if objects refer to each other in a "
          "circle; think about what the copy should refer to.",
          "Types with value semantics are copied by the language; a std::variant of them needs no clone(). The block "
          "patternkit/cloneable.hpp gives any class hierarchy this behaviour from outside.",
          "Abstract Factory, Composite, Memento"},
         prototype::options(),
         prototype::run});

    lessons.push_back(
        {"singleton",
         "Singleton",
         "one object for the whole program, and why that is often a bad idea",
         {"A class creates its single object itself, refuses any other one, and hands it to everybody who asks.",
          "Several parts of the program read the settings file on their own, and after a change they work with different "
          "settings.",
          {{"Settings", "singleton: private constructor, instance() as the only way to the object"},
           {"LookRegistry", "registry: the environment variable PATTERNS_LOOK selects the class"},
           {"PlainSettings", "the alternative: an ordinary object that is handed over"}},
          "Really only one object can exist because the thing itself exists once, such as the memory of a device, and "
          "handing it over is not possible.",
          "Mostly. It is a global variable with a nicer name: functions depend on it without saying so, tests influence "
          "each other, and \"exactly one\" often turns out to be wrong later. That one object is enough is no reason to "
          "forbid a second one.",
          "Create one object in main() and hand it over as a reference; the example shows the same program in this form. "
          "If it has to be a singleton, a static variable in a function is safe with threads and with any order of "
          "initialisation.",
          "Abstract Factory, Flyweight, State"},
         singleton::options(),
         singleton::run});

    return category;
}

}  // namespace patterns
