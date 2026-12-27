// The whole program in a pseudo-terminal, looking at a fake system.
#include <gtest/gtest.h>
#include <signal.h>

#include <chrono>

#include "support/fake_system.hpp"
#include "support/pty_program.hpp"

namespace {

using test::FakeSystem;
using test::PtyProgram;
using test::VirtualTerminal;

test::ProgramSetup setup_for(const FakeSystem& system, std::vector<std::string> arguments = {}) {
    test::ProgramSetup setup;
    setup.arguments = {MONITOR_PROGRAM, "--proc", system.path("proc"), "--etc", system.path("etc")};
    setup.arguments.insert(setup.arguments.end(), arguments.begin(), arguments.end());
    setup.environment = {{"TERM", "xterm"}, {"LC_ALL", "C.UTF-8"}};
    return setup;
}

class Terminal : public ::testing::Test {
protected:
    void SetUp() override { test::add_three_processes(system_); }

    void expect_given_back(PtyProgram& program) {
        EXPECT_TRUE(program.settings_are_restored());
        EXPECT_FALSE(program.screen().alternative_screen());
        EXPECT_TRUE(program.screen().cursor_visible());
        EXPECT_TRUE(program.screen().errors().empty()) << program.screen().errors().front();
        EXPECT_TRUE(program.screen().misplaced().empty()) << program.screen().misplaced().front();
    }
    // The line of the table that is shown in reverse.
    static std::string selected_line(const VirtualTerminal& screen) {
        for (const std::string& line : screen.styled_lines()) {
            const std::size_t begin = line.find("{7}");
            if (begin != std::string::npos) return line.substr(begin + 3);
        }
        return {};
    }

    FakeSystem system_;
};

TEST_F(Terminal, EveryWayToEndRestoresTheTerminal) {
    const std::pair<const char*, int> ways[] = {{"q", 0}, {"\x1b", 0}, {"\x03", 0}, {"TERM", 0}, {"HUP", 1}};
    for (const auto& [way, status] : ways) {
        SCOPED_TRACE(way);
        PtyProgram program(setup_for(system_));
        ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
        EXPECT_TRUE(program.settings_are_raw());
        if (std::string(way) == "TERM") {
            program.signal(SIGTERM);
        } else if (std::string(way) == "HUP") {
            program.signal(SIGHUP);
        } else {
            program.send(way);
        }
        EXPECT_EQ(program.wait_for_end(), status);
        expect_given_back(program);
    }
}

TEST_F(Terminal, AClosedTerminalEndsTheProgramWithinASecond) {
    PtyProgram program(setup_for(system_, {"-d", "3600"}));
    ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
    program.hang_up();
    EXPECT_TRUE(program.wait_for_end(1000).has_value());
}

TEST_F(Terminal, AfterAChangeOfSizeThePictureIsThatOfAFreshStart) {
    // Nothing in the fake system changes, so two programs show the same as soon as both have measured once.
    PtyProgram program(setup_for(system_));
    ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
    const std::pair<int, int> sizes[] = {{12, 40}, {30, 120}, {5, 20}, {3, 10}, {24, 80}, {60, 200}, {15, 60}};
    for (const auto& [rows, columns] : sizes) {
        SCOPED_TRACE(std::to_string(rows) + "x" + std::to_string(columns));
        program.resize(rows, columns);
        auto setup = setup_for(system_);
        setup.rows = rows;
        setup.columns = columns;
        PtyProgram fresh(setup);
        const std::string expected = rows < 5 ? "Too small" : "MEM";
        ASSERT_TRUE(fresh.wait_for_text(expected));
        fresh.read_for(400);  // until the first measurement is over
        const auto wanted = fresh.screen().styled_lines();
        EXPECT_TRUE(program.wait_for([&](const VirtualTerminal& screen) { return screen.styled_lines() == wanted; }, 3000))
            << program.screen().all() << "\n" << fresh.screen().all();
    }
    EXPECT_TRUE(program.screen().errors().empty());
}

TEST_F(Terminal, SizeChangesWhileAQuestionOrAFilterIsOpen) {
    PtyProgram program(setup_for(system_));
    ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
    program.send("/ed");
    ASSERT_TRUE(program.wait_for_text("Filter: ed"));
    program.resize(12, 40);
    EXPECT_TRUE(program.wait_for([](const VirtualTerminal& screen) { return screen.line(11) == "Filter: ed"; }));
    program.resize(24, 80);
    EXPECT_TRUE(program.wait_for([](const VirtualTerminal& screen) { return screen.line(23) == "Filter: ed" && !screen.shows("#"); }));
    program.send("\r");
    EXPECT_TRUE(program.wait_for_text("1 of 3 processes with \"ed\""));
}

TEST_F(Terminal, TheSelectionFollowsTheProcess) {
    PtyProgram program(setup_for(system_, {"-d", "0.1"}));
    ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
    program.send("\x1b[B\x1b[B");
    ASSERT_TRUE(program.wait_for([](const auto& screen) { return selected_line(screen).find("server") != std::string::npos; }));

    test::FakeProcess grown;
    grown.number = 30;
    grown.name = "grown";
    grown.resident_kilobytes = 900 * 1024;
    grown.arguments = {"/usr/bin/grown"};
    system_.add(grown);
    ASSERT_TRUE(program.wait_for_text("/usr/bin/grown"));
    EXPECT_NE(selected_line(program.screen()).find("server"), std::string::npos) << program.screen().all();

    system_.remove_process(20);
    ASSERT_TRUE(program.wait_for([](const auto& screen) { return !screen.shows("server"); }));
    EXPECT_NE(selected_line(program.screen()).find("editor"), std::string::npos) << program.screen().all();
}

TEST_F(Terminal, KeysAreAnsweredQuicklyWhateverTheInterval) {
    PtyProgram program(setup_for(system_, {"-d", "3600"}));
    ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
    program.read_for(400);
    // The fastest of several attempts: other programs may keep the computer busy.
    auto best = std::chrono::milliseconds(10000);
    for (int attempt = 0; attempt < 5; ++attempt) {
        const auto begin = std::chrono::steady_clock::now();
        program.send("h");
        ASSERT_TRUE(program.wait_for_text("Ctrl-C"));
        best = std::min(best, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin));
        program.send("h");
        ASSERT_TRUE(program.wait_for([](const auto& screen) { return !screen.shows("Ctrl-C"); }));
    }
    EXPECT_LT(best.count(), 50);
}

TEST_F(Terminal, PauseStopsTheRefresh) {
    PtyProgram program(setup_for(system_, {"-d", "0.1"}));
    ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
    program.send(" ");
    ASSERT_TRUE(program.wait_for_text("PAUSED"));
    system_.remove_process(10);
    program.read_for(400);
    EXPECT_TRUE(program.screen().shows("/usr/bin/editor"));
    program.send(" ");
    EXPECT_TRUE(program.wait_for([](const auto& screen) { return !screen.shows("/usr/bin/editor") && !screen.shows("PAUSED"); }));
}

TEST_F(Terminal, NothingIsWrittenWhileNothingChanges) {
    PtyProgram program(setup_for(system_, {"-d", "0.1"}));
    ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
    program.read_for(600);
    const std::size_t before = program.screen().bytes_received();
    program.read_for(600);
    EXPECT_EQ(program.screen().bytes_received(), before);
}

TEST_F(Terminal, ShorterTextLeavesNothingOfTheLongerOne) {
    PtyProgram program(setup_for(system_, {"-d", "0.1"}));
    ASSERT_TRUE(program.wait_for_text("/usr/sbin/server -D"));
    test::FakeProcess server;
    server.number = 20;
    server.resident_kilobytes = 20 * 1024;
    server.arguments = {"zz"};
    system_.add(server);
    EXPECT_TRUE(program.wait_for([](const VirtualTerminal& screen) {
        for (const std::string& line : screen.lines()) {
            const std::size_t at = line.find(" zz ");
            if (at != std::string::npos) return line.find_first_not_of(' ', at + 4) == line.rfind("│");
        }
        return false;
    })) << program.screen().all();
}

TEST_F(Terminal, HostileNamesReachTheTerminalOnlyAsText) {
    test::FakeProcess hostile;
    hostile.number = 40;
    hostile.resident_kilobytes = 90 * 1024;
    hostile.name = "\x1b]0;x\x07";
    hostile.arguments = {"evil\x1b[2J\x1b[31m%s%n%d", "größe", "\xE2\x80\xAE\xFF"};
    system_.add(hostile);
    auto setup = setup_for(system_);
    setup.columns = 160;
    PtyProgram program(setup);
    ASSERT_TRUE(program.wait_for_text("evil␛[2J␛[31m%s%n%d"));
    EXPECT_TRUE(program.screen().shows("größe"));
    EXPECT_TRUE(program.screen().shows("<U+202E>\uFFFD"));
    program.send("q");
    EXPECT_EQ(program.wait_for_end(), 0);
    expect_given_back(program);
}

TEST_F(Terminal, EndsAfterTheWantedNumberOfPictures) {
    PtyProgram program(setup_for(system_, {"-d", "0.1", "--count", "3"}));
    EXPECT_EQ(program.wait_for_end(), 0);
    expect_given_back(program);
}

TEST_F(Terminal, StopAndContinue) {
    PtyProgram program(setup_for(system_));
    ASSERT_TRUE(program.wait_for_text("/usr/bin/editor"));
    program.send("\x1a");
    ASSERT_TRUE(program.wait_for_stop());
    EXPECT_TRUE(program.settings_are_restored());
    program.signal(SIGCONT);
    EXPECT_TRUE(program.wait_for([](const auto& screen) { return screen.alternative_screen() && screen.shows("/usr/bin/editor"); }));
    program.send("q");
    EXPECT_EQ(program.wait_for_end(), 0);
}

TEST_F(Terminal, UnknownTerminalsAreRefused) {
    for (const char* type : {"", "dumb", "no-such-terminal"}) {
        auto setup = setup_for(system_);
        setup.environment["TERM"] = type;
        PtyProgram program(setup);
        EXPECT_EQ(program.wait_for_end(), 2) << type;
        EXPECT_TRUE(program.screen().shows("monitor: ")) << type;
        EXPECT_FALSE(program.screen().alternative_screen());
    }
    auto setup = setup_for(system_);
    setup.environment.erase("TERM");
    PtyProgram program(setup);
    EXPECT_EQ(program.wait_for_end(), 2);
}

TEST_F(Terminal, ColoursCanBeSwitchedOff) {
    const auto has_colour = [&](const std::string& variable, const std::string& option) {
        test::FakeProcess running;
        running.number = 50;
        running.state = 'R';
        system_.add(running);
        auto setup = setup_for(system_);
        if (!variable.empty()) setup.environment["NO_COLOR"] = variable;
        if (!option.empty()) setup.arguments.push_back(option);
        PtyProgram program(setup);
        EXPECT_TRUE(program.wait_for_text("/sbin/init"));
        for (const std::string& line : program.screen().styled_lines()) {
            if (line.find("{32}") != std::string::npos) return true;
        }
        return false;
    };
    EXPECT_TRUE(has_colour("", ""));
    EXPECT_FALSE(has_colour("1", ""));
    EXPECT_FALSE(has_colour("", "--no-color"));
}

TEST_F(Terminal, LocaleWithoutUtf8) {
    test::FakeProcess process;
    process.number = 40;
    process.arguments = {"größe"};
    system_.add(process);
    auto setup = setup_for(system_);
    setup.environment["LC_ALL"] = "C";
    PtyProgram program(setup);
    ASSERT_TRUE(program.wait_for_text("gr??e"));
    for (const char c : program.screen().all()) ASSERT_LT(static_cast<unsigned char>(c), 0x80);
    EXPECT_TRUE(program.screen().shows("+- box"));
}

}  // namespace
