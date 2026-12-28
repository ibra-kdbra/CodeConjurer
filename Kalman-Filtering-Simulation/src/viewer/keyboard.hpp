#pragma once

#include <string_view>

#include "session.hpp"

namespace kfs::viewer {

/// Digits, brackets and signs. They are taken from the typed text and not from the key, because each keyboard has them
/// at another place: '[' is AltGr+8 on a German one, and the digits of a French one need shift.
/// `held`: the key repeats itself because it is held down.
void typed(std::string_view text, bool held, Session& session);

/// Letters and the space bar. These keys work also while an input method is waiting for more letters.
void pressed(char key, bool held, Session& session);

}  // namespace kfs::viewer
