#pragma once

#include <atomic>

namespace ai2048 {

/// Set by Ctrl-C and by requests to end the program, after watch_interrupts() was called. A second one ends the program
/// at once, so that nobody has to wait for a part that does not look at the flag.
extern std::atomic<bool> interrupted;
void watch_interrupts();

/// Called before the program is ended by a second signal, for example to repair the terminal; nullptr for nothing.
/// Only functions that are allowed in a signal handler may be used there.
void before_sudden_end(void (*function)());

/// The status of a program that was ended by the signal, as shells count it: 130 for Ctrl-C.
int interrupted_status();

} // namespace ai2048
