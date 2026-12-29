// Where everything is in the window: the board, the texts beside it, the buttons, and the box for questions. Only numbers, no drawing.
#pragma once

#include <string>
#include <vector>

#include "chess3d/scene/vec.hpp"

namespace scene {

/// What a button does. The numbers have no meaning.
enum class ButtonId {
    Help,
    NewGame,
    Undo,
    Redo,
    Save,
    Open,
    Draw,
    Resign,
    Flip,
    StandardView,
    MoveList,
    Quit,
    LevelDown,
    LevelUp,
    Yes,
    No,
    Close,
    Queen,
    Rook,
    Bishop,
    Knight,
    FileRow,  // with the number of the row in `row`
};

struct Button {
    ButtonId id = ButtonId::Help;
    Rect area;
    std::string label;
    std::string key;  // the key that does the same, shown in the button
    int row = 0;
};

struct Layout {
    double size = 15;  // of normal text, in pixels
    Rect board;        // the picture of the board
    Rect panel;        // everything beside or below it
    Rect headline;
    Rect notice;
    Rect captured;
    Rect moves;  // empty if the list is hidden or there is no room
    Rect level;  // the text between the two level buttons
    std::vector<Button> buttons;
};

/// Divides a window of the given size in pixels. `scale` is the display scale: 1 for usual screens, 2 for very fine ones.
Layout layoutWindow(double width, double height, double scale, bool showMoves);

struct BoxLayout {
    double size = 15;
    Rect box;
    Rect title;
    std::vector<Rect> lines;  // one for each line of text
    std::vector<Button> buttons;
};

/// One line of the help page.
struct HelpLine {
    const char* keys;
    const char* text;
};
const std::vector<HelpLine>& helpLines();

/// A question with buttons below it.
BoxLayout layoutQuestion(const Layout& layout, double width, double height, const std::string& title, std::vector<Button> choices);
BoxLayout layoutHelp(const Layout& layout, double width, double height);
/// A list of names, `first` is the number of the first visible one.
BoxLayout layoutFiles(const Layout& layout, double width, double height, const std::vector<std::string>& names, std::size_t selected);

/// The button at a place, or nullptr.
const Button* buttonAt(const std::vector<Button>& buttons, double x, double y);

/// The size in which label and key of a button are written so that both fit.
double buttonTextSize(const Button& button, double size);

}  // namespace scene
