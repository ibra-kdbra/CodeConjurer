// The explanations of the structural patterns. The README of this folder shows the same texts; a test compares them.

#include "lessons.hpp"

#include "adapter.hpp"
#include "bridge.hpp"
#include "composite.hpp"
#include "decorator.hpp"
#include "facade.hpp"
#include "flyweight.hpp"
#include "proxy.hpp"

namespace patterns {

Category structural_lessons() {
    Category category{"structural", {}};
    std::vector<Lesson>& lessons = category.lessons;

    lessons.push_back(
        {"adapter",
         "Adapter",
         "makes a class usable through an interface it was not written for",
         {"A class that already exists gets the interface that somebody else expects, without being changed.",
          "The display wants degrees Celsius, but the old sensor delivers tenths of a degree Fahrenheit, and -9999 if it "
          "is broken. Every place that uses it has to calculate, and one of them forgets the special number and shows "
          "-573.3 degrees.",
          {{"Thermometer", "target: what the display expects"},
           {"OldSensor", "adaptee: works well, but speaks another language"},
           {"SensorThermometer", "adapter by inheritance: is a thermometer and privately a sensor"},
           {"ThermometerFor", "adapter by a contained object: asks a sensor that exists already"},
           {"display()", "client: knows only thermometers"}},
          "A class does what you need but has other names, units or parameters, and you cannot or should not change it.",
          "If you can change the class and nobody else depends on it, change it. If the behaviour does not fit either, "
          "an adapter only hides the problem.",
          "For a single function a lambda is the adapter. A template needs no common base class; there a free function "
          "celsius(const OldSensor&) next to the others is enough.",
          "Bridge, Decorator, Proxy, Facade"},
         adapter::options(),
         adapter::run});

    lessons.push_back(
        {"bridge",
         "Bridge",
         "what is drawn and how it is drawn, each in its own family of classes",
         {"What something is and how it is done are kept in two separate hierarchies, and an object of the first one "
          "refers to one of the second.",
          "Two shapes and two ways of drawing lead to four classes: TextRectangle, SvgRectangle, TextLine, SvgLine. With "
          "a third way there are six, and so on.",
          {{"Shape", "abstraction: has a target and may get another one"},
           {"Rectangle, Line", "refined abstractions: describe themselves with segments"},
           {"Target", "implementor: a few simple operations"},
           {"TextCanvas, SvgPicture", "concrete implementors"}},
          "Two properties of a thing change independently of each other, or the way it is done should be exchangeable at "
          "run time or hidden from the users of a library.",
          "With only one implementation the second hierarchy is empty words. The operations of the implementor have to "
          "suit all sides; if they do not, the bridge becomes a bottleneck.",
          "A function template draw(shape, target) joins both sides when the program is compiled. A pointer to a hidden "
          "class (pimpl) is a bridge with one implementation, used to keep a header stable.",
          "Adapter, Abstract Factory, Strategy"},
         bridge::options(),
         bridge::run});

    lessons.push_back(
        {"composite",
         "Composite",
         "single things and groups of them are used in the same way",
         {"Objects form a tree of parts and groups, and whoever uses the tree does not have to distinguish them.",
          "The function that adds the hours asks for each entry of the plan whether it is a task, a list of tasks or a "
          "list of lists. Somewhere this question is forgotten, and a part of the plan is missing in the sum.",
          {{"Activity", "component: name, work, duration, and the steps it consists of"},
           {"Task", "leaf: has hours and refuses steps"},
           {"Stage", "composite: owns its steps, which are done in turn or at once"},
           {"walk()", "client: goes through a whole plan without asking what is a stage"}},
          "Things contain things of the same kind to any depth: folders, windows, plans, companies.",
          "If the depth is fixed, a vector in a struct is clearer. If single things and groups have little in common, a "
          "shared interface consists mainly of functions that fail.",
          "A struct with a name and a std::vector of itself is often enough. A std::variant of leaf and group makes the "
          "difference visible to the compiler. std::unique_ptr shows that the group owns what is in it.",
          "Iterator, Visitor, Decorator"},
         composite::options(),
         composite::run});

    lessons.push_back(
        {"decorator",
         "Decorator",
         "adds abilities to single objects by wrapping them",
         {"An object is put around another one with the same interface and changes or adds something. Both look the "
          "same from outside, so this can be repeated as often and in any order one likes.",
          "One class for each combination: a gauge that rounds, one that smooths, one that smooths and then rounds, "
          "one that rounds first. Or one class with a switch for each of these, in an order that is fixed for ever.",
          {{"Series", "component: hands out readings one after the other"},
           {"Gauge", "concrete component: the readings as they were measured"},
           {"Stage", "decorator: is a series and has one inside"},
           {"Shift, Clamp, Smooth, Round, Changes", "concrete decorators"},
           {"all_of()", "client: does not know what is around the gauge"}},
          "Abilities are combined freely, for single objects and while the program runs, and the code that uses the "
          "objects should not notice it.",
          "With many layers it is hard to see where a wrong value comes from, and no compiler notices a wrong order. "
          "If the combination never changes, call functions one after another.",
          "For sequences C++20 has views: levels | std::views::transform(f) | std::views::filter(g), put together by "
          "the compiler. While the program runs, a std::function that calls another one is the smallest decorator.",
          "Composite, Strategy, Adapter, Proxy"},
         decorator::options(),
         decorator::run});

    lessons.push_back(
        {"facade",
         "Facade",
         "one simple function in front of several complicated parts",
         {"A single simple interface stands in front of a group of classes for those who only want the usual result.",
          "Everybody who wants a report has to know the reader, the checker, the calculator and two writers, and to call "
          "them in the right order. If one of these parts changes, all these places have to change with it.",
          {{"report()", "facade: one call from the lines to the report"},
           {"read_lines()", "part behind it, the reader: divides the text"},
           {"check_lines()", "the checker: names and values are possible"},
           {"summarize()", "the calculator: smallest, largest and mean value of each place"},
           {"as_text(), as_markdown()", "the writers"}},
          "A library has many parts but most users need the same path through them, or the parts should be exchangeable "
          "without all callers noticing it.",
          "If the facade gets a parameter for every property of its parts, it is one more part. Do not lock the parts "
          "away from those who need them.",
          "A facade needs no class: in C++ it is often a free function in a small header, as in this example. C++20 "
          "modules can export only the facade.",
          "Mediator, Adapter, Abstract Factory"},
         facade::options(),
         facade::run});

    lessons.push_back(
        {"flyweight",
         "Flyweight",
         "many equal objects share one",
         {"What is the same in very many objects is stored once and shared; what differs is handed over when it is "
          "needed.",
          "Each note of a melody has its own waveform with some thousand numbers, although only five of the fourteen "
          "notes are different.",
          {{"Note", "flyweight: pitch, length and waveform; is told its place when it is played"},
           {"NotePool", "flyweight factory: gives equal requests the same note"},
           {"Melody", "client: knows the places and stores a small number for each"}},
          "There are very many objects, most of them are equal except for a few values, and memory is measurably the "
          "problem.",
          "With few or small objects the pool costs more than it saves. Shared objects must not change, otherwise all "
          "users change with them; to change one place, it gets another object.",
          "A std::vector of small values with an index into a table, as here, often beats objects with pointers. The "
          "block patternkit/shared_store.hpp shares any values and releases unused ones.",
          "Composite, State, Singleton"},
         flyweight::options(),
         flyweight::run});

    lessons.push_back(
        {"proxy",
         "Proxy",
         "a stand-in that controls the way to another object",
         {"An object takes the place of another one with the same interface and decides when and whether the real one is "
          "used.",
          "Opening a book calculates all its tables, although only one value is wanted. Or every reader has to check "
          "whether a table has been calculated already.",
          {{"Table", "subject: the common interface"},
           {"CalculatedTable", "real subject: calculates all rows when it is created"},
           {"TableOnDemand", "virtual proxy: knows title and size, creates the table at the first use"},
           {"GuardedTable", "protection proxy: asks for a permission first"},
           {"Book", "client: has a proxy in the place of each table"}},
          "An object is expensive, far away or not for everybody, and the users should not have to think about it.",
          "The interface hides that a harmless call may take long or fail. If the caller should know that, say it in the "
          "type and return a std::optional or a std::future.",
          "std::shared_ptr is a proxy that counts its users. For creation at first use alone there is the block "
          "patternkit/lazy.hpp, also with several threads.",
          "Adapter, Decorator, Flyweight"},
         proxy::options(),
         proxy::run});

    return category;
}

}  // namespace patterns
