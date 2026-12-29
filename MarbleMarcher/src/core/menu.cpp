#include "core/menu.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "core/tricks.hpp"

namespace marble {
namespace {

constexpr Colour white{0.96f, 0.97f, 1.0f, 1.0f};
constexpr Colour faint{0.72f, 0.77f, 0.86f, 1.0f};
constexpr Colour bright{1.0f, 0.86f, 0.42f, 1.0f};
constexpr double narrowest = 240;   // width of the layout in units; its height is always at least 480
constexpr double widest = 440;
constexpr double highest = 480;

struct Range {
    int low, high, step;
};

std::optional<Range> rangeOf(SettingItem item) {
    switch (item) {
        case SettingItem::music:
        case SettingItem::sounds: return Range{0, 100, 5};
        case SettingItem::mouse: return Range{10, 400, 10};
        case SettingItem::picture: return Range{20, 200, 5};  // 20 stands for "automatic"
        default: return std::nullopt;
    }
}

int numberOf(const Settings& settings, SettingItem item) {
    switch (item) {
        case SettingItem::music: return settings.music;
        case SettingItem::sounds: return settings.sounds;
        case SettingItem::mouse: return settings.mouse;
        case SettingItem::picture: return settings.picture == 0 ? 20 : settings.picture;
        case SettingItem::inverted: return settings.inverted;
        case SettingItem::fullScreen: return settings.fullScreen;
        case SettingItem::frameRate: return settings.frameRate;
        case SettingItem::calm: return settings.calm;
    }
    return 0;
}

void setNumber(Settings& settings, SettingItem item, int value) {
    if (const auto range = rangeOf(item)) {
        value = std::clamp(value, range->low, range->high);
    }
    switch (item) {
        case SettingItem::music: settings.music = value; break;
        case SettingItem::sounds: settings.sounds = value; break;
        case SettingItem::mouse: settings.mouse = value; break;
        case SettingItem::picture: settings.picture = value < 25 ? 0 : value; break;
        case SettingItem::inverted: settings.inverted = value != 0; break;
        case SettingItem::fullScreen: settings.fullScreen = value != 0; break;
        case SettingItem::frameRate: settings.frameRate = value != 0; break;
        case SettingItem::calm: settings.calm = value != 0; break;
    }
}

struct SettingRow {
    SettingItem item;
    const char* label;
};
constexpr std::array<SettingRow, 8> settingRows = {{
    {SettingItem::music, "Music"},
    {SettingItem::sounds, "Sounds"},
    {SettingItem::mouse, "Mouse speed"},
    {SettingItem::inverted, "Mouse up is down"},
    {SettingItem::fullScreen, "Full screen"},
    {SettingItem::picture, "Picture size"},
    {SettingItem::frameRate, "Pictures per second"},
    {SettingItem::calm, "Less motion"},
}};

std::string keysText(const Bindings& bindings, Action action, const std::function<std::string(int)>& name) {
    std::string text;
    for (int slot = 0; slot < 2; ++slot) {
        const int place = bindings.place(action, slot);
        if (place != 0) {
            text += (text.empty() ? "" : ", ") + (name ? name(place) : std::to_string(place));
        }
    }
    return text.empty() ? "none" : text;
}

}  // namespace

void stepSetting(Settings& settings, SettingItem item, int direction) {
    const auto range = rangeOf(item);
    const int now = numberOf(settings, item);
    setNumber(settings, item, range ? now + (direction < 0 ? -range->step : range->step) : !now);
}

void placeSetting(Settings& settings, SettingItem item, double part) {
    if (const auto range = rangeOf(item)) {
        const double wanted = range->low + std::clamp(part, 0.0, 1.0) * (range->high - range->low);
        setNumber(settings, item, static_cast<int>(std::lround(wanted / range->step)) * range->step);
    } else {
        stepSetting(settings, item, 1);
    }
}

double settingPart(const Settings& settings, SettingItem item) {
    const auto range = rangeOf(item);
    if (!range) return -1;
    return static_cast<double>(numberOf(settings, item) - range->low) / (range->high - range->low);
}

std::string settingText(const Settings& settings, SettingItem item, int automaticPercent) {
    const int value = numberOf(settings, item);
    if (item == SettingItem::picture && settings.picture == 0) {
        return "auto, " + std::to_string(automaticPercent) + " %";
    }
    if (rangeOf(item)) {
        return value == 0 ? "off" : std::to_string(value) + " %";
    }
    return value != 0 ? "on" : "off";
}

Box TextLine::box() const {
    const double width = textWidth(text, size);
    const double from = align == Overlay::Align::left ? x : align == Overlay::Align::centre ? x - width / 2 : x - width;
    return {from, y - size, width, size};
}

void Menu::enterPage(Page page) {
    page_ = page;
    focus_ = 0;
    focusChosen_ = false;
    waiting_.reset();
}

void Menu::open(Page page) {
    before_.push_back(page_);
    enterPage(page);
}

void Menu::replace(Page page) {
    before_.clear();
    enterPage(page);
}

Menu::Answer Menu::back() {
    if (waiting_) {
        waiting_.reset();
        return {};
    }
    if (page_ == Page::pause) return {Command::resume, 0, 0, false};
    if (page_ == Page::interlude) return {Command::goOn, 0, 0, false};
    if (page_ == Page::finale) return {Command::leaveLevel, 0, 0, false};
    if (!before_.empty()) {
        const Page page = before_.back();
        before_.pop_back();
        enterPage(page);
        return {Command::back, 0, 0, false};
    }
    return {};
}

void Menu::showLevelPage(int page, int levelCount) {
    const int last = std::max((levelCount - 1) / levelsPerPage, 0);
    levelPage_ = std::clamp(page, 0, last);
}

// Entries below each other, all inside the used area.
void Menu::arrangeList(const std::vector<Entry>& entries, double top, double width) {
    const double bottom = 468;
    const double pitch = std::min(40.0, (bottom - top) / static_cast<double>(entries.size()));
    const double x = left_ + (wide_ - width) / 2;
    for (Entry entry : entries) {
        entry.box = {x, top, width, pitch - 5};
        layout_.entries.push_back(entry);
        top += pitch;
    }
}

double Menu::paragraph(double y, const std::string& text, Colour colour) {
    for (const std::string& line : wrapText(text, smallestText, wide_ - 24)) {
        layout_.lines.push_back({left_ + wide_ / 2, y, smallestText, line, colour, Overlay::Align::centre});
        y += 20;
    }
    return y;
}

void Menu::addMessages(const MenuFacts& facts, double y) {
    for (const std::string& message : facts.messages) {
        for (const std::string& line : wrapText(message, smallestText, wide_ - 24)) {
            if (y > 472) return;
            layout_.lines.push_back({left_ + wide_ / 2, y, smallestText, line, bright, Overlay::Align::centre});
            y += 18;
        }
    }
}

void Menu::arrangeLevels(const MenuFacts& facts) {
    const std::vector<Level>& levels = *facts.levels;
    levelCount_ = static_cast<int>(levels.size());
    showLevelPage(levelPage_, levelCount_);
    const int pages = (levelCount_ - 1) / levelsPerPage + 1;
    const int columns = wide_ >= 400 ? 3 : 2;
    const int rows = levelsPerPage / columns;
    const double gap = 6;
    const double cellWidth = (wide_ - 16 - gap * (columns - 1)) / columns;
    const double cellHeight = (264 - gap * (rows - 1)) / rows;
    const auto open = [&](int number) { return facts.practice || facts.store->unlocked(number, levels); };

    layout_.lines.push_back({left_ + wide_ / 2, 34, 18,
                             "Levels " + std::to_string(levelPage_ + 1) + " / " + std::to_string(pages), white,
                             Overlay::Align::centre});
    const int first = levelPage_ * levelsPerPage;
    for (int i = 0; i < levelsPerPage && first + i < levelCount_; ++i) {
        const int number = first + i + 1;
        const Level& level = levels[static_cast<std::size_t>(number - 1)];
        const auto best = facts.store->best(number, level);
        Entry entry;
        entry.box = {left_ + 8 + (i % columns) * (cellWidth + gap), 48 + (i / columns) * (cellHeight + gap), cellWidth, cellHeight};
        entry.label = std::to_string(number);
        entry.value = !open(number) ? "???" : best ? timeText(*best) : "open";
        entry.command = Command::startLevel;
        entry.argument = number;
        entry.enabled = open(number);
        entry.small = true;
        layout_.entries.push_back(entry);
    }

    // What there is to know about the chosen level.
    chosenLevel_ = std::clamp(chosenLevel_, 1, levelCount_);
    const Level& level = levels[static_cast<std::size_t>(chosenLevel_ - 1)];
    const auto best = facts.store->best(chosenLevel_, level);
    const double middle = left_ + wide_ / 2;
    double y = 334;
    if (!open(chosenLevel_)) {
        layout_.lines.push_back({middle, y, 14, std::to_string(chosenLevel_) + "  ???", faint, Overlay::Align::centre});
        layout_.lines.push_back({middle, y + 22, smallestText, "Locked: finish level " + std::to_string(chosenLevel_ - 1) + " first",
                                 white, Overlay::Align::centre});
    } else {
        layout_.lines.push_back({middle, y, 14, std::to_string(chosenLevel_) + "  " + level.name, bright, Overlay::Align::centre});
        layout_.lines.push_back({middle, y + 22, smallestText, best ? "best time " + timeText(*best) : "not finished yet", white,
                                 Overlay::Align::centre});
    }
    if (level.medals[0] > 0) {
        static constexpr std::array<const char*, 3> names = {"gold", "silver", "bronze"};
        for (std::size_t i = 0; i < 3; ++i) {
            const bool won = best && *best <= level.medals[i];
            layout_.lines.push_back({left_ + wide_ * (0.18 + 0.32 * static_cast<double>(i)), y + 44, smallestText,
                                     std::string(won ? "* " : "") + names[i], won ? bright : faint, Overlay::Align::centre});
            layout_.lines.push_back({left_ + wide_ * (0.18 + 0.32 * static_cast<double>(i)), y + 62, smallestText,
                                     timeText(level.medals[i]), won ? bright : faint, Overlay::Align::centre});
        }
    }

    const double buttonWidth = (wide_ - 16 - gap * 3) / 4;
    const auto button = [&](int slot, const char* label, Command command, int argument, bool enabled) {
        Entry entry;
        entry.box = {left_ + 8 + slot * (buttonWidth + gap), 414, buttonWidth, 30};
        entry.label = label;
        entry.command = command;
        entry.argument = argument;
        entry.enabled = enabled;
        layout_.entries.push_back(entry);
    };
    button(0, "<", Command::turnPage, -1, levelPage_ > 0);
    button(1, "Watch", Command::watchRun, chosenLevel_, facts.store->bestRun(chosenLevel_, level).has_value());
    button(2, "Back", Command::back, 0, true);
    button(3, ">", Command::turnPage, 1, levelPage_ + 1 < pages);
}

void Menu::arrangeKeyList(const MenuFacts& facts) {
    struct Row {
        std::string what, how;
    };
    std::vector<Row> rows;
    const Bindings& keys = facts.settings->keys;
    for (const ActionInfo& info : actions()) {
        rows.push_back({info.label, keysText(keys, info.action, facts.keyName)});
    }
    rows.push_back({"Turn the camera", "mouse"});
    rows.push_back({"Camera distance", "wheel"});
    rows.push_back({"Restart level", "right button"});
    rows.push_back({"Pause", "middle button"});
    rows.push_back({"Skip the flight", "Space, click"});
    rows.push_back({"Faster flight", "left button"});
    double y = 62;
    for (const Row& row : rows) {
        layout_.lines.push_back({left_ + 12, y, smallestText, row.what, faint, Overlay::Align::left});
        layout_.lines.push_back({left_ + wide_ - 12, y, smallestText, row.how, white, Overlay::Align::right});
        y += 24;
    }
}

const Layout& Menu::arrange(int width, int height, const MenuFacts& facts) {
    layout_ = {};
    // The layout is as wide as the window allows between `narrowest` and `widest`; what is left over stays free.
    const double aspect = static_cast<double>(width) / height;
    wide_ = std::clamp(highest * aspect, narrowest, widest);
    high_ = std::max(highest, wide_ / aspect);
    const double unit = std::min(height / highest, width / narrowest);
    layout_.unit = unit;
    left_ = (width / unit - wide_) / 2;
    const double middle = left_ + wide_ / 2;
    const auto heading = [&](const char* text) {
        layout_.lines.push_back({middle, 34, 18, text, white, Overlay::Align::centre});
    };
    const auto entry = [](std::string label, Command command, int argument = 0) {
        Entry made;
        made.label = std::move(label);
        made.command = command;
        made.argument = argument;
        return made;
    };
    const auto opens = [&](const char* label, Page page) { return entry(label, Command::open, static_cast<int>(page)); };
    const double listWidth = std::min(wide_ - 24, 300.0);

    switch (page_) {
        case Page::none:
        case Page::watch: break;
        case Page::title: {
            const double size = std::min(34.0, 34.0 * (wide_ - 24) / textWidth("Marble Marcher", 34));
            layout_.lines.push_back({middle, 78, size, "Marble Marcher", bright, Overlay::Align::centre});
            paragraph(106, "Roll to the flag. What you see is what you touch.", white);
            std::vector<Entry> list{entry("Play", Command::play, 1)};
            if (facts.nextLevel > 1) {
                list.insert(list.begin(), entry("Continue with level " + std::to_string(facts.nextLevel), Command::play, facts.nextLevel));
                list[1].label = "Play from level 1";
            }
            list.insert(list.end(), {opens("Levels", Page::levels), opens("Controls", Page::controls),
                         opens("Settings", Page::settings), opens("Watch a landscape", Page::watch), entry("Quit", Command::quit)});
            arrangeList(list, 136, listWidth);
            addMessages(facts, 430);
            layout_.lines.push_back({middle, 470, smallestText, "\xc2\xa9 Marble Marcher", faint, Overlay::Align::centre});
            break;
        }
        case Page::levels: arrangeLevels(facts); break;
        case Page::controls: {
            heading("Controls");
            arrangeKeyList(facts);
            const bool haveTricks = facts.practice || facts.store->allFinished(*facts.levels);
            std::vector<Entry> list{opens("Keys", Page::keys)};
            if (haveTricks) list.push_back(opens("Tricks", Page::tricks));
            list.push_back(entry("Back", Command::back));
            const double each = (wide_ - 24 - 6 * (static_cast<double>(list.size()) - 1)) / static_cast<double>(list.size());
            for (std::size_t i = 0; i < list.size(); ++i) {
                list[i].box = {left_ + 12 + static_cast<double>(i) * (each + 6), 412, each, 32};
                list[i].small = false;
                layout_.entries.push_back(list[i]);
            }
            break;
        }
        case Page::tricks: {
            heading("Tricks");
            double y = 64;
            for (const TrickInfo& info : tricks()) {
                layout_.lines.push_back({left_ + 12, y, smallestText, info.name, faint, Overlay::Align::left});
                layout_.lines.push_back({left_ + wide_ - 12, y, smallestText, facts.keyName ? facts.keyName(info.key) : "", white,
                                         Overlay::Align::right});
                y += 26;
            }
            y = paragraph(y + 8, "While \"Change numbers\" is on, the keys 1 to 9 choose a number and the wheel changes it.", white);
            paragraph(y + 4, "Runs with tricks are not saved.", bright);
            arrangeList({entry("Back", Command::back)}, 428, listWidth);
            break;
        }
        case Page::settings: {
            heading("Settings");
            std::vector<Entry> list;
            for (const SettingRow& row : settingRows) {
                Entry made = entry(row.label, Command::changeSetting, static_cast<int>(row.item));
                made.value = settingText(*facts.settings, row.item, facts.automaticPercent);
                made.slider = settingPart(*facts.settings, row.item);
                list.push_back(made);
            }
            list.push_back(opens("Change keys", Page::keys));
            list.push_back(entry("Back", Command::back));
            arrangeList(list, 52, wide_ - 24);
            addMessages(facts, 472);
            break;
        }
        case Page::keys: {
            heading("Change keys");
            std::vector<Entry> list;
            for (const ActionInfo& info : actions()) {
                Entry made = entry(info.label, Command::chooseKey, static_cast<int>(info.action));
                made.value = waiting_ == info.action ? "press a key" : keysText(facts.settings->keys, info.action, facts.keyName);
                list.push_back(made);
            }
            list.push_back(entry("Usual keys", Command::usualKeys));
            list.push_back(entry("Back", Command::back));
            arrangeList(list, 52, wide_ - 24);
            break;
        }
        case Page::pause:
            heading("Pause");
            arrangeList({entry("Continue", Command::resume), entry("Restart level", Command::restart),
                         opens("Controls", Page::controls), opens("Settings", Page::settings),
                         entry("Quit to the menu", Command::leaveLevel)},
                        120, listWidth);
            addMessages(facts, 350);
            break;
        case Page::interlude: {
            heading("Half of the way");
            double y = paragraph(110, "You have crossed the quiet landscapes. The next ones are higher, smaller and some of them move.", white);
            y = paragraph(y + 12, "A moving floor carries you, a moving wall pushes you. Wait for the right moment.", white);
            y = paragraph(y + 12, "All times so far: " + timeText(facts.runSteps), bright);
            arrangeList({entry("Go on", Command::goOn)}, std::max(330.0, y - 8), listWidth);
            break;
        }
        case Page::finale: {
            heading("The last flag");
            double y = paragraph(110, "You have been to all " + std::to_string(facts.levels->size()) + " landscapes.", white);
            y = paragraph(y + 12, "All times together: " + timeText(facts.runSteps), bright);
            y = paragraph(y + 12, "Now there are tricks: look at the page with the controls. And every medal time can be beaten.", white);
            arrangeList({entry("To the menu", Command::leaveLevel)}, std::max(330.0, y - 8), listWidth);
            break;
        }
    }

    // From units to picture points.
    for (Entry& made : layout_.entries) {
        made.box = {made.box.x * unit, made.box.y * unit, made.box.width * unit, made.box.height * unit};
    }
    for (TextLine& line : layout_.lines) {
        line.x *= unit;
        line.y *= unit;
        line.size *= unit;
    }
    if (page_ != Page::none && page_ != Page::watch) {
        layout_.panel = {left_ * unit, 0, wide_ * unit, highest * unit};
    }

    const int count = static_cast<int>(layout_.entries.size());
    if (!focusChosen_ && page_ == Page::levels) {
        for (int i = 0; i < count; ++i) {
            if (layout_.entries[static_cast<std::size_t>(i)].command == Command::startLevel &&
                layout_.entries[static_cast<std::size_t>(i)].argument == chosenLevel_) {
                focus_ = i;
            }
        }
    }
    focus_ = count == 0 ? 0 : std::clamp(focus_, 0, count - 1);
    return layout_;
}

void Menu::draw(Overlay& overlay) const {
    const double unit = layout_.unit;
    if (layout_.panel.width > 0) {
        overlay.box(layout_.panel, 0, {0.03f, 0.05f, 0.10f, 0.58f});
    }
    for (std::size_t i = 0; i < layout_.entries.size(); ++i) {
        const Entry& entry = layout_.entries[i];
        const Box& box = entry.box;
        const bool focused = static_cast<int>(i) == focus_;
        if (focused) {  // a frame, besides the colour
            overlay.box({box.x - 2 * unit, box.y - 2 * unit, box.width + 4 * unit, box.height + 4 * unit}, 7 * unit, bright);
        }
        overlay.box(box, 5 * unit, focused ? Colour{0.16f, 0.22f, 0.36f, 1.0f} : Colour{0.10f, 0.14f, 0.24f, 0.85f});
        if (entry.slider >= 0) {
            overlay.box({box.x, box.y + box.height - 4 * unit, std::max(box.width * entry.slider, 4 * unit), 4 * unit}, 2 * unit, bright);
        }
        const Colour colour = !entry.enabled ? Colour{0.55f, 0.59f, 0.68f, 1.0f} : focused ? bright : white;
        const double size = Menu::smallestText * unit;
        const double base = box.y + box.height / 2 + size / 2 - (entry.slider >= 0 ? 1.5 * unit : 0);
        if (entry.value.empty()) {
            overlay.text(box.x + box.width / 2, base, size, entry.label, colour, Overlay::Align::centre);
        } else {
            overlay.text(box.x + 9 * unit, base, size, entry.label, colour);
            overlay.text(box.x + box.width - 9 * unit, base, size, entry.value, colour, Overlay::Align::right);
        }
    }
    for (const TextLine& line : layout_.lines) {
        overlay.text(line.x, line.y, line.size, line.text, line.colour, line.align);
    }
}

Menu::Answer Menu::take(int index) {
    const Entry entry = layout_.entries[static_cast<std::size_t>(index)];
    if (entry.command == Command::startLevel) {
        chosenLevel_ = entry.argument;
    }
    if (!entry.enabled) {
        return {};
    }
    switch (entry.command) {
        case Command::open:
            open(static_cast<Page>(entry.argument));
            return {Command::open, entry.argument, 0, false};
        case Command::back: return back();
        case Command::turnPage:
            showLevelPage(levelPage_ + entry.argument, levelCount_);
            chosenLevel_ = levelPage_ * levelsPerPage + 1;
            focusChosen_ = false;
            return {Command::turnPage, entry.argument, 0, false};
        case Command::chooseKey: waiting_ = static_cast<Action>(entry.argument); break;
        default: break;
    }
    return {entry.command, entry.argument, 0, false};
}

Menu::Answer Menu::pointAt(double x, double y) {
    Answer answer;
    for (std::size_t i = 0; i < layout_.entries.size(); ++i) {
        if (layout_.entries[i].box.holds(x, y)) {
            answer.focusMoved = focus_ != static_cast<int>(i);
            focus_ = static_cast<int>(i);
            focusChosen_ = true;
            if (layout_.entries[i].command == Command::startLevel) {
                chosenLevel_ = layout_.entries[i].argument;
            }
        }
    }
    return answer;
}

Menu::Answer Menu::click(double x, double y) {
    if (waiting_) {
        waiting_.reset();
        return {};
    }
    for (std::size_t i = 0; i < layout_.entries.size(); ++i) {
        const Entry& entry = layout_.entries[i];
        if (!entry.box.holds(x, y)) continue;
        focus_ = static_cast<int>(i);
        focusChosen_ = true;
        if (entry.command == Command::changeSetting && entry.slider >= 0) {
            const double inset = 6 * layout_.unit;  // so that both ends can be reached
            return {Command::placeSetting, entry.argument, (x - entry.box.x - inset) / (entry.box.width - 2 * inset), false};
        }
        return take(static_cast<int>(i));
    }
    return {};
}

// Goes to the nearest entry in a direction; from the end of a list to its beginning.
void Menu::moveFocus(int dx, int dy) {
    if (layout_.entries.empty()) return;
    const auto middle = [&](int i) {
        const Box& box = layout_.entries[static_cast<std::size_t>(i)].box;
        return std::pair(box.x + box.width / 2, box.y + box.height / 2);
    };
    const auto [x, y] = middle(focus_);
    int best = -1;
    double least = 0;
    for (const bool around : {false, true}) {
        for (int i = 0; i < static_cast<int>(layout_.entries.size()); ++i) {
            const auto [ox, oy] = middle(i);
            const double along = (ox - x) * dx + (oy - y) * dy;
            const double aside = std::abs((ox - x) * dy) + std::abs((oy - y) * dx);
            if (i == focus_ || (around ? along >= 0 : along <= layout_.unit)) continue;
            const double cost = along + 2.2 * aside;  // going around, `along` is negative: the farthest entry wins
            if (best < 0 || cost < least) {
                best = i;
                least = cost;
            }
        }
        if (best >= 0) break;
    }
    if (best >= 0) {
        focus_ = best;
        focusChosen_ = true;
        const Entry& entry = layout_.entries[static_cast<std::size_t>(best)];
        if (entry.command == Command::startLevel) chosenLevel_ = entry.argument;
    }
}

Menu::Answer Menu::key(int place) {
    if (waiting_) {
        const Action action = *waiting_;
        waiting_.reset();
        // Escape gives up, except for the action that it belongs to.
        if (place == place::escape && action != Action::pause) return {};
        return {Command::bindKey, static_cast<int>(action), static_cast<double>(place), false};
    }
    if (page_ == Page::watch) return back();
    if (place == place::escape || place == place::backspace) return back();
    if (layout_.entries.empty()) return {};

    const Entry& entry = layout_.entries[static_cast<std::size_t>(focus_)];
    const int old = focus_;
    switch (place) {
        case place::up: moveFocus(0, -1); break;
        case place::down: moveFocus(0, 1); break;
        case place::left:
        case place::right: {
            const int direction = place == place::left ? -1 : 1;
            if (entry.command == Command::changeSetting) {
                return {Command::changeSetting, entry.argument, static_cast<double>(direction), false};
            }
            moveFocus(direction, 0);
            break;
        }
        case place::enter:
        case place::keypadEnter:
        case place::space: {
            Answer answer = take(focus_);
            if (answer.command == Command::changeSetting) answer.part = 1;
            return answer;
        }
        default: return {};
    }
    Answer answer;
    answer.focusMoved = focus_ != old;
    return answer;
}

}  // namespace marble
