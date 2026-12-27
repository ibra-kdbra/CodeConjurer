// The parts of the program that need SDL. Without SDL they are replaced by a message.
#pragma once

#include "options.h"

namespace pong {

// Plays until the player ends the program, and returns the exit status. Messages go to standard error.
int playInWindow(const Options& options);

// Writes number and name of every controller to standard output and returns the exit status.
int listControllers();

} // namespace pong
