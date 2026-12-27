// What the window shows and how it reacts to keys and clicks, without the window itself.
#pragma once

#include "canvas.h"
#include "layout.h"
#include "session.h"
#include "sound.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace hangman {

enum class Key { Enter, Space, Tab, Escape, Backspace, F1, F2, F3, F4, F11 };

class GameScreen {
public:
    struct Settings {
        std::string listName;
        std::optional<double> autoNextSeconds;
        bool soundOn = true;
    };

    enum class Mode { Playing, WordEntry, Result, Leaving, Help };

    GameScreen(Session& session, const Settings& settings);

    // A key counts once until it is released, however often the system repeats it.
    void keyDown(Key key);
    void keyUp(Key key) { held_.erase(key); }
    // Releases all keys, because their real release will be reported to another window. Only F11 stays held: the change
    // to the full screen takes the focus away for a moment, and the window watches that key itself.
    void focusLost();
    // Letters arrive here, after the keyboard layout has done its work.
    void typed(char32_t character);
    // In the coordinates of the last canvas.
    void click(Point where);
    void passTime(double seconds);

    // A line in the window, for things that went wrong outside the game.
    void notify(const std::string& message);

    void draw(Canvas& canvas);
    void requestDrawing() { needsDrawing_ = true; }
    bool needsDrawing() const { return needsDrawing_; }

    std::vector<Sound> takeSounds();
    bool takeFullScreenRequest();
    bool isFinished() const { return finished_; }
    bool soundOn() const { return soundOn_; }
    Mode mode() const { return mode_; }

    ScreenText describe() const;

private:
    struct Button {
        std::u32string label;
        Key key;
    };

    std::vector<Button> buttons() const;
    // The letters on the screen. One that was guessed although no word of the list needs it stands behind the others.
    std::vector<char32_t> keys() const;
    std::vector<PanelRow> panel() const;
    void press(Key key);
    void pressWhilePlaying(Key key);
    void pressInWordEntry(Key key);
    void setMode(Mode mode);
    void guessLetter(char32_t letter);
    void guessWord();
    void reactTo(Guess guess, const std::u32string& what);
    void showHint();
    void afterMove();
    void nextRound();

    void drawWord(Canvas& canvas, const Layout& layout) const;
    void drawKeys(Canvas& canvas, const Layout& layout) const;
    void drawPanel(Canvas& canvas, const Layout& layout) const;
    void drawHelp(Canvas& canvas) const;

    Session& session_;
    Settings settings_;
    Mode mode_ = Mode::Playing;
    Mode behindHelp_ = Mode::Playing;
    std::set<Key> held_;
    std::u32string entry_;
    std::u32string message_;
    Layout layout_; // of the last drawing, for clicks
    double secondsInResult_ = 0;
    std::vector<Sound> sounds_;
    bool soundOn_ = true;
    bool fullScreenRequest_ = false;
    bool finished_ = false;
    bool needsDrawing_ = true;
};

// The rows of the help page.
const std::vector<HelpRow>& helpRows();

} // namespace hangman
