// Themes: all colours of the window and of the drawings.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "pages/picture.hpp"

namespace algo {

using Colour = std::uint32_t; // 0xRRGGBB

struct Theme {
    std::string name;
    std::string title;
    // The window
    Colour window, windowText;
    Colour field, fieldText, hint; // text fields, lists, and the hint in an empty field
    Colour button, buttonText;
    Colour selection, selectionText;
    Colour disabledText;
    Colour warning; // a message that something was not done, on `window`
    // The drawing
    Colour canvas, label; // `label` is also used for lines
    Colour node, nodeText, nodeBorder;
    Colour emptyNode;                   // on the canvas, for a place without an element
    std::array<Colour, 6> mark;         // fill of a marked node, in the order of Mark
    Colour markText, markBorder;
};

const std::vector<Theme>& allThemes();
const Theme* findTheme(const std::string& name);

// The contrast of two colours as WCAG 2 defines it, from 1 to 21.
double contrast(Colour a, Colour b);

} // namespace algo
