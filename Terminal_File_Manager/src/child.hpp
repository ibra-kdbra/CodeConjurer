// Runs other programs in the terminal.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace app {

struct Child {
    std::vector<std::string> arguments;  // the first one is the program, looked up in PATH
    int directory = -1;                  // an open directory
    std::string path;                    // its path, for the variable PWD
    bool look_only = false;              // for less: without shell commands, editor and writing files
};

// Starts the program and waits until it has ended. Ctrl-Z stops this program together with the other one. `give_up`
// is asked after every signal; if it returns true, the waiting ends. Returns why the program could not be started, or an
// empty text.
std::string run_child(const Child& child, const std::function<bool()>& give_up);

}  // namespace app
