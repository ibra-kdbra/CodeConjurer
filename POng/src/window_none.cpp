#include "window.h"

#include <iostream>

namespace pong {

int playInWindow(const Options&) {
    std::cerr << "pong: this program was built without SDL and has no window; only --simulate works\n";
    return 1;
}

int listControllers() {
    std::cerr << "pong: this program was built without SDL and cannot use controllers\n";
    return 1;
}

} // namespace pong
