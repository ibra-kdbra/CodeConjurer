// The whole program in a pseudo-terminal, with real files in a sandbox.
#include <fcntl.h>
#include <gtest/gtest.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <memory>
#include <thread>

#include "support/pty_program.hpp"
#include "support/sandbox.hpp"

namespace {

using std::chrono::milliseconds;
using std::chrono::steady_clock;
using test::PtyProgram;
using test::Sandbox;
using Names = std::vector<std::string>;

// GCC and Clang say it in different ways.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
constexpr bool with_sanitizer = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(undefined_behavior_sanitizer)
constexpr bool with_sanitizer = true;
#else
constexpr bool with_sanitizer = false;
#endif
#else
constexpr bool with_sanitizer = false;
#endif

const std::string up = "\x1b[A";
const std::string down = "\x1b[B";
const std::string right = "\x1b[C";
const std::string left = "\x1b[D";

class Terminal : public testing::Test {
protected:
    Terminal() {
        setup_.arguments = {TFM_PROGRAM};
        setup_.environment = {{"TERM", "xterm"}, {"LC_ALL", "C.UTF-8"}, {"HOME", sandbox_.home()}, {"PATH", "/usr/bin:/bin"}, {"SHELL", "/bin/sh"}};
        setup_.directory = sandbox_.path();
    }
    ~Terminal() override {
        if (!program_) return;
        EXPECT_TRUE(screen().errors().empty()) << screen().errors().front();
    }

    void start(const std::vector<std::string>& arguments = {}) {
        setup_.arguments.insert(setup_.arguments.end(), arguments.begin(), arguments.end());
        program_ = std::make_unique<PtyProgram>(setup_);
        ASSERT_TRUE(wait("│") || setup_.columns < 40) << screen().all();
    }
    // Permissions mean something for the program even if the tests run as root.
    void without_privileges() {
        if (geteuid() != 0) return;
        if (access("/usr/bin/setpriv", X_OK) != 0) GTEST_SKIP() << "setpriv is needed for this as root";
        setup_.arguments.insert(setup_.arguments.begin(), {"/usr/bin/setpriv", "--bounding-set=-dac_override,-dac_read_search"});
    }

    void send(const std::string& bytes) { program_->send(bytes); }
    void command(const std::string& line) { send(":" + line + "\r"); }
    bool wait(const std::string& text) { return program_->wait_for_text(text); }
    bool wait_until(const std::function<bool()>& condition) {
        return program_->wait_for([&](const test::VirtualTerminal&) { return condition(); });
    }
    test::VirtualTerminal& screen() { return program_->screen(); }
    std::string last_line() { return screen().line(screen().rows() - 1); }

    // The name in the line that is shown in reverse.
    std::string selected() {
        for (const std::string& line : screen().styled_lines()) {
            const std::size_t mark = line.find("7");
            const std::size_t begin = line.find("{");
            for (std::size_t at = begin; at != std::string::npos; at = line.find("{", at + 1)) {
                const std::size_t end = line.find("}", at);
                const std::string style = line.substr(at + 1, end - at - 1);
                if (mark == std::string::npos || (";" + style + ";").find(";7;") == std::string::npos) continue;
                std::string text = line.substr(end + 1, line.find("{", end) - end - 1);
                text.erase(0, text.find_first_not_of(" +"));
                return text.substr(0, text.find_last_not_of(' ') + 1);
            }
        }
        return "<none>";
    }
    bool wait_selected(const std::string& name) {
        return wait_until([&] { return selected() == name; });
    }
    void expect_given_back() {
        EXPECT_TRUE(program_->settings_are_restored());
        EXPECT_FALSE(screen().alternative_screen());
        EXPECT_TRUE(screen().cursor_visible());
        EXPECT_TRUE(screen().wraps());
        EXPECT_FALSE(screen().marks_paste());
        EXPECT_TRUE(screen().style_is_standard());
        EXPECT_TRUE(screen().misplaced().empty()) << screen().misplaced().front();
    }
    void quit() {
        send("q");
        EXPECT_EQ(program_->wait_for_end(), 0);
        expect_given_back();
    }

    const Sandbox sandbox_;
    test::ProgramSetup setup_;
    std::unique_ptr<PtyProgram> program_;
};
using Situation = Terminal;
using Ending = Terminal;
using Typing = Terminal;
using OtherPrograms = Terminal;

// ------------------------------------------------------------------- situations in which data or the program could be lost

TEST_F(Situation, RmInAnEmptyDirectory) {
    start();
    ASSERT_TRUE(wait("(empty)"));
    send(down + up + right);
    command("rm");
    EXPECT_TRUE(wait("rm: there is no entry"));
    quit();
}

TEST_F(Situation, TheLastEntryOfTheListIsDeleted) {
    sandbox_.file("a");
    sandbox_.file("b");
    start();
    send(down);
    ASSERT_TRUE(wait_selected("b"));
    command("rm");
    EXPECT_TRUE(wait_selected("a"));
    EXPECT_EQ(sandbox_.names(), Names{"a"});
    EXPECT_EQ(sandbox_.names("/home/.local/share/Trash/files"), Names{"b"});
    quit();
}

TEST_F(Situation, AfterARenameTheNextCommandMeansTheSameEntry) {
    for (const char* name : {"a", "b", "c"}) sandbox_.file(name);
    start();
    command("rename zed");
    command("rm");
    ASSERT_TRUE(wait("\"zed\": in the trash"));
    EXPECT_EQ(sandbox_.names(), (Names{"b", "c"}));
    quit();
}

TEST_F(Situation, RenameToAnExistingName) {
    sandbox_.file("a", "mine");
    sandbox_.file("b", "yours");
    start();
    command("rename b");
    ASSERT_TRUE(wait("\"b\" exists."));
    send("\r");
    ASSERT_TRUE(wait("nothing was changed"));
    EXPECT_EQ(sandbox_.read("b"), "yours");
    quit();
}

TEST_F(Situation, EveryCharacterOfANameArrives) {
    sandbox_.file("a");
    start();
    command("rename b_2-3.4.txt");
    ASSERT_TRUE(wait_selected("b_2-3.4.txt"));
    EXPECT_EQ(sandbox_.names(), Names{"b_2-3.4.txt"});
    quit();
}

TEST_F(Situation, ANameWithSpaces) {
    sandbox_.file("a");
    start();
    command("rename my new file");
    ASSERT_TRUE(wait_selected("my new file"));
    EXPECT_EQ(sandbox_.names(), Names{"my new file"});
    quit();
}

TEST_F(Situation, RenameAFileToTheNameOfADirectory) {
    sandbox_.directory("other");
    sandbox_.file("a");
    start();
    command("rename other");
    ASSERT_TRUE(wait("\"other\" exists."));
    EXPECT_FALSE(screen().shows("denied"));
    send("c");
    ASSERT_TRUE(wait("nothing was changed"));
    command("cp a/b");
    EXPECT_TRUE(wait("Not a directory"));
    quit();
}

TEST_F(Situation, ADirectoryThatMayBeEnteredButNotRead) {
    without_privileges();
    if (IsSkipped()) return;
    sandbox_.directory("closed", 0111);
    start();
    ASSERT_TRUE(wait("Permission denied")) << "in the preview";
    send(right);
    ASSERT_TRUE(wait_until([&] { return screen().line(0).find("closed") != std::string::npos; }));
    EXPECT_TRUE(wait("Permission denied"));
    command("mkdir x");
    EXPECT_TRUE(wait("mkdir \"x\": Permission denied"));
    send(left);
    EXPECT_TRUE(wait_selected("closed/"));
    quit();
}

TEST_F(Situation, AParentThatMayNotBeEntered) {
    without_privileges();
    if (IsSkipped()) return;
    sandbox_.directory("closed");
    sandbox_.directory("closed/inner");
    sandbox_.file("closed/inner/a");
    const std::string closed = sandbox_.path("closed");
    const std::string where = sandbox_.home() + "/where";
    setup_.directory = closed;
    start({"--cwd-file", where});
    ASSERT_TRUE(wait_selected("inner/"));
    for (const mode_t mode : {0, 0400, 0600}) {  // with 0400 and 0600 the names in it can still be read
        SCOPED_TRACE(mode);
        send(right);
        ASSERT_TRUE(wait_selected("a"));
        chmod(closed.c_str(), mode);
        send(left);
        EXPECT_TRUE(wait("parent directory: Permission denied"));
        EXPECT_EQ(selected(), "a");
        send("-");
        EXPECT_TRUE(wait("directory before: Permission denied"));
        EXPECT_EQ(selected(), "a");
        command("cd ..");
        EXPECT_TRUE(wait("cd \"..\": Permission denied"));
        EXPECT_EQ(selected(), "a");
        command("cd ../..");
        ASSERT_TRUE(wait_selected("closed/"));
        EXPECT_TRUE(wait(mode == 0 ? "│ Permission denied" : "│ inner?")) << "in the preview";
        send(right);
        EXPECT_TRUE(wait("open \"closed\": Permission denied"));
        EXPECT_EQ(selected(), "closed/");
        chmod(closed.c_str(), 0755);
        send(right);
        ASSERT_TRUE(wait_selected("inner/"));
    }
    send(right);
    ASSERT_TRUE(wait_selected("a"));
    chmod(closed.c_str(), 0600);
    send(left);
    EXPECT_TRUE(wait("parent directory: Permission denied"));
    quit();
    chmod(closed.c_str(), 0755);
    EXPECT_EQ(sandbox_.read("/home/where"), closed + "/inner") << "a shell can stay there";
}

TEST_F(Situation, AStartThatMayNotBeEntered) {
    without_privileges();
    if (IsSkipped()) return;
    sandbox_.directory("closed");
    sandbox_.file("closed/a");
    setup_.arguments.push_back("closed");
    for (const mode_t mode : {0, 0400, 0600}) {
        SCOPED_TRACE(mode);
        chmod(sandbox_.path("closed").c_str(), mode);
        program_ = std::make_unique<PtyProgram>(setup_);
        EXPECT_EQ(program_->wait_for_end(), 2);
        EXPECT_FALSE(screen().alternative_screen());
        EXPECT_TRUE(screen().shows("tfm: \"closed\": Permission denied")) << screen().all();
    }
}

TEST_F(Situation, ALinkIntoADirectoryThatMayNotBeEntered) {
    without_privileges();
    if (IsSkipped()) return;
    sandbox_.directory("z");
    sandbox_.file("z/f");
    sandbox_.link("link", "z/f");
    chmod(sandbox_.path("z").c_str(), 0);
    start({"link"});
    ASSERT_TRUE(wait_selected("link@!"));
    EXPECT_TRUE(wait("-> z/f (Permission denied)"));
    EXPECT_TRUE(wait("target: Permission denied"));
    send(right);
    EXPECT_TRUE(wait("open \"link\": the target \"z/f\": Permission denied"));
    quit();
}

TEST_F(Situation, TheWayToTheCurrentDirectoryIsClosed) {
    without_privileges();
    if (IsSkipped()) return;
    sandbox_.directory("closed");
    sandbox_.directory("closed/inner");
    sandbox_.file("closed/inner/a");
    setup_.directory = sandbox_.path("closed/inner");
    // The shell is already inside when the permission disappears.
    setup_.arguments.insert(setup_.arguments.begin(), {"/bin/sh", "-c", "chmod 0 ..; exec \"$@\"", "sh"});
    start();
    EXPECT_TRUE(wait_selected("a"));
    command("rename b");
    EXPECT_TRUE(wait_selected("b"));
    program_->read_for(1200);  // longer than the time between two looks at the directory
    EXPECT_EQ(selected(), "b");
    quit();
}

TEST_F(Situation, TheCurrentDirectoryIsDeletedByAnotherProgram) {
    sandbox_.directory("d");
    sandbox_.directory("d/e");
    sandbox_.file("z");
    setup_.directory = sandbox_.path("d/e");
    start();
    sandbox_.remove("d");
    EXPECT_TRUE(wait("does not exist any more"));
    EXPECT_TRUE(wait_selected("z"));
    quit();
}

TEST_F(Situation, ALinkThatPointsToItself) {
    sandbox_.link("loop", "loop");
    sandbox_.file("normal");
    start();
    EXPECT_TRUE(wait("loop@!") && wait("normal"));
    EXPECT_TRUE(wait("-> loop (Too many levels of symbolic links)"));
    quit();
}

TEST_F(Situation, LinksCanBeRecognised) {
    sandbox_.directory("d");
    sandbox_.link("good", "d");
    sandbox_.link("lost", "nowhere");
    start();
    EXPECT_TRUE(wait(" good@ ") && wait(" lost@! ") && wait(" d/ "));
    quit();
}

TEST_F(Situation, LettersOutsideAscii) {
    sandbox_.file("größe-日本語.txt");
    start();
    EXPECT_TRUE(wait("größe-日本語.txt"));
    quit();
}

[[maybe_unused]] long memory_of(pid_t process) {
    std::ifstream file("/proc/" + std::to_string(process) + "/status");
    std::string line;
    while (std::getline(file, line)) {
        if (line.rfind("VmHWM:", 0) == 0) return std::stol(line.substr(6));
    }
    return -1;
}

TEST_F(Situation, FilesOfAHundredGigabytes) {
    for (const char* name : {"huge1", "huge2", "huge3"}) {
        sandbox_.file(name, "beginning of " + std::string(name) + "\n" + std::string(5000, 'x'));
        if (truncate(sandbox_.path(name).c_str(), 100LL << 30) != 0) GTEST_SKIP() << "no files of this size here";
    }
    start();
    ASSERT_TRUE(wait("beginning of huge1"));
    const auto begin = steady_clock::now();
    for (int round = 0; round < 10; ++round) {
        send("G");
        ASSERT_TRUE(wait("beginning of huge3"));
        send("g");
        ASSERT_TRUE(wait("beginning of huge1"));
    }
    EXPECT_LT(steady_clock::now() - begin, std::chrono::seconds(5));
#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
    EXPECT_LT(memory_of(program_->pid()), 50 * 1024) << "KiB";
#endif
    quit();
}

TEST_F(Situation, LongNamesUseOneLine) {
    for (int index = 10; index < 40; ++index) sandbox_.file(std::to_string(index) + std::string(200, 'x') + ".txt");
    start();
    ASSERT_TRUE(wait("….txt"));
    send("G");
    EXPECT_TRUE(wait_until([&] { return selected().rfind("39x", 0) == 0; })) << screen().all();
    for (int row = 1; row < 23; ++row) EXPECT_NE(screen().line(row).find("….txt"), std::string::npos);
    quit();
}

TEST_F(Situation, ASmallerTerminalStillShowsTheSelection) {
    for (int index = 10; index < 60; ++index) sandbox_.file(std::to_string(index));
    start();
    send("G" + up);
    ASSERT_TRUE(wait_selected("58"));
    for (const auto& [rows, columns] : std::vector<std::pair<int, int>>{{8, 80}, {5, 30}, {3, 10}, {40, 200}, {12, 45}}) {
        program_->resize(rows, columns);
        EXPECT_TRUE(wait_selected("58")) << rows << " x " << columns;
    }
    program_->resize(1, 1);
    EXPECT_TRUE(wait_until([&] { return screen().line(0) == "T"; }));
    program_->resize(24, 80);
    EXPECT_TRUE(wait_selected("58"));
    screen().resize(24, 80);  // forgets what was written for sizes that were already over
    quit();
}

TEST_F(Situation, ANewSizeWhileTypingACommand) {
    sandbox_.file("a");
    start();
    send(":rename new-na");
    ASSERT_TRUE(wait(":rename new-na"));
    program_->resize(10, 40);
    ASSERT_TRUE(wait_until([&] { return last_line() == ":rename new-na"; })) << screen().all();
    send("me\r");
    EXPECT_TRUE(wait_selected("new-name"));
    quit();
}

TEST_F(Situation, ACommandLongerThanTheLine) {
    sandbox_.file("a");
    setup_.columns = 40;
    start();
    const std::string name = "0123456789-0123456789-0123456789-0123456789-END";
    send(":rename " + name);
    ASSERT_TRUE(wait_until([&] { return last_line().find("6789-END") != std::string::npos; }));
    send("\r");
    ASSERT_TRUE(wait_until([&] { return sandbox_.exists(name); }));
    quit();
}

TEST_F(Situation, TheInputIsNoTerminalOrEnds) {
    setup_.arguments = {"/bin/sh", "-c", "exec \"$0\" < /dev/null", TFM_PROGRAM};
    program_ = std::make_unique<PtyProgram>(setup_);
    EXPECT_EQ(program_->wait_for_end(2000), 2);
    EXPECT_TRUE(screen().shows("standard input is not a terminal"));
    program_.reset();
    setup_.arguments = {TFM_PROGRAM};
    start();
    const auto begin = steady_clock::now();
    program_->hang_up();
    EXPECT_TRUE(program_->wait_for_end(5000).has_value());
    EXPECT_LT(steady_clock::now() - begin, milliseconds(1500));
}

TEST_F(Situation, FewFileHandles) {
    sandbox_.directory("d");
    sandbox_.file("d/inside", "inside");
    sandbox_.file("e", "text");
    int ran = 0;
    // The check of virtual tables opens a pipe itself and reports a mistake if it cannot.
    const int least = with_sanitizer ? 10 : 4;
    for (int limit = least; limit <= 16; ++limit) {
        SCOPED_TRACE(limit);
        setup_.arguments = {"/bin/sh", "-c", "ulimit -n " + std::to_string(limit) + "; exec \"$0\"", TFM_PROGRAM};
        program_ = std::make_unique<PtyProgram>(setup_);
        if (wait_until([&] { return screen().shows("│") || screen().shows("Too many open files\n"); }) && screen().shows("│")) {
            ++ran;
            send("lhG");
            command("cp d2");
            command("cp ../work/f");
            send("ggl:touch new\r");
            program_->read_for(100);
            send("\x03");
        }
        const std::optional<int> status = program_->wait_for_end();
        ASSERT_TRUE(status == 0 || status == 1) << screen().all();
        expect_given_back();
        // Whatever could not be done: what was there is complete, and nothing is there in part.
        for (const std::string& name : sandbox_.names()) {
            if (name == "d") continue;
            EXPECT_EQ(sandbox_.read(name), name == "new" ? "" : "text") << name;
            if (name != "e") ::unlink(sandbox_.path(name).c_str());
        }
        EXPECT_EQ(sandbox_.read("d/inside"), "inside");
        ::unlink(sandbox_.path("d/new").c_str());
    }
    EXPECT_GE(ran, 5);
}

// The system sends a signal in this case, which ends a program that does not block it where it copies.
TEST_F(Situation, AFileThatWouldBecomeTooLarge) {
    const std::string content(1 << 20, 'x');
    sandbox_.file("large", content);
    setup_.arguments = {"/bin/sh", "-c", "ulimit -f 64; exec \"$0\"", TFM_PROGRAM};
    start();
    command("cp copy");
    EXPECT_TRUE(wait("cp \"large\" to \"copy\": File too large")) << screen().all();
    EXPECT_EQ(sandbox_.names(), Names{"large"});
    EXPECT_EQ(sandbox_.read("large"), content);
    quit();
}

// ------------------------------------------------------------------------------------------------------------ the end

TEST_F(Ending, EveryWayGivesTheTerminalBack) {
    sandbox_.file("a");
    const std::pair<const char*, int> ways[] = {{"q", 0}, {"\x03", 0}, {":exit\r", 0}, {":half a command\x03", 0}, {"?\x03", 0}, {"TERM", 0}, {"HUP", 1}, {"INT", 0}};
    for (const auto& [way, status] : ways) {
        SCOPED_TRACE(way);
        start();
        EXPECT_TRUE(program_->settings_are_raw());
        const std::string text = way;
        if (text == "TERM" || text == "HUP" || text == "INT") {
            program_->signal(text == "TERM" ? SIGTERM : text == "HUP" ? SIGHUP : SIGINT);
        } else {
            send(text);
        }
        EXPECT_EQ(program_->wait_for_end(), status);
        expect_given_back();
    }
}

TEST_F(Ending, StoppedAndContinued) {
    sandbox_.file("a");
    start();
    send("\x1a");
    ASSERT_TRUE(program_->wait_for_stop());
    expect_given_back();
    program_->signal(SIGCONT);
    ASSERT_TRUE(wait_until([&] { return screen().alternative_screen(); }));
    EXPECT_TRUE(wait_selected("a"));
    EXPECT_TRUE(program_->settings_are_raw());
    quit();
}

TEST_F(Ending, WritesTheLastDirectory) {
    sandbox_.directory("a\nb");
    sandbox_.file("/home/where", "something longer than any path that could be written here " + std::string(300, 'x'));
    start({"--cwd-file", sandbox_.home() + "/where"});
    send(right);
    ASSERT_TRUE(wait("a␊b  0/0"));
    quit();
    EXPECT_EQ(sandbox_.read("/home/where"), sandbox_.path("a\nb"));
}

TEST_F(Ending, AnActionThatIsInterruptedLeavesTheOriginal) {
    // Real writes of this size take long enough to be interrupted; if not, the copy has to be complete.
    const std::string content(60 << 20, 'x');
    sandbox_.file("big", content);
    sandbox_.directory("to");
    start();
    command("cp to");
    program_->read_for(130);
    program_->signal(SIGTERM);
    EXPECT_TRUE(program_->wait_for_end().has_value());
    expect_given_back();
    EXPECT_EQ(sandbox_.read("big").size(), content.size());
    const Names left_over = sandbox_.names("to");
    EXPECT_TRUE(left_over.empty() || (left_over == Names{"big"} && sandbox_.read("to/big") == content)) << left_over.front();
}

// The window of the terminal is closed in the middle of a large copy. To remove what is there takes a moment.
TEST_F(Ending, AClosedTerminalLeavesNoHalfCopy) {
    constexpr int files = with_sanitizer ? 3000 : 30000;
    const std::string total = " of " + std::to_string(files + files / 1000 + 1) + " entries";
    sandbox_.directory("big");
    for (int number = 0; number < files; ++number) {
        if (number % 1000 == 0) sandbox_.directory("big/" + std::to_string(number / 1000));
        const std::string path = sandbox_.path("big/" + std::to_string(number / 1000) + "/" + std::to_string(number));
        ::close(::open(path.c_str(), O_WRONLY | O_CREAT, 0600));
    }
    sandbox_.directory("target");
    start();
    command("cp target");
    ASSERT_TRUE(wait_until([&] {
        const std::string line = last_line();
        const std::size_t end = line.find(total);
        const std::size_t begin = end == std::string::npos ? end : line.rfind(' ', end - 1);
        if (begin == std::string::npos) return line.find("done") != std::string::npos;
        return std::stoi(line.substr(begin + 1)) >= files / 5 * 4;
    })) << last_line();
    program_->hang_up();
    // It is interrupted while it tidies up, as if the disk were slow. So the result does not depend on this computer.
    std::this_thread::sleep_for(milliseconds(50));
    program_->signal(SIGSTOP);
    std::this_thread::sleep_for(milliseconds(1000));
    program_->signal(SIGCONT);
    EXPECT_TRUE(program_->wait_for_end(10000).has_value());
    const Names left = sandbox_.names("target");
    EXPECT_TRUE(left.empty() || left == Names{"big"}) << left.front();
}

TEST_F(Ending, StartInPlacesThatDoNotExist) {
    sandbox_.file("a");
    for (const std::string& path : {std::string("missing"), std::string("a/b"), std::string("\x1b[2J")}) {
        setup_.arguments = {TFM_PROGRAM, path};
        program_ = std::make_unique<PtyProgram>(setup_);
        EXPECT_EQ(program_->wait_for_end(), 2);
        EXPECT_FALSE(screen().alternative_screen());
        EXPECT_TRUE(screen().shows("tfm: \"")) << screen().all();
    }
    setup_.arguments = {TFM_PROGRAM, "--cwd-file", "/no/such/directory/file"};
    program_ = std::make_unique<PtyProgram>(setup_);
    EXPECT_EQ(program_->wait_for_end(), 2);
    setup_.arguments = {TFM_PROGRAM};
    setup_.environment["TERM"] = "dumb";
    program_ = std::make_unique<PtyProgram>(setup_);
    EXPECT_EQ(program_->wait_for_end(), 2);
}

TEST_F(Ending, AFileAsTheStart) {
    sandbox_.directory("d");
    sandbox_.file("d/a");
    sandbox_.file("d/b");
    start({"d/b"});
    EXPECT_TRUE(wait_selected("b"));
    quit();
}

// ------------------------------------------------------------------------------------------------------------- typing

TEST_F(Typing, EscapeWithoutADelay) {
    sandbox_.file("a");
    start();
    for (int round = 0; round < 5; ++round) {
        send(":xyz");
        ASSERT_TRUE(wait(":xyz"));
        const auto begin = steady_clock::now();
        send("\x1b");
        ASSERT_TRUE(wait_until([&] { return !screen().shows(":xyz"); }));
        EXPECT_LT(steady_clock::now() - begin, milliseconds(500));
    }
    quit();
}

TEST_F(Typing, LettersOutsideAsciiInSinglePieces) {
    sandbox_.file("a");
    start();
    send(":rename ");
    for (const char byte : std::string("grö日.txt")) {
        send(std::string(1, byte));
        program_->read_for(3);
    }
    send("\r");
    EXPECT_TRUE(wait_selected("grö日.txt"));
    EXPECT_EQ(sandbox_.names(), Names{"grö日.txt"});
    quit();
}

TEST_F(Typing, AThousandPastedCharacters) {
    sandbox_.file("a");
    start();
    std::string text;
    while (text.size() < 1000) text += "q:rm " + std::to_string(text.size()) + " ";
    text.resize(1000);
    // Pasted into the list it does nothing; pasted into the command line all of it arrives.
    send("\x1b[200~" + text + "\r\x1b[201~");
    send(":rename \x1b[200~" + text + "\x1b[201~\r");
    EXPECT_TRUE(wait("File name too long")) << screen().all();
    EXPECT_EQ(sandbox_.names(), Names{"a"});
    text.resize(255);
    send(":rename \x1b[200~" + text + "\x1b[201~\r");
    ASSERT_TRUE(wait_until([&] { return !sandbox_.exists("a"); }));
    EXPECT_EQ(sandbox_.names(), Names{text});
    quit();
}

TEST_F(Typing, ChangesByOtherProgramsAppearWithoutAKey) {
    sandbox_.file("a");
    start();
    ASSERT_TRUE(wait_selected("a"));
    const auto begin = steady_clock::now();
    sandbox_.file("new-one");
    EXPECT_TRUE(wait("new-one"));
    EXPECT_LT(steady_clock::now() - begin, milliseconds(2000));
    quit();
}

TEST_F(Typing, WithoutUtf8AndWithoutColours) {
    sandbox_.file("größe");
    sandbox_.directory("d");
    setup_.environment["LC_ALL"] = "C";
    setup_.environment["NO_COLOR"] = "1";
    program_ = std::make_unique<PtyProgram>(setup_);
    EXPECT_TRUE(wait("gr??e")) << screen().all();
    int styles = 0;
    for (const std::string& line : screen().styled_lines()) {
        for (std::size_t at = line.find('{'); at != std::string::npos; at = line.find('{', at + 1), ++styles) {
            const std::string style = line.substr(at + 1, line.find('}', at) - at - 1);
            // Bold, dim, underlined and reverse have one digit. Colours are numbers from 30 on.
            const auto both_digits = [](char a, char b) { return a != ';' && b != ';'; };
            EXPECT_EQ(std::adjacent_find(style.begin(), style.end(), both_digits), style.end()) << line;
        }
    }
    EXPECT_GT(styles, 1) << "the selection and the directory are still visible";
    quit();
}

// ------------------------------------------------------------------------------------------------------ other programs

// An editor that writes down how it was called.
std::string script(const Sandbox& sandbox, const std::string& commands) {
    const std::string path = sandbox.home() + "/editor";
    test::write_file(path, "#!/bin/sh\n" + commands);
    chmod(path.c_str(), 0755);
    return path;
}

TEST_F(OtherPrograms, TheEditorGetsTheRightFile) {
    sandbox_.file("a b;c", "old");
    sandbox_.file("-x", "old");
    setup_.environment["EDITOR"] = script(sandbox_, "for word; do printf '<%s>' \"$word\"; done > \"$HOME/called\"\npwd >> \"$HOME/called\"\n"
                                                    "echo \"$PWD\" >> \"$HOME/called\"\nstty -a >> \"$HOME/called\"\necho changed > \"$2\"\n") + " '--an option'";
    start();
    ASSERT_TRUE(wait("a b;c"));
    send("/a b\r\r");
    ASSERT_TRUE(wait_until([&] { return sandbox_.read("a b;c") == "changed\n"; }));
    EXPECT_TRUE(wait(" changed")) << "the preview is new: " << screen().all();
    const std::string called = sandbox_.read("/home/called");
    EXPECT_EQ(called.find("<--an option><a b;c>" + sandbox_.path() + "\n" + sandbox_.path() + "\n"), 0U) << called;
    EXPECT_NE(called.find(" icanon"), std::string::npos) << "the terminal belongs to the editor";
    EXPECT_NE(called.find(" echo "), std::string::npos);
    send("g\r");
    ASSERT_TRUE(wait_until([&] { return sandbox_.read("-x") == "changed\n"; }));
    EXPECT_EQ(sandbox_.read("/home/called").find("<--an option><./-x>"), 0U);
    quit();
}

TEST_F(OtherPrograms, ThePictureIsCompleteAfterwards) {
    sandbox_.file("a");
    setup_.environment["VISUAL"] = script(sandbox_, "printf '\\033[2J\\033[HGARBAGE\\033[0;1;31m'; stty -echo -icanon\n"
                                                    "while [ ! -e \"$HOME/seen\" ]; do sleep 0.02; done\n");
    start();
    ASSERT_TRUE(wait_selected("a"));
    ASSERT_TRUE(wait("content") && wait_until([&] { return last_line().find("-rw") == 0; })) << screen().all();
    const auto before = screen().lines();
    send("\r");
    ASSERT_TRUE(wait("GARBAGE"));
    sandbox_.file("/home/seen");
    ASSERT_TRUE(wait_until([&] { return screen().alternative_screen() && !screen().shows("GARBAGE"); }));
    EXPECT_TRUE(wait_until([&] { return screen().lines() == before; })) << screen().all();
    quit();
}

TEST_F(OtherPrograms, ThatDoNotExist) {
    sandbox_.file("a");
    setup_.environment["EDITOR"] = "/no/such/editor";
    start();
    send("\r");
    EXPECT_TRUE(wait("edit \"a\": /no/such/editor: No such file or directory"));
    quit();
}

// Ctrl-C and Ctrl-\ are meant for the program that has the terminal.
TEST_F(OtherPrograms, SignalsFromTheKeyboardEndOnlyThem) {
    sandbox_.file("a");
    for (const char* key : {"\x03", "\x1c"}) {
        setup_.arguments = {TFM_PROGRAM};
        setup_.environment["EDITOR"] = script(sandbox_, "echo RUNNING; exec sleep 60\n");
        start();
        send("\r");
        ASSERT_TRUE(wait("RUNNING"));
        send(key);
        ASSERT_TRUE(wait_until([&] { return screen().alternative_screen(); }));
        EXPECT_TRUE(wait_selected("a"));
        quit();
    }
}

TEST_F(OtherPrograms, StoppedTogetherAndContinued) {
    sandbox_.file("a");
    setup_.environment["EDITOR"] = script(sandbox_, "echo RUNNING; read -r line; echo \"$line\" > \"$HOME/line\"\n");
    start();
    send("\r");
    ASSERT_TRUE(wait("RUNNING"));
    send("\x1a");
    ASSERT_TRUE(program_->wait_for_stop());
    // What the command "fg" of a shell does.
    kill(-program_->pid(), SIGCONT);
    program_->read_for(100);
    send("typed\n");
    ASSERT_TRUE(wait_until([&] { return screen().alternative_screen(); }));
    EXPECT_EQ(sandbox_.read("/home/line"), "typed\n");
    // The Ctrl-Z was not meant for the time afterwards.
    EXPECT_TRUE(wait_selected("a"));
    quit();
}

// A shell gives the terminal to each of its commands. If it is killed meanwhile, nobody else takes it back.
TEST_F(OtherPrograms, AKilledShellDoesNotKeepTheTerminal) {
    sandbox_.file("a");
    setup_.environment["EDITOR"] = script(sandbox_, "set -m\n/bin/sh -c 'echo RUNNING; while [ ! -e \"$HOME/seen\" ]; do sleep 0.02; done; "
                                                    "kill -9 $PPID; exec sleep 0.2'\n");
    start();
    send("\r");
    ASSERT_TRUE(wait("RUNNING"));
    sandbox_.file("/home/seen");
    ASSERT_TRUE(wait_until([&] { return screen().alternative_screen(); }));
    send(":touch b\r");
    EXPECT_TRUE(wait_until([&] { return sandbox_.exists("b"); })) << screen().all();
    quit();
}

TEST_F(OtherPrograms, TheEndWhileOneIsRunning) {
    sandbox_.file("a");
    setup_.environment["EDITOR"] = script(sandbox_, "echo $$ > \"$HOME/process\"; echo RUNNING; exec sleep 5\n");
    start();
    send("\r");
    ASSERT_TRUE(wait("RUNNING"));
    program_->signal(SIGTERM);
    EXPECT_EQ(program_->wait_for_end(4000), 0);
    kill(std::stoi(sandbox_.read("/home/process")), SIGKILL);
}

TEST_F(OtherPrograms, AShellInThisDirectory) {
    sandbox_.directory("d");
    setup_.directory = sandbox_.path("d");
    start();
    command("shell");
    ASSERT_TRUE(wait_until([&] { return !screen().alternative_screen(); }));
    send("echo here > file; exit\n");
    ASSERT_TRUE(wait_until([&] { return screen().alternative_screen(); }));
    EXPECT_EQ(sandbox_.read("d/file"), "here\n");
    EXPECT_TRUE(wait_selected("file"));
    quit();
}

TEST_F(OtherPrograms, LessWithoutWaysOutInReadOnlyMode) {
    if (access("/usr/bin/less", X_OK) != 0) GTEST_SKIP() << "less is not installed";
    sandbox_.file("a", "the content\n");
    setup_.environment["EDITOR"] = script(sandbox_, "touch \"$HOME/edited\"\n");
    start({"--read-only"});
    send("\r");
    ASSERT_TRUE(wait("(END)")) << screen().all();
    for (const char* way_out : {"!touch \"$HOME/escaped\"\n", "v"}) {
        send(way_out);
        program_->read_for(200);
        send("\x03");
        program_->read_for(100);
    }
    // The letters may have opened the help of less, which has to be left first.
    for (int attempt = 0; attempt < 5 && !screen().shows("[read-only]"); ++attempt) {
        send("q");
        program_->wait_for_text("[read-only]", 1000);
    }
    ASSERT_TRUE(screen().shows("[read-only]")) << screen().all();
    command("rm");
    EXPECT_TRUE(wait("switched off by --read-only"));
    EXPECT_FALSE(sandbox_.exists("/home/escaped"));
    EXPECT_FALSE(sandbox_.exists("/home/edited"));
    EXPECT_TRUE(sandbox_.exists("a"));
    send("q");
    EXPECT_EQ(program_->wait_for_end(), 0);
    program_.reset();  // what less writes is not judged here
}

}  // namespace
