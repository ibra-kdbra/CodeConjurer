// Starts the program as a user would, and checks its output and the way it ends.
#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

struct Result {
    int status = -1; // 1000 + signal if the program was killed
    std::string out;
    std::string err;
    double processorSeconds = 0;
};

class Program : public testing::Test {
protected:
    void SetUp() override {
        std::string pattern = testing::TempDir() + "pong-test-XXXXXX";
        ASSERT_NE(mkdtemp(pattern.data()), nullptr);
        directory = pattern;
    }

    void TearDown() override {
        for (const char* name : {"in", "out", "err", "script"}) {
            unlink((directory + "/" + name).c_str());
        }
        rmdir(directory.c_str());
    }

    std::string write(const std::string& name, const std::string& text) {
        const std::string path = directory + "/" + name;
        std::ofstream(path, std::ios::binary) << text;
        return path;
    }

    std::string read(const std::string& name) const {
        std::ostringstream text;
        text << std::ifstream(directory + "/" + name, std::ios::binary).rdbuf();
        return text.str();
    }

    pid_t start(std::vector<std::string> arguments, const std::string& input = "", const std::string& output = "") {
        write("in", input);
        const std::string outPath = output.empty() ? directory + "/out" : output;
        const pid_t child = fork();
        if (child == 0) {
            dup2(open((inputPath.empty() ? directory + "/in" : inputPath).c_str(), O_RDONLY), 0);
            dup2(open(outPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600), 1);
            dup2(open((directory + "/err").c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600), 2);
            for (const char* name : {"DISPLAY", "WAYLAND_DISPLAY", "SDL_VIDEODRIVER", "SDL_AUDIODRIVER"}) {
                unsetenv(name);
            }
            for (const auto& [name, value] : environment) {
                setenv(name.c_str(), value.c_str(), 1);
            }
            std::vector<char*> argv{const_cast<char*>(PONG_PROGRAM)};
            for (std::string& argument : arguments) {
                argv.push_back(argument.data());
            }
            argv.push_back(nullptr);
            if (chdir("/") == 0) {
                execv(PONG_PROGRAM, argv.data());
            }
            _exit(127);
        }
        return child;
    }

    // Until the program catches SIGTERM. Before that a signal would just kill it, however long a busy computer needs.
    static void waitUntilReady(pid_t child) {
        for (int i = 0; i < 1000; ++i) {
            std::ifstream status("/proc/" + std::to_string(child) + "/status");
            for (std::string line; std::getline(status, line);) {
                if (line.rfind("SigCgt:", 0) == 0 && (std::stoull(line.substr(7), nullptr, 16) >> (SIGTERM - 1) & 1) != 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    return;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    Result finish(pid_t child) {
        Result result;
        int status = 0;
        rusage usage{};
        if (child > 0 && wait4(child, &status, 0, &usage) == child) {
            result.status = WIFEXITED(status) ? WEXITSTATUS(status) : 1000 + WTERMSIG(status);
        }
        const auto seconds = [](const timeval& time) {
            return static_cast<double>(time.tv_sec) + static_cast<double>(time.tv_usec) / 1e6;
        };
        result.processorSeconds = seconds(usage.ru_utime) + seconds(usage.ru_stime);
        result.out = read("out");
        result.err = read("err");
        return result;
    }

    Result run(std::vector<std::string> arguments, const std::string& input = "", const std::string& output = "") {
        return finish(start(std::move(arguments), input, output));
    }

    std::map<std::string, std::string> environment;
    std::string inputPath; // read by the program instead of the text for `input`
    std::string directory;
};

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) {
        lines.push_back(line);
    }
    return lines;
}

// Serves and lets the ball pass until one side has five points. The computer is told to stay at the upper edge.
std::string wholeGame() {
    std::string script = "left 0\nright 0\n";
    for (int i = 0; i < 9; ++i) {
        script += "serve\nrun 60\nstate\n";
    }
    return script;
}

} // namespace

TEST_F(Program, HelpAndVersion) {
    const Result help = run({"--help"});
    EXPECT_EQ(help.status, 0);
    EXPECT_EQ(help.err, "");
    EXPECT_EQ(help.out.rfind("Usage: pong [mouse|keyboard|joystick] [options]\n", 0), 0U);
    const Result version = run({"--version"});
    EXPECT_EQ(version.status, 0);
    EXPECT_EQ(version.out, "pong 1.0.0\n");
}

TEST_F(Program, WrongUse) {
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"Joystick"}, {"joystik"}, {"mouse", "keyboard"}, {"--points", "0"}, {"--points", "100"},
          {"--points"}, {"--level", "medium"}, {"--seed", "x"}, {"--nonsense"}, {"--simulate"}, {"extra", "words"}}) {
        const Result result = run(arguments);
        EXPECT_EQ(result.status, 2) << arguments[0];
        EXPECT_EQ(result.out, "");
        EXPECT_EQ(result.err.rfind("pong: ", 0), 0U) << result.err;
        EXPECT_TRUE(contains(result.err, "Usage: pong"));
    }
}

TEST_F(Program, AGameToFivePoints) {
    const Result result = run({"--seed", "3", "--simulate", write("script", wholeGame())});
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.err, "");
    const std::vector<std::string> lines = linesOf(result.out);
    ASSERT_EQ(lines.size(), 9U);
    int last = 0;
    bool isOver = false;
    for (const std::string& line : lines) {
        double number = 0;
        int left = -1;
        int right = -1;
        char state[20] = "";
        ASSERT_EQ(std::sscanf(line.c_str(), "time %lf ball %*f %*f speed %*f %*f left %*f right %*f score %d %d %19s",
                              &number, &left, &right, state),
                  4)
            << line;
        if (isOver) {
            continue; // the next serve has started a new game
        }
        EXPECT_EQ(left + right, last + 1) << line;
        last = left + right;
        isOver = std::string(state) == "over";
        EXPECT_EQ(isOver, left == 5 || right == 5) << line;
    }
    EXPECT_TRUE(isOver);

    const Result again = run({"--seed", "3", "--simulate", "-"}, wholeGame());
    EXPECT_EQ(again.out, result.out) << "standard input, same seed";
    EXPECT_NE(run({"--seed", "4", "--simulate", "-"}, wholeGame()).out, result.out);
}

TEST_F(Program, FaultyLines) {
    const Result result = run({"--simulate", "-"}, "state\nrun 9999\nfly\n");
    EXPECT_EQ(result.status, 3);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "standard input:2: \"run\" needs one number from 0 to 3600\n"
                          "standard input:3: unknown command \"fly\"\n");
}

TEST_F(Program, EmptyFile) {
    const Result result = run({"--simulate", write("script", "")});
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.out + result.err, "");
}

TEST_F(Program, FilesThatCannotBeRead) {
    const Result missing = run({"--simulate", "/nowhere/at/all"});
    EXPECT_EQ(missing.status, 1);
    EXPECT_EQ(missing.err, "pong: /nowhere/at/all: No such file or directory\n");
    const Result folder = run({"--simulate", directory});
    EXPECT_EQ(folder.status, 1);
    EXPECT_EQ(folder.err, "pong: " + directory + ": Is a directory\n");
    const Result endless = run({"--simulate", "/dev/zero"});
    EXPECT_EQ(endless.status, 1);
    EXPECT_EQ(endless.err, "pong: /dev/zero is larger than 1 MB\n");
    inputPath = directory;
    const Result input = run({"--simulate", "-"});
    EXPECT_EQ(input.status, 1);
    EXPECT_EQ(input.err, "pong: standard input: Is a directory\n");
}

TEST_F(Program, NamesOfFilesCannotDisturbTheTerminal) {
    EXPECT_EQ(run({"--simulate", "/nowhere/\x1b[31m\nfile"}).err, "pong: /nowhere/?[31m?file: No such file or directory\n");
    const std::string longName = "/nowhere/" + std::string(200, 'x') + "ä";
    EXPECT_EQ(run({"--simulate", longName}).err, "pong: " + longName + ": No such file or directory\n");
}

TEST_F(Program, FullDisk) {
    if (access("/dev/full", W_OK) != 0) {
        GTEST_SKIP() << "there is no /dev/full";
    }
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"--simulate", "-"}, {"--help"}, {"--version"}}) {
        const Result result = run(arguments, "state\n", "/dev/full");
        EXPECT_EQ(result.status, 1) << arguments[0];
        EXPECT_EQ(result.err, "pong: the output cannot be written\n");
    }
}

TEST_F(Program, ALocaleWithADecimalComma) {
    const std::string script = "right 100.5\nserve\nrun 0.25\nstate\n";
    const std::string expected = run({"--seed", "1", "--simulate", "-"}, script).out;
    EXPECT_TRUE(contains(expected, "time 0.250 ") && contains(expected, " right 100.500 ")) << expected;
    // If the locale is not installed this has no effect; the unit tests do not depend on it.
    environment["LC_ALL"] = "de_DE.UTF-8";
    EXPECT_EQ(run({"--seed", "1", "--simulate", "-"}, script).out, expected);
}

TEST_F(Program, WithoutADisplayItEndsAtOnce) {
    const auto begin = std::chrono::steady_clock::now();
    const Result result = run({});
    const std::chrono::duration<double> time = std::chrono::steady_clock::now() - begin;
    EXPECT_EQ(result.status, 1);
    EXPECT_LT(time.count(), 2);
    EXPECT_EQ(result.err.rfind("pong: ", 0), 0U) << result.err;
    EXPECT_EQ(linesOf(result.err).size(), 1U) << result.err;
}

#if PONG_HAS_WINDOW

TEST_F(Program, ReasonsForNoDisplay) {
    const std::string old = "pong: no display: No available video device\n"; // all that old versions of SDL tell
    std::string reason = run({}).err;
    EXPECT_TRUE(reason == "pong: no display: DISPLAY is not set\n" || reason == old) << reason;
    environment["DISPLAY"] = ":12345";
    reason = run({"keyboard"}).err;
    EXPECT_TRUE(reason == "pong: no display: \":12345\" cannot be opened\n" || reason == old) << reason;
    environment["SDL_VIDEODRIVER"] = "nonsense";
    const Result result = run({});
    EXPECT_EQ(result.status, 1);
    EXPECT_EQ(result.err.rfind("pong: no display: ", 0), 0U) << result.err;
}

TEST_F(Program, WithoutAController) {
    const Result list = run({"--list-joysticks"});
    EXPECT_EQ(list.status, 0);
    if (list.out != "No controller found\n") {
        GTEST_SKIP() << "this computer has a controller";
    }
    const Result result = run({"joystick"});
    EXPECT_EQ(result.status, 1);
    EXPECT_EQ(result.err, "pong: no controller found\n");
}

TEST_F(Program, SignalsEndItOrderly) {
    environment = {{"SDL_VIDEODRIVER", "dummy"}, {"SDL_AUDIODRIVER", "dummy"}};
    for (const int signal : {SIGINT, SIGTERM}) {
        const pid_t child = start({});
        waitUntilReady(child);
        ASSERT_EQ(kill(child, signal), 0);
        const Result result = finish(child);
        EXPECT_EQ(result.status, 0);
        EXPECT_EQ(result.err, "");
    }
}

TEST_F(Program, AMissingSoundDeviceIsOneLine) {
    environment = {{"SDL_VIDEODRIVER", "dummy"}, {"SDL_AUDIODRIVER", "nonsense"}};
    for (const bool mute : {false, true}) {
        const pid_t child = start(mute ? std::vector<std::string>{"--mute"} : std::vector<std::string>{});
        waitUntilReady(child);
        ASSERT_EQ(kill(child, SIGTERM), 0) << "it goes on without sound";
        const Result result = finish(child);
        EXPECT_EQ(result.status, 0);
        EXPECT_EQ(linesOf(result.err).size(), mute ? 0U : 1U) << result.err;
        EXPECT_EQ(contains(result.err, "pong: no sound: "), !mute);
    }
}

TEST_F(Program, TheTitleNeedsHardlyAnyProcessorTime) {
    environment = {{"SDL_VIDEODRIVER", "dummy"}, {"SDL_AUDIODRIVER", "dummy"}};
    // The time for the start is the same in both runs.
    const auto measure = [&](int milliseconds) {
        const pid_t child = start({"--mute"});
        waitUntilReady(child);
        std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
        kill(child, SIGTERM);
        return finish(child).processorSeconds;
    };
    const double shortTime = measure(500);
    const double longTime = measure(2500);
    RecordProperty("milliseconds", static_cast<int>((longTime - shortTime) * 1000));
    EXPECT_LT(longTime - shortTime, 0.1) << "5 % of two seconds";
}

#endif
