// The pages of the menu for windows of every shape, with mouse and keyboard.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>

#include "core/display.hpp"
#include "core/menu.hpp"
#include "core/tricks.hpp"
#include "folder.hpp"
#include "level_texts.hpp"

namespace marble {
namespace {

struct Size {
    int width, height;
};
// The sizes at the ends of what is promised, and the usual ones.
const std::vector<Size> sizes = {{320, 180}, {1280, 720},  {3440, 1440}, {600, 1200}, {480, 480},
                                 {640, 160}, {1920, 1080}, {5120, 1440}, {720, 1440}, {1024, 768}};

const std::vector<Page> pages = {Page::title, Page::levels, Page::controls, Page::tricks,    Page::settings,
                                 Page::keys,  Page::pause,  Page::interlude, Page::finale};

struct Desk {
    Desk() : store("") {
        for (int i = 0; i < 30; ++i) levels.push_back(testing_levels::plain());
        facts.levels = &levels;
        facts.store = &store;
        facts.settings = &store.settings();
        facts.keyName = [](int place) { return "Key " + std::to_string(place); };
        facts.runSteps = 123456;
    }
    std::vector<Level> levels;
    Store store;
    MenuFacts facts;
    Menu menu;
};

// Everything that is on a page lies in the window and nothing covers anything else.
void expectTidy(const Layout& layout, const Size& size, const std::string& where) {
    std::vector<std::pair<Box, std::string>> things;
    for (const Entry& entry : layout.entries) {
        things.emplace_back(entry.box, entry.label);
        const double text = textWidth(entry.label, 12 * layout.unit) + textWidth(entry.value, 12 * layout.unit);
        EXPECT_LE(text, entry.box.width) << where << ": '" << entry.label << "' '" << entry.value << "' does not fit";
        EXPECT_GE(entry.box.height, 12 * layout.unit) << where;
        EXPECT_TRUE(canShow(entry.label) && canShow(entry.value)) << where;
    }
    for (const TextLine& line : layout.lines) {
        things.emplace_back(line.box(), line.text);
        EXPECT_TRUE(canShow(line.text)) << where << ": " << line.text;
        // At a height of 480, 12 points; in very narrow windows the width decides.
        EXPECT_GE(line.size, 12 * std::min(size.height / 480.0, size.width / 240.0) - 1e-9) << where;
    }
    for (std::size_t i = 0; i < things.size(); ++i) {
        EXPECT_TRUE(things[i].first.inside(size.width, size.height)) << where << ": '" << things[i].second << "' is not inside";
        for (std::size_t k = 0; k < i; ++k) {
            EXPECT_FALSE(things[i].first.overlaps(things[k].first))
                << where << ": '" << things[i].second << "' lies over '" << things[k].second << "'";
        }
    }
}

TEST(Menu, EveryPageFitsIntoEveryWindow) {
    for (const bool practice : {false, true}) {
        for (const Size& size : sizes) {
            for (const Page page : pages) {
                Desk desk;
                desk.facts.practice = practice;
                desk.menu.replace(page);
                for (int levelPage = 0; levelPage < (page == Page::levels ? 3 : 1); ++levelPage) {
                    desk.menu.showLevelPage(levelPage, 30);
                    const Layout& layout = desk.menu.arrange(size.width, size.height, desk.facts);
                    expectTidy(layout, size, "page " + std::to_string(static_cast<int>(page)) + " at " +
                                                 std::to_string(size.width) + "x" + std::to_string(size.height));
                    EXPECT_FALSE(layout.entries.empty());
                }
            }
        }
    }
}

// Starting from the first entry the arrow keys lead to every other one.
TEST(Menu, EveryEntryIsReachedWithTheKeyboard) {
    for (const Size& size : sizes) {
        for (const Page page : pages) {
            Desk desk;
            desk.facts.practice = true;
            desk.menu.replace(page);
            const auto count = desk.menu.arrange(size.width, size.height, desk.facts).entries.size();
            std::set<int> reached{desk.menu.focus()};
            std::vector<Menu> open{desk.menu};
            while (!open.empty()) {
                const Menu from = open.back();
                open.pop_back();
                for (const int key : {place::up, place::down, place::left, place::right}) {
                    Menu next = from;
                    next.key(key);
                    next.arrange(size.width, size.height, desk.facts);
                    if (reached.insert(next.focus()).second) open.push_back(next);
                }
            }
            EXPECT_EQ(reached.size(), count) << "page " << static_cast<int>(page) << " at " << size.width;
        }
    }
}

const Entry& entryNamed(const Layout& layout, const std::string& label) {
    for (const Entry& entry : layout.entries) {
        if (entry.label == label) return entry;
    }
    throw std::runtime_error("no entry " + label);
}

TEST(Menu, AClickUsesItsOwnPosition) {
    Desk desk;
    const Layout layout = desk.menu.arrange(1280, 720, desk.facts);
    const Box play = entryNamed(layout, "Play").box;
    const Box quit = entryNamed(layout, "Quit").box;
    desk.menu.pointAt(play.x + 5, play.y + 5);  // the pointer was seen here last
    EXPECT_EQ(desk.menu.click(quit.x + 5, quit.y + 5).command, Command::quit);
    desk.menu.pointAt(quit.x + 5, quit.y + 5);
    EXPECT_EQ(desk.menu.click(1, 1).command, Command::none);  // beside everything
    EXPECT_EQ(desk.menu.click(play.x + 5, play.y + 5).command, Command::play);
}

TEST(Menu, PagesOpenAndCloseWithTheKeyboard) {
    Desk desk;
    Menu& menu = desk.menu;
    const auto press = [&](int key) {
        menu.arrange(1280, 720, desk.facts);
        return menu.key(key);
    };
    const auto choose = [&](const std::string& label) {
        for (int i = 0; i < 40; ++i) {
            const Layout& layout = menu.arrange(1280, 720, desk.facts);
            if (layout.entries[static_cast<std::size_t>(menu.focus())].label == label) return menu.key(place::enter);
            menu.key(place::down);
        }
        ADD_FAILURE() << label << " was not found";
        return Menu::Answer{};
    };
    choose("Settings");
    EXPECT_EQ(menu.page(), Page::settings);
    choose("Change keys");
    EXPECT_EQ(menu.page(), Page::keys);
    press(place::escape);
    EXPECT_EQ(menu.page(), Page::settings);
    press(place::escape);
    EXPECT_EQ(menu.page(), Page::title);
    press(place::escape);
    EXPECT_EQ(menu.page(), Page::title);  // Escape does not quit
    EXPECT_EQ(choose("Quit").command, Command::quit);

    menu.replace(Page::pause);
    EXPECT_EQ(press(place::escape).command, Command::resume);
    EXPECT_EQ(choose("Restart level").command, Command::restart);
    EXPECT_EQ(choose("Quit to the menu").command, Command::leaveLevel);
}

TEST(Menu, ThePointerIsFreeOnEveryPage) {
    Menu menu;
    for (const Page page : pages) {
        menu.replace(page);
        EXPECT_TRUE(menu.pointerFree());
    }
    menu.replace(Page::watch);
    EXPECT_TRUE(menu.pointerFree());
    menu.replace(Page::none);
    EXPECT_FALSE(menu.pointerFree());
}

TEST(Menu, PagesOfLevelsThatDoNotExistAreNotShown) {
    Desk desk;
    Menu& menu = desk.menu;
    menu.open(Page::levels);
    for (const int page : {-1, 3, 100, -2147483647, 2147483647}) {
        menu.showLevelPage(page, 30);
        EXPECT_GE(menu.levelPage(), 0);
        EXPECT_LE(menu.levelPage(), 2);
        menu.arrange(1280, 720, desk.facts);
    }
    menu.showLevelPage(2, 30);
    menu.arrange(1280, 720, desk.facts);
    const Entry next = entryNamed(menu.arrange(1280, 720, desk.facts), ">");
    EXPECT_FALSE(next.enabled);
    menu.click(next.box.x + 2, next.box.y + 2);
    EXPECT_EQ(menu.levelPage(), 2);
    const Entry before = entryNamed(menu.arrange(1280, 720, desk.facts), "<");
    menu.click(before.box.x + 2, before.box.y + 2);
    EXPECT_EQ(menu.levelPage(), 1);
}

TEST(Menu, LockedLevelsSayWhy) {
    Desk desk;
    desk.levels = {testing_levels::plain(), testing_levels::moving()};
    Menu& menu = desk.menu;
    menu.open(Page::levels);
    const Entry second = entryNamed(menu.arrange(1280, 720, desk.facts), "2");
    EXPECT_FALSE(second.enabled);
    EXPECT_EQ(menu.click(second.box.x + 3, second.box.y + 3).command, Command::none);
    bool told = false;
    for (const TextLine& line : menu.arrange(1280, 720, desk.facts).lines) told |= line.text == "Locked: finish level 1 first";
    EXPECT_TRUE(told);
    Replay run;
    desk.store.finished(1, desk.levels[0], 150, run);
    const Layout layout = menu.arrange(1280, 720, desk.facts);
    const Entry opened = entryNamed(layout, "2");
    EXPECT_TRUE(opened.enabled);
    EXPECT_EQ(entryNamed(layout, "1").value, "0:02.500");
    const Menu::Answer answer = menu.click(opened.box.x + 3, opened.box.y + 3);
    EXPECT_EQ(answer.command, Command::startLevel);
    EXPECT_EQ(answer.argument, 2);
}

TEST(Menu, MedalsAreMarkedByMoreThanColour) {
    Desk desk;
    desk.menu.open(Page::levels);
    desk.store.finished(1, desk.levels[0], 150, {});  // between gold (120) and silver (180)
    int stars = 0;
    for (const TextLine& line : desk.menu.arrange(1280, 720, desk.facts).lines) stars += line.text[0] == '*';
    EXPECT_EQ(stars, 2);
}

TEST(Menu, SettingsChangeWithMouseAndKeys) {
    Settings settings;
    stepSetting(settings, SettingItem::music, -1);
    EXPECT_EQ(settings.music, 55);
    for (int i = 0; i < 50; ++i) stepSetting(settings, SettingItem::music, -1);
    EXPECT_EQ(settings.music, 0);
    EXPECT_EQ(settingText(settings, SettingItem::music, 0), "off");
    placeSetting(settings, SettingItem::mouse, 1.7);
    EXPECT_EQ(settings.mouse, 400);
    placeSetting(settings, SettingItem::mouse, -3);
    EXPECT_EQ(settings.mouse, 10);
    placeSetting(settings, SettingItem::picture, 0);
    EXPECT_EQ(settings.picture, 0);
    EXPECT_EQ(settingText(settings, SettingItem::picture, 43), "auto, 43 %");
    stepSetting(settings, SettingItem::picture, 1);
    EXPECT_EQ(settings.picture, 25);
    stepSetting(settings, SettingItem::calm, 1);
    EXPECT_TRUE(settings.calm);
    stepSetting(settings, SettingItem::calm, -1);
    EXPECT_FALSE(settings.calm);

    Desk desk;
    desk.menu.open(Page::settings);
    const Entry mouse = entryNamed(desk.menu.arrange(1280, 720, desk.facts), "Mouse speed");
    const Menu::Answer half = desk.menu.click(mouse.box.x + mouse.box.width / 2, mouse.box.y + 4);
    EXPECT_EQ(half.command, Command::placeSetting);
    EXPECT_NEAR(half.part, 0.5, 1e-9);
    EXPECT_GE(desk.menu.click(mouse.box.x + mouse.box.width - 1, mouse.box.y + 4).part, 1);
    EXPECT_LE(desk.menu.click(mouse.box.x + 1, mouse.box.y + 4).part, 0);
    desk.menu.arrange(1280, 720, desk.facts);
    EXPECT_EQ(desk.menu.key(place::left).part, -1);
}

TEST(Menu, AKeyIsBoundToAnAction) {
    Desk desk;
    desk.menu.open(Page::keys);
    const Entry restart = entryNamed(desk.menu.arrange(1280, 720, desk.facts), "Restart level");
    desk.menu.click(restart.box.x + 3, restart.box.y + 3);
    ASSERT_EQ(desk.menu.waitingForKey(), Action::restart);
    EXPECT_EQ(entryNamed(desk.menu.arrange(1280, 720, desk.facts), "Restart level").value, "press a key");
    const Menu::Answer answer = desk.menu.key(place::q);
    EXPECT_EQ(answer.command, Command::bindKey);
    EXPECT_EQ(answer.argument, static_cast<int>(Action::restart));
    EXPECT_EQ(answer.part, place::q);
    EXPECT_FALSE(desk.menu.waitingForKey().has_value());
    // Escape gives up.
    desk.menu.click(restart.box.x + 3, restart.box.y + 3);
    EXPECT_EQ(desk.menu.key(place::escape).command, Command::none);
    EXPECT_EQ(desk.menu.page(), Page::keys);
}

// The list of the tricks is made from the table that also gives the program its keys.
TEST(Menu, TheListOfTricksShowsTheKeysThatWork) {
    Desk desk;
    desk.menu.open(Page::tricks);
    const Layout layout = desk.menu.arrange(1280, 720, desk.facts);
    std::set<int> keys;
    for (const TrickInfo& info : tricks()) {
        keys.insert(info.key);
        const auto name = std::find_if(layout.lines.begin(), layout.lines.end(), [&](const TextLine& l) { return l.text == info.name; });
        ASSERT_NE(name, layout.lines.end()) << info.name;
        EXPECT_EQ((name + 1)->text, "Key " + std::to_string(info.key));
        EXPECT_EQ((name + 1)->y, name->y);
    }
    EXPECT_EQ(keys.size(), trickCount);
    for (const ActionInfo& info : actions()) EXPECT_EQ(keys.count(info.first) + keys.count(info.second), 0u);
}

TEST(Overlay, TheCopyrightSignCanBeShown) {
    EXPECT_TRUE(canShow("\xc2\xa9"));
    EXPECT_GT(textWidth("\xc2\xa9", 50), textWidth("c", 50));
}

TEST(Overlay, EveryCharacterHasStrokes) {
    for (char c = 33; c < 127; ++c) {
        Overlay overlay;
        const std::string text(1, c);
        EXPECT_TRUE(canShow(text)) << c;
        overlay.text(0, 100, 50, text, {});
        EXPECT_GE(overlay.marks().size(), 1u) << c;
        EXPECT_GT(textWidth(text, 50), 0);
        for (const Mark& mark : overlay.marks()) {
            EXPECT_GE(mark.ax, -12) << c;
            EXPECT_LE(mark.bx, textWidth(text, 50) + 12) << c;
            EXPECT_GE(std::min(mark.ay, mark.by), 100 - 50 * 1.35) << c;
            EXPECT_LE(std::max(mark.ay, mark.by), 100 + 50 * 0.45) << c;
        }
    }
    EXPECT_TRUE(canShow("\u00c4\u00d6\u00dc\u00e4\u00f6\u00fc\u00df\u00e9\u00e8\u00e7\u00f1\u00a9"));  // keys of other keyboards
    EXPECT_FALSE(canShow("\u4e2d"));
    Overlay overlay;
    overlay.text(0, 0, 10, "\xff\xc3", {});  // no valid text: something is drawn or not, but nothing breaks
}

TEST(Overlay, TextsHaveADarkSeam) {
    Overlay overlay;
    overlay.text(10, 40, 20, "Il", {1, 1, 1, 1});
    bool dark = false, bright = false;
    for (const Mark& mark : overlay.marks()) {
        dark |= mark.colour.r < 0.2f;
        bright |= mark.colour.r > 0.9f;
    }
    EXPECT_TRUE(dark && bright);
}

TEST(Overlay, LongTextsAreBroken) {
    const std::string text = "Nothing will be saved. Cannot create '/a/folder/with/a/very/long/name' because of a reason";
    for (const double width : {80.0, 200.0, 1000.0}) {
        std::string together;
        for (const std::string& line : wrapText(text, 12, width)) {
            EXPECT_TRUE(textWidth(line, 12) <= width) << line;
            together += line;
        }
        std::string packed = text;
        packed.erase(std::remove(packed.begin(), packed.end(), ' '), packed.end());
        together.erase(std::remove(together.begin(), together.end(), ' '), together.end());
        EXPECT_EQ(together, packed);
    }
}

TEST(Display, EverythingIsInsideTheWindow) {
    for (const Size& size : sizes) {
        Course course(testing_levels::plain(), 24, {true, std::nullopt});
        const auto look = [&](const DisplayFacts& facts) {
            Overlay overlay;
            drawDisplay(overlay, size.width, size.height, facts);
            EXPECT_FALSE(overlay.marks().empty());
            for (const Mark& mark : overlay.marks()) {
                const double r = mark.kind == Mark::Kind::stroke ? mark.radius : 0;
                EXPECT_GE(std::min(mark.ax, mark.bx) - r, -1) << size.width << "x" << size.height;
                EXPECT_GE(std::min(mark.ay, mark.by) - r, -1) << size.width << "x" << size.height;
                EXPECT_LE(std::max(mark.ax, mark.bx) + r, size.width + 1) << size.width << "x" << size.height;
                EXPECT_LE(std::max(mark.ay, mark.by) + r, size.height + 1) << size.width << "x" << size.height;
            }
        };
        DisplayFacts facts;
        facts.course = &course;
        Scene scene = course.picture(1, {}, size.width, size.height);
        facts.scene = &scene;
        facts.runSteps = longestRun - 1;
        facts.pictures = 143.9;
        facts.level = 24;
        facts.record = true;
        Tricks tricks;
        for (const TrickInfo& info : marble::tricks()) tricks.next(info.trick);
        facts.tricks = &tricks;
        facts.messages = {"Not saved: cannot write '/somewhere/marblemarcher/records.txt': No space left on device"};
        look(facts);
        Course::Input input;
        input.skip = true;
        course.step(input);
        course.step(input);
        input.skip = false;
        input.keys = Steering::ahead;
        for (int i = 0; course.phase() != Course::Phase::won && i < 1000; ++i) {
            course.step(input);
            if (i % 45 == 0) {
                scene = course.picture(1, {}, size.width, size.height);
                facts.stepsShown = i;
                look(facts);
            }
        }
        scene = course.picture(1, {}, size.width, size.height);
        look(facts);
    }
}

}  // namespace
}  // namespace marble
