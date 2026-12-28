// The explanations of the behavioral patterns. The README of this folder shows the same texts; a test compares them.

#include "lessons.hpp"

#include "chain_of_responsibility.hpp"
#include "command.hpp"
#include "interpreter.hpp"
#include "iterator.hpp"
#include "mediator.hpp"
#include "memento.hpp"
#include "observer.hpp"
#include "state.hpp"
#include "strategy.hpp"
#include "template_method.hpp"
#include "visitor.hpp"

namespace patterns {

Category behavioral_lessons() {
    Category category{"behavioral", {}};
    std::vector<Lesson>& lessons = category.lessons;

    lessons.push_back(
        {"chain-of-responsibility",
         "Chain of Responsibility",
         "a request goes from one handler to the next until one takes it",
         {"The sender of a request does not know who will handle it; the possible handlers stand in a chain and each one "
          "either handles the request or passes it on.",
          "One function with a list of if and else knows every handler and every limit. Each new manager and each new "
          "kind of request changes that function, and all callers share it.",
          {{"Request", "travels along the chain; new kinds are derived classes"},
           {"Approver", "handler: decides or asks its successor; refuses a chain that would become a ring"},
           {"Manager", "concrete handler: may approve up to a limit"},
           {"run()", "client: talks to the first one only and looks at the answer"}},
          "Several objects could take a request and the right one is only known at run time, or the order of the "
          "handlers is configured: approvals, event handling in windows, filters of a server.",
          "If exactly one handler is known beforehand, call it. Do not use a chain if a request must never get lost and "
          "nobody checks the answer.",
          "A std::vector of std::function that return std::optional, and a loop that stops at the first answer. The "
          "chain is then data in one place, and it cannot become a ring.",
          "Command, Composite, Decorator"},
         chain_of_responsibility::options(),
         chain_of_responsibility::run});

    lessons.push_back(
        {"command",
         "Command",
         "a change is an object that can be kept, combined and undone",
         {"A change becomes an object with the functions execute and undo. It can be kept, combined with others, done "
          "later, taken back and done again.",
          "The planner calls the functions of the seating plan directly. To take something back it would need a copy "
          "of the whole plan for each step, or it would have to know the opposite of every kind of change.",
          {{"Command", "command: does something and can take it back"},
           {"Seat, Free, Swap", "concrete commands: remember what undo needs"},
           {"Party", "macro command: several commands as one step, all or nothing"},
           {"Planner", "invoker: executes and keeps commands without knowing them"},
           {"SeatingPlan", "receiver: does the real work"},
           {"run_script()", "client: creates a command for each line"}},
          "You need undo and redo, a list of things to do later, a log of what was done, or steps that only make sense "
          "together.",
          "An action that is called at once and never taken back needs no class. If the state is small, keeping copies "
          "of it is simpler than an undo for every action.",
          "Without undo a lambda in a std::function is a complete command, with undo a pair of them. The block "
          "patternkit/history.hpp accepts both classes and lambdas.",
          "Memento, Composite, Chain of Responsibility"},
         command::options(),
         command::run});

    lessons.push_back(
        {"interpreter",
         "Interpreter",
         "each rule of a small language is a class, a sentence is a tree",
         {"Each rule of a small language becomes a class. A sentence becomes a tree of objects, and each object "
          "evaluates its own part.",
          "Every throw of dice is a function in the program, and a new one means a new version. Or one large function "
          "works through the text sign by sign, and nobody dares to add \"best 3 of 4d6\" to it.",
          {{"Expression", "abstract expression: can be evaluated"},
           {"Number, Dice, Name", "terminal expressions: the leaves of the tree"},
           {"Selection, Multiple, Sum", "nonterminal expressions: put the results of their parts together"},
           {"Context", "context: the meaning of the names and the work that is left"},
           {"parse()", "builds the tree; not a part of the pattern, but it needs one"}},
          "Users write small formulas, filters or rules that are evaluated more than once or in different contexts, "
          "and the grammar has few rules.",
          "With many rules there are too many classes; use a generator for parsers or an existing language. If each "
          "sentence is evaluated only once, the parser can calculate the result itself, without a tree.",
          "A std::variant for the kinds of nodes with one std::visit for each thing that you want to know; then new "
          "questions are easy to add and new rules are not. Or the parser returns lambdas that call each other.",
          "Composite, Visitor, Flyweight"},
         interpreter::options(),
         interpreter::run});

    lessons.push_back(
        {"iterator",
         "Iterator",
         "walks through a collection without knowing how it is stored",
         {"A loop asks a small object for the next element. Only this object knows whether the elements lie in a row or "
          "hang in a tree.",
          "Every loop knows that the songs are in a vector and the folders in a tree. Another container or another "
          "order means changing all loops, and two walks at the same time get into each other's way.",
          {{"Playlist, Folder", "aggregates: contain the elements"},
           {"Playlist::Iterator", "concrete iterator: external, forward and backward"},
           {"Filtered, Walk", "ranges with their own iterators: a filter, a tree in two orders"},
           {"visit()", "internal iterator: takes an action that may stop the walk"}},
          "You write a container or a new order of walking through one, or an algorithm should work with several "
          "kinds of collections.",
          "Do not write an iterator for a class that only wraps a standard container: return its begin() and end(), "
          "unless it should do more. That of Playlist refuses to leave the list and stays valid when the list grows. "
          "A rare walk through a tree is simpler as a function that takes an action.",
          "The standard library is built on this pattern: range for, algorithms, std::reverse_iterator. C++20 brings "
          "std::views::filter and std::views::take; C++23 brings std::generator, which saves the bookkeeping of Walk.",
          "Composite, Visitor, Factory Method"},
         iterator::options(),
         iterator::run});

    lessons.push_back(
        {"mediator",
         "Mediator",
         "objects that depend on each other only talk to one in the middle",
         {"One object holds the rules for how a group of objects works together, so that these objects do not have to "
          "know each other.",
          "The oven stops the car, the car asks the boiler, the boiler asks the kettle. Each appliance knows the limit "
          "and all the others, a new one means changing them all, and nobody finds the rules.",
          {{"PowerControl", "mediator: the interface to which a turned switch is reported"},
           {"House", "concrete mediator: owns the appliances and knows all rules"},
           {"Appliance", "colleague: knows its own state and the mediator"}},
          "Many objects influence each other, and the rules for it change together: machines that share something "
          "scarce, trains at a junction, the turns of a game.",
          "With two objects a direct call is easier to follow. A mediator that learns more and more becomes the "
          "largest class of the program; split it by subject before that happens.",
          "A std::function or a signal in each appliance, connected by the house, replaces the interface PowerControl; "
          "the house with the rules remains. See the block patternkit/signal.hpp.",
          "Observer, Facade"},
         mediator::options(),
         mediator::run});

    lessons.push_back(
        {"memento",
         "Memento",
         "saves the state of an object without showing what is in it",
         {"An object gives away its state as a sealed parcel and can later be set back to it; nobody else can look "
          "inside.",
          "To save a player, all of his data get public functions for reading and writing. Then everybody uses them, "
          "and a new item in the bag means changing the code that saves.",
          {{"Player", "originator: creates parcels and is the only one who can open them"},
           {"Player::Saved", "memento: all members private, only Player is a friend"},
           {"SaveList", "caretaker: keeps parcels under names, with a limit"}},
          "You need to go back to an earlier state and the state is small, or the undo of single actions would be too "
          "complicated.",
          "If the state is large and changes are small, commands with undo need less memory. If the state is a plain "
          "struct without rules, copy the struct.",
          "Value types make this easy: a private nested struct that is copied. For parts that are shared and never "
          "changed, a std::shared_ptr<const T> makes the copies cheap.",
          "Command, Prototype, State"},
         memento::options(),
         memento::run});

    lessons.push_back(
        {"observer",
         "Observer",
         "tells everybody who is interested that something has changed",
         {"An object keeps a list of others that want to know about its changes and informs all of them, without "
          "knowing what they do.",
          "The shelf itself writes on the display, orders new goods and keeps the books. Each further wish changes the "
          "shelf, and it cannot be tested without a buyer who really orders something.",
          {{"Shelf", "subject: log_on(), log_off(), and book() for sales and deliveries"},
           {"Listener", "observer: booked() tells it of the change; logs off at the end of its life"},
           {"Display", "concrete observer: shows the new stock"},
           {"Buyer", "concrete observer: orders, and logs off until the delivery comes"},
           {"Ledger", "concrete observer: adds up"}},
          "A change in one place has consequences in others, and their number and kind are not known beforehand.",
          "Observers that change the subject while it informs them make the order of the news a riddle; the shelf "
          "refuses that. If there is always exactly one receiver, call it.",
          "A list of std::function instead of a base class. The difficult part remains the same: logging on and off "
          "during the news, and the end of either side. patternkit/signal.hpp solves it for any arguments.",
          "Mediator, State, Singleton"},
         observer::options(),
         observer::run});

    lessons.push_back(
        {"state",
         "State",
         "an object behaves differently in each state, one class for each",
         {"The behaviour that depends on the state of an object moves into one class for each state; the object passes "
          "its events on to the present one.",
          "Every function of the turnstile contains the same switch over the states. A new state has to be added in "
          "all of them, and a forgotten case is noticed when somebody is stuck.",
          {{"Turnstile", "context: has a present state and gives it every event"},
           {"State", "state: one pure virtual function for each event"},
           {"Locked, Unlocked, OutOfOrder", "concrete states: answer with the next state"}},
          "An object has several states with clearly different behaviour, and the rules for the changes are worth "
          "reading in one place each.",
          "For two states a bool is enough. If the states differ only in where the events lead, a table is shorter "
          "than classes.",
          "An enum class with a table of transitions, as in patternkit/state_machine.hpp, which can be checked for "
          "gaps; or a std::variant of states if each state has data of its own.",
          "Strategy, Flyweight, Singleton"},
         state::options(),
         state::run});

    lessons.push_back(
        {"strategy",
         "Strategy",
         "one of several algorithms is chosen and handed over",
         {"Algorithms for the same task get a common interface, so that the one who uses them can be given any of them.",
          "The function that gives change contains all rules for choosing coins and a parameter that selects one. "
          "Nobody can add a rule without changing it, and none can be tested alone.",
          {{"ChangeRule", "strategy: chooses coins from a till"},
           {"LargestFirst", "concrete strategy \"greedy\": quick, but not always good. With 4x1,3x2 in the till it finds "
            "no way to pay 6, although 3 3 is possible"},
           {"FewestCoins, MostCoins", "concrete strategies that compare all ways and can say that there is none"},
           {"CashDesk", "context: pays with the rule that it was given"}},
          "There are several ways to do the same thing, with different advantages, and the choice depends on the user, the "
          "data or the test.",
          "If only one way exists, an interface for it is guesswork. If the ways need different information, a common "
          "interface becomes a compromise that fits nobody.",
          "A parameter of the type std::function, or a template parameter if the choice is known when the program is "
          "compiled; std::sort takes its comparison like that. A class helps if a strategy has a name and settings.",
          "State, Template Method, Decorator"},
         strategy::options(),
         strategy::run});

    lessons.push_back(
        {"template-method",
         "Template Method",
         "the order of the steps is fixed, derived classes fill them in",
         {"A base class writes down the steps of a procedure in their order; derived classes define the steps, but "
          "cannot change the order.",
          "The text report and the CSV report are two copies of the same loop. A correction in one of them, such as "
          "closing after an error, is forgotten in the other.",
          {{"Report", "abstract class: write() is the template method and not virtual"},
           {"heading, row, total", "steps that each format has to define"},
           {"open, close", "hooks: steps that a format may leave empty"},
           {"TextReport, CsvReport", "concrete classes"}},
          "Several procedures have the same frame, and the frame contains something that must not be forgotten: a "
          "closing step, a check, a lock.",
          "If the steps should be combined freely or exchanged at run time, inheritance is too rigid. With many steps "
          "nobody knows any more which ones have to be defined.",
          "A function that takes the steps as lambdas or as a struct of functions. For a closing step alone, an object "
          "whose destructor does it.",
          "Strategy, Factory Method, Builder"},
         template_method::options(),
         template_method::run});

    lessons.push_back(
        {"visitor",
         "Visitor",
         "adds computations to a fixed set of classes from outside",
         {"A computation over objects of several classes is put into a class of its own, with one function for each of "
          "their types.",
          "Area, bounds and drawing are functions of every shape. Each new computation changes all shapes, and the "
          "shapes know about SVG although they are only geometry.",
          {{"Shape", "element: accept() calls back the function for its own type"},
           {"Circle, Box, Group", "concrete elements"},
           {"ShapeVisitor", "visitor: one pure virtual function for each element"},
           {"AreaVisitor, BoundsVisitor", "concrete visitors, also SvgVisitor"},
           {"ShapeData", "the same shapes as a std::variant"}},
          "The set of types is stable but new computations are added often: syntax trees, documents, shapes.",
          "If new types are added more often than computations, a visitor hurts: every visitor has to change. Then "
          "virtual functions in the types are right.",
          "std::variant with std::visit. The types need no common base class and no accept(), the result is simply "
          "returned, and a forgotten type is still an error of the compiler. The example shows both.",
          "Composite, Iterator, Interpreter"},
         visitor::options(),
         visitor::run});

    return category;
}

}  // namespace patterns
