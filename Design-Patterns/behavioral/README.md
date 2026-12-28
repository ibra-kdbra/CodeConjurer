# Behavioral patterns

Who does what, who tells whom, and what happens when: eleven patterns about the work that objects share.

The explanations below are the output of `patterns show NAME`. Each pattern has a header with the classes that take part, a source file with the example, the stored output of the example in [expected](expected) and its tests in [tests](tests).

This folder can be built alone; the program then knows only these patterns:

```sh
cd behavioral
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The program is `build/bin/patterns`. The commands below are written as if this folder were in the path.

- [Chain of Responsibility](#chain-of-responsibility)
- [Command](#command)
- [Interpreter](#interpreter)
- [Iterator](#iterator)
- [Mediator](#mediator)
- [Memento](#memento)
- [Observer](#observer)
- [State](#state)
- [Strategy](#strategy)
- [Template Method](#template-method)
- [Visitor](#visitor)

## Chain of Responsibility

Expenses go from the team lead to the department head and to the director until somebody may approve them. If nobody may, the caller learns that.

Files: [chain_of_responsibility.hpp](chain_of_responsibility.hpp), [chain_of_responsibility.cpp](chain_of_responsibility.cpp), [test](tests/chain_of_responsibility_test.cpp), [output](expected/chain_of_responsibility.txt)

```console
$ patterns show chain-of-responsibility
Chain of Responsibility (behavioral)
The sender of a request does not know who will handle it; the possible handlers
stand in a chain and each one either handles the request or passes it on.

Without the pattern
  One function with a list of if and else knows every handler and every limit.
  Each new manager and each new kind of request changes that function, and all
  callers share it.

Who takes part
  Request   travels along the chain; new kinds are derived classes
  Approver  handler: decides or asks its successor; refuses a chain that would
            become a ring
  Manager   concrete handler: may approve up to a limit
  run()     client: talks to the first one only and looks at the answer

When to use it
  Several objects could take a request and the right one is only known at run
  time, or the order of the handlers is configured: approvals, event handling in
  windows, filters of a server.

When not to use it
  If exactly one handler is known beforehand, call it. Do not use a chain if a
  request must never get lost and nobody checks the answer.

In modern C++
  A std::vector of std::function that return std::optional, and a loop that
  stops at the first answer. The chain is then data in one place, and it cannot
  become a ring.

Related: Command, Composite, Decorator
Source:  behavioral/chain_of_responsibility.hpp
         behavioral/chain_of_responsibility.cpp
Try it:  patterns run chain-of-responsibility
```

To try:

```console
$ patterns run chain --amount 100 --amount 101 --amount 10001
100: approved by the team lead
101: approved by the department head
10001: nobody may approve this
```

## Command

The seating plan of a table: guests take, leave and swap seats, and a party is seated as a whole or not at all. The commands come from a file or, with `-`, from the standard input.

Files: [command.hpp](command.hpp), [command.cpp](command.cpp), [test](tests/command_test.cpp), [output](expected/command.txt)

```console
$ patterns show command
Command (behavioral)
A change becomes an object with the functions execute and undo. It can be kept,
combined with others, done later, taken back and done again.

Without the pattern
  The planner calls the functions of the seating plan directly. To take
  something back it would need a copy of the whole plan for each step, or it
  would have to know the opposite of every kind of change.

Who takes part
  Command           command: does something and can take it back
  Seat, Free, Swap  concrete commands: remember what undo needs
  Party             macro command: several commands as one step, all or nothing
  Planner           invoker: executes and keeps commands without knowing them
  SeatingPlan       receiver: does the real work
  run_script()      client: creates a command for each line

When to use it
  You need undo and redo, a list of things to do later, a log of what was done,
  or steps that only make sense together.

When not to use it
  An action that is called at once and never taken back needs no class. If the
  state is small, keeping copies of it is simpler than an undo for every action.

In modern C++
  Without undo a lambda in a std::function is a complete command, with undo a
  pair of them. The block patternkit/history.hpp accepts both classes and
  lambdas.

Related: Memento, Composite, Chain of Responsibility
Source:  behavioral/command.hpp
         behavioral/command.cpp
Try it:  patterns run command
```

To try:

```console
$ printf 'seat 1 Anna\nparty\nswap 1 4\nseat 1 Ben\nseat 2 Clara\nend\nshow\nundo\nshow\n' | patterns run command --script -
1 Ben, 2 Clara, 4 Anna
1 Anna
$ printf 'seat 1 Anna\nparty\nseat 2 Ben\nseat 1 Clara\nend\n' | patterns run command --script -
patterns: line 5: seat 1 is taken by "Anna"
```

## Interpreter

Throws of dice as they are written in rules of games, such as `best 3 of 4d6 + 1`. They are not thrown but calculated: how many of all possible throws lead to each result.

Files: [interpreter.hpp](interpreter.hpp), [interpreter.cpp](interpreter.cpp), [test](tests/interpreter_test.cpp), [output](expected/interpreter.txt)

```console
$ patterns show interpreter
Interpreter (behavioral)
Each rule of a small language becomes a class. A sentence becomes a tree of
objects, and each object evaluates its own part.

Without the pattern
  Every throw of dice is a function in the program, and a new one means a new
  version. Or one large function works through the text sign by sign, and nobody
  dares to add "best 3 of 4d6" to it.

Who takes part
  Expression                abstract expression: can be evaluated
  Number, Dice, Name        terminal expressions: the leaves of the tree
  Selection, Multiple, Sum  nonterminal expressions: put the results of their
                            parts together
  Context                   context: the meaning of the names and the work that
                            is left
  parse()                   builds the tree; not a part of the pattern, but it
                            needs one

When to use it
  Users write small formulas, filters or rules that are evaluated more than once
  or in different contexts, and the grammar has few rules.

When not to use it
  With many rules there are too many classes; use a generator for parsers or an
  existing language. If each sentence is evaluated only once, the parser can
  calculate the result itself, without a tree.

In modern C++
  A std::variant for the kinds of nodes with one std::visit for each thing that
  you want to know; then new questions are easy to add and new rules are not. Or
  the parser returns lambdas that call each other.

Related: Composite, Visitor, Flyweight
Source:  behavioral/interpreter.hpp
         behavioral/interpreter.cpp
Try it:  patterns run interpreter
```

To try:

```console
$ patterns run interpreter --throw 'best 3 of 4d6' --at-least 15
best 3 of 4d6
  lowest 3, highest 18, mean 12.2446 (15869/1296)
  at least 15: 300 of 1296, 23.15 %
$ patterns run interpreter --let hit='1d20 + 5' --throw hit --throw '2 * (hit - 10)' --at-least 18
hit
  lowest 6, highest 25, mean 15.5000 (31/2)
  at least 18: 8 of 20, 40.00 %
2 * (hit - 10)
  lowest -8, highest 30, mean 11
  at least 18: 7 of 20, 35.00 %
$ patterns run interpreter --throw '3 * 1d4 - 1d2' --list
3 * 1d4 - 1d2
  lowest 1, highest 11, mean 6
   1  1 of 8   12.50 %
   2  1 of 8   12.50 %
   4  1 of 8   12.50 %
   5  1 of 8   12.50 %
   7  1 of 8   12.50 %
   8  1 of 8   12.50 %
  10  1 of 8   12.50 %
  11  1 of 8   12.50 %
$ patterns run interpreter --throw '2d6 + (1d4 - 1'
patterns: in "2d6 + (1d4 - 1", position 15: the bracket from position 7 is not closed
```

## Iterator

Two collections and seven ways through them: external iteration (the caller asks for the next element) forward, backward and with a filter; a tree in depth-first and breadth-first order; internal iteration (the caller hands over an action), which the action can stop.

Files: [iterator.hpp](iterator.hpp), [iterator.cpp](iterator.cpp), [test](tests/iterator_test.cpp), [output](expected/iterator.txt)

```console
$ patterns show iterator
Iterator (behavioral)
A loop asks a small object for the next element. Only this object knows whether
the elements lie in a row or hang in a tree.

Without the pattern
  Every loop knows that the songs are in a vector and the folders in a tree.
  Another container or another order means changing all loops, and two walks at
  the same time get into each other's way.

Who takes part
  Playlist, Folder    aggregates: contain the elements
  Playlist::Iterator  concrete iterator: external, forward and backward
  Filtered, Walk      ranges with their own iterators: a filter, a tree in two
                      orders
  visit()             internal iterator: takes an action that may stop the walk

When to use it
  You write a container or a new order of walking through one, or an algorithm
  should work with several kinds of collections.

When not to use it
  Do not write an iterator for a class that only wraps a standard container:
  return its begin() and end(), unless it should do more. That of Playlist
  refuses to leave the list and stays valid when the list grows. A rare walk
  through a tree is simpler as a function that takes an action.

In modern C++
  The standard library is built on this pattern: range for, algorithms,
  std::reverse_iterator. C++20 brings std::views::filter and std::views::take;
  C++23 brings std::generator, which saves the bookkeeping of Walk.

Related: Composite, Visitor, Factory Method
Source:  behavioral/iterator.hpp
         behavioral/iterator.cpp
Try it:  patterns run iterator
```

To try:

```console
$ patterns run iterator --longer-than 3 --first 0
forward: Rain (3) Harbour (6) Lanterns (4) Night train (8) Coffee (2)
backward: Coffee (2) Night train (8) Lanterns (4) Harbour (6) Rain (3)
filtered: Harbour (6) Lanterns (4) Night train (8)
counted by std::count_if: 3
depth first: music jazz trio big-band folk dances
breadth first: music jazz folk trio big-band dances
internal: Rain Harbour Lanterns - stopped by the action
the first ones: - 0 visited
```

## Mediator

The appliances of a house share one connection. Each one only tells the house that its switch was turned; the house decides who runs and who has to wait.

Files: [mediator.hpp](mediator.hpp), [mediator.cpp](mediator.cpp), [test](tests/mediator_test.cpp), [output](expected/mediator.txt)

```console
$ patterns show mediator
Mediator (behavioral)
One object holds the rules for how a group of objects works together, so that
these objects do not have to know each other.

Without the pattern
  The oven stops the car, the car asks the boiler, the boiler asks the kettle.
  Each appliance knows the limit and all the others, a new one means changing
  them all, and nobody finds the rules.

Who takes part
  PowerControl  mediator: the interface to which a turned switch is reported
  House         concrete mediator: owns the appliances and knows all rules
  Appliance     colleague: knows its own state and the mediator

When to use it
  Many objects influence each other, and the rules for it change together:
  machines that share something scarce, trains at a junction, the turns of a
  game.

When not to use it
  With two objects a direct call is easier to follow. A mediator that learns
  more and more becomes the largest class of the program; split it by subject
  before that happens.

In modern C++
  A std::function or a signal in each appliance, connected by the house,
  replaces the interface PowerControl; the house with the rules remains. See the
  block patternkit/signal.hpp.

Related: Observer, Facade
Source:  behavioral/mediator.hpp
         behavioral/mediator.cpp
Try it:  patterns run mediator
```

To try:

```console
$ patterns run mediator --limit 5000 --switch 'car on, kettle on, kettle off' --trace
~ the oven is created
~ the kettle is created
~ the car is created
~ the boiler is created
limit 5000 W
oven    2500 W
kettle  2000 W
car     3500 W, can wait
boiler  2000 W, can wait

              used  oven    kettle  car     boiler
~ the car reports that it was switched on
~   the car runs
car on        3500  -       -       runs    -
~ the kettle reports that it was switched on
~   the house lets the car wait
~   the car stops
~   the kettle runs
kettle on     2000  -       runs    waits   -
~ the kettle reports that it was switched off
~   the kettle stops
~   the car runs
kettle off    3500  -       -       runs    -
~ the oven is destroyed
~ the kettle is destroyed
~ the car is destroyed
~ the boiler is destroyed
```

## Memento

A player in a game saves his state and comes back to it. The list of saved states has a limit.

Files: [memento.hpp](memento.hpp), [memento.cpp](memento.cpp), [test](tests/memento_test.cpp), [output](expected/memento.txt)

```console
$ patterns show memento
Memento (behavioral)
An object gives away its state as a sealed parcel and can later be set back to
it; nobody else can look inside.

Without the pattern
  To save a player, all of his data get public functions for reading and
  writing. Then everybody uses them, and a new item in the bag means changing
  the code that saves.

Who takes part
  Player         originator: creates parcels and is the only one who can open
                 them
  Player::Saved  memento: all members private, only Player is a friend
  SaveList       caretaker: keeps parcels under names, with a limit

When to use it
  You need to go back to an earlier state and the state is small, or the undo of
  single actions would be too complicated.

When not to use it
  If the state is large and changes are small, commands with undo need less
  memory. If the state is a plain struct without rules, copy the struct.

In modern C++
  Value types make this easy: a private nested struct that is copied. For parts
  that are shared and never changed, a std::shared_ptr<const T> makes the copies
  cheap.

Related: Command, Prototype, State
Source:  behavioral/memento.hpp
         behavioral/memento.cpp
Try it:  patterns run memento
```

To try:

```console
$ patterns run memento --restore start
saved as start; kept: start
at the bridge: at (3, 1), 10 points, bag: rope
saved as bridge; kept: start, bridge
in the cave: at (5, -3), 35 points, bag: rope, lamp
saved as cave; kept: bridge, cave
a bat steals the bag: at (5, -3), 0 points, bag: empty
patterns: no saved state is called "start"; known are bridge, cave
$ patterns run memento --restore start --limit 3 | tail -n 1
restored again: at (0, 0), 0 points, bag: empty
```

## Observer

The shelf of a shop, from which pieces are sold and to which new ones are delivered. A display, a buyer and a ledger want to know about it. The buyer orders when too few pieces are left; it logs off while it is told of that and logs on again when the delivery comes, so it does not order twice.

Files: [observer.hpp](observer.hpp), [observer.cpp](observer.cpp), [test](tests/observer_test.cpp), [output](expected/observer.txt)

```console
$ patterns show observer
Observer (behavioral)
An object keeps a list of others that want to know about its changes and informs
all of them, without knowing what they do.

Without the pattern
  The shelf itself writes on the display, orders new goods and keeps the books.
  Each further wish changes the shelf, and it cannot be tested without a buyer
  who really orders something.

Who takes part
  Shelf     subject: log_on(), log_off(), and book() for sales and deliveries
  Listener  observer: booked() tells it of the change; logs off at the end of
            its life
  Display   concrete observer: shows the new stock
  Buyer     concrete observer: orders, and logs off until the delivery comes
  Ledger    concrete observer: adds up

When to use it
  A change in one place has consequences in others, and their number and kind
  are not known beforehand.

When not to use it
  Observers that change the subject while it informs them make the order of the
  news a riddle; the shelf refuses that. If there is always exactly one
  receiver, call it.

In modern C++
  A list of std::function instead of a base class. The difficult part remains
  the same: logging on and off during the news, and the end of either side.
  patternkit/signal.hpp solves it for any arguments.

Related: Mediator, State, Singleton
Source:  behavioral/observer.hpp
         behavioral/observer.cpp
Try it:  patterns run observer
```

To try:

```console
$ patterns run observer --stock 6 --book -2,-1,+20 --minimum 5
stock 4
order 16, fewer than 5 are left
stock 3
stock 23
3 bookings: 3 sold, 20 delivered
$ patterns run observer --stock 3 --book -4; echo "status $?"
patterns: only 3 pieces on the shelf; a booking of -4 is not possible
status 1
```

## State

A turnstile with three states and four events. Every one of the twelve pairs has an answer.

Files: [state.hpp](state.hpp), [state.cpp](state.cpp), [test](tests/state_test.cpp), [output](expected/state.txt)

```console
$ patterns show state
State (behavioral)
The behaviour that depends on the state of an object moves into one class for
each state; the object passes its events on to the present one.

Without the pattern
  Every function of the turnstile contains the same switch over the states. A
  new state has to be added in all of them, and a forgotten case is noticed when
  somebody is stuck.

Who takes part
  Turnstile                     context: has a present state and gives it every
                                event
  State                         state: one pure virtual function for each event
  Locked, Unlocked, OutOfOrder  concrete states: answer with the next state

When to use it
  An object has several states with clearly different behaviour, and the rules
  for the changes are worth reading in one place each.

When not to use it
  For two states a bool is enough. If the states differ only in where the events
  lead, a table is shorter than classes.

In modern C++
  An enum class with a table of transitions, as in patternkit/state_machine.hpp,
  which can be checked for gaps; or a std::variant of states if each state has
  data of its own.

Related: Strategy, Flyweight, Singleton
Source:  behavioral/state.hpp
         behavioral/state.cpp
Try it:  patterns run state
```

To try:

```console
$ patterns run state --events coin,push,push
start: locked
coin     locked -> unlocked: the arm is released
push     unlocked -> locked: one person passes
push     stays locked: the bell rings
$ patterns run state --events coin,jump
patterns: unknown event "jump"; known are coin, push, failure, repair
```

## Strategy

A cash desk has to give change, and three rules choose the coins from its till: always the largest coin that fits, as few coins as possible, as many as possible.

Files: [strategy.hpp](strategy.hpp), [strategy.cpp](strategy.cpp), [test](tests/strategy_test.cpp), [output](expected/strategy.txt)

```console
$ patterns show strategy
Strategy (behavioral)
Algorithms for the same task get a common interface, so that the one who uses
them can be given any of them.

Without the pattern
  The function that gives change contains all rules for choosing coins and a
  parameter that selects one. Nobody can add a rule without changing it, and
  none can be tested alone.

Who takes part
  ChangeRule              strategy: chooses coins from a till
  LargestFirst            concrete strategy "greedy": quick, but not always
                          good. With 4x1,3x2 in the till it finds no way to pay
                          6, although 3 3 is possible
  FewestCoins, MostCoins  concrete strategies that compare all ways and can say
                          that there is none
  CashDesk                context: pays with the rule that it was given

When to use it
  There are several ways to do the same thing, with different advantages, and
  the choice depends on the user, the data or the test.

When not to use it
  If only one way exists, an interface for it is guesswork. If the ways need
  different information, a common interface becomes a compromise that fits
  nobody.

In modern C++
  A parameter of the type std::function, or a template parameter if the choice
  is known when the program is compiled; std::sort takes its comparison like
  that. A class helps if a strategy has a name and settings.

Related: State, Template Method, Decorator
Source:  behavioral/strategy.hpp
         behavioral/strategy.cpp
Try it:  patterns run strategy
```

To try:

```console
$ patterns run strategy --till 4x1,3x2
greedy finds no way
fewest  3 3          2 coins
most    3 3          2 coins
$ patterns run strategy --amount 30 --till 25x1,10x3,1x40 --strategy fewest
fewest  10 10 10     3 coins
$ patterns run strategy --amount 7 --till 4x2,2x9
greedy finds no way
fewest proves that it is impossible
most proves that it is impossible
```

## Template Method

The same report as a text for people and as CSV.

Files: [template_method.hpp](template_method.hpp), [template_method.cpp](template_method.cpp), [test](tests/template_method_test.cpp), [output](expected/template_method.txt)

```console
$ patterns show template-method
Template Method (behavioral)
A base class writes down the steps of a procedure in their order; derived
classes define the steps, but cannot change the order.

Without the pattern
  The text report and the CSV report are two copies of the same loop. A
  correction in one of them, such as closing after an error, is forgotten in the
  other.

Who takes part
  Report                 abstract class: write() is the template method and not
                         virtual
  heading, row, total    steps that each format has to define
  open, close            hooks: steps that a format may leave empty
  TextReport, CsvReport  concrete classes

When to use it
  Several procedures have the same frame, and the frame contains something that
  must not be forgotten: a closing step, a check, a lock.

When not to use it
  If the steps should be combined freely or exchanged at run time, inheritance
  is too rigid. With many steps nobody knows any more which ones have to be
  defined.

In modern C++
  A function that takes the steps as lambdas or as a struct of functions. For a
  closing step alone, an object whose destructor does it.

Related: Strategy, Factory Method, Builder
Source:  behavioral/template_method.hpp
         behavioral/template_method.cpp
Try it:  patterns run template-method
```

To try:

```console
$ patterns run template-method --format csv --row 'nails, long=12' --row 'glue "strong"=3'
name,amount
"nails, long",12
"glue ""strong""",3
total,15
```

## Visitor

Area, bounds and an SVG picture of the same shapes, once with double dispatch and once with `std::variant`.

Files: [visitor.hpp](visitor.hpp), [visitor.cpp](visitor.cpp), [test](tests/visitor_test.cpp), [output](expected/visitor.txt)

```console
$ patterns show visitor
Visitor (behavioral)
A computation over objects of several classes is put into a class of its own,
with one function for each of their types.

Without the pattern
  Area, bounds and drawing are functions of every shape. Each new computation
  changes all shapes, and the shapes know about SVG although they are only
  geometry.

Who takes part
  Shape                       element: accept() calls back the function for its
                              own type
  Circle, Box, Group          concrete elements
  ShapeVisitor                visitor: one pure virtual function for each
                              element
  AreaVisitor, BoundsVisitor  concrete visitors, also SvgVisitor
  ShapeData                   the same shapes as a std::variant

When to use it
  The set of types is stable but new computations are added often: syntax trees,
  documents, shapes.

When not to use it
  If new types are added more often than computations, a visitor hurts: every
  visitor has to change. Then virtual functions in the types are right.

In modern C++
  std::variant with std::visit. The types need no common base class and no
  accept(), the result is simply returned, and a forgotten type is still an
  error of the compiler. The example shows both.

Related: Composite, Iterator, Interpreter
Source:  behavioral/visitor.hpp
         behavioral/visitor.cpp
Try it:  patterns run visitor
```

To try:

```console
$ patterns run visitor --radius 1 | head -n 3
double dispatch: area 29.64, bounds (0, 0) to (10, 8)
std::variant:    area 29.64, bounds (0, 0) to (10, 8)
svg, the same from both: yes
```
