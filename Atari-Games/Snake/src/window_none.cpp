#include "window.h"

#include <iostream>

namespace snake {

WindowResult run_window(Interface&)
{
    std::cerr << "snake: this program was built without SFML and has no window; --simulate plays without one\n";
    return WindowResult::no_display;
}

} // namespace snake
