// A program outside this project that uses the installed library.
#include <cstdio>
#include <muster/map.hpp>
#include <muster/world.hpp>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    muster::World world = muster::readMapFile(argv[1]);
    world.go(world.unitIds(), {900, 500});
    while (!world.atRest()) world.step();
    std::printf("%zu units at rest, overlap: %s\n", world.unitCount(), world.findOverlap() ? "yes" : "no");
    return world.findOverlap() || world.unitCount() == 0 ? 1 : 0;
}
