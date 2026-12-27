// Writes random programs into a folder, for tests with other engines:
//   random_programs FOLDER FIRST_SEED COUNT
#include "generator.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fputs("usage: random_programs FOLDER FIRST_SEED COUNT\n", stderr);
        return 2;
    }
    const std::uint64_t first = std::strtoull(argv[2], nullptr, 10);
    const std::uint64_t count = std::strtoull(argv[3], nullptr, 10);
    for (std::uint64_t seed = first; seed < first + count; ++seed) {
        std::ofstream file(std::string(argv[1]) + "/random_" + std::to_string(seed) + ".js");
        file << jsteps::testing::ProgramGenerator(seed).make();
        if (!file.flush()) {
            std::fputs("cannot write into the folder\n", stderr);
            return 1;
        }
    }
    return 0;
}
