# Structural patterns

How objects are put together to form something larger: seven patterns.

The explanations below are the output of `patterns show NAME`. Each pattern has a header with the classes that take part, a source file with the example, the stored output of the example in [expected](expected) and its tests in [tests](tests).

This folder can be built alone; the program then knows only these patterns:

```sh
cd structural
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The program is `build/bin/patterns`. The commands below are written as if this folder were in the path.

- [Adapter](#adapter)
- [Bridge](#bridge)
- [Composite](#composite)
- [Decorator](#decorator)
- [Facade](#facade)
- [Flyweight](#flyweight)
- [Proxy](#proxy)

## Adapter

An old sensor delivers tenths of a degree Fahrenheit, a new display wants degrees Celsius. Two variants: by inheritance (class adapter) and by a contained object (object adapter), which can also be connected to another sensor.

Files: [adapter.hpp](adapter.hpp), [adapter.cpp](adapter.cpp), [test](tests/adapter_test.cpp), [output](expected/adapter.txt)

```console
$ patterns show adapter
Adapter (structural)
A class that already exists gets the interface that somebody else expects,
without being changed.

Without the pattern
  The display wants degrees Celsius, but the old sensor delivers tenths of a
  degree Fahrenheit, and -9999 if it is broken. Every place that uses it has to
  calculate, and one of them forgets the special number and shows -573.3
  degrees.

Who takes part
  Thermometer        target: what the display expects
  OldSensor          adaptee: works well, but speaks another language
  SensorThermometer  adapter by inheritance: is a thermometer and privately a
                     sensor
  ThermometerFor     adapter by a contained object: asks a sensor that exists
                     already
  display()          client: knows only thermometers

When to use it
  A class does what you need but has other names, units or parameters, and you
  cannot or should not change it.

When not to use it
  If you can change the class and nobody else depends on it, change it. If the
  behaviour does not fit either, an adapter only hides the problem.

In modern C++
  For a single function a lambda is the adapter. A template needs no common base
  class; there a free function celsius(const OldSensor&) next to the others is
  enough.

Related: Bridge, Decorator, Proxy, Facade
Source:  structural/adapter.hpp
         structural/adapter.cpp
Try it:  patterns run adapter
```

To try:

```console
$ patterns run adapter --readings 320,319,-9999
reading  by inheritance  by a contained object
320      0.0 C           0.0 C
319      -0.1 C          -0.1 C
-9999    no value        no value
connected to another sensor: 37.0 C
$ patterns run adapter --readings -4597
patterns: the reading -4597 is below absolute zero
```

## Bridge

A rectangle and a line, drawn with characters or as SVG.

Files: [bridge.hpp](bridge.hpp), [bridge.cpp](bridge.cpp), [test](tests/bridge_test.cpp), [output](expected/bridge.txt)

```console
$ patterns show bridge
Bridge (structural)
What something is and how it is done are kept in two separate hierarchies, and
an object of the first one refers to one of the second.

Without the pattern
  Two shapes and two ways of drawing lead to four classes: TextRectangle,
  SvgRectangle, TextLine, SvgLine. With a third way there are six, and so on.

Who takes part
  Shape                   abstraction: has a target and may get another one
  Rectangle, Line         refined abstractions: describe themselves with
                          segments
  Target                  implementor: a few simple operations
  TextCanvas, SvgPicture  concrete implementors

When to use it
  Two properties of a thing change independently of each other, or the way it is
  done should be exchangeable at run time or hidden from the users of a library.

When not to use it
  With only one implementation the second hierarchy is empty words. The
  operations of the implementor have to suit all sides; if they do not, the
  bridge becomes a bottleneck.

In modern C++
  A function template draw(shape, target) joins both sides when the program is
  compiled. A pointer to a hidden class (pimpl) is a bridge with one
  implementation, used to keep a header stable.

Related: Adapter, Abstract Factory, Strategy
Source:  structural/bridge.hpp
         structural/bridge.cpp
Try it:  patterns run bridge
```

To try:

```console
$ patterns run bridge --target svg
<svg xmlns="http://www.w3.org/2000/svg" viewBox="-0.5 -0.5 9 5" stroke="black" stroke-width="0.1" stroke-linecap="square">
  <rect x="1" y="1" width="6" height="2" fill="white" stroke="none"/>
  <line x1="1" y1="1" x2="7" y2="1"/>
  <line x1="7" y1="1" x2="7" y2="3"/>
  <line x1="1" y1="3" x2="7" y2="3"/>
  <line x1="1" y1="1" x2="1" y2="3"/>
  <line x1="0" y1="0" x2="8" y2="4"/>
</svg>
```

## Composite

A plan of work. Each stage of it consists of tasks and other stages, which are done in turn, in `[ ]`, or at once, in `{ }`. For every part of the plan the program shows how long it takes.

Files: [composite.hpp](composite.hpp), [composite.cpp](composite.cpp), [test](tests/composite_test.cpp), [output](expected/composite.txt)

```console
$ patterns show composite
Composite (structural)
Objects form a tree of parts and groups, and whoever uses the tree does not have
to distinguish them.

Without the pattern
  The function that adds the hours asks for each entry of the plan whether it is
  a task, a list of tasks or a list of lists. Somewhere this question is
  forgotten, and a part of the plan is missing in the sum.

Who takes part
  Activity  component: name, work, duration, and the steps it consists of
  Task      leaf: has hours and refuses steps
  Stage     composite: owns its steps, which are done in turn or at once
  walk()    client: goes through a whole plan without asking what is a stage

When to use it
  Things contain things of the same kind to any depth: folders, windows, plans,
  companies.

When not to use it
  If the depth is fixed, a vector in a struct is clearer. If single things and
  groups have little in common, a shared interface consists mainly of functions
  that fail.

In modern C++
  A struct with a name and a std::vector of itself is often enough. A
  std::variant of leaf and group makes the difference visible to the compiler.
  std::unique_ptr shows that the group owns what is in it.

Related: Iterator, Visitor, Decorator
Source:  structural/composite.hpp
         structural/composite.cpp
Try it:  patterns run composite
```

To try:

```console
$ patterns run composite --plan 'dinner {cook [shop 2, stew 3], set the table 1}'
dinner, at once         5 h
  cook, in turn         5 h
    shop                2 h
    stew                3 h
  set the table         1 h
work 6 h, duration 5 h
$ patterns run composite --plan 'dinner {cook 2'
patterns: position 15: expected , or }
```

## Decorator

The readings of a river gauge pass through stages that correct, limit, smooth or round them, in any order and number. The example shows how much the order matters: 999 is a fault of the gauge, and the limit helps more in front of the average than behind it.

Files: [decorator.hpp](decorator.hpp), [decorator.cpp](decorator.cpp), [test](tests/decorator_test.cpp), [output](expected/decorator.txt)

```console
$ patterns show decorator
Decorator (structural)
An object is put around another one with the same interface and changes or adds
something. Both look the same from outside, so this can be repeated as often and
in any order one likes.

Without the pattern
  One class for each combination: a gauge that rounds, one that smooths, one
  that smooths and then rounds, one that rounds first. Or one class with a
  switch for each of these, in an order that is fixed for ever.

Who takes part
  Series                                component: hands out readings one after
                                        the other
  Gauge                                 concrete component: the readings as they
                                        were measured
  Stage                                 decorator: is a series and has one
                                        inside
  Shift, Clamp, Smooth, Round, Changes  concrete decorators
  all_of()                              client: does not know what is around the
                                        gauge

When to use it
  Abilities are combined freely, for single objects and while the program runs,
  and the code that uses the objects should not notice it.

When not to use it
  With many layers it is hard to see where a wrong value comes from, and no
  compiler notices a wrong order. If the combination never changes, call
  functions one after another.

In modern C++
  For sequences C++20 has views: levels | std::views::transform(f) |
  std::views::filter(g), put together by the compiler. While the program runs, a
  std::function that calls another one is the smallest decorator.

Related: Composite, Strategy, Adapter, Proxy
Source:  structural/decorator.hpp
         structural/decorator.cpp
Try it:  patterns run decorator
```

To try:

```console
$ patterns run decorator --levels 212,214,216,-,221,219 --stages 'shift 3, round 5'
hour                0    1    2    3    4    5
gauge             212  214  216    -  221  219
shift 3, round 5  215  215  220    -  225  220
$ patterns run decorator --levels 212,214,216,-,221,219 --stages 'round 5, changes'
hour                0    1    2    3    4    5
gauge             212  214  216    -  221  219
round 5, changes  210  215         -  220
```

## Facade

One call turns measured values into a report. The four parts behind it, in [report_parts.hpp](report_parts.hpp), can also be used alone.

Files: [facade.hpp](facade.hpp), [facade.cpp](facade.cpp), [test](tests/facade_test.cpp), [output](expected/facade.txt)

```console
$ patterns show facade
Facade (structural)
A single simple interface stands in front of a group of classes for those who
only want the usual result.

Without the pattern
  Everybody who wants a report has to know the reader, the checker, the
  calculator and two writers, and to call them in the right order. If one of
  these parts changes, all these places have to change with it.

Who takes part
  report()                  facade: one call from the lines to the report
  read_lines()              part behind it, the reader: divides the text
  check_lines()             the checker: names and values are possible
  summarize()               the calculator: smallest, largest and mean value of
                            each place
  as_text(), as_markdown()  the writers

When to use it
  A library has many parts but most users need the same path through them, or
  the parts should be exchangeable without all callers noticing it.

When not to use it
  If the facade gets a parameter for every property of its parts, it is one more
  part. Do not lock the parts away from those who need them.

In modern C++
  A facade needs no class: in C++ it is often a free function in a small header,
  as in this example. C++20 modules can export only the facade.

Related: Mediator, Adapter, Abstract Factory
Source:  structural/facade.hpp
         structural/facade.cpp
Try it:  patterns run facade
```

To try:

```console
$ patterns run facade --data 'roof,-2.5;cellar,11;roof,4' --style markdown
| place | values | smallest | largest | mean |
| --- | ---: | ---: | ---: | ---: |
| roof | 2 | -2.5 | 4.0 | 0.8 |
| cellar | 1 | 11.0 | 11.0 | 11.0 |
$ patterns run facade --data 'roof,-2.5;cellar'
patterns: line 2: a comma between place and value is missing in "cellar"
```

## Flyweight

A melody in which equal notes share one object. No sound is played; the program shows which notes there are and how much memory their waveforms need, together with the numbers that stand at the places of the melody.

Files: [flyweight.hpp](flyweight.hpp), [flyweight.cpp](flyweight.cpp), [test](tests/flyweight_test.cpp), [output](expected/flyweight.txt)

```console
$ patterns show flyweight
Flyweight (structural)
What is the same in very many objects is stored once and shared; what differs is
handed over when it is needed.

Without the pattern
  Each note of a melody has its own waveform with some thousand numbers,
  although only five of the fourteen notes are different.

Who takes part
  Note      flyweight: pitch, length and waveform; is told its place when it is
            played
  NotePool  flyweight factory: gives equal requests the same note
  Melody    client: knows the places and stores a small number for each

When to use it
  There are very many objects, most of them are equal except for a few values,
  and memory is measurably the problem.

When not to use it
  With few or small objects the pool costs more than it saves. Shared objects
  must not change, otherwise all users change with them; to change one place, it
  gets another object.

In modern C++
  A std::vector of small values with an index into a table, as here, often beats
  objects with pointers. The block patternkit/shared_store.hpp shares any values
  and releases unused ones.

Related: Composite, State, Singleton
Source:  structural/flyweight.hpp
         structural/flyweight.cpp
Try it:  patterns run flyweight
```

To try:

```console
$ patterns run flyweight --melody 'a a:2 a5 a' --repeat 1000000
4000000 notes, 3 shared objects
  a    440.0 Hz   2000000 times
  a:2  440.0 Hz   1000000 times
  a5   880.0 Hz   1000000 times
waveforms and places: 8032000 bytes; a waveform for each place: 40000000000
the beginning:
  beat 1: a sounds with 4000 samples
  beat 2: a:2 sounds with 8000 samples
  beat 4: a5 sounds with 4000 samples
the first a becomes a5: 4000000 notes, 3 shared objects
$ patterns run flyweight --melody 'c d h'
patterns: position 5: "h" is no note; notes are written like c, f#, a3 or g:2
```

## Proxy

A book of three tables that are calculated when somebody reads a value for the first time, and a second kind of proxy that asks for a permission first.

Files: [proxy.hpp](proxy.hpp), [proxy.cpp](proxy.cpp), [test](tests/proxy_test.cpp), [output](expected/proxy.txt)

```console
$ patterns show proxy
Proxy (structural)
An object takes the place of another one with the same interface and decides
when and whether the real one is used.

Without the pattern
  Opening a book calculates all its tables, although only one value is wanted.
  Or every reader has to check whether a table has been calculated already.

Who takes part
  Table            subject: the common interface
  CalculatedTable  real subject: calculates all rows when it is created
  TableOnDemand    virtual proxy: knows title and size, creates the table at the
                   first use
  GuardedTable     protection proxy: asks for a permission first
  Book             client: has a proxy in the place of each table

When to use it
  An object is expensive, far away or not for everybody, and the users should
  not have to think about it.

When not to use it
  The interface hides that a harmless call may take long or fail. If the caller
  should know that, say it in the type and return a std::optional or a
  std::future.

In modern C++
  std::shared_ptr is a proxy that counts its users. For creation at first use
  alone there is the block patternkit/lazy.hpp, also with several threads.

Related: Adapter, Decorator, Flyweight
Source:  structural/proxy.hpp
         structural/proxy.cpp
Try it:  patterns run proxy
```

To try:

```console
$ patterns run proxy --ask primes:1000 --ask powers:39 | grep -v rows
3 tables, 0 calculated
primes, row 1000: 7919
powers, row 39: 4052555153018976267
3 tables, 2 calculated
a copy, written and read: 3 tables, 0 calculated
guarded: you have no permission to read values in "Triangular numbers"
$ patterns run proxy --ask powers:40
patterns: there is no row 40 in "Powers of 3"; it has 39
```
