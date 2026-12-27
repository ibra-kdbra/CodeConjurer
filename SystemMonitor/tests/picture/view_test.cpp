#include "screen/view.hpp"

#include <gtest/gtest.h>

#include <random>

#include "model/units.hpp"
#include "screen/table.hpp"
#include "term/text.hpp"

namespace {

using namespace screen;

struct Size {
    int rows;
    int columns;
};
const Size sizes[] = {{60, 200}, {30, 120}, {24, 80}, {15, 60}, {12, 40}, {5, 20}, {4, 19}, {1, 1}, {24, 40}, {60, 25}, {7, 200}, {16, 66}};

State sample(int processes, int cores, std::mt19937& random) {
    State state;
    model::Snapshot& snapshot = state.snapshot;
    snapshot.host = "box";
    snapshot.system_name = "Tiny Linux 3 \"Pine\"";
    snapshot.kernel = "6.8.0-31-generic";
    snapshot.uptime = 400000;
    snapshot.load = {1.2, 0.8, 0.5};
    snapshot.cpu_percent = static_cast<double>(random() % 1001) / 10;
    for (int core = 0; core < cores; ++core) snapshot.cores[core] = static_cast<double>(random() % 1001) / 10;
    snapshot.memory_total = 8ULL << 30;
    snapshot.memory_used = random() % (8ULL << 30);
    snapshot.swap_total = 2ULL << 30;
    snapshot.swap_used = random() % (2ULL << 30);
    const std::string names[] = {"größe", "日本語のプログラム", "a\nb\x1b[2J", "\xFF\xFE", "%s%n", "x", "administrator-of-things"};
    for (int index = 0; index < processes; ++index) {
        model::Process process;
        process.identity = {static_cast<std::uint64_t>(1000000 + index * 7), 1};
        process.user = names[random() % std::size(names)];
        process.state = "RSDZ"[random() % 4];
        process.cpu_percent = static_cast<double>(random() % 4000) / 10;
        process.resident = random() % (1ULL << 33);
        process.memory_percent = static_cast<double>(random() % 1000) / 10;
        process.cpu_seconds = static_cast<double>(random() % 100000);
        process.age_seconds = static_cast<double>(random() % 31536000);
        process.command = names[random() % std::size(names)] + " " + names[random() % std::size(names)] + " --long-option=1";
        if (random() % 5 == 0) process.cpu_percent.reset();
        if (random() % 5 == 0) process.resident.reset();
        snapshot.processes.push_back(process);
    }
    state.shown = model::arrange(snapshot, state.order, {});
    return state;
}

int marks_in(const std::string& line, const std::string& mark) {
    int count = 0;
    const std::size_t open = line.find('[');
    if (open == std::string::npos) return -1;
    for (std::size_t at = open + 1; line.compare(at, mark.size(), mark) == 0; at += mark.size()) ++count;
    return count;
}

// The rules that hold for every picture.
void check(const State& state, int rows, int columns) {
    SCOPED_TRACE(std::to_string(rows) + " rows, " + std::to_string(columns) + " columns");
    const term::Canvas canvas = draw(state, rows, columns);
    ASSERT_EQ(canvas.rows(), rows);
    for (int row = 0; row < rows; ++row) ASSERT_LE(term::width_of(canvas.text(row)), columns);

    const Layout layout = lay_out(state, rows, columns);
    ASSERT_EQ(layout.too_small, rows < 5 || columns < 20);
    if (layout.too_small) return;
    ASSERT_GE(layout.process_rows, 2);
    ASSERT_EQ(layout.table_row + 1 + layout.process_rows + (layout.compact ? 1 : 2), rows);

    const int left = layout.compact ? 0 : 2;
    if (!layout.compact && state.mode == Mode::browse) {
        const std::string sides = state.ascii ? "+|" : "┌│├└┐┤┘";
        for (int row = 0; row < rows - 1; ++row) {
            for (const int column : {0, columns - 1}) {
                ASSERT_NE(sides.find(canvas.at(row, column).glyph), std::string::npos) << "row " << row << ": " << canvas.text(row);
            }
        }
        // The bars have the right number of marks for their width and number.
        for (int row = 1; row < layout.table_row; ++row) {
            const std::string line = canvas.text(row);
            const std::size_t open = line.find('[');
            const std::size_t close = line.find(']');
            if (open == std::string::npos || line.find('%') == std::string::npos) continue;
            const double percent = std::stod(line.substr(close + 1));
            const int width = term::width_of(line.substr(open + 1, close - open - 1));
            const int marks = marks_in(line, state.ascii ? "#" : "█");
            // The number is rounded to one decimal place, the bar is not.
            ASSERT_GE(marks, marks_of(width, percent - 0.05)) << line;
            ASSERT_LE(marks, marks_of(width, percent + 0.05)) << line;
        }
    }

    // One empty column between the columns of the table, in every line.
    if (state.mode != Mode::browse) return;
    const auto table = choose_columns(state.snapshot, state.shown, state.order, columns - 2 * left);
    ASSERT_GE(table.back().width, 1);
    for (std::size_t index = 0; index + 1 < table.size(); ++index) {
        ASSERT_EQ(table[index].start + table[index].width + 1, table[index + 1].start);
        for (int row = layout.table_row; row <= layout.table_row + layout.process_rows; ++row) {
            const int gap = left + table[index].start + table[index].width;
            if (state.shown.empty()) break;
            ASSERT_EQ(canvas.at(row, gap).glyph, " ") << canvas.text(row);
        }
    }
    // Numbers are complete, never shortened.
    for (int line = 0; line < layout.process_rows; ++line) {
        const std::size_t index = state.top + static_cast<std::size_t>(line);
        if (index >= state.shown.size()) break;
        const model::Process& process = state.snapshot.processes[state.shown[index]];
        const std::string text = canvas.text(layout.table_row + 1 + line);
        for (const TableColumn& column : table) {
            if (!is_right_aligned(column.field)) continue;
            ASSERT_NE(text.find(text_of(column.field, process)), std::string::npos) << text;
        }
    }
}

TEST(View, HoldsTheRulesInEverySizeAndMode) {
    std::mt19937 random(11);
    for (int round = 0; round < 60; ++round) {
        for (const int processes : {0, 1, 2, 300}) {
            State state = sample(processes, round % 3 == 0 ? 0 : 1 << (random() % 8), random);
            state.per_core = round % 2 == 0;
            state.ascii = round % 5 == 0;
            state.order.column = static_cast<model::Column>(round % 7);
            state.mode = static_cast<Mode>(round % 4);
            if (state.mode == Mode::question && processes > 0) state.asked_about = state.snapshot.processes[0];
            if (processes > 0) state.selected = random() % static_cast<unsigned>(processes);
            state.shift = static_cast<int>(random() % 30);
            for (const Size size : sizes) ASSERT_NO_FATAL_FAILURE(check(state, size.rows, size.columns));
        }
    }
}

TEST(View, EverySizeUpToThirtyByHundred) {
    std::mt19937 random(12);
    const State state = sample(40, 4, random);
    for (int rows = 1; rows <= 30; ++rows) {
        for (int columns = 1; columns <= 100; ++columns) ASSERT_NO_FATAL_FAILURE(check(state, rows, columns));
    }
}

TEST(View, BarsHaveTheRightLength) {
    EXPECT_EQ(marks_of(50, 0), 0);
    EXPECT_EQ(marks_of(50, 50), 25);
    EXPECT_EQ(marks_of(50, 98), 49);
    EXPECT_EQ(marks_of(50, 100), 50);
    EXPECT_EQ(marks_of(50, 250), 50);
    EXPECT_EQ(marks_of(0, 100), 0);
}

TEST(View, EverythingIsVisibleInAnOrdinaryTerminal) {
    std::mt19937 random(13);
    State state = sample(200, 4, random);
    for (auto& process : state.snapshot.processes) {
        process.age_seconds = 31536000;
        process.user = "administrator-of-things";
    }
    const term::Canvas canvas = draw(state, 24, 80);
    std::string all;
    for (int row = 0; row < 24; ++row) all += canvas.text(row) + "\n";
    for (const char* text : {"box", "Tiny Linux 3 \"Pine\"", "6.8.0-31-generic", "4d 15:06:40", "1.20 0.80 0.50", "200 processes",
                             "running", "CPU", "Memory", "Swap", "PID", "USER", " S ", "CPU%", "▼MEM", "MEM%", "TIME", "AGE",
                             "COMMAND", "365d 00:00:00", "administrat…", "q end", "h help", "1 cores", "+- speed"}) {
        EXPECT_NE(all.find(text), std::string::npos) << text << "\n" << all;
    }
}

TEST(View, ColumnsDisappearInTheDocumentedOrder) {
    std::mt19937 random(14);
    State state = sample(5, 4, random);
    const std::vector<Field> order = {Field::age, Field::time, Field::memory_share, Field::state, Field::user, Field::cpu};
    std::size_t missing = 0;
    for (int width = 200; width >= 20; --width) {
        const auto columns = choose_columns(state.snapshot, state.shown, state.order, width);
        const auto has = [&](Field field) {
            for (const auto& column : columns) {
                if (column.field == field) return true;
            }
            return false;
        };
        EXPECT_TRUE(has(Field::number) && has(Field::memory) && has(Field::command));
        std::size_t now = 0;
        while (now < order.size() && !has(order[now])) ++now;
        for (std::size_t index = now; index < order.size(); ++index) EXPECT_TRUE(has(order[index])) << width;
        EXPECT_GE(now, missing) << width;
        missing = now;
    }
    EXPECT_EQ(missing, order.size());
}

TEST(View, TextFromProcessesIsOnlyText) {
    State state;
    model::Process process;
    process.identity = {5, 1};
    process.user = "administrator-of-things";
    process.command = "zz 100%s%n\x1b[31m\n\xE2\x80\xAEx";
    state.snapshot.processes = {process};
    state.shown = {0};
    const term::Canvas canvas = draw(state, 30, 120);
    std::string all;
    for (int row = 0; row < 30; ++row) all += canvas.text(row) + "\n";
    EXPECT_NE(all.find("zz 100%s%n␛[31m␊<U+202E>x"), std::string::npos) << all;
    EXPECT_NE(all.find(" administrator-of-things "), std::string::npos) << "wide terminals have space for the whole name";
}

TEST(View, LongCommandsCanBeMoved) {
    State state;
    model::Process process;
    process.identity = {5, 1};
    process.command = "日本語 abcdefghijklmnopqrstuvwxyz";
    state.snapshot.processes = {process};
    state.shown = {0};
    const Layout layout = lay_out(state, 10, 40);
    const auto command_at = [&](int shift) {
        state.shift = shift;
        const std::string line = draw(state, 10, 40).text(layout.table_row + 1);
        return line.substr(line.rfind("- ") + 2);
    };
    EXPECT_EQ(command_at(0), "日本語 abcdefghijkl…");
    EXPECT_EQ(command_at(1), "…本語 abcdefghijklm…");
    EXPECT_EQ(command_at(2), "… 語 abcdefghijklmn…");
    EXPECT_EQ(command_at(8), "…cdefghijklmnopqrst…");
    EXPECT_EQ(command_at(31), "…z");
    EXPECT_EQ(command_at(32), "…");
    EXPECT_EQ(command_at(200), "…") << "an empty field would look like a process without a command";
}

TEST(View, ManyCores) {
    std::mt19937 random(15);
    State state = sample(20, 128, random);
    state.per_core = true;
    const auto text = [&](int rows, int columns) {
        const term::Canvas canvas = draw(state, rows, columns);
        std::string all;
        for (int row = 0; row < rows; ++row) all += canvas.text(row) + "\n";
        return all;
    };
    EXPECT_NE(text(60, 200).find("127 ["), std::string::npos);
    EXPECT_NE(text(24, 80).find("more cores"), std::string::npos);
}

TEST(View, HelpNamesEveryKey) {
    std::string all;
    for (const std::string& line : help_lines()) {
        all += line + "\n";
        EXPECT_LE(term::width_of(line), 44);
    }
    for (const char* key : {"q ", "Esc", "Ctrl-C", "Up", "Down", "PageUp", "PageDown", "Home", "End", " k ", " j ", "Left", "Right",
                            "c m t a p u", "/", "1", "+ -", "Space", "x ", "h ?"}) {
        EXPECT_NE(all.find(key), std::string::npos) << key;
    }
}

}  // namespace
