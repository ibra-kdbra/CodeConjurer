#include "interface.h"
#include "raster.h"
#include "tones.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <set>

using namespace snake;
using Page = Interface::Page;

namespace {

Interface::Start small_open_field()
{
    Interface::Start start;
    start.seed = 3;
    start.name = "mira";
    Field field;
    field.width = field.height = 10;
    start.field = field;
    start.steps_per_second = 10;
    start.open_edges = true;
    return start;
}

Raster picture_of(const Interface& interface, int width = 800, int height = 800)
{
    Canvas canvas;
    interface.draw(canvas);
    Raster raster(width, height);
    raster.paint(canvas);
    return raster;
}

/// Turns the snake towards the food and lets time pass until it has eaten.
void eat(Interface& interface)
{
    const int length = interface.course()->length();
    for (int i = 0; i < 100 && interface.course()->length() == length; ++i) {
        const Cell head = interface.course()->head(), food = *interface.course()->food();
        if (food.x != head.x)
            interface.press(food.x < head.x ? Key::left : Key::right);
        else
            interface.press(food.y < head.y ? Key::up : Key::down);
        interface.pass(0.1);
    }
    ASSERT_EQ(interface.course()->length(), length + 1);
}

/// Three quick turns bring the head into the body, if the snake is longer than four cells.
void bite(Interface& interface)
{
    const Direction direction = interface.course()->direction();
    const bool level = direction == Direction::left || direction == Direction::right;
    const std::array<Key, 3> turns = level ? std::array<Key, 3>{Key::up, direction == Direction::left ? Key::right : Key::left, Key::down}
                                           : std::array<Key, 3>{Key::left, direction == Direction::up ? Key::down : Key::up, Key::right};
    for (const Key key : turns)
        interface.press(key);
    for (int i = 0; i < 4; ++i)
        interface.pass(0.1);
}

bool contains(const std::vector<Sound>& sounds, Sound sound)
{
    return std::find(sounds.begin(), sounds.end(), sound) != sounds.end();
}

} // namespace

TEST(Menu, HasFourEntriesThatWork)
{
    Keeper keeper(std::nullopt);
    Interface interface(small_open_field(), keeper);
    EXPECT_EQ(interface.entries(), (std::vector<std::string>{"New Game", "Leaderboard", "Settings", "Exit"}));
    EXPECT_FALSE(interface.moves());

    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::game);
    interface.press(Key::back);
    interface.press(Key::up);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::main_menu);

    interface.press(Key::down);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::leaderboard);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::main_menu);

    interface.press(Key::down);
    interface.press(Key::down);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::settings);
    interface.press(Key::back);

    interface.press(Key::up); // from the first entry to the last one
    EXPECT_EQ(interface.selected(), 3u);
    EXPECT_FALSE(interface.ended());
    interface.press(Key::confirm);
    EXPECT_TRUE(interface.ended());
}

TEST(Menu, TheMouseWorksToo)
{
    const std::array<Page, 4> pages = {Page::game, Page::leaderboard, Page::settings, Page::main_menu};
    for (std::size_t i = 0; i < 4; ++i) {
        Keeper keeper(std::nullopt);
        Interface interface(small_open_field(), keeper);
        interface.resize(500, 700);
        const Rectangle area = interface.entry_area(i);
        const float x = area.x + area.width * 0.9F, y = area.y + area.height * 0.9F;
        interface.point(x, y);
        EXPECT_EQ(interface.selected(), i);
        interface.click(area.x - 5, y); // beside the entry
        EXPECT_EQ(interface.page(), Page::main_menu);
        EXPECT_FALSE(interface.ended());
        interface.click(x, y);
        EXPECT_EQ(interface.page(), pages[i]);
        EXPECT_EQ(interface.ended(), i == 3);
    }
}

TEST(Menu, PixelsHaveTheIntendedColours)
{
    Keeper keeper(std::nullopt);
    Interface interface(small_open_field(), keeper);
    for (const auto& [width, height] : {std::pair{800, 800}, {640, 480}, {300, 900}}) {
        interface.resize(static_cast<float>(width), static_cast<float>(height));
        const Raster picture = picture_of(interface, width, height);
        EXPECT_TRUE(picture.at(0, 0) == colours::ground);
        for (std::size_t i = 0; i < 4; ++i) {
            const Rectangle area = interface.entry_area(i);
            EXPECT_TRUE(picture.at(area, 0.95F, 0.5F) == (i == 0 ? colours::selected_entry : colours::entry)) << i;
            EXPECT_GT(picture.count(area, colours::text), 20) << "the text of the entry";
        }
    }
}

TEST(Game, TurnsWhenAKeyIsPressed)
{
    Keeper keeper(std::nullopt);
    Interface interface(small_open_field(), keeper);
    interface.press(Key::confirm);
    const Cell start = interface.course()->head();
    interface.pass(5);
    EXPECT_EQ(interface.course()->steps(), 0) << "it waits for the first key";
    EXPECT_FALSE(interface.moves());
    interface.press(Key::up);
    EXPECT_TRUE(interface.moves());
    interface.pass(0.001); // the first step comes at once
    EXPECT_EQ(interface.course()->head(), (Cell{start.x, start.y - 1}));
    interface.press(Key::left);
    interface.press(Key::up);
    for (int i = 0; i < 20; ++i)
        interface.pass(0.01);
    EXPECT_EQ(interface.course()->head(), (Cell{start.x - 1, start.y - 2}));
}

TEST(Game, SameSpeedOnEveryDisplay)
{
    for (const double pictures : {10.0, 60.0, 144.0}) {
        Keeper keeper(std::nullopt);
        Interface interface(small_open_field(), keeper);
        interface.press(Key::confirm);
        interface.press(Key::right);
        for (int i = 0; i < static_cast<int>(3 * pictures); ++i)
            interface.pass(1 / pictures);
        EXPECT_NEAR(static_cast<double>(interface.course()->steps()), 31, 1) << pictures;
        const long long before = interface.course()->steps();
        interface.pass(1000); // the computer was asleep
        EXPECT_EQ(interface.course()->steps(), before + 1);
    }
}

TEST(Game, PausesAndGoesOn)
{
    Keeper keeper(std::nullopt);
    Interface interface(small_open_field(), keeper);
    interface.press(Key::confirm);
    interface.lose_focus();
    EXPECT_EQ(interface.page(), Page::game) << "nothing to pause yet";
    interface.press(Key::right);
    interface.pass(0.1);
    const long long steps = interface.course()->steps();
    for (int way = 0; way < 3; ++way) {
        if (way == 0)
            interface.press(Key::pause);
        else if (way == 1)
            interface.press(Key::space);
        else
            interface.lose_focus();
        EXPECT_EQ(interface.page(), Page::paused);
        EXPECT_FALSE(interface.moves());
        interface.pass(0.2);
        EXPECT_EQ(interface.course()->steps(), steps);
        interface.press(way == 0 ? Key::pause : way == 1 ? Key::space : Key::confirm);
        EXPECT_EQ(interface.page(), Page::game);
    }
    interface.pass(0.1);
    EXPECT_EQ(interface.course()->steps(), steps + 1);
}

TEST(Game, EscapeOpensAMenu)
{
    Keeper keeper(std::nullopt);
    Interface interface(small_open_field(), keeper);
    interface.press(Key::confirm);
    interface.press(Key::up);
    interface.pass(0.1);
    const long long steps = interface.course()->steps();
    EXPECT_GT(steps, 0);
    interface.press(Key::back);
    EXPECT_EQ(interface.entries(), (std::vector<std::string>{"Continue", "Restart", "Main menu"}));
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::game);
    EXPECT_EQ(interface.course()->steps(), steps);

    interface.press(Key::pause);
    interface.press(Key::back); // from the pause into the menu
    EXPECT_EQ(interface.page(), Page::game_menu);
    interface.press(Key::down);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::game);
    EXPECT_EQ(interface.course()->steps(), 0) << "a new game";

    interface.press(Key::back);
    interface.press(Key::down);
    interface.press(Key::down);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::main_menu);
}

TEST(Game, ShowsPointsLengthAndColours)
{
    Keeper keeper(std::nullopt);
    keeper.add({500, 54, "40x40 normal deadly", "2026-12-27T10:00:00Z", "a"});
    Interface interface(small_open_field(), keeper);
    interface.press(Key::confirm);
    const auto check = [&](int width, int height) {
        interface.resize(static_cast<float>(width), static_cast<float>(height));
        const Raster picture = picture_of(interface, width, height);
        const Course& course = *interface.course();
        EXPECT_TRUE(picture.at(interface.cell_area(course.head()), 0.2F, 0.5F) == colours::head);
        EXPECT_TRUE(picture.at(interface.cell_area(course.body()[2]), 0.5F, 0.5F) == colours::body);
        EXPECT_TRUE(picture.at(interface.cell_area(*course.food()), 0.5F, 0.5F) == colours::food);
        for (const float x : {0.0F, 0.4F, 0.7F}) { // points, length and best result
            const Rectangle part = {x * static_cast<float>(width), 0, 0.3F * static_cast<float>(width),
                                    interface.cell_area({0, 0}).y - 2};
            EXPECT_GT(picture.count(part, colours::text), 30) << x;
        }
    };
    check(800, 800);
    check(400, 900);
}

TEST(Game, TheFieldIsAlwaysCompletelyVisible)
{
    Keeper keeper(std::nullopt);
    for (const auto& [columns, rows] : {std::pair{40, 40}, {200, 5}, {5, 200}, {60, 20}}) {
        Interface::Start start;
        Field field;
        field.width = columns;
        field.height = rows;
        start.field = field;
        Interface interface(start, keeper);
        interface.press(Key::confirm);
        for (const auto& [width, height] : {std::pair{800, 800}, {1920, 400}, {200, 1000}, {97, 61}, {1, 1}, {0, 0}}) {
            interface.resize(static_cast<float>(width), static_cast<float>(height));
            const Rectangle first = interface.cell_area({0, 0}), last = interface.cell_area({columns - 1, rows - 1});
            EXPECT_FLOAT_EQ(first.width, first.height);
            EXPECT_GT(first.width, 0);
            Canvas canvas;
            interface.draw(canvas);
            if (width < 50)
                continue;
            EXPECT_GE(first.x, 0);
            EXPECT_GE(first.y, 0);
            EXPECT_LE(last.x + last.width, static_cast<float>(width) + 0.01F);
            EXPECT_LE(last.y + last.height, static_cast<float>(height) + 0.01F);
        }
    }
}

TEST(Result, IsShownAndRemembered)
{
    Keeper keeper(std::nullopt);
    Interface interface(small_open_field(), keeper);
    interface.press(Key::confirm);
    interface.press(Key::up);
    interface.take_sounds();
    eat(interface);
    EXPECT_TRUE(contains(interface.take_sounds(), Sound::eat));
    eat(interface);
    bite(interface);
    ASSERT_EQ(interface.page(), Page::result);
    EXPECT_EQ(interface.course()->ending(), Ending::body);
    EXPECT_TRUE(contains(interface.take_sounds(), Sound::crash));
    EXPECT_EQ(interface.entries(), (std::vector<std::string>{"Play again", "Leaderboard", "Main menu"}));
    EXPECT_EQ(interface.selected(), 0u);
    ASSERT_EQ(keeper.leaderboard().records().size(), 1u);
    const Record& record = keeper.leaderboard().records().front();
    EXPECT_EQ(record.points, interface.course()->points());
    EXPECT_GE(record.points, 20);
    EXPECT_EQ(record.length, interface.course()->length());
    EXPECT_EQ(record.settings, "10x10 10/s open");
    EXPECT_EQ(record.name, "mira");

    // The keys that were meant for the snake do nothing here.
    interface.press(Key::down);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::result);
    EXPECT_EQ(interface.selected(), 0u);
    EXPECT_TRUE(interface.moves());
    interface.pass(0.6);
    EXPECT_FALSE(interface.moves());

    interface.press(Key::down);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::leaderboard);
    const Raster picture = picture_of(interface);
    EXPECT_GT(picture.count({0, 0, 800, 800}, colours::head), 50) << "the new result is marked";
    interface.press(Key::back);
    EXPECT_EQ(interface.page(), Page::result);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.page(), Page::game);
    EXPECT_EQ(interface.course()->points(), 0);
}

TEST(Result, WallAndNothingEaten)
{
    Keeper keeper(std::nullopt);
    Interface::Start start = small_open_field();
    start.open_edges = false;
    Interface interface(start, keeper);
    interface.press(Key::confirm);
    interface.press(Key::up);
    for (int i = 0; i < 20 && interface.page() == Page::game; ++i)
        interface.pass(0.1);
    ASSERT_EQ(interface.page(), Page::result);
    EXPECT_EQ(interface.course()->ending(), Ending::wall);
    if (interface.course()->points() == 0) {
        EXPECT_TRUE(keeper.leaderboard().records().empty());
    }
    const Raster picture = picture_of(interface);
    EXPECT_GT(picture.count({0, 0, 800, 800}, colours::title), 200);
}

TEST(SettingsPage, ChangesAreKept)
{
    Keeper keeper(std::nullopt);
    Interface interface(Interface::Start{}, keeper);
    interface.press(Key::down);
    interface.press(Key::down);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.entries(), (std::vector<std::string>{"Speed: normal", "Edges: deadly", "Field: normal 40x40",
                                                             "Sound: on", "Back"}));
    interface.press(Key::confirm);
    interface.press(Key::right);
    EXPECT_EQ(interface.entries()[0], "Speed: rising");
    interface.press(Key::right);
    EXPECT_EQ(interface.entries()[0], "Speed: slow");
    interface.press(Key::left);
    EXPECT_EQ(interface.entries()[0], "Speed: rising");
    interface.press(Key::down);
    interface.press(Key::left);
    interface.press(Key::down);
    interface.press(Key::left);
    interface.press(Key::down);
    interface.press(Key::space);
    EXPECT_EQ(interface.entries(), (std::vector<std::string>{"Speed: rising", "Edges: open", "Field: small 20x20",
                                                             "Sound: off", "Back"}));
    EXPECT_TRUE(keeper.settings() == (Settings{Speed::rising, Size::small, true, false}));
    interface.press(Key::down);
    interface.press(Key::right); // "Back" has no value to change
    EXPECT_EQ(interface.page(), Page::settings);
    interface.press(Key::confirm);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.course()->field().width, 20);
    EXPECT_TRUE(interface.course()->field().open_edges);
}

TEST(SettingsPage, TheCommandLineIsNotStored)
{
    Keeper keeper(std::nullopt);
    Interface::Start start = small_open_field();
    start.mute = true;
    Interface interface(start, keeper);
    interface.press(Key::down);
    EXPECT_TRUE(interface.take_sounds().empty()) << "mute";
    interface.press(Key::down);
    interface.press(Key::confirm);
    EXPECT_EQ(interface.entries(), (std::vector<std::string>{"Speed: 10 per second", "Edges: open", "Field: 10x10",
                                                             "Sound: off", "Back"}));
    interface.press(Key::confirm); // back to the setting from the file
    EXPECT_EQ(interface.entries()[0], "Speed: normal");
    EXPECT_TRUE(keeper.settings() == Settings());
    interface.press(Key::confirm);
    EXPECT_TRUE(keeper.settings() == (Settings{Speed::fast, Size::normal, false, true})) << "only the speed is new";
}

TEST(Drawing, LettersAreDifferentAndStayInTheirPlace)
{
    const std::string signs = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,:;!?-+=_/\\()[]<>'\"%*#&@|\x01";
    std::set<std::string> pictures;
    for (const char sign : signs) {
        Canvas canvas;
        canvas.text(10, 10, 45, std::string(1, sign), {255, 255, 255});
        Raster raster(60, 80);
        raster.paint(canvas);
        const float width = Canvas::text_width(45, "X");
        EXPECT_EQ(width, 25);
        EXPECT_EQ(raster.count({0, 0, 60, 80}, {255, 255, 255}), raster.count({9, 9, width + 2, 47}, {255, 255, 255})) << sign;
        std::string picture;
        for (int y = 0; y < 80; ++y)
            for (int x = 0; x < 60; ++x)
                picture += raster.at(x, y).red > 0 ? '#' : '.';
        EXPECT_NE(picture.find('#'), std::string::npos) << sign;
        EXPECT_TRUE(pictures.insert(picture).second) << sign << " looks like another sign";
    }
    Canvas small, large, plain, accented, blank;
    small.text(0, 0, 10, "abc", {});
    large.text(0, 0, 10, "ABC", {});
    EXPECT_EQ(small.shapes().size(), large.shapes().size());
    plain.text(0, 0, 10, "Jurgen", {});
    accented.text(0, 0, 10, "J\xC3\xBCrgen", {});
    EXPECT_EQ(plain.shapes().size(), accented.shapes().size());
    EXPECT_EQ(Canvas::text_width(10, "J\xC3\xBCrgen"), Canvas::text_width(10, "Jurgen"));
    blank.text(0, 0, 10, "  ", {});
    EXPECT_TRUE(blank.shapes().empty());
    EXPECT_EQ(Canvas::text_width(10, ""), 0);
}

TEST(Tones, AreAudibleAndDoNotClick)
{
    for (const Sound sound : {Sound::move, Sound::choose, Sound::eat, Sound::crash, Sound::win}) {
        const std::vector<std::int16_t> samples = tone(sound);
        ASSERT_GT(samples.size(), 500u);
        ASSERT_LT(samples.size(), tone_rate);
        int loudest = 0, jump = 0, before = 0;
        for (const std::int16_t sample : samples) {
            loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
            jump = std::max(jump, std::abs(sample - before));
            before = sample;
        }
        EXPECT_GT(loudest, 2000);
        EXPECT_LT(jump, loudest);
        EXPECT_LT(std::abs(static_cast<int>(samples.back())), 100);
    }
}
