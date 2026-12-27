// Where everything stands in the window. All sizes follow from measured text, nothing is drawn here.
#pragma once

#include "canvas.h"
#include "unicode.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hangman {

constexpr int kSmallestWidth = 640;
constexpr int kSmallestHeight = 480;

enum class Align { Left, Centre, Right };

struct TextLine {
    std::u32string text;
    Point start; // left end of the base line
};

struct TextBlock {
    Box box; // the place that was offered; the text never leaves it
    float size = 0;
    std::vector<TextLine> lines;
};

// Breaks text between words. A word that is wider than a whole line is broken anywhere.
std::vector<std::u32string> wrapText(std::u32string_view text, float width, float size);

// Finds the largest letters, up to `largest`, with which the text fits into the box.
TextBlock fitText(std::u32string_view text, const Box& box, float largest, Align align, bool mayWrap);

struct PanelRow {
    enum class Tone { Normal, Good, Bad, Input };
    std::u32string text;
    float weight = 1; // share of the height
    Tone tone = Tone::Normal;
};

// What the window has to say, without any place.
struct ScreenText {
    std::vector<Cell> cells;
    std::u32string counters;
    std::u32string source;
    std::u32string count;
    std::u32string hint;
    std::u32string message;
    std::vector<char32_t> keys;
    std::vector<std::u32string> buttons;
    std::vector<PanelRow> panel; // takes the place of the keys unless it is empty
};

struct Layout {
    Box window;
    TextBlock counters;
    TextBlock source;
    Box word;
    float wordSize = 0;
    std::vector<Box> cells; // one for each cell of the word; the base line lies kCellBase times the size below the top
    TextBlock count;
    TextBlock hint;
    TextBlock message;
    Box picture;
    Box keyArea; // keys or panel
    std::vector<Box> keys;
    std::vector<TextBlock> panel;
    std::vector<TextBlock> buttons; // the box is the button itself
};

// Measures of a cell in units of the letter size.
constexpr float kCellWidth = 1.34f;
constexpr float kCellHeight = 2.15f;
constexpr float kCellBase = 1.62f;

// Width and height of the picture for a window of this size. A window below the smallest size gets a larger picture that
// is made smaller, because nothing would be readable otherwise. The picture of a very narrow window has an upper limit.
std::pair<int, int> pictureSize(int windowWidth, int windowHeight);

Layout arrange(const ScreenText& text, int width, int height);

using HelpRow = std::pair<std::u32string, std::u32string>;

struct HelpLayout {
    TextBlock title;
    std::vector<std::pair<TextBlock, TextBlock>> rows;
};

HelpLayout arrangeHelp(std::u32string_view title, const std::vector<HelpRow>& rows, int width, int height);

} // namespace hangman
