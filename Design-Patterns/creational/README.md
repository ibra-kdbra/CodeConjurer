# Creational patterns

Who creates an object, and which one. All examples but the last one have the same scene, a train with an engine, wagons and couplings, so that only the way of creating differs. The train itself is in [train.hpp](train.hpp).

The explanations below are the output of `patterns show NAME`. Each pattern has a header with the classes that take part, a source file with the example, the stored output of the example in [expected](expected) and its tests in [tests](tests).

This folder can be built alone; the program then knows only these patterns:

```sh
cd creational
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The program is `build/bin/patterns`. The commands below are written as if this folder were in the path.

- [Abstract Factory](#abstract-factory)
- [Builder](#builder)
- [Factory Method](#factory-method)
- [Prototype](#prototype)
- [Singleton](#singleton)

## Abstract Factory

Three works build engines, wagons and couplings, for fast trains, for goods and for a park. A coupling holds only vehicles from the same works; the last lines of the output show what happens if the parts are mixed by hand.

Files: [abstract_factory.hpp](abstract_factory.hpp), [abstract_factory.cpp](abstract_factory.cpp), [test](tests/abstract_factory_test.cpp), [output](expected/abstract_factory.txt)

```console
$ patterns show abstract-factory
Abstract Factory (creational)
An object creates all parts of a family; whoever uses it gets parts that fit
together and does not learn their classes.

Without the pattern
  The code that puts a train together chooses each engine, wagon and coupling by
  itself. One wrong choice, and two vehicles cannot be coupled; this is noticed
  only when the train is put together.

Who takes part
  Works                               abstract factory: one function for each
                                      kind of part
  ExpressWorks, GoodsWorks, ToyWorks  concrete factories: one for each family
  Engine, Wagon, Coupling             abstract products
  Coach, Tub, GoodsWagon              some of the concrete products; those of
                                      express and toy are hidden in the source
                                      file
  assemble()                          client: knows only the abstract types

When to use it
  A program has several families of parts that must not be mixed, such as the
  drivers of different databases or the controls of different operating systems.

When not to use it
  With one family there is nothing to choose. If new kinds of parts are added
  often, every factory has to change each time.

In modern C++
  A struct of std::function, one for each part, can be put together at run time.
  If the family is known when the program is compiled, a template parameter with
  the types of the parts needs no virtual call.

Related: Factory Method, Prototype, Singleton
Source:  creational/abstract_factory.hpp
         creational/abstract_factory.cpp
Try it:  patterns run abstract-factory
```

To try:

```console
$ patterns run abstract-factory --family express
express: 3 vehicles, 72 m, 176 t
  .-----.  .-------.  .-------.
 /  0   |  |:  1  :|  |:  2  :|
<-------'=='-------'=='-------'
  oo oo      oo oo      oo oo
$ patterns run abstract-factory --family wood
patterns: unknown family "wood"; known are express, goods, toy
```

## Builder

One list of vehicles, two builders: one puts a train together, the other one only writes its brake sheet.

Files: [builder.hpp](builder.hpp), [builder.cpp](builder.cpp), [test](tests/builder_test.cpp), [output](expected/builder.txt)

```console
$ patterns show builder
Builder (creational)
One function goes through the vehicles and says what comes next. What is made of
it, a train or only a sheet of figures, is decided by the object that it talks
to.

Without the pattern
  The function that reads the list of vehicles creates engine and wagons itself.
  For a brake sheet without a train, all of it has to be written a second time.

Who takes part
  Yardmaster         director: knows the vehicles and their order
  TrainBuilder       builder: start, add_engine, add_wagon
  RealTrainBuilder   concrete builder: its product is a train that can be drawn
  BrakeSheetBuilder  concrete builder: its product is a sheet with sums, no
                     vehicle is created

When to use it
  Something is built in many steps and there are several kinds of results, or an
  object must not be visible before it is complete.

When not to use it
  If a constructor with a few parameters is enough, a builder only adds words.
  Its results have no common type, so the client has to know which one it uses.

In modern C++
  For objects with many optional settings a struct with defaults is the shorter
  form; C++20 can name the members when it is created: {.width = 80, .colour =
  red}.

Related: Abstract Factory, Composite, Template Method
Source:  creational/builder.hpp
         creational/builder.cpp
Try it:  patterns run builder
```

To try:

```console
$ patterns run builder --steps 'engine, wagon 40, wagon 60'
  _______   _______    _______
 /  0   |  |   1   |  |   2   |
<_______|--|_______|--|_______|
  oo oo      oo oo      oo oo
57 m, 200 t, 12 axles, heaviest axle 19.5 t in wagon 2
$ patterns run builder --wagons 500 | tail -n 1
9519 m, 25469 t, 2004 axles, heaviest axle 21.0 t in wagon 63
$ patterns run builder --steps 'engine, wagon 70'
patterns: vehicle 1 has a load of 70 t; 0 to 66 t are allowed for this wagon
```

## Factory Method

A train is published, and the class of the format is decided in four ways: by a subclass; by a parameter, where derived classes can add and replace formats; by a template argument; and by a function that is called at the first use, and only then.

Files: [factory_method.hpp](factory_method.hpp), [factory_method.cpp](factory_method.cpp), [test](tests/factory_method_test.cpp), [output](expected/factory_method.txt)

```console
$ patterns show factory-method
Factory Method (creational)
A class knows when it needs an object but leaves the decision which one it is to
a function that others can define.

Without the pattern
  The code that publishes a train creates the CSV table by its class name.
  Whoever wants another format copies all of it, or adds one more if to a list
  in the middle.

Who takes part
  TrainFormat                          product: writes a train
  DrawnFormat, TableFormat, SvgFormat  concrete products
  Publisher                            creator: calls the factory method
                                       make_format()
  TablePublisher                       concrete creator: a subclass decides
  NamedPublisher                       a parameter decides; derived classes add
                                       and replace formats
  PublisherOf, ThriftyPublisher        a template argument decides; a function
                                       decides, once, at the first use

When to use it
  A class of a library has to create objects whose types only the user of the
  library knows.

When not to use it
  If the type is known, create the object. A whole class hierarchy only to
  choose a type is too much.

In modern C++
  Hand over a std::function that creates the object, or use a table of such
  functions under names: see the block patternkit/factory_registry.hpp.
  std::unique_ptr says who owns the result.

Related: Abstract Factory, Template Method, Prototype
Source:  creational/factory_method.hpp
         creational/factory_method.cpp
Try it:  patterns run factory-method
```

To try:

```console
$ patterns run factory-method --format text
  _______   _______    _______    _______
 /  0   |  |   1   |  |   2   |  |   3   |
<_______|--|_______|--|_______|--|_______|
  oo oo      oo oo      oo oo      oo oo
$ patterns run factory-method --format svg
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 79 4" font-size="3" text-anchor="middle">
  <rect x="0" width="19" height="4" fill="tan"/>
  <text x="9.5" y="3">0</text>
  <rect x="20" width="19" height="4" fill="lightgray"/>
  <text x="29.5" y="3">1</text>
  <rect x="40" width="19" height="4" fill="lightgray"/>
  <text x="49.5" y="3">2</text>
  <rect x="60" width="19" height="4" fill="lightgray"/>
  <text x="69.5" y="3">3</text>
</svg>
```

## Prototype

A catalogue of prepared wagons. Whoever orders one gets a copy, which can be changed without an effect on the catalogue.

Files: [prototype.hpp](prototype.hpp), [prototype.cpp](prototype.cpp), [test](tests/prototype_test.cpp), [output](expected/prototype.txt)

```console
$ patterns show prototype
Prototype (creational)
New objects are created by copying a prepared one, without the copying code
having to know its class.

Without the pattern
  The catalogue has to know the class and all settings of each wagon in order to
  make one. A tank wagon that is already filled with milk needs a class of its
  own or a special case.

Who takes part
  CatalogueWagon        prototype: clone() returns a complete copy with a new
                        serial number
  TankWagon, DiningCar  concrete prototypes: copy themselves with all their data
  Transporter           concrete prototype that owns another wagon, which is
                        copied with it
  WagonCatalogue        client: copies wagons that it knows only by name

When to use it
  The kinds of objects are data and not classes, creating an object is expensive
  but copying is not, or an object has to be copied whose type is only known at
  run time.

When not to use it
  If the type is known, use the copy constructor. Copying is difficult if
  objects refer to each other in a circle; think about what the copy should
  refer to.

In modern C++
  Types with value semantics are copied by the language; a std::variant of them
  needs no clone(). The block patternkit/cloneable.hpp gives any class hierarchy
  this behaviour from outside.

Related: Abstract Factory, Composite, Memento
Source:  creational/prototype.hpp
         creational/prototype.cpp
Try it:  patterns run prototype
```

To try:

```console
$ patterns run prototype --wagon diner --wagon transporter
  _______   _______     _____
 /  0   |  |=  1  =|   [  2  ]
<_______|--|_______|--=========
  oo oo      oo oo     ooo ooo
wagon 1: serial number 1, dining car with soup, bread
wagon 2: serial number 2, transporter that carries a tank wagon with 9 t of oil
$ patterns run prototype --wagon sleeper
patterns: the catalogue has no wagon "sleeper"; known are diner, tank, transporter
```

## Singleton

The settings of a program in two forms. The simple one has one class. The one with a registry has three classes, *plain*, *loud* and *quiet*; the environment variable `PATTERNS_LOOK` selects one, and *plain* is taken if it is not set or empty. The last line of the output comes from the same program without the pattern.

Files: [singleton.hpp](singleton.hpp), [singleton.cpp](singleton.cpp), [test](tests/singleton_test.cpp), [output](expected/singleton.txt)

```console
$ patterns show singleton
Singleton (creational)
A class creates its single object itself, refuses any other one, and hands it to
everybody who asks.

Without the pattern
  Several parts of the program read the settings file on their own, and after a
  change they work with different settings.

Who takes part
  Settings       singleton: private constructor, instance() as the only way to
                 the object
  LookRegistry   registry: the environment variable PATTERNS_LOOK selects the
                 class
  PlainSettings  the alternative: an ordinary object that is handed over

When to use it
  Really only one object can exist because the thing itself exists once, such as
  the memory of a device, and handing it over is not possible.

When not to use it
  Mostly. It is a global variable with a nicer name: functions depend on it
  without saying so, tests influence each other, and "exactly one" often turns
  out to be wrong later. That one object is enough is no reason to forbid a
  second one.

In modern C++
  Create one object in main() and hand it over as a reference; the example shows
  the same program in this form. If it has to be a singleton, a static variable
  in a function is safe with threads and with any order of initialisation.

Related: Abstract Factory, Flyweight, State
Source:  creational/singleton.hpp
         creational/singleton.cpp
Try it:  patterns run singleton
```

To try:

```console
$ PATTERNS_LOOK=loud patterns run singleton
simple form:         The language is English.
seen by 16 threads:  the same object, created 1 time
with a registry:     *** The language is English. *** (look: loud)
without the pattern: The language is English.
$ PATTERNS_LOOK=green patterns run singleton; echo "status $?"
patterns: PATTERNS_LOOK is "green"; known are loud, plain, quiet
status 1
```
