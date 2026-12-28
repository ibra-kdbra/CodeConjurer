// The command line of the program itself.
#pragma once

#include <string>
#include <vector>

#include "files/order.hpp"

namespace app {

struct Options {
    files::Order order;
    bool show_hidden = true;
    bool no_color = false;
    bool read_only = false;
    std::string cwd_file;
    std::string path;  // empty: the current directory
    bool help = false;
    bool version = false;
};

struct ParsedOptions {
    Options options;
    std::string error;  // empty if everything is understood
};

ParsedOptions parse_options(const std::vector<std::string>& arguments);
std::string help_text();

}  // namespace app
