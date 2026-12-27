// The window with keyboard, mouse and loudspeaker.
#pragma once

#include "game_screen.h"

#include <string>

namespace hangman {

// Empty if a window can be opened, else the reason.
std::string displayProblem();

// Runs until the player leaves. Returns false if the window could not be opened.
bool runWindow(GameScreen& screen);

} // namespace hangman
