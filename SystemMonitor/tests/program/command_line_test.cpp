#include <gtest/gtest.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>

#include "options.hpp"
#include "support/fake_system.hpp"
#include "support/pty_program.hpp"

namespace {

using test::FakeSystem;

test::ProgramSetup monitor(std::vector<std::string> arguments) {
    test::ProgramSetup setup;
    arguments.insert(arguments.begin(), MONITOR_PROGRAM);
    setup.arguments = std::move(arguments);
    setup.environment = {{"TERM", "xterm"}, {"LC_ALL", "C.UTF-8"}};
    return setup;
}

test::ProgramSetup monitor(const FakeSystem& system, std::vector<std::string> arguments) {
    for (const std::string& argument : {std::string("--proc"), system.path("proc"), std::string("--etc"), system.path("etc")}) {
        arguments.push_back(argument);
    }
    return monitor(std::move(arguments));
}

int count(const std::string& text, const std::string& part) {
    int found = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++found;
    return found;
}

TEST(Options, AreUnderstoodInEveryForm) {
    using app::parse_options;
    const auto parsed = parse_options({"-d", "0.5", "--sort=-cpu", "-uanna", "--filter", "", "-n0", "--count=3", "--per-core",
                                       "--solaris", "--ascii", "--no-color", "--json"});
    ASSERT_EQ(parsed.error, "");
    EXPECT_DOUBLE_EQ(parsed.options.interval, 0.5);
    EXPECT_EQ(parsed.options.order.column, model::Column::cpu);
    EXPECT_TRUE(parsed.options.order.reversed);
    EXPECT_EQ(parsed.options.user, "anna");
    EXPECT_EQ(parsed.options.lines, 0U);
    EXPECT_EQ(parsed.options.count, 3U);
    EXPECT_TRUE(parsed.options.relative_to_computer);
    EXPECT_EQ(parsed.options.output, app::Output::json);
    EXPECT_TRUE(parse_options({"-s", "-mem"}).options.order.reversed) << "the value may begin with a hyphen";
    EXPECT_FALSE(parse_options({"--solaris", "--irix"}).options.relative_to_computer);
    EXPECT_DOUBLE_EQ(parse_options({"-d", ".25"}).options.interval, 0.25);
    EXPECT_DOUBLE_EQ(parse_options({"-d", "3600"}).options.interval, 3600);
    EXPECT_EQ(parse_options({}).options.order.column, model::Column::memory);
    EXPECT_EQ(parse_options({"--proc", "/proc/"}).options.proc, "/proc") << "the running system and not a saved state";
    EXPECT_EQ(parse_options({"--proc", "/"}).options.proc, "/");
}

TEST(Options, WrongOnesAreRefused) {
    const std::vector<std::vector<std::string>> cases = {
        {"-d", "0"},   {"-d", "0.09"}, {"-d", "3601"}, {"-d", "1,5"},   {"-d", "nan"},  {"-d", "inf"}, {"-d", "1e3"}, {"-d", "-1"},
        {"-d", ""},    {"-d", "."},    {"-d"},         {"-s", "size"},  {"-n", "-1"},   {"-n", "x"},   {"--count", "0"}, {"--once=1"},
        {"--unknown"}, {"-z"},         {"file"},       {"-"},           {"--"},         {"--user", ""}, {"-n", "99999999999999999999"}};
    for (const auto& arguments : cases) {
        EXPECT_NE(app::parse_options(arguments).error, "") << arguments[0] << " " << (arguments.size() > 1 ? arguments[1] : "");
    }
    const auto result = test::run(monitor({"--sort", "size"}));
    EXPECT_EQ(result.status, 2);
    EXPECT_EQ(result.out, "");
    EXPECT_NE(result.err.find("size"), std::string::npos);
    EXPECT_EQ(app::parse_options({"\x1b[2J"}).error, "unexpected argument \"␛[2J\"");
}

TEST(CommandLine, HelpNamesEveryOption) {
    const auto help = test::run(monitor({"--help"}));
    EXPECT_EQ(help.status, 0);
    for (const char* option : {"-d", "--interval", "-s", "--sort", "-u", "--user", "-f", "--filter", "-n", "--lines", "--once", "--json",
                               "--count", "--per-core", "--irix", "--solaris", "--ascii", "--no-color", "--proc", "--etc", "--cgroup",
                               "-h", "--help", "--version"}) {
        EXPECT_NE(help.out.find(option), std::string::npos) << option;
    }
    const auto version = test::run(monitor({"--version"}));
    EXPECT_EQ(version.status, 0);
    EXPECT_EQ(version.out.substr(0, 8), "monitor ");
}

TEST(CommandLine, OnePictureAsText) {
    FakeSystem system;
    test::add_three_processes(system);
    for (const auto& arguments : std::vector<std::vector<std::string>>{{"--once"}, {}}) {
        const auto result = test::run(monitor(system, arguments));
        EXPECT_EQ(result.status, 0);
        EXPECT_EQ(result.err, "");
        EXPECT_NE(result.out.find("Tiny Linux 3 \"Pine\""), std::string::npos) << result.out;
        EXPECT_NE(result.out.find("COMMAND\n     10 anna "), std::string::npos) << "largest memory first: " << result.out;
        EXPECT_EQ(count(result.out, "\n"), 10);
    }
}

TEST(CommandLine, SelectsAndLimitsProcesses) {
    FakeSystem system;
    test::add_three_processes(system);
    const auto lines_after = [&](std::vector<std::string> arguments) {
        arguments.push_back("--once");
        const auto result = test::run(monitor(system, std::move(arguments)));
        EXPECT_EQ(result.status, 0) << result.err;
        return result.out.substr(result.out.find("COMMAND\n") + 8);
    };
    EXPECT_EQ(count(lines_after({"-n", "2"}), "\n"), 2);
    EXPECT_EQ(count(lines_after({"-u", "anna"}), "\n"), 2);
    EXPECT_EQ(count(lines_after({"-u", "0"}), "\n"), 1);
    EXPECT_EQ(count(lines_after({"-f", "TWO WORDS"}), "\n"), 1);
    EXPECT_EQ(lines_after({"-s", "pid"}).substr(0, 7), "     10");
    EXPECT_EQ(lines_after({"-s", "-pid"}).substr(0, 7), "     30");

    for (int number = 100; number < 120; ++number) {
        test::FakeProcess process;
        process.number = number;
        system.add(process);
    }
    EXPECT_EQ(count(lines_after({}), "\n"), 10);
    EXPECT_EQ(count(lines_after({"-n", "0"}), "\n"), 23);
}

TEST(CommandLine, JsonIsAcceptedByPython) {
    FakeSystem system;
    test::add_three_processes(system);
    test::FakeProcess odd;
    odd.number = 40;
    odd.name = "a) S\n\xFF\"";
    odd.arguments = {"\xFF\xFE", "", "tab\t\"quote\""};
    system.add(odd);
    const auto result = test::run(monitor(system, {"--json", "--count", "2", "-d", "0.1"}));
    EXPECT_EQ(result.status, 0);
    ASSERT_EQ(count(result.out, "\n"), 2) << "one object per line";

    test::ProgramSetup python;
    python.arguments = {"/usr/bin/env", "python3", "-I", "-m", "json.tool"};
    python.environment = {{"PATH", "/usr/local/bin:/usr/bin:/bin"}};
    const auto checked = test::run(python, result.out.substr(0, result.out.find('\n')));
    if (checked.status == 127) GTEST_SKIP() << "python3 is not installed";
    EXPECT_EQ(checked.status, 0) << checked.err;
    EXPECT_NE(checked.out.find("\"process_count\": 4"), std::string::npos);
    EXPECT_NE(checked.out.find("\"\\udcff\\udcfe\""), std::string::npos) << checked.out;
}

TEST(CommandLine, CountsPictures) {
    FakeSystem system;
    test::add_three_processes(system);
    const auto result = test::run(monitor(system, {"--once", "--count", "3", "-d", "0.1"}));
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(count(result.out, "Processes 3"), 3);
}

TEST(CommandLine, ErrorsHaveTheirStatus) {
    FakeSystem system;
    const auto no_proc = test::run(monitor({"--once", "--proc", system.path("missing")}));
    EXPECT_EQ(no_proc.status, 1);
    EXPECT_NE(no_proc.err.find("missing"), std::string::npos);
    EXPECT_EQ(test::run(monitor(system, {"--once", "-u", "nobody-here"})).status, 2);
}

TEST(CommandLine, OutputThatCannotBeWrittenIsAnError) {
    FakeSystem system;
    test::add_three_processes(system);
    const std::string call = std::string(MONITOR_PROGRAM) + " --proc " + system.path("proc") + " --count 50 -d 0.1 --once";
    test::ProgramSetup shell;
    shell.environment = {{"PATH", "/usr/bin:/bin"}};
    shell.arguments = {"/bin/sh", "-c", call + " > /dev/full"};
    const auto full = test::run(shell);
    EXPECT_EQ(full.status, 1);
    EXPECT_NE(full.err.find("No space left"), std::string::npos);

    shell.arguments = {"/bin/sh", "-c", "{ " + call + "; echo status $? >&2; } | head -n 1 > /dev/null"};
    const auto broken = test::run(shell);
    EXPECT_EQ(broken.err, "status 1\n") << "no message for a reader that has gone";
}

// Starts the monitor with an output that is larger than a pipe, and returns when the pipe is full.
pid_t fill_a_pipe(FakeSystem& system, int& reader, int flags) {
    test::FakeProcess process;
    process.arguments = {"x", std::string(200000, 'y')};
    system.add(process);
    int ends[2];
    if (pipe2(ends, O_CLOEXEC | flags) != 0) return -1;
    fcntl(ends[0], F_SETFL, 0);
    const std::string proc = system.path("proc");
    const pid_t child = fork();
    if (child == 0) {
        dup2(ends[1], 1);
        execl(MONITOR_PROGRAM, "monitor", "--json", "-d", "0.1", "--proc", proc.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    close(ends[1]);
    reader = ends[0];
    int waiting = 0;
    for (int before = -1; waiting < 4096 || waiting != before; usleep(100000)) {
        before = waiting;
        ioctl(reader, FIONREAD, &waiting);
    }
    return child;
}

TEST(CommandLine, OneSignalIsEnoughIfNobodyReads) {
    FakeSystem system;
    int reader = -1;
    const pid_t child = fill_a_pipe(system, reader, 0);
    kill(child, SIGTERM);
    int status = -1;
    for (int wait = 0; wait < 300 && waitpid(child, &status, WNOHANG) == 0; ++wait) usleep(10000);
    EXPECT_EQ(status, 0);
    if (status == -1) {
        kill(child, SIGKILL);
        waitpid(child, &status, 0);
    }
    close(reader);
}

TEST(CommandLine, WaitsForASlowReaderThatDoesNotBlock) {
    FakeSystem system;
    int reader = -1;
    const pid_t child = fill_a_pipe(system, reader, O_NONBLOCK);
    std::string out;
    char buffer[65536];
    for (ssize_t count; (count = ::read(reader, buffer, sizeof buffer)) > 0;) out.append(buffer, static_cast<std::size_t>(count));
    close(reader);
    int status = 0;
    waitpid(child, &status, 0);
    EXPECT_EQ(status, 0);
    EXPECT_GT(out.size(), 200000U);
    EXPECT_EQ(out.substr(out.size() - 5), "]}]}\n") << "the object is complete";
}

TEST(CommandLine, SignalsEndTextOutputNormally) {
    FakeSystem system;
    test::ProgramSetup shell;
    shell.environment = {{"PATH", "/usr/bin:/bin"}};
    shell.arguments = {"/bin/sh", "-c",
                       std::string(MONITOR_PROGRAM) + " --proc " + system.path("proc") +
                           " --once --count 1000 -d 0.1 > /dev/null & sleep 0.5; kill -TERM $!; wait $!; echo $?"};
    EXPECT_EQ(test::run(shell).out, "0\n");
}

TEST(CommandLine, LocaleWithoutUtf8GetsOnlyAscii) {
    FakeSystem system;
    test::FakeProcess process;
    process.arguments = {"größe"};
    system.add(process);
    auto setup = monitor(system, {"--once"});
    setup.environment["LC_ALL"] = "C";
    const auto result = test::run(setup);
    EXPECT_NE(result.out.find("gr??e"), std::string::npos) << result.out;
    EXPECT_TRUE(std::all_of(result.out.begin(), result.out.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; }));
}

}  // namespace
