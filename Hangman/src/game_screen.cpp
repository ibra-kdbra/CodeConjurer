#include "game_screen.h"

#include "gallows.h"
#include "letters.h"

#include <algorithm>
#include <utility>

namespace hangman {
namespace {

constexpr Color kPaper{255, 255, 255};
constexpr Color kInk{20, 20, 20};
constexpr Color kQuiet{95, 95, 95};
constexpr Color kHint{20, 70, 160};
constexpr Color kGood{0, 110, 60};
constexpr Color kBad{185, 25, 20};
constexpr Color kLine{190, 190, 190};
constexpr Color kFaint{244, 244, 244};

// A double click on the last letter must not skip the result.
constexpr double kClickPause = 0.4;
constexpr std::size_t kLongestEntry = 60;
constexpr std::size_t kLongestSource = 44;

std::u32string wide(std::string_view text) {
    return decodeUtf8(text).value_or(U"?");
}

std::u32string counted(std::uint64_t count, const char32_t* what) {
    return wide(std::to_string(count)) + U" " + what + (count == 1 ? U"" : U"s");
}

std::u32string shortSource(const std::string& name) {
    const std::u32string text = wide(printable(name));
    // The end of a path says more than its beginning.
    return U"Words: " + (text.size() <= kLongestSource ? text : U"…" + text.substr(text.size() - kLongestSource + 1));
}

void drawBlock(Canvas& canvas, const TextBlock& block, Color color) {
    for (const TextLine& line : block.lines) {
        drawText(canvas, line.text, line.start, block.size, color);
    }
}

} // namespace

const std::vector<HelpRow>& helpRows() {
    static const std::vector<HelpRow> rows = {
        {U"A to Z", U"guess a letter, or click on it"},
        {U"Tab", U"guess the whole word, a wrong one costs an error"},
        {U"F2", U"show the hint if it is hidden, for one error"},
        {U"F3", U"give up and see the word"},
        {U"Enter, Space", U"next word after the end of a round"},
        {U"F4", U"sound off and on"},
        {U"F11", U"full screen on and off"},
        {U"Escape", U"leave the game"},
        {U"F1", U"this page"},
        {U"Points", U"10 for each different letter, minus 5 for each error,"},
        {U"", U"at least 10 for a win and none for a loss"},
        {U"Series", U"rounds won one after the other"},
    };
    return rows;
}

GameScreen::GameScreen(Session& session, const Settings& settings)
    : session_(session), settings_(settings), soundOn_(settings.soundOn) {}

void GameScreen::notify(const std::string& message) {
    message_ = wide(printable(message));
    needsDrawing_ = true;
}

void GameScreen::setMode(Mode mode) {
    mode_ = mode;
    needsDrawing_ = true;
}

void GameScreen::keyDown(Key key) {
    if (held_.insert(key).second) {
        press(key);
    }
}

void GameScreen::focusLost() {
    const bool holdsF11 = held_.count(Key::F11) != 0;
    held_.clear();
    if (holdsF11) {
        held_.insert(Key::F11);
    }
}

void GameScreen::press(Key key) {
    if (key == Key::F11) {
        fullScreenRequest_ = true;
        return;
    }
    if (key == Key::F4) {
        soundOn_ = !soundOn_;
        needsDrawing_ = true;
        return;
    }
    if (mode_ == Mode::Help) {
        if (key == Key::F1 || key == Key::Escape || key == Key::Enter || key == Key::Space) {
            setMode(behindHelp_);
        }
        return;
    }
    if (key == Key::F1) {
        behindHelp_ = mode_;
        setMode(Mode::Help);
        return;
    }
    switch (mode_) {
    case Mode::Playing:
        pressWhilePlaying(key);
        break;
    case Mode::WordEntry:
        pressInWordEntry(key);
        break;
    case Mode::Result:
        if (key == Key::Enter || key == Key::Space) {
            nextRound();
        } else if (key == Key::Escape) {
            finished_ = true;
        }
        break;
    case Mode::Leaving:
        if (key == Key::Enter) {
            finished_ = true;
        } else if (key == Key::Escape) {
            setMode(Mode::Playing);
        }
        break;
    case Mode::Help:
        break;
    }
}

void GameScreen::pressWhilePlaying(Key key) {
    switch (key) {
    case Key::Tab:
        entry_.clear();
        message_.clear();
        setMode(Mode::WordEntry);
        break;
    case Key::Escape:
        setMode(Mode::Leaving);
        break;
    case Key::F2:
        showHint();
        break;
    case Key::F3:
        session_.giveUp();
        message_.clear();
        afterMove();
        break;
    default:
        break;
    }
}

void GameScreen::pressInWordEntry(Key key) {
    switch (key) {
    case Key::Enter:
        guessWord();
        break;
    case Key::Tab:
    case Key::Escape:
        setMode(Mode::Playing);
        break;
    case Key::Backspace:
        if (!entry_.empty()) {
            entry_.pop_back();
            needsDrawing_ = true;
        }
        break;
    default:
        break;
    }
}

void GameScreen::typed(char32_t character) {
    if (isControl(character) || isIgnorable(character)) {
        return;
    }
    if (mode_ == Mode::Playing) {
        guessLetter(character);
    } else if (mode_ == Mode::WordEntry && entry_.size() < kLongestEntry) {
        entry_ = composeAccents(entry_ + character);
        needsDrawing_ = true;
    } else if (mode_ == Mode::Leaving) {
        if (foldCase(character) == U'y') {
            finished_ = true;
        } else if (foldCase(character) == U'n') {
            setMode(Mode::Playing);
        }
    }
}

void GameScreen::click(Point where) {
    if (mode_ == Mode::Help) {
        setMode(behindHelp_);
        return;
    }
    const std::vector<Button> all = buttons();
    for (std::size_t i = 0; i < all.size() && i < layout_.buttons.size(); ++i) {
        if (layout_.buttons[i].box.contains(where)) {
            press(all[i].key);
            return;
        }
    }
    if (mode_ == Mode::Result) {
        if (secondsInResult_ >= kClickPause) {
            nextRound();
        }
        return;
    }
    if (mode_ == Mode::Playing) {
        const std::vector<char32_t> letters = keys();
        for (std::size_t i = 0; i < layout_.keys.size() && i < letters.size(); ++i) {
            if (layout_.keys[i].contains(where)) {
                guessLetter(letters[i]);
                return;
            }
        }
    }
}

void GameScreen::passTime(double seconds) {
    if (mode_ != Mode::Result) {
        return;
    }
    secondsInResult_ += seconds;
    if (settings_.autoNextSeconds && secondsInResult_ >= *settings_.autoNextSeconds) {
        nextRound();
    }
}

void GameScreen::guessLetter(char32_t letter) {
    if (!isLetter(letter)) {
        return;
    }
    reactTo(session_.guessLetter(letter), std::u32string(1, capitalOf(session_.round().keyFor(letter))));
}

void GameScreen::guessWord() {
    const std::u32string typedWord = std::exchange(entry_, {});
    setMode(Mode::Playing);
    message_.clear();
    reactTo(session_.guessWord(typedWord), U"“" + typedWord + U"”");
}

void GameScreen::reactTo(Guess guess, const std::u32string& what) {
    switch (guess) {
    case Guess::Right:
        message_ = what + U" is right.";
        sounds_.push_back(Sound::Right);
        break;
    case Guess::Wrong:
        message_ = what + U" is wrong.";
        sounds_.push_back(Sound::Wrong);
        break;
    case Guess::Repeated:
        message_ = what + U" was already guessed.";
        break;
    case Guess::Ignored:
        return;
    }
    afterMove();
}

void GameScreen::showHint() {
    switch (session_.askForHint()) {
    case HintRequest::Shown:
        message_ = U"The hint costs one error.";
        sounds_.push_back(Sound::Wrong);
        break;
    case HintRequest::NoneInList:
        message_ = U"There is no hint for this word.";
        break;
    case HintRequest::AlreadyVisible:
        message_ = U"The hint is already there.";
        break;
    case HintRequest::Ignored:
        break;
    }
    afterMove();
}

void GameScreen::afterMove() {
    needsDrawing_ = true;
    const Outcome outcome = session_.round().outcome();
    if (outcome == Outcome::Running) {
        return;
    }
    // Only one melody, not the sound of the last letter as well.
    sounds_.clear();
    sounds_.push_back(outcome == Outcome::Won ? Sound::Won : Sound::Lost);
    secondsInResult_ = 0;
    setMode(Mode::Result);
}

void GameScreen::nextRound() {
    session_.nextRound();
    message_.clear();
    entry_.clear();
    setMode(Mode::Playing);
}

std::vector<Sound> GameScreen::takeSounds() {
    std::vector<Sound> sounds = std::exchange(sounds_, {});
    if (!soundOn_) {
        sounds.clear();
    }
    return sounds;
}

bool GameScreen::takeFullScreenRequest() {
    return std::exchange(fullScreenRequest_, false);
}

std::vector<GameScreen::Button> GameScreen::buttons() const {
    const Button sound{soundOn_ ? U"F4 Sound off" : U"F4 Sound on", Key::F4};
    const Button help{U"F1 Help", Key::F1};
    switch (mode_) {
    case Mode::Playing: {
        std::vector<Button> all{{U"Tab Whole word", Key::Tab}};
        if (!session_.round().hintVisible() && !session_.round().hint().empty()) {
            all.push_back({U"F2 Show hint", Key::F2});
        }
        all.push_back({U"F3 Give up", Key::F3});
        all.push_back(sound);
        all.push_back(help);
        return all;
    }
    case Mode::WordEntry:
        return {{U"Enter Guess", Key::Enter}, {U"Escape Back", Key::Escape}};
    case Mode::Result:
        return {{U"Enter Next word", Key::Enter}, sound, help};
    case Mode::Leaving:
        return {{U"Enter Leave", Key::Enter}, {U"Escape Stay", Key::Escape}};
    case Mode::Help:
        break;
    }
    return {};
}

std::vector<char32_t> GameScreen::keys() const {
    std::vector<char32_t> all = session_.keys();
    for (char32_t key : session_.round().guessed()) {
        if (!std::binary_search(session_.keys().begin(), session_.keys().end(), key)) {
            all.push_back(key);
        }
    }
    return all;
}

std::vector<PanelRow> GameScreen::panel() const {
    using Tone = PanelRow::Tone;
    const Round& round = session_.round();
    switch (mode_) {
    case Mode::WordEntry:
        return {{U"Type the whole word", 1, Tone::Normal},
                {entry_ + U"|", 1.6f, Tone::Input},
                {U"Enter: guess it   Escape: back to the letters", 0.8f, Tone::Normal}};
    case Mode::Leaving:
        return {{U"Leave this round?", 1.4f, Tone::Normal}, {U"Enter: leave   Escape: stay", 1, Tone::Normal}};
    case Mode::Result: {
        const bool isWon = round.outcome() == Outcome::Won;
        const std::u32string title = isWon ? U"You win!" : round.gaveUp() ? U"You gave up." : U"You lose!";
        const std::u32string points = wide(std::to_string(round.points())) + U" points, " +
                                      counted(static_cast<std::uint64_t>(round.errors()), U"error");
        return {{title, 1.5f, isWon ? Tone::Good : Tone::Bad},
                {U"The word is “" + wide(round.word()) + U"”", 1, Tone::Normal},
                {points, 1, Tone::Normal},
                {U"Enter: next word", 1, Tone::Normal}};
    }
    case Mode::Playing:
    case Mode::Help:
        break;
    }
    return {};
}

ScreenText GameScreen::describe() const {
    const Round& round = session_.round();
    const Statistics& total = session_.total();
    ScreenText text;
    text.cells = round.cells();
    const std::pair<const char32_t*, std::uint64_t> counters[] = {{U"Won", total.won},
                                                                 {U"Lost", total.lost},
                                                                 {U"Series", total.series},
                                                                 {U"Best", total.bestSeries},
                                                                 {U"Points", total.points}};
    for (const auto& [name, value] : counters) {
        text.counters += (text.counters.empty() ? U"" : U"   ") + std::u32string(name) + U" " + wide(std::to_string(value));
    }
    text.source = shortSource(settings_.listName);
    text.count = counted(static_cast<std::uint64_t>(round.letterCount()), U"letter") + U", " +
                 wide(std::to_string(round.errors())) + U" of " + wide(std::to_string(round.maxErrors())) + U" errors";
    if (round.hint().empty()) {
        text.hint = U"no hint";
    } else if (round.hintVisible() || round.outcome() != Outcome::Running) {
        text.hint = wide(round.hint());
    } else {
        text.hint = U"The hint is hidden. F2 shows it and costs one error.";
    }
    text.message = message_;
    text.keys = keys();
    for (const Button& button : buttons()) {
        text.buttons.push_back(button.label);
    }
    text.panel = panel();
    return text;
}

void GameScreen::draw(Canvas& canvas) {
    needsDrawing_ = false;
    canvas.clear(kPaper);
    if (mode_ == Mode::Help) {
        drawHelp(canvas);
        return;
    }
    const Round& round = session_.round();
    layout_ = arrange(describe(), canvas.width(), canvas.height());
    drawBlock(canvas, layout_.counters, kQuiet);
    drawBlock(canvas, layout_.source, kQuiet);
    drawWord(canvas, layout_);
    drawBlock(canvas, layout_.count, kQuiet);
    drawBlock(canvas, layout_.hint, round.hint().empty() ? kQuiet : kHint);
    drawBlock(canvas, layout_.message, kInk);
    drawPicture(canvas, layout_.picture,
                round.outcome() == Outcome::Won ? freePicture() : hangingPicture(round.errors(), round.maxErrors()));
    if (layout_.panel.empty()) {
        drawKeys(canvas, layout_);
    } else {
        drawPanel(canvas, layout_);
    }
    for (const TextBlock& button : layout_.buttons) {
        const float corner = button.box.height * 0.2f;
        canvas.box(button.box, kFaint, corner);
        canvas.frame(button.box, 1.5f, kLine, corner);
        drawBlock(canvas, button, kInk);
    }
}

void GameScreen::drawWord(Canvas& canvas, const Layout& layout) const {
    const Round& round = session_.round();
    const float size = layout.wordSize;
    const float pen = penThickness(size);
    for (std::size_t i = 0; i < round.cells().size(); ++i) {
        const Box& place = layout.cells[i];
        const float base = place.y + size * kCellBase;
        const bool isKnown = round.isKnown(i);
        const bool isMissed = !isKnown && round.outcome() != Outcome::Running;
        if (!isKnown) {
            // Under a missed letter the line moves down, so that letters with a tail stay readable.
            const float y = isMissed ? base + size * 0.43f : base;
            const float half = size * 0.48f;
            canvas.line({place.centre().x - half, y}, {place.centre().x + half, y}, pen, isMissed ? kBad : kInk);
        }
        if (isKnown || isMissed) {
            const std::u32string& letter = round.cells()[i].shown;
            const float x = place.centre().x - textWidth(letter, size) / 2;
            drawText(canvas, letter, {x, base}, size, isMissed ? kBad : kInk);
        }
    }
}

void GameScreen::drawKeys(Canvas& canvas, const Layout& layout) const {
    const Round& round = session_.round();
    const std::vector<char32_t> letters = keys();
    for (std::size_t i = 0; i < layout.keys.size(); ++i) {
        const Box& place = layout.keys[i];
        const char32_t key = letters[i];
        const bool isUsed = round.wasGuessed(key);
        const bool isRight = isUsed && round.isInWord(key);
        const float corner = place.width * 0.18f;
        if (isRight) {
            canvas.box(place, kGood, corner);
        } else {
            canvas.frame(place, 1.5f, isUsed ? kLine : kQuiet, corner);
        }
        const std::u32string label(1, capitalOf(key));
        const TextBlock text = fitText(label, place.shrunk(place.width * 0.06f), place.width, Align::Centre, false);
        drawBlock(canvas, text, isRight ? kPaper : isUsed ? kBad : kInk);
        if (isUsed && !isRight) {
            const Box cross = place.shrunk(place.width * 0.16f);
            canvas.line({cross.x, cross.bottom()}, {cross.right(), cross.y}, penThickness(text.size), kBad);
        }
    }
}

void GameScreen::drawPanel(Canvas& canvas, const Layout& layout) const {
    const std::vector<PanelRow> rows = panel();
    canvas.box(layout.keyArea, kFaint, 8);
    canvas.frame(layout.keyArea, 1.5f, kLine, 8);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const TextBlock& block = layout.panel[i];
        Color color = kInk;
        if (rows[i].tone == PanelRow::Tone::Good) {
            color = kGood;
        } else if (rows[i].tone == PanelRow::Tone::Bad) {
            color = kBad;
        } else if (rows[i].tone == PanelRow::Tone::Input) {
            canvas.box(block.box, kPaper, 6);
            canvas.frame(block.box, 1.5f, kQuiet, 6);
        }
        drawBlock(canvas, block, color);
    }
}

void GameScreen::drawHelp(Canvas& canvas) const {
    const HelpLayout page = arrangeHelp(U"Hangman: guess the word before the figure is complete", helpRows(),
                                        canvas.width(), canvas.height());
    drawBlock(canvas, page.title, kInk);
    for (const auto& [key, meaning] : page.rows) {
        drawBlock(canvas, key, kHint);
        drawBlock(canvas, meaning, kInk);
    }
}

} // namespace hangman
