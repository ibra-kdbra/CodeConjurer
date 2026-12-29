// Names of files as they are shown. A name can contain anything but a slash.
#pragma once

#include <QString>

namespace wordproc {

// Line breaks and characters that change the direction of writing are made visible as a
// replacement character; long names lose their middle.
QString shownName(const QString &name, int longest = 60);
// The same for a complete path; nothing is shortened.
QString shownPath(const QString &path);
// "&" would underline the next letter in a menu.
QString forMenu(const QString &text);
// "[*]" has a meaning in the title of a window.
QString forTitle(const QString &text);

} // namespace wordproc
