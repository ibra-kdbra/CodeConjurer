// An own kind of unit: smaller and faster than the others, drawn as an arrow head. M creates one at the mouse, B a wide
// slow one. Everything else works as in the game, also the options.
#include <vector>

#include "program.hpp"

namespace {

using namespace muster;

constexpr int scoutKind = 1;
constexpr int wagonKind = 2;

UnitSpec scout() { return {.size = 24, .speed = 420, .colour = 0x2B6CB0, .kind = scoutKind}; }
UnitSpec wagon() { return {.size = 90, .speed = 90, .colour = 0x8A5A2B, .kind = wagonKind}; }

void drawScout(Brush& brush, const Unit& unit, Point centre, double half) {
    brush.convex({{centre.x, centre.y - half}, {centre.x + half, centre.y + half}, {centre.x - half, centre.y + half}}, unit.spec.colour);
}

void drawWagon(Brush& brush, const Unit& unit, Point centre, double half) {
    brush.fill({centre.x - half, centre.y - half * 0.7, centre.x + half, centre.y + half * 0.7}, unit.spec.colour);
    for (const double x : {-0.6, 0.6})
        for (const double y : {-0.75, 0.75}) brush.disc({centre.x + x * half, centre.y + y * half}, half * 0.25, 0x222222);
}

void prepare(Commander& commander) {
    commander.bind(keyOf('M'), [](Commander& c, double now) { c.create(scout(), now); });
    commander.bind(keyOf('B'), [](Commander& c, double now) { c.create(wagon(), now); });
    commander.world().addUnitNear({200, 500}, scout());
    commander.world().addUnitNear({300, 500}, wagon());
    commander.world().addUnitNear({450, 500});
}

}  // namespace

int main(int argc, char** argv) {
    Extras extras;
    extras.looks = {{scoutKind, drawScout}, {wagonKind, drawWagon}};
    extras.prepare = prepare;
    return runProgram(argc, argv, extras);
}
