// The connection to a real terminal, tested with a small program in a pseudo-terminal.
#include <gtest/gtest.h>
#include <signal.h>

#include "support/pty_program.hpp"

namespace {

using test::ProgramSetup;
using test::PtyProgram;

ProgramSetup probe(const std::string& way = "end") {
    ProgramSetup setup;
    setup.arguments = {SESSION_PROBE, way};
    setup.environment = {{"TERM", "xterm"}, {"ASAN_OPTIONS", "allow_user_segv_handler=1:handle_abort=0"}};
    return setup;
}

void expect_terminal_given_back(PtyProgram& program) {
    EXPECT_TRUE(program.settings_are_restored());
    EXPECT_FALSE(program.screen().alternative_screen());
    EXPECT_TRUE(program.screen().cursor_visible());
    EXPECT_TRUE(program.screen().wraps());
    EXPECT_FALSE(program.screen().marks_paste());
}

TEST(Session, GivesTheTerminalBackAfterEveryKindOfEnd) {
    const std::pair<const char*, int> cases[] = {
        {"end", 0}, {"throw", 3}, {"abort", 128 + SIGABRT}, {"crash", 128 + SIGSEGV}};
    for (const auto& [way, status] : cases) {
        SCOPED_TRACE(way);
        PtyProgram program(probe(way));
        ASSERT_TRUE(program.wait_for_text("ready"));
        EXPECT_TRUE(program.settings_are_raw());
        EXPECT_TRUE(program.screen().alternative_screen());
        EXPECT_FALSE(program.screen().wraps());
        EXPECT_TRUE(program.screen().marks_paste());
        program.send("!");
        EXPECT_EQ(program.wait_for_end(), status);
        expect_terminal_given_back(program);
    }
}

TEST(Session, ReportsSignals) {
    for (const int number : {SIGINT, SIGTERM, SIGHUP}) {
        SCOPED_TRACE(number);
        PtyProgram program(probe());
        ASSERT_TRUE(program.wait_for_text("ready"));
        if (number == SIGINT) {
            program.send("\x03");
        } else {
            program.signal(number);
        }
        EXPECT_EQ(program.wait_for_end(), 10 + number);
        expect_terminal_given_back(program);
    }
}

TEST(Session, GivesTheTerminalBackBeforeASignalEndsTheProgram) {
    for (const int number : {SIGQUIT, SIGUSR1, SIGUSR2, SIGALRM, SIGXCPU, SIGIO, SIGPWR, SIGRTMIN, SIGRTMAX}) {
        SCOPED_TRACE(number);
        PtyProgram program(probe());
        ASSERT_TRUE(program.wait_for_text("ready"));
        program.signal(number);
        EXPECT_EQ(program.wait_for_end(), 128 + number);
        expect_terminal_given_back(program);
    }
}

TEST(Session, ACrashInTheBackgroundDoesNotStopTheProgram) {
    ProgramSetup setup = probe();
    setup.shell_takes_over = true;
    PtyProgram program(setup);
    ASSERT_TRUE(program.wait_for_text("ready"));
    program.signal(SIGSTOP);
    ASSERT_TRUE(program.wait_for_stop());
    program.signal(SIGQUIT);
    program.signal(SIGCONT);
    EXPECT_EQ(program.wait_for_end(3000), 128 + SIGQUIT);
    EXPECT_FALSE(program.screen().alternative_screen());
}

TEST(Session, OneSignalIsEnoughIfTheTerminalTakesNothing) {
    for (const int number : {SIGINT, SIGTERM, SIGHUP}) {
        SCOPED_TRACE(number);
        PtyProgram program(probe("flood"));
        ASSERT_TRUE(program.wait_for_text("ready"));
        program.send("!");
        ASSERT_TRUE(program.wait_until_full());
        program.signal(number);
        EXPECT_EQ(program.wait_for_end_without_reading(3000), 10 + number);
    }
}

TEST(Session, NoticesThatTheTerminalIsGone) {
    PtyProgram program(probe());
    ASSERT_TRUE(program.wait_for_text("ready"));
    program.hang_up();
    const auto status = program.wait_for_end(1000);
    ASSERT_TRUE(status.has_value());
    EXPECT_TRUE(*status == 7 || *status == 10 + SIGHUP || *status == 1) << *status;
}

TEST(Session, FollowsTheSize) {
    PtyProgram program(probe());
    ASSERT_TRUE(program.wait_for_text("24x80"));
    program.resize(40, 100);
    EXPECT_TRUE(program.wait_for_text("40x100"));
    program.resize(2, 9);
    EXPECT_TRUE(program.wait_for_text("2x9"));
    program.resize(1, 1);
    EXPECT_TRUE(program.wait_for([](const auto& screen) { return screen.line(0) == "r"; }));
    program.resize(65535, 65535);
    EXPECT_TRUE(program.wait_for_text("500x2000")) << "a size that no terminal has must not use up the memory";
}

TEST(Session, StopsAndContinues) {
    PtyProgram program(probe());
    ASSERT_TRUE(program.wait_for_text("ready"));
    program.send("\x1a");
    ASSERT_TRUE(program.wait_for_stop());
    expect_terminal_given_back(program);
    program.signal(SIGCONT);
    ASSERT_TRUE(program.wait_for([](const auto& screen) { return screen.alternative_screen() && screen.shows("ready"); }));
    EXPECT_TRUE(program.settings_are_raw());
    program.send("!");
    EXPECT_EQ(program.wait_for_end(), 0);
}

// What "kill %1" does in a shell: the program is in the background, is asked to end and then continued.
TEST(Session, EndsInTheBackgroundInsteadOfStoppingAgain) {
    for (const bool stopped_by_key : {true, false}) {
        SCOPED_TRACE(stopped_by_key ? "Ctrl-Z" : "SIGSTOP");
        ProgramSetup setup = probe();
        setup.shell_takes_over = true;
        PtyProgram program(setup);
        ASSERT_TRUE(program.wait_for_text("ready"));
        if (stopped_by_key) {
            program.send("\x1a");
        } else {
            program.signal(SIGSTOP);
        }
        ASSERT_TRUE(program.wait_for_stop());
        const std::size_t before = program.screen().bytes_received();
        program.signal(SIGTERM);
        program.signal(SIGCONT);
        EXPECT_EQ(program.wait_for_end(3000), 10 + SIGTERM);
        EXPECT_FALSE(program.screen().alternative_screen());
        EXPECT_TRUE(program.screen().cursor_visible());
        if (stopped_by_key) {
            EXPECT_EQ(program.screen().bytes_received(), before) << "the shell has the terminal";
        }
    }
}

TEST(Session, EscapeAndPasteArriveAsKeys) {
    PtyProgram program(probe());
    ASSERT_TRUE(program.wait_for_text("ready"));
    program.send("\x1b");
    EXPECT_TRUE(program.wait_for_text("escape", 1000));
    program.send("\x1b[200~two words\x1b[201~");
    EXPECT_TRUE(program.wait_for_text("paste:two words"));
    program.send("\x1b[15~");
    EXPECT_TRUE(program.wait_for_text("function:5"));
    EXPECT_TRUE(program.screen().errors().empty());
}

TEST(Session, RefusesAnythingThatIsNoTerminal) {
    EXPECT_EQ(test::run(probe()).status, 3);
}

}  // namespace
