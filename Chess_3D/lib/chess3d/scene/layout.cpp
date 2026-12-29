#include "chess3d/scene/layout.hpp"

#include <algorithm>

#include "chess3d/scene/lettering.hpp"

namespace scene {

namespace {

struct Choice {
    ButtonId id;
    const char* label;
    const char* key;
};

constexpr Choice panelButtons[] = {
    {ButtonId::Help, "Help", "H"},   {ButtonId::NewGame, "New", "R"},  {ButtonId::Undo, "Undo", "U"},
    {ButtonId::Redo, "Redo", "\xe2\x87\xa7U"},  {ButtonId::Save, "Save", "S"},    {ButtonId::Open, "Open", "O"},
    {ButtonId::Draw, "Draw", "D"},   {ButtonId::Resign, "Resign", "G"}, {ButtonId::Flip, "Flip", "V"},
    {ButtonId::StandardView, "View", "C"}, {ButtonId::MoveList, "Moves", "L"}, {ButtonId::Quit, "Quit", "Esc"},
};
constexpr int panelButtonCount = static_cast<int>(sizeof panelButtons / sizeof panelButtons[0]);

int buttonRows(int columns) { return (panelButtonCount + columns - 1) / columns + 1; }

double buttonsHeight(double unit, int columns) { return buttonRows(columns) * unit * 1.75 + (buttonRows(columns) - 1) * unit * 0.35; }

/// Puts the buttons of the panel into rows, and the level of the computer between minus and plus into the last one.
void placeButtons(Layout& layout, double x, double y, double width, int columns) {
    const double gap = layout.size * 0.35;
    const double height = layout.size * 1.75;
    const double cell = (width - gap * (columns - 1)) / columns;
    for (int i = 0; i < panelButtonCount; ++i) {
        const Rect area{x + (i % columns) * (cell + gap), y + (i / columns) * (height + gap), cell, height};
        layout.buttons.push_back({panelButtons[i].id, area, panelButtons[i].label, panelButtons[i].key, 0});
    }
    y += (buttonRows(columns) - 1) * (height + gap);
    const double side = std::min(layout.size * 3, width * 0.25);
    const double middle = std::min(width - 2 * side, layout.size * 11);
    layout.buttons.push_back({ButtonId::LevelDown, {x, y, side, height}, "-", "[", 0});
    layout.level = {x + side, y, middle, height};
    layout.buttons.push_back({ButtonId::LevelUp, {x + side + middle, y, side, height}, "+", "]", 0});
}

BoxLayout boxInMiddle(const Layout& layout, double width, double height, double boxWidth, double boxHeight) {
    BoxLayout box;
    box.size = layout.size;
    boxWidth = std::min(boxWidth, width);
    boxHeight = std::min(boxHeight, height);
    box.box = {(width - boxWidth) / 2, (height - boxHeight) / 2, boxWidth, boxHeight};
    return box;
}

}  // namespace

Layout layoutWindow(double width, double height, double scale, bool showMoves) {
    Layout layout;
    width = std::max(width, 1.0);
    height = std::max(height, 1.0);
    scale = std::clamp(scale, 0.5, 4.0);
    // Text follows the display scale, grows a little in large windows and gives way in very small ones.
    const double room = std::min(width / 640, height / 480) / scale;
    layout.size = 14 * scale * std::clamp(room, 0.2, 1.0) * std::clamp(0.75 + 0.25 * room, 1.0, 1.5);
    const double unit = layout.size;
    const double margin = unit * 0.7;

    if (width >= height * 1.1) {
        const double panelWidth = std::min(17 * unit, width * 0.45);
        layout.panel = {width - panelWidth, 0, panelWidth, height};
        layout.board = {0, 0, width - panelWidth, height};
        const double x = layout.panel.x + margin;
        const double inner = panelWidth - 2 * margin;
        double y = margin;
        layout.headline = {x, y, inner, unit * 1.5 * 2};
        y = layout.headline.bottom();
        layout.notice = {x, y, inner, unit * lineDistance * 0.85 * 4};
        y = layout.notice.bottom() + margin * 0.5;
        layout.captured = {x, y, inner, unit * 1.45 * 2};
        y = layout.captured.bottom() + margin * 0.5;
        const double buttonsTop = std::max(y, height - margin - buttonsHeight(unit, 3));
        placeButtons(layout, x, buttonsTop, inner, 3);
        const double listHeight = buttonsTop - margin * 0.7 - y;
        if (showMoves && listHeight > unit * lineDistance) layout.moves = {x, y, inner, listHeight};
        return layout;
    }

    // Texts below the board: buttons and messages on the left, the moves on the right if there is room.
    const int columns = width > 30 * unit ? 6 : width > 21 * unit ? 4 : 3;
    const double needed = margin * 3 + unit * 1.5 * 2 + unit * lineDistance * 0.85 * 3 + unit * 1.45 * 2 + buttonsHeight(unit, columns);
    const double panelHeight = std::min(std::max(needed, height - width * 1.05), height * 0.62);
    layout.panel = {0, height - panelHeight, width, panelHeight};
    layout.board = {0, 0, width, height - panelHeight};
    const double inner = width - 2 * margin;
    const double spare = panelHeight - needed;
    const bool below = spare > unit * lineDistance * 2;  // room for the list under everything else
    const bool beside = !below && inner > 34 * unit;
    const double left = showMoves && beside ? inner * 0.6 : inner;
    double y = layout.panel.y + margin;
    layout.headline = {margin, y, left, unit * 1.5 * 2};
    y = layout.headline.bottom();
    layout.notice = {margin, y, left, unit * lineDistance * 0.85 * 3};
    y = layout.notice.bottom() + margin * 0.5;
    layout.captured = {margin, y, left, unit * 1.45 * 2};
    y = layout.captured.bottom() + margin * 0.5;
    placeButtons(layout, margin, y, inner, columns);
    if (showMoves && beside) {
        const double x = margin * 2 + left;
        layout.moves = {x, layout.panel.y + margin, width - margin - x, layout.captured.bottom() - layout.panel.y - margin};
    } else if (showMoves && below) {
        const double top = y + buttonsHeight(unit, columns) + margin;
        layout.moves = {margin, top, inner, height - margin - top};
    }
    return layout;
}

const std::vector<HelpLine>& helpLines() {
    static const std::vector<HelpLine> lines = {
        {"Left button", "choose the side, select, move, drag a piece"},
        {"Middle, right button", "turn the view (also Shift and left button)"},
        {"Wheel, + -", "zoom"},
        {"Arrows, Enter", "select and move with the keyboard"},
        {"U, Shift+U", "take back, make again"},
        {"R", "new game"},
        {"C, V", "view from your side, from the other side"},
        {"F, F11", "full screen on and off"},
        {"L, page keys", "list of moves on and off, scroll it"},
        {"S, O", "save the game, open a game"},
        {"D, G", "claim or offer a draw, resign"},
        {"[ ]", "level of the computer"},
        {"Q R B N, 1 to 4", "choose the piece of a promotion"},
        {"H, F1", "this page"},
        {"Escape", "close, deselect, quit"},
    };
    return lines;
}

BoxLayout layoutQuestion(const Layout& layout, double width, double height, const std::string& title, std::vector<Button> choices) {
    const double unit = layout.size;
    const double margin = unit * 1.2;
    const double textSize = unit * 1.15;
    const int count = static_cast<int>(choices.size());
    const double wanted = std::max(textWidth(title, textSize) + 2 * margin, count * unit * 6.5 + margin);
    BoxLayout box = boxInMiddle(layout, width, height, std::min(wanted, width * 0.96), unit * 8);
    box.title = {box.box.x + margin, box.box.y + margin, box.box.width - 2 * margin, textSize * lineDistance * 2};
    const double gap = unit * 0.5;
    const double cell = (box.box.width - 2 * margin - gap * (count - 1)) / std::max(1, count);
    for (int i = 0; i < count; ++i) {
        Button button = choices[static_cast<std::size_t>(i)];
        button.area = {box.box.x + margin + i * (cell + gap), box.box.bottom() - margin - unit * 2, cell, unit * 2};
        box.buttons.push_back(button);
    }
    return box;
}

BoxLayout layoutHelp(const Layout& layout, double width, double height) {
    const auto& lines = helpLines();
    const double count = static_cast<double>(lines.size());
    // Shrink the text before anything is cut off.
    const double unit = std::min({layout.size, (width * 0.96) / 41, (height * 0.96) / (count * lineDistance * 1.1 + 6.5)});
    const double margin = unit * 1.2;
    BoxLayout box = boxInMiddle(layout, width, height, 41 * unit, (count * lineDistance * 1.1 + 6.5) * unit);
    box.size = unit;
    box.title = {box.box.x + margin, box.box.y + margin, box.box.width - 2 * margin, unit * 2};
    double y = box.title.bottom();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        box.lines.push_back({box.box.x + margin, y, box.box.width - 2 * margin, unit * lineDistance * 1.1});
        y += unit * lineDistance * 1.1;
    }
    box.buttons.push_back({ButtonId::Close, {box.box.right() - margin - unit * 7, box.box.bottom() - unit * 2.6, unit * 7, unit * 1.9}, "Close", "Esc", 0});
    return box;
}

BoxLayout layoutFiles(const Layout& layout, double width, double height, const std::vector<std::string>& names, std::size_t selected) {
    const double unit = layout.size;
    const double margin = unit * 1.2;
    const double rowHeight = unit * 1.8;
    const double frame = margin * 2 + unit * 2.2 + unit * 2.6;
    const auto fit = static_cast<std::size_t>(std::clamp((height * 0.92 - frame) / rowHeight, 1.0, 14.0));
    const std::size_t visible = std::min(fit, names.size());
    BoxLayout box = boxInMiddle(layout, width, height, 34 * unit, frame + rowHeight * static_cast<double>(visible));
    const double inner = box.box.width - 2 * margin;
    box.title = {box.box.x + margin, box.box.y + margin, inner, unit * 2.2};
    const std::size_t first = selected < visible ? 0 : selected - visible + 1;
    for (std::size_t i = 0; i < visible; ++i) {
        const std::size_t number = first + i;
        const Rect area{box.box.x + margin, box.title.bottom() + rowHeight * static_cast<double>(i), inner, rowHeight * 0.94};
        box.buttons.push_back({ButtonId::FileRow, area, fitText(names[number], unit, inner - unit), "", static_cast<int>(number)});
    }
    box.buttons.push_back({ButtonId::Close, {box.box.right() - margin - unit * 7, box.box.bottom() - unit * 2.6, unit * 7, unit * 1.9}, "Close", "Esc", 0});
    return box;
}

const Button* buttonAt(const std::vector<Button>& buttons, double x, double y) {
    for (const Button& button : buttons)
        if (button.area.contains(x, y)) return &button;
    return nullptr;
}

double buttonTextSize(const Button& button, double size) {
    const double gap = button.key.empty() ? 0 : 0.6;
    const double units = textWidth(button.label, 1) + gap + textWidth(button.key, 0.8);
    return std::min(size, (button.area.width - size * 0.5) / units);
}

}  // namespace scene
