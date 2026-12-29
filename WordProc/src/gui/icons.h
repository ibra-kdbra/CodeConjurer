// The icons are drawn by the program in the colour of the text around them, so that they can be
// read in light and dark windows alike and follow every change at once.
#pragma once

#include <QIcon>

namespace wordproc {

enum class Icon {
    New, Open, Save, Print, Preview, Undo, Redo, Cut, Copy, Paste, Find, Replace,
    Bold, Italic, Underline, StrikeOut, TextColour, Highlight,
    AlignLeft, AlignCentre, AlignRight, Justify, Bullets, Numbers, Indent, Outdent,
    Link, Table, Picture, Previous, Next, Close
};

QIcon icon(Icon which);

// The sign of the program itself, in fixed colours.
QIcon programIcon();

} // namespace wordproc
