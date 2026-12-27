#include "screen/monitor.hpp"

#include <gtest/gtest.h>
#include <signal.h>

#include <random>

#include "term/text.hpp"

namespace {

using namespace screen;
using term::Key;

model::Process make(std::uint64_t number, std::uint64_t memory, const std::string& command = "command", std::uint64_t start = 1) {
    model::Process process;
    process.identity = {number, start};
    process.user = "anna";
    process.user_number = 1000;
    process.resident = memory;
    process.cpu_percent = static_cast<double>(number);
    process.command = command;
    return process;
}

model::Snapshot snapshot_of(std::vector<model::Process> processes) {
    model::Snapshot snapshot;
    snapshot.processes = std::move(processes);
    return snapshot;
}

model::Snapshot many(int count) {
    std::vector<model::Process> processes;
    for (int index = 1; index <= count; ++index) processes.push_back(make(static_cast<std::uint64_t>(index), 100000 - static_cast<std::uint64_t>(index)));
    return snapshot_of(processes);
}

Request press(Monitor& monitor, const std::string& characters) {
    Request request;
    for (const char c : characters) request = monitor.press(Key{Key::Name::character, std::string(1, c), 0});
    return request;
}
Request press(Monitor& monitor, Key::Name name) { return monitor.press(Key{name, {}, 0}); }

std::uint64_t selected(const Monitor& monitor) { return monitor.selected() ? monitor.selected()->identity.number : 0; }

std::string last_line(const Monitor& monitor) {
    const term::Canvas canvas = monitor.draw();
    return canvas.text(canvas.rows() - 1);
}

TEST(Monitor, TheSelectionFollowsTheProcess) {
    Monitor monitor({});
    monitor.update(snapshot_of({make(1, 300), make(2, 200), make(3, 100)}));
    EXPECT_EQ(selected(monitor), 0U);
    press(monitor, Key::Name::down);
    press(monitor, Key::Name::down);
    EXPECT_EQ(selected(monitor), 2U);
    monitor.update(snapshot_of({make(1, 300), make(2, 50), make(3, 100)}));
    EXPECT_EQ(selected(monitor), 2U);
    EXPECT_EQ(monitor.state().selected, 2U);
    press(monitor, "p");
    EXPECT_EQ(selected(monitor), 2U);
    EXPECT_EQ(monitor.state().selected, 1U);
}

TEST(Monitor, TheNextLineIsSelectedWhenTheProcessEnds) {
    Monitor monitor({});
    monitor.update(snapshot_of({make(1, 300), make(2, 200), make(3, 100)}));
    press(monitor, "jj");
    monitor.update(snapshot_of({make(1, 300), make(3, 100)}));
    EXPECT_EQ(selected(monitor), 3U);
    monitor.update(snapshot_of({make(1, 300)}));
    EXPECT_EQ(selected(monitor), 1U);
    monitor.update(snapshot_of({}));
    EXPECT_EQ(selected(monitor), 0U);
    monitor.update(snapshot_of({make(1, 300)}));
    EXPECT_EQ(selected(monitor), 0U);
}

TEST(Monitor, TheSameNumberWithAnotherStartIsAnotherProcess) {
    Monitor monitor({});
    monitor.update(snapshot_of({make(1, 300), make(2, 200)}));
    press(monitor, "jj");
    monitor.update(snapshot_of({make(2, 900, "new", 77), make(1, 300), make(3, 10)}));
    EXPECT_EQ(monitor.state().selected, 1U) << "the line at the same place";
    EXPECT_EQ(selected(monitor), 1U);
}

TEST(Monitor, MovesThroughTheList) {
    Monitor monitor({});
    monitor.resize(24, 80);
    monitor.update(many(100));
    const auto page = static_cast<std::uint64_t>(lay_out(monitor.state(), 24, 80).process_rows);
    press(monitor, Key::Name::home);
    EXPECT_EQ(selected(monitor), 1U);
    press(monitor, Key::Name::page_down);
    EXPECT_EQ(selected(monitor), 1 + page);
    press(monitor, Key::Name::page_up);
    EXPECT_EQ(selected(monitor), 1U);
    press(monitor, Key::Name::end);
    EXPECT_EQ(selected(monitor), 100U);
    EXPECT_EQ(monitor.state().top, 100 - page);
    press(monitor, "j");
    EXPECT_EQ(selected(monitor), 100U);
    press(monitor, "k");
    EXPECT_EQ(selected(monitor), 99U);
}

TEST(Monitor, UpOnTheFirstLineReleasesTheSelection) {
    Monitor monitor({});
    monitor.update(many(3));
    press(monitor, "jk");
    EXPECT_EQ(selected(monitor), 0U);
    monitor.update(snapshot_of({make(1, 1), make(2, 2), make(3, 3)}));
    EXPECT_EQ(monitor.state().top, 0U);
    EXPECT_FALSE(monitor.state().selected);
}

TEST(Monitor, SortKeysAndTheirRepetition) {
    Monitor monitor({});
    monitor.update(many(3));
    const std::pair<char, model::Column> keys[] = {{'c', model::Column::cpu},  {'m', model::Column::memory}, {'t', model::Column::time},
                                                   {'a', model::Column::age},  {'p', model::Column::number}, {'u', model::Column::user}};
    for (const auto& [key, column] : keys) {
        press(monitor, std::string(1, key));
        EXPECT_EQ(monitor.state().order.column, column);
        EXPECT_FALSE(monitor.state().order.reversed);
        press(monitor, std::string(1, key));
        EXPECT_TRUE(monitor.state().order.reversed);
    }
}

TEST(Monitor, FiltersWhileTyping) {
    Monitor monitor({});
    monitor.update(snapshot_of({make(1, 3, "Editor"), make(2, 2, "server"), make(3, 1, "other")}));
    press(monitor, "/");
    EXPECT_EQ(monitor.state().mode, Mode::filter);
    press(monitor, "ed");
    EXPECT_EQ(monitor.state().shown.size(), 1U);
    const term::Canvas canvas = monitor.draw();
    EXPECT_EQ(canvas.text(canvas.rows() - 1), "Filter: ed");
    ASSERT_TRUE(canvas.cursor);
    EXPECT_EQ(canvas.cursor->column, 10);
    press(monitor, Key::Name::enter);
    EXPECT_EQ(monitor.state().shown.size(), 1U);
    EXPECT_EQ(press(monitor, "q").kind, Request::Kind::end) << "after Enter the keys have their meaning again";
    press(monitor, "/");
    press(monitor, Key::Name::backspace);
    press(monitor, "q");
    EXPECT_TRUE(monitor.state().shown.empty());
    press(monitor, Key::Name::escape);
    EXPECT_EQ(monitor.state().shown.size(), 3U);
    EXPECT_EQ(monitor.state().mode, Mode::browse);
}

TEST(Monitor, ASignalNeedsAnAnswer) {
    Monitor monitor({});
    monitor.update(snapshot_of({make(4711, 3, "python3 train.py")}));
    press(monitor, "x");
    EXPECT_EQ(monitor.state().mode, Mode::browse) << "nothing is selected";
    press(monitor, "jx");
    ASSERT_EQ(monitor.state().mode, Mode::question);
    std::string all;
    const term::Canvas canvas = monitor.draw();
    for (int row = 0; row < canvas.rows(); ++row) all += canvas.text(row) + "\n";
    for (const char* text : {"4711 of anna", "python3 train.py", "[N]o"}) EXPECT_NE(all.find(text), std::string::npos) << text;

    EXPECT_EQ(press(monitor, Key::Name::enter).kind, Request::Kind::nothing);
    EXPECT_EQ(monitor.state().mode, Mode::browse);
    press(monitor, "x");
    EXPECT_EQ(press(monitor, "n").kind, Request::Kind::nothing);
    press(monitor, "x");
    EXPECT_EQ(press(monitor, Key::Name::escape).kind, Request::Kind::nothing);
    press(monitor, "x");
    const Request request = press(monitor, "y");
    EXPECT_EQ(request.kind, Request::Kind::signal);
    EXPECT_EQ(request.signal, SIGTERM);
    EXPECT_EQ(request.target.number, 4711U);
    press(monitor, "x");
    EXPECT_EQ(press(monitor, "k").signal, SIGKILL);
}

TEST(Monitor, TheQuestionKeepsItsProcess) {
    Monitor monitor({});
    monitor.update(snapshot_of({make(1, 3), make(2, 2)}));
    press(monitor, "jx");
    monitor.update(snapshot_of({make(2, 2)}));  // process 1 has ended while the question was open
    const Request request = press(monitor, "y");
    EXPECT_EQ(request.target.number, 1U) << "never the one that took its place";
}

TEST(Monitor, AQuestionThatIsNotVisibleIsWithdrawn) {
    Monitor monitor({});
    monitor.update(many(2));
    press(monitor, "jx");
    monitor.resize(2, 10);
    EXPECT_EQ(press(monitor, "y").kind, Request::Kind::nothing);
}

TEST(Monitor, NoSignalsForASavedState) {
    Settings settings;
    settings.can_signal = false;
    Monitor monitor(settings);
    monitor.update(many(2));
    press(monitor, "jx");
    EXPECT_EQ(monitor.state().mode, Mode::browse);
    EXPECT_NE(last_line(monitor).find("saved state"), std::string::npos);
}

TEST(Monitor, IntervalAndPause) {
    Monitor monitor({});
    monitor.update(many(1));
    EXPECT_EQ(press(monitor, "+").kind, Request::Kind::change_interval);
    EXPECT_DOUBLE_EQ(monitor.state().interval, 0.5);
    press(monitor, "---");
    EXPECT_DOUBLE_EQ(monitor.state().interval, 5);
    press(monitor, "++++++++++++");
    EXPECT_DOUBLE_EQ(monitor.state().interval, 0.1);
    press(monitor, "--------------------");
    EXPECT_DOUBLE_EQ(monitor.state().interval, 3600);

    press(monitor, " ");
    EXPECT_TRUE(monitor.state().paused);
    EXPECT_EQ(last_line(monitor).substr(0, 6), "PAUSED");
    EXPECT_NE(last_line(monitor).find("Space continue"), std::string::npos);
    EXPECT_EQ(press(monitor, " ").kind, Request::Kind::renew);
    EXPECT_FALSE(monitor.state().paused);
}

TEST(Monitor, IntervalsBetweenTheSteps) {
    Settings settings;
    settings.interval = 1.7;
    Monitor shorter(settings);
    press(shorter, "+");
    EXPECT_DOUBLE_EQ(shorter.state().interval, 1);
    Monitor longer(settings);
    press(longer, "-");
    EXPECT_DOUBLE_EQ(longer.state().interval, 2);
}

TEST(Monitor, HelpScrollsAndCloses) {
    Monitor monitor({});
    monitor.update(many(3));
    monitor.resize(5, 40);
    press(monitor, "h");
    EXPECT_EQ(monitor.draw().text(0).substr(0, 5), "q Esc");
    press(monitor, Key::Name::page_down);
    press(monitor, Key::Name::page_down);
    press(monitor, Key::Name::page_down);
    press(monitor, Key::Name::page_down);
    EXPECT_NE(monitor.draw().text(4).find("sight"), std::string::npos) << "the last line can be reached";
    monitor.resize(30, 80);
    const term::Canvas larger = monitor.draw();
    std::string all;
    for (int row = 0; row < larger.rows(); ++row) all += larger.text(row);
    EXPECT_NE(all.find("q Esc"), std::string::npos) << "with more space the help begins with its first line again";
    press(monitor, "q");
    EXPECT_EQ(monitor.state().mode, Mode::browse);
}

TEST(Monitor, KeysThatEnd) {
    Monitor monitor({});
    EXPECT_EQ(press(monitor, "q").kind, Request::Kind::end);
    EXPECT_EQ(press(monitor, Key::Name::escape).kind, Request::Kind::end);
    EXPECT_EQ(monitor.press(Key{Key::Name::control, "c", 0}).kind, Request::Kind::end);
}

TEST(Monitor, RandomKeysSizesAndProcesses) {
    std::mt19937 random(21);
    const std::string letters = "kjcmtapu/1+- xhynfoq?";
    const Key::Name names[] = {Key::Name::up,   Key::Name::down, Key::Name::page_up, Key::Name::page_down, Key::Name::home,
                               Key::Name::end,  Key::Name::left, Key::Name::right,   Key::Name::enter,     Key::Name::escape,
                               Key::Name::backspace};
    const std::string commands[] = {"größe", "日本語", "x\ny", "foo --bar", "[kworker]"};
    Monitor monitor({});
    int rows = 24;
    int columns = 80;
    for (int step = 0; step < 20000; ++step) {
        switch (random() % 8) {
            case 0: {
                std::vector<model::Process> processes;
                const unsigned count = random() % 60;
                for (unsigned index = 0; index < count; ++index) {
                    processes.push_back(make(1 + random() % 90, random() % 1000, commands[random() % 5], random() % 2));
                }
                monitor.update(snapshot_of(processes));
                break;
            }
            case 1:
                rows = 1 + static_cast<int>(random() % 40);
                columns = 1 + static_cast<int>(random() % 120);
                monitor.resize(rows, columns);
                break;
            case 2:
            case 3: press(monitor, names[random() % std::size(names)]); break;
            default: press(monitor, std::string(1, letters[random() % letters.size()])); break;
        }
        const State& state = monitor.state();
        const Layout layout = lay_out(state, rows, columns);
        if (state.selected) {
            ASSERT_LT(*state.selected, state.shown.size());
            ASSERT_GE(*state.selected, state.top);
            if (!layout.too_small) {
                ASSERT_LT(*state.selected, state.top + static_cast<std::size_t>(layout.process_rows));
            }
        }
        if (step % 4 == 0) {
            const term::Canvas canvas = monitor.draw();
            ASSERT_EQ(canvas.rows(), rows);
            ASSERT_LT(canvas.cursor.value_or(term::Position{}).column, columns);
        }
    }
}

}  // namespace
