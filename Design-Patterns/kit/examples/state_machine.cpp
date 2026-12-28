#include <patternkit/state_machine.hpp>

#include <iostream>

enum class Lamp { off, on, broken };
enum class Event { press, fall };

int main() {
    using Table = patternkit::TransitionTable<Lamp, Event>;
    Table table({Lamp::off, Lamp::on, Lamp::broken}, {Event::press, Event::fall});
    table.on(Lamp::off, Event::press, Lamp::on)
        .on(Lamp::on, Event::press, Lamp::off)
        .on(Lamp::on, Event::fall, Lamp::broken)
        .stay(Lamp::broken, Event::press, [] { std::cout << "click, but no light\n"; })
        .stay(Lamp::broken, Event::fall)
        .entering(Lamp::on, [] { std::cout << "light\n"; })
        .leaving(Lamp::on, [] { std::cout << "darkness\n"; });
    std::cout << "pairs without a rule: " << table.gaps().size() << '\n';  // what if it falls while it is off?
    table.on(Lamp::off, Event::fall, Lamp::broken);
    std::cout << "pairs without a rule: " << table.gaps().size() << '\n';

    patternkit::StateMachine<Lamp, Event> lamp(table, Lamp::off);
    for (const Event event : {Event::press, Event::fall, Event::press}) lamp.handle(event);
    std::cout << (lamp.state() == Lamp::broken ? "broken" : "in order") << '\n';
}
