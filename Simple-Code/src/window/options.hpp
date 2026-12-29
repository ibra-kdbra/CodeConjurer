// The arguments of the window program.
#pragma once

#include <string>
#include <vector>

namespace algo {

struct Options {
    std::string page;
    std::string open;
    std::string theme;
    std::string screenshot;
    int width = 0; // 0: not given
    int height = 0;
    bool example = false;
    bool help = false;
    bool version = false;
    std::string error; // not empty: the arguments are wrong
};

Options parseOptions(const std::vector<std::string>& arguments);
std::string usage();

} // namespace algo
