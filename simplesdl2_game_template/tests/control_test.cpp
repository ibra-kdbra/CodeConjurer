// Mouse, keys, time and scripts, without any window.
#include <cmath>
#include <random>
#include <sstream>

#include "check.hpp"
#include "commander.hpp"
#include "script.hpp"
#include "step_clock.hpp"

using namespace muster;

namespace {

using Ids = std::vector<UnitId>;

// A world with a user. The time goes on by a second between two actions unless something else is said.
struct Desk {
    World world;
    Commander commander;
    double now = 100;

    explicit Desk(double side = 1000, Commander::Settings settings = {}) : world(side, side), commander(world, settings) {}

    void give(const Input& input) { commander.handle(input, now); }
    void click(Point p, Button button = Button::Left) {
        now += 1;
        give(Input::down(button, p));
        give(Input::up(button, p));
    }
    void drag(Point from, Point to) {
        now += 1;
        give(Input::down(Button::Left, from));
        give(Input::move({(from.x + to.x) / 2, (from.y + to.y) / 2}));
        give(Input::move(to));
        give(Input::up(Button::Left, to));
    }
    void press(Key key) {
        give(Input::press(key));
        give(Input::lift(key));
    }
    void press(char key) { press(keyOf(key)); }
    void with(Key held, char key) {
        give(Input::press(held));
        press(key);
        give(Input::lift(held));
    }
    void steps(int count) {
        for (int i = 0; i < count; ++i) world.step();
    }
    const Ids& selection() const { return commander.selection(); }
    Point place(UnitId id) const { return world.unit(id)->position; }
};

}  // namespace

TEST(a_new_order_does_not_draw_units_a_step_back) {
    Desk desk;
    desk.world.addUnit({100, 500});
    desk.world.addUnit({100, 700});
    desk.world.go({1}, {300, 500});
    while (!desk.world.atRest()) desk.steps(1);
    desk.world.go({2}, {600, 700});
    desk.commander.setFraction(0.25);  // a picture before the next step
    CHECK((desk.commander.shownPlace(*desk.world.unit(1)) == desk.place(1)));
}

TEST(the_time_of_a_picture_goes_on_during_a_pause) {
    std::istringstream in("picture a.ppm\nkey P\nstep 120\npicture b.ppm\n");
    std::ostringstream out;
    std::ostringstream errors;
    World world(1000, 1000);
    Commander commander(world, {});
    std::vector<double> times;
    const Script script = Script::read(in, "test");
    runScript(script, commander, {out, errors, [&](const std::string&, double now) { times.push_back(now); }}, [] { return true; });
    CHECK_EQUAL(times.size(), std::size_t{2});
    if (times.size() == 2) CHECK_NEAR(times[1] - times[0], 2.0, 0.05);
}

TEST(a_map_that_cannot_be_saved_is_reported) {
    Desk desk(1000, {.mapFile = "/no/such/folder/a.map"});
    desk.with(Key::Ctrl, 'S');
    CHECK(desk.commander.message(desk.now).rfind("Not saved: ", 0) == 0);
}

// --- Selecting ---

TEST(click_selects) {
    Desk desk;
    desk.world.addUnit({500, 500});
    desk.world.addUnit({600, 500});
    const auto selects = [&](Point p) {
        desk.commander.select({});
        desk.click(p);
        return desk.selection() == Ids{1};
    };
    // A unit at (500, 500) covers 475 <= x < 525.
    CHECK(selects({500, 500}));
    CHECK(selects({475, 475}));
    CHECK(selects({524.99, 524.99}));
    CHECK(!selects({525, 500}));
    CHECK(!selects({500, 525}));
    CHECK(!selects({474.99, 500}));
    CHECK(!selects({500, 474.99}));
    desk.click({500, 500});
    desk.click({600, 500});
    CHECK(desk.selection() == Ids{2});
    desk.click({100, 100});
    CHECK(desk.selection().empty());
}

TEST(shift_click) {
    Desk desk;
    desk.world.addUnit({500, 500});
    desk.world.addUnit({600, 500});
    desk.click({500, 500});
    desk.give(Input::press(Key::Shift));
    desk.click({600, 500});
    CHECK((desk.selection() == Ids{1, 2}));
    desk.click({500, 500});
    CHECK(desk.selection() == Ids{2});
    desk.click({100, 100});  // nothing hit: nothing changes
    CHECK(desk.selection() == Ids{2});
    desk.drag({400, 400}, {510, 510});
    CHECK((desk.selection() == Ids{2, 1}));
    desk.give(Input::lift(Key::Shift));
    desk.drag({400, 400}, {510, 510});
    CHECK(desk.selection() == Ids{1});
}

TEST(small_movement_is_a_click) {
    Desk desk;
    desk.world.addUnit({500, 500});
    desk.world.addUnit({560, 500});
    desk.now += 1;
    desk.give(Input::down(Button::Left, {523, 500}));
    desk.give(Input::move({527, 500}));
    CHECK(!desk.commander.area());
    desk.give(Input::up(Button::Left, {527, 500}));
    CHECK(desk.selection() == Ids{1});  // the unit under the pointer when the button went down
    desk.now += 1;
    desk.give(Input::down(Button::Left, {523, 500}));
    desk.give(Input::move({528, 500}));
    CHECK(desk.commander.area().has_value());
    desk.give(Input::up(Button::Left, {540, 500}));
    CHECK((desk.selection() == Ids{1, 2}));
}

TEST(area_in_all_directions) {
    Desk desk;
    desk.world.addUnit({300, 300});
    desk.world.addUnit({500, 500});
    desk.world.addUnit({700, 300});
    const Point a{310, 310};
    const Point b{480, 480};
    for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}, std::pair{Point{a.x, b.y}, Point{b.x, a.y}}, std::pair{Point{b.x, a.y}, Point{a.x, b.y}}}) {
        desk.commander.select({});
        desk.drag(from, to);
        CHECK((desk.selection() == Ids{1, 2}));
    }
    // It must touch the unit: 300 + 25 is the first x that does not belong to it.
    desk.drag({325, 320}, {470, 470});
    CHECK(desk.selection().empty());
    desk.drag({324, 320}, {475, 475});
    CHECK((desk.selection() == Ids{1, 2}));
    desk.drag({50, 600}, {200, 900});  // without any unit
    CHECK(desk.selection().empty());
    // Released outside of the window.
    desk.drag({400, 400}, {-300, -5000});
    CHECK(desk.selection() == Ids{1});
    desk.drag({400, 100}, {5000, 400});
    CHECK(desk.selection() == Ids{3});
}

TEST(double_click) {
    Desk desk(2000);
    const UnitSpec other{.size = 30};
    desk.world.addUnit({100, 100});
    desk.world.addUnit({300, 100});
    desk.world.addUnit({500, 100}, other);
    desk.world.addUnit({1800, 1800});  // not visible
    desk.click({100, 100});
    CHECK(desk.selection() == Ids{1});
    desk.now -= 0.8;  // the click before was 0.2 seconds ago
    desk.click({100, 100});
    CHECK((desk.selection() == Ids{1, 2}));
    desk.now -= 0.8;
    desk.click({100, 100});  // the third one begins again
    CHECK(desk.selection() == Ids{1});
    desk.now -= 0.4;
    desk.click({100, 100});  // too late
    CHECK(desk.selection() == Ids{1});
    desk.now -= 0.8;
    desk.click({300, 100});  // somewhere else
    CHECK(desk.selection() == Ids{2});
}

TEST(all_and_groups) {
    Desk desk;
    for (int i = 0; i < 4; ++i) desk.world.addUnit({100.0 + 100 * i, 100});
    desk.with(Key::Ctrl, 'A');
    CHECK((desk.selection() == Ids{1, 2, 3, 4}));
    desk.click({100, 100});
    desk.with(Key::Ctrl, '1');
    desk.drag({180, 80}, {320, 120});
    desk.with(Key::Ctrl, '9');
    CHECK((desk.selection() == Ids{2, 3}));
    desk.press('1');
    CHECK(desk.selection() == Ids{1});
    desk.press('9');
    CHECK((desk.selection() == Ids{2, 3}));
    desk.world.removeUnit(2);
    desk.press('5');
    CHECK(desk.selection().empty());
    desk.commander.select({4, 77, 1, 4});
    CHECK((desk.selection() == Ids{4, 1}));
    desk.press('9');
    CHECK(desk.selection() == Ids{3});
}

// If two units lie on top of each other, the one that is drawn later is taken.
TEST(uppermost_unit) {
    Desk desk;
    desk.world.addUnit({600, 500});
    desk.world.addUnit({400, 500});
    desk.world.go({1}, {900, 500});
    desk.world.go({2}, {800, 500});
    desk.world.go({1}, {300, 500});
    desk.steps(29);
    desk.click(desk.place(1));  // both are moving
    CHECK(desk.selection() == Ids{2});
    desk.world.stop({2});  // now the second one rests, and the first one is just above it
    CHECK(desk.world.unit(2)->state == State::Resting && desk.world.unit(1)->state == State::Moving);
    desk.click(desk.place(1));
    CHECK(desk.selection() == Ids{1});
    CHECK_EQUAL(desk.commander.unitsFromBelow().back().id, 1);
}

// --- Orders ---

TEST(right_click) {
    Desk desk;
    desk.world.addUnit({100, 500});
    desk.world.addUnit({700, 500});
    desk.click({500, 500}, Button::Right);  // nothing is selected
    CHECK(desk.world.atRest());
    CHECK(!desk.commander.mark());
    desk.click({100, 500});
    desk.click({400, 300}, Button::Right);
    CHECK((desk.world.unit(1)->target == Point{400, 300}));
    CHECK((desk.commander.mark()->place == Point{400, 300}));
    CHECK(desk.commander.isBusy(desk.now));
    desk.click({712, 517}, Button::Right);  // on a unit: beside it
    const Point beside = desk.world.finalPlace(1);
    CHECK_NEAR(distance(beside, {700, 500}), 50, 1e-9);
    desk.give(Input::press(Key::Shift));
    desk.click({900, 900}, Button::Right);
    desk.click({100, 900}, Button::Right);
    desk.give(Input::lift(Key::Shift));
    CHECK_EQUAL(desk.world.unit(1)->further.size(), std::size_t{2});
    while (!desk.world.atRest()) desk.steps(1);
    CHECK((desk.place(1) == Point{100, 900}));
    desk.click({500, 100}, Button::Right);
    desk.steps(10);
    desk.press('S');
    CHECK(desk.world.atRest());
    CHECK(!(desk.place(1) == Point{100, 900}));
}

TEST(new_units) {
    Desk desk;
    desk.give(Input::move({300, 400}));
    // The key is held: the system repeats it.
    desk.give(Input::press(keyOf('N')));
    for (int i = 0; i < 50; ++i) desk.give(Input::press(keyOf('N'), true));
    desk.give(Input::lift(keyOf('N')));
    CHECK_EQUAL(desk.world.unitCount(), std::size_t{1});
    CHECK((desk.place(1) == Point{300, 400}));
    desk.press('N');
    CHECK_EQUAL(desk.world.unitCount(), std::size_t{2});
    CHECK(!desk.world.findOverlap());
    desk.give(Input::move({-5000, 99999}));  // outside: the nearest place inside
    desk.press('N');
    CHECK((desk.place(3) == Point{25, 975}));
    for (const char other : {'X', 'Q', '0'}) desk.press(other);
    desk.press(Key::Other);
    CHECK_EQUAL(desk.world.unitCount(), std::size_t{3});
    CHECK_EQUAL(desk.commander.message(desk.now), std::string());

    Desk small(100);
    for (int i = 0; i < 5; ++i) small.press('N');
    CHECK(small.world.unitCount() >= 1 && small.world.unitCount() < 5);
    CHECK(small.commander.message(small.now).find("no room") != std::string::npos);
    CHECK_EQUAL(small.commander.message(small.now + 60), std::string());
}

TEST(removing_units) {
    Desk desk;
    for (int i = 0; i < 3; ++i) desk.world.addUnit({100.0 + 100 * i, 100});
    desk.drag({80, 80}, {210, 120});
    desk.press(Key::Delete);
    CHECK(desk.world.unitIds() == Ids{3});
    CHECK(desk.selection().empty());
    desk.press(Key::Delete);
    CHECK_EQUAL(desk.world.unitCount(), std::size_t{1});
}

// Without any input nothing happens, neither at the start nor later.
TEST(nothing_happens_by_itself) {
    Desk desk;
    desk.world.addUnit({500, 500});
    CHECK(!desk.commander.isBusy(desk.now));
    desk.commander.pass(10);
    desk.give(Input::move({500, 500}));
    desk.give(Input::up(Button::Left, {500, 500}));
    desk.give(Input::up(Button::Right, {500, 500}));
    CHECK(desk.selection().empty() && desk.world.atRest());
    CHECK(!desk.commander.area() && !desk.commander.draft() && !desk.commander.mark());
    CHECK_EQUAL(desk.world.unitCount(), std::size_t{1});
}

// --- Dragging units ---

TEST(only_the_first_button_ends_dragging) {
    for (const Button other : {Button::Middle, Button::Right}) {
        Desk desk(1000, {.dragUnits = true});
        desk.world.addUnit({500, 500});
        desk.now += 1;
        desk.give(Input::down(Button::Left, {510, 510}));
        desk.give(Input::move({560, 510}));
        CHECK(desk.world.unit(1)->state == State::Held);
        desk.give(Input::down(other, {560, 510}));
        desk.give(Input::up(other, {560, 510}));
        CHECK(desk.world.unit(1)->state == State::Held);
        desk.give(Input::move({610, 610}));
        CHECK((desk.place(1) == Point{600, 600}));
        desk.give(Input::up(Button::Left, {610, 610}));
        CHECK(desk.world.unit(1)->state == State::Resting);
        desk.give(Input::move({100, 100}));
        CHECK((desk.place(1) == Point{600, 600}));
    }
}

TEST(when_a_drag_moves_a_unit) {
    Desk desk;
    desk.world.addUnit({500, 500});
    desk.drag({500, 500}, {600, 600});  // an area
    CHECK((desk.place(1) == Point{500, 500}));
    CHECK(desk.selection() == Ids{1});
    desk.give(Input::press(Key::Alt));
    desk.drag({500, 500}, {600, 600});
    desk.give(Input::lift(Key::Alt));
    CHECK((desk.place(1) == Point{600, 600}));
    desk.press('E');
    desk.drag({600, 600}, {700, 600});
    desk.press('E');
    CHECK((desk.place(1) == Point{700, 600}));
}

TEST(moving_unit_dragged_and_removed) {
    Desk desk(1000, {.dragUnits = true});
    desk.world.addUnit({100, 500});
    desk.click({100, 500});
    desk.click({900, 500}, Button::Right);
    desk.steps(30);
    CHECK((desk.place(1) == Point{200, 500}));
    desk.drag({200, 500}, {300, 200});
    desk.steps(100);
    CHECK((desk.place(1) == Point{300, 200}));  // the old order is forgotten
    // It disappears while it hangs at the mouse.
    desk.now += 1;
    desk.give(Input::down(Button::Left, {300, 200}));
    desk.give(Input::move({400, 200}));
    desk.press(Key::Delete);
    desk.give(Input::move({500, 200}));
    desk.give(Input::up(Button::Left, {500, 200}));
    CHECK_EQUAL(desk.world.unitCount(), std::size_t{0});
}

TEST(loss_of_the_focus) {
    Desk desk(1000, {.dragUnits = true});
    desk.world.addUnit({500, 500});
    desk.now += 1;
    desk.give(Input::press(Key::Shift));
    desk.give(Input::down(Button::Left, {100, 100}));
    desk.give(Input::move({900, 900}));
    CHECK(desk.commander.area().has_value());
    desk.give(Input::focusLost());
    CHECK(!desk.commander.area());
    CHECK(desk.selection().empty());
    desk.give(Input::up(Button::Left, {900, 900}));
    CHECK(desk.selection().empty());
    // Shift counts as released.
    desk.world.addUnit({700, 500});
    desk.click({500, 500});
    desk.click({700, 500});
    CHECK(desk.selection() == Ids{2});
    desk.now += 1;
    desk.give(Input::down(Button::Left, {500, 500}));
    desk.give(Input::move({500, 600}));
    desk.give(Input::focusLost());
    CHECK(desk.world.unit(1)->state == State::Resting);
    CHECK((desk.place(1) == Point{500, 600}));
}

TEST(thousand_movements_at_once) {
    Desk desk(1000, {.dragUnits = true});
    desk.world.addUnit({100, 100}, {.size = 20});
    desk.world.addUnit({500, 500});
    desk.now += 1;
    desk.give(Input::down(Button::Left, {100, 100}));
    for (int i = 0; i <= 1000; ++i) {
        const double angle = i * 0.01;
        desk.give(Input::move({500 + 300 * std::cos(angle), 500 + 300 * std::sin(angle)}));
    }
    desk.give(Input::up(Button::Left, {500 + 300 * std::cos(10), 500 + 300 * std::sin(10)}));
    CHECK_NEAR(distance(desk.place(1), {500 + 300 * std::cos(10), 500 + 300 * std::sin(10)}), 0, 0.01);
    CHECK(desk.world.atRest());
}

// --- View ---

TEST(camera) {
    Desk desk(5000);
    const Camera& camera = desk.commander.camera();
    CHECK((camera.toWorld({0, 0}) == Point{0, 0}));
    desk.now += 1;
    desk.give(Input::down(Button::Middle, {500, 500}));
    desk.give(Input::move({400, 300}));
    desk.give(Input::up(Button::Middle, {400, 300}));
    CHECK((camera.toWorld({0, 0}) == Point{100, 200}));
    // The place under the pointer stays there.
    desk.give(Input::wheel(3, {700, 100}));
    CHECK_NEAR(distance(camera.toWorld({700, 100}), {800, 300}), 0, 1e-9);
    CHECK(camera.zoom() > 1.5);
    desk.give(Input::wheel(-3, {700, 100}));
    CHECK_NEAR(distance(camera.toWorld({0, 0}), {100, 200}), 0, 1e-9);
    // It ends at the border.
    desk.give(Input::press(Key::Right));
    CHECK(desk.commander.isBusy(desk.now));
    for (int i = 0; i < 100; ++i) desk.commander.pass(0.1);
    desk.give(Input::lift(Key::Right));
    CHECK(!desk.commander.isBusy(desk.now));
    CHECK_NEAR(camera.toWorld({1000, 0}).x, 5000, 1e-9);
    for (int i = 0; i < 1000; ++i) desk.give(Input::wheel(-1, {0, 0}));
    CHECK(camera.zoom() == Camera::farthest);
    CHECK_NEAR(camera.toWorld({500, 500}).x, 2500, 1e-9);  // a small world stands in the middle
    for (int i = 0; i < 1000; ++i) desk.give(Input::wheel(1, {0, 0}));
    CHECK(camera.zoom() == Camera::nearest);
    desk.give(Input::resize(0, 0));
    desk.give(Input::resize(300, 200));
    CHECK(camera.width() == 300 && camera.height() == 200);
}

TEST(clicks_with_a_zoomed_view) {
    Desk desk(3000);
    desk.world.addUnit({1500, 1500});
    desk.give(Input::wheel(-5, {500, 500}));
    const Point p = desk.commander.camera().toWindow({1520, 1480});
    desk.click(p);
    CHECK(desk.selection() == Ids{1});
    desk.click(desk.commander.camera().toWindow({2000, 700}), Button::Right);
    CHECK_NEAR(distance(*desk.world.unit(1)->target, {2000, 700}), 0, 0.001);
}

TEST(click_hits_what_the_picture_shows) {
    Desk desk;
    desk.world.addUnit({100, 500}, {.size = 10, .speed = 5000});
    desk.world.go({1}, {900, 500});
    desk.steps(1);  // 83 pixels in one step
    desk.commander.setFraction(0.5);
    CHECK_NEAR(desk.commander.shownPlace(*desk.world.unit(1)).x, 100 + 5000 / 60.0 / 2, 0.01);
    desk.click({141, 500});
    CHECK(desk.selection() == Ids{1});
    desk.click({183, 500});
    CHECK(desk.selection().empty());
}

// --- Modes ---

TEST(edit_mode) {
    Desk desk;
    desk.world.addUnit({500, 500});
    desk.press('E');
    CHECK(desk.commander.editing());
    desk.now += 1;
    desk.give(Input::down(Button::Left, {103, 207}));
    desk.give(Input::move({141, 352}));
    CHECK((desk.commander.draft()->wall == Rect{100, 200, 150, 360}));
    CHECK(desk.commander.draft()->possible);
    desk.give(Input::up(Button::Left, {141, 352}));
    CHECK_EQUAL(desk.world.walls().size(), std::size_t{1});
    CHECK((desk.world.walls()[0].area == Rect{100, 200, 150, 360}));
    desk.drag({400, 400}, {600, 600});  // over a unit
    CHECK_EQUAL(desk.world.walls().size(), std::size_t{1});
    CHECK(!desk.commander.message(desk.now).empty());
    desk.drag({950, 950}, {1200, 1300});  // over the border: cut off
    CHECK((desk.world.walls()[1].area == Rect{950, 950, 1000, 1000}));
    desk.click({120, 300}, Button::Right);
    CHECK_EQUAL(desk.world.walls().size(), std::size_t{1});
    desk.click({120, 300}, Button::Right);
    CHECK_EQUAL(desk.world.walls().size(), std::size_t{1});
    desk.press('E');
    CHECK(!desk.commander.editing());
    desk.drag({100, 200}, {200, 300});
    CHECK_EQUAL(desk.world.walls().size(), std::size_t{1});
}

TEST(escape_and_help) {
    Desk desk;
    desk.press(Key::Help);
    CHECK(desk.commander.helpIsOpen());
    desk.now += 1;
    desk.give(Input::down(Button::Left, {100, 100}));
    desk.give(Input::move({300, 300}));
    desk.press(Key::Escape);  // the area
    CHECK(!desk.commander.area() && desk.commander.helpIsOpen());
    desk.press(Key::Escape);  // the help
    CHECK(!desk.commander.helpIsOpen() && !desk.commander.wantsToEnd());
    desk.press(Key::Escape);
    CHECK(!desk.commander.wantsToEnd());
    desk.now += 1.5;
    desk.press(Key::Escape);  // too late
    CHECK(!desk.commander.wantsToEnd());
    desk.now += 0.5;
    desk.press(Key::Escape);
    CHECK(desk.commander.wantsToEnd());
}

TEST(pause) {
    Desk desk;
    desk.world.addUnit({100, 500});
    desk.press('P');
    CHECK(desk.commander.paused());
    desk.click({100, 500});
    desk.click({900, 500}, Button::Right);
    CHECK(desk.selection() == Ids{1});
    CHECK(desk.world.unit(1)->state != State::Resting);
    CHECK(!desk.commander.isBusy(desk.now + 10));  // the picture does not change
    desk.press('P');
    CHECK(desk.commander.isBusy(desk.now + 10));
}

TEST(own_keys) {
    Desk desk;
    int called = 0;
    desk.commander.bind(keyOf('M'), [&](Commander& c, double now) {
        ++called;
        c.create({.size = 24}, now);
    });
    desk.give(Input::press(keyOf('M')));
    desk.give(Input::press(keyOf('M'), true));
    desk.give(Input::lift(keyOf('M')));
    CHECK_EQUAL(called, 1);
    CHECK_EQUAL(desk.world.unit(1)->spec.size, 24.0);
}

// --- Time ---

// The pictures per second and pauses of the computer change nothing: after the same number of steps everything is at the
// same place.
TEST(pictures_per_second_do_not_matter) {
    constexpr int length = 1200;
    const auto play = [&](const std::function<double()>& nextPicture) {
        World world(1000, 1000);
        std::mt19937 random(42);
        const auto place = [&] { return Point{static_cast<double>(random() % 1000), static_cast<double>(random() % 1000)}; };
        for (int i = 0; i < 20; ++i) world.addUnitNear(place());
        StepClock clock(World::stepsPerSecond);
        int steps = 0;
        std::vector<Point> places;
        while (steps < length) {
            for (int due = clock.pass(nextPicture()); due > 0 && steps < length; --due, ++steps) {
                if (steps % 100 == 0) {
                    Ids some;
                    for (const UnitId id : world.unitIds())
                        if (random() % 2 == 0) some.push_back(id);
                    world.go(some, place());
                }
                world.step();
            }
            CHECK(clock.fraction() >= 0 && clock.fraction() <= 1);
        }
        for (const Unit& u : world.units()) places.push_back(u.position);
        return places;
    };
    const auto expected = play([] { return 1 / 60.0; });
    CHECK(play([] { return 1 / 30.0; }) == expected);
    CHECK(play([] { return 1 / 144.0; }) == expected);
    CHECK(play([] { return 1 / 1000.0; }) == expected);
    std::mt19937 pauses(3);
    CHECK(play([&] { return static_cast<double>(pauses() % 1000) / (pauses() % 10 == 0 ? 500.0 : 20000.0); }) == expected);
}

TEST(step_clock) {
    for (const double rate : {24.0, 30.0, 59.94, 60.0, 144.0, 1000.0}) {
        StepClock clock(60);
        int steps = 0;
        for (int i = 0; i < static_cast<int>(10 * rate); ++i) steps += clock.pass(1 / rate);
        CHECK(std::abs(steps - 600) <= 1);
    }
    StepClock clock(60);
    CHECK_EQUAL(clock.pass(3600), 15);  // at most a quarter of a second
    CHECK_EQUAL(clock.pass(-5), 0);
    CHECK_EQUAL(clock.pass(0), 0);
}

// --- Scripts ---

namespace {

struct Outcome {
    int status;
    std::string out;
    std::string errors;
};
Outcome play(const std::string& text) {
    std::istringstream in(text);
    std::ostringstream out;
    std::ostringstream errors;
    World world(1000, 1000);
    Commander commander(world, {});
    int status = 2;
    try {
        const Script script = Script::read(in, "test");
        status = runScript(script, commander, {out, errors, [](const std::string&, double) {}}, [] { return true; });
    } catch (const FileError& error) {
        errors << error.what();
    }
    return {status, out.str(), errors.str()};
}

}  // namespace

TEST(script_example) {
    const Outcome outcome = play("unit 100 500\nunit 500 500\nselect 1\ngo 900 500\nstep 60\nprint\nrest\nprint\n");
    CHECK_EQUAL(outcome.status, 0);
    CHECK_EQUAL(outcome.out, std::string("1 297.99 471.72 moving 900.00 500.00\n2 500.00 500.00 resting -\n1 900.00 500.00 resting -\n2 500.00 500.00 resting -\n"));
    CHECK_EQUAL(outcome.errors, std::string());
}

TEST(script_expectations) {
    CHECK_EQUAL(play("unit 100 500\nexpect 1 100 500\nexpect-state 1 resting\nexpect-no-overlap").status, 0);
    const Outcome place = play("unit 100 500\n\nexpect 1 101 500\nexpect 1 100.5 500 1");
    CHECK_EQUAL(place.status, 1);
    CHECK_EQUAL(place.errors, std::string("test:3: unit 1 was expected at 101.00 500.00, it is at 100.00 500.00\n"));
    const Outcome state = play("unit 100 500\nexpect-state 1 moving\nprint");
    CHECK_EQUAL(state.status, 1);
    CHECK_EQUAL(state.errors, std::string("test:2: unit 1 was expected to be moving, it is resting\n"));
    CHECK_EQUAL(state.out, std::string("1 100.00 500.00 resting -\n"));  // the script goes on
    // `rest` ends after the given time even if something still moves.
    CHECK_EQUAL(play("unit 100 500\nselect 1\ngo 900 500\nrest 1\nexpect 1 300 500\nexpect-state 1 moving").status, 0);
}

TEST(script_inputs) {
    const Outcome outcome = play(
        "mouse move 200 200\nkey N\nmouse move 400 200\nkey n\n"
        "key Ctrl+A\ngo 500 500\nrest\nexpect-no-overlap\n"
        "mouse down left 10 10\nmouse move 20 20\nkey Escape\nmouse up left 20 20\n"
        "key down Shift\nmouse wheel 1 500 500\nkey up Shift\nmouse wheel -1 500 500\nfocus lost\n"
        "key Delete\nprint\nunit 300 300\nselect 3\ngo 500 300\nthen 500 500\nrest\nexpect 3 500 500\nquit\nexpect 3 0 0");
    CHECK_EQUAL(outcome.errors, std::string());
    CHECK_EQUAL(outcome.status, 0);
    CHECK_EQUAL(outcome.out, std::string());
}

TEST(wrong_scripts) {
    for (const char* line : {"jump 5", "unit 5", "unit x 5", "wall 1 2 3", "mouse", "mouse move 5", "mouse down top 5 5", "mouse up left 5", "key", "key Q+", "key Turbo",
                             "key down", "select x", "select 0", "go 5", "go 5 nan", "then 5", "stop now", "step", "step -1", "step 1.5", "rest x", "rest -1", "rest 1 2", "print 1",
                             "expect 1", "expect 1 5 5 -1", "expect-state 1 flying", "expect-no-overlap 5", "picture", "picture a.png", "quit 5", "focus found"}) {
        const Outcome outcome = play(std::string("# first line\n") + line);
        if (outcome.status != 2 || outcome.errors.rfind("test:2: ", 0) != 0) NOTE_FAILURE(std::string(line) + ": " + outcome.errors);
    }
    // Wrong only at the time when it is carried out.
    for (const char* line : {"unit 5 5", "unit 510 500", "wall 400 400 200 200", "wall 0 0 2000 10", "select 9", "expect 9 5 5", "expect-state 9 resting"}) {
        const Outcome outcome = play(std::string("unit 500 500\n") + line);
        if (outcome.status != 2 || outcome.errors.rfind("test:2: ", 0) != 0) NOTE_FAILURE(std::string(line) + ": " + outcome.errors);
    }
}

TEST(damaged_scripts) {
    const std::string example = "unit 100 500\nwall 300 300 40 400\nselect 1\ngo 900 500\nstep 60\nmouse down left 5 5\nmouse move 500 500\nmouse up left 500 500\nkey Ctrl+A\nrest 5\nprint\nexpect 1 5 5\n";
    std::mt19937 random(9);
    int counts[3]{};
    for (int i = 0; i < 1000; ++i) {
        std::string text = example;
        for (unsigned k = random() % 4 + 1; k > 0; --k) {
            const std::size_t at = random() % text.size();
            if (random() % 2) text[at] = static_cast<char>(random() % 128);
            else text.erase(at, random() % 4);
        }
        ++counts[play(text).status];
    }
    std::printf("       %d scripts were wrong, %d were carried out\n", counts[2], counts[0] + counts[1]);
    CHECK(counts[2] > 500 && counts[0] + counts[1] > 20);
}

int main(int argc, char** argv) { return check::main(argc, argv); }
