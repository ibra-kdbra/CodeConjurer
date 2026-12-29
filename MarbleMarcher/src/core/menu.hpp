// The pages of the menu: which entries there are, where they lie and what they do. Drawing goes to an Overlay, so all
// of it works without a window.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/overlay.hpp"
#include "core/store.hpp"

namespace marble {

enum class Page { none, title, levels, controls, tricks, settings, keys, pause, interlude, finale, watch };

enum class Command {
    none, play, open, back, resume, restart, leaveLevel, quit, startLevel, watchRun, turnPage, changeSetting, placeSetting,
    chooseKey, bindKey, usualKeys, goOn
};

enum class SettingItem { music, sounds, mouse, inverted, fullScreen, picture, frameRate, calm };

// One step to the left or to the right, or a place on the slider from 0 to 1.
void stepSetting(Settings& settings, SettingItem item, int direction);
void placeSetting(Settings& settings, SettingItem item, double part);
std::string settingText(const Settings& settings, SettingItem item, int automaticPercent);
// Position on the slider, or a negative number for a switch.
double settingPart(const Settings& settings, SettingItem item);

struct Entry {
    Box box;
    std::string label;
    std::string value;
    Command command = Command::none;
    int argument = 0;
    bool enabled = true;
    double slider = -1;    // 0 to 1: filled part
    bool small = false;
};

struct TextLine {
    double x = 0, y = 0, size = 12;
    std::string text;
    Colour colour;
    Overlay::Align align = Overlay::Align::left;

    Box box() const;
};

struct Layout {
    std::vector<Entry> entries;
    std::vector<TextLine> lines;
    Box panel;
    double unit = 1;   // picture points per unit; the smallest text is 12 units high
};

// What the pages need to know.
struct MenuFacts {
    const std::vector<Level>* levels = nullptr;
    const Store* store = nullptr;
    const Settings* settings = nullptr;
    bool practice = false;                    // everything is unlocked
    int automaticPercent = 100;               // resolution chosen by the automatic mode
    std::int64_t runSteps = 0;                // sum of all times of a complete run
    int nextLevel = 1;                        // the first one that is not finished yet
    std::vector<std::string> messages;
    std::function<std::string(int)> keyName;  // of a place on the present keyboard
};

class Menu {
public:
    static constexpr int levelsPerPage = 12;
    static constexpr double smallestText = 12;  // height of a capital letter in units

    struct Answer {
        Command command = Command::none;
        int argument = 0;
        double part = 0;         // for placeSetting
        bool focusMoved = false;
    };

    void open(Page page);        // remembers the page before, for `back`
    void replace(Page page);     // forgets it
    Answer back();
    Page page() const { return page_; }
    // In every page the pointer is free; only without a page the game catches it.
    bool pointerFree() const { return page_ != Page::none; }

    const Layout& arrange(int width, int height, const MenuFacts& facts);
    void draw(Overlay& overlay) const;

    Answer pointAt(double x, double y);
    Answer click(double x, double y);   // uses this position and no other
    Answer key(int place);

    int focus() const { return focus_; }
    int levelPage() const { return levelPage_; }
    void showLevelPage(int page, int levelCount);  // pages that do not exist are not shown
    int chosenLevel() const { return chosenLevel_; }
    void chooseLevel(int number) { chosenLevel_ = number; levelPage_ = (number - 1) / levelsPerPage; }
    std::optional<Action> waitingForKey() const { return waiting_; }

private:
    void arrangeList(const std::vector<Entry>& entries, double top, double width);
    void arrangeLevels(const MenuFacts& facts);
    void arrangeKeyList(const MenuFacts& facts);
    double paragraph(double y, const std::string& text, Colour colour);
    void addMessages(const MenuFacts& facts, double y);
    Answer take(int index);
    void moveFocus(int dx, int dy);
    void enterPage(Page page);

    Page page_ = Page::title;
    std::vector<Page> before_;
    Layout layout_;
    double left_ = 0, wide_ = 0, high_ = 0;   // the used area in units
    int focus_ = 0;
    bool focusChosen_ = false;
    int levelPage_ = 0;
    int levelCount_ = 0;
    int chosenLevel_ = 1;
    std::optional<Action> waiting_;
};

}  // namespace marble
