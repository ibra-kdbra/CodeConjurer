#include <gtest/gtest.h>

#include <sstream>

#include "model/arrangement.hpp"
#include "model/sampler.hpp"
#include "report/json_report.hpp"
#include "report/text_report.hpp"
#include "support/fake_system.hpp"
#include "support/pty_program.hpp"

namespace {

using test::FakeSystem;

// The picture of section 4.1 of a system monitor: 25 % of 8 GiB used, 52.5 % processor use.
model::Snapshot sample(FakeSystem& system) {
    test::add_three_processes(system);
    proc::TimePoint now{};
    proc::Reader reader(system.places(), [&] { return now; });
    model::Sampler sampler({});
    system.write("proc/stat", "cpu  1000 0 500 8000 100 0 50 0 0 0\ncpu0 1 1 1 1\ncpu1 1 1 1 1\n");
    system.write("proc/uptime", "400000.00 1.00\n");
    sampler.next(reader.read());
    now += std::chrono::seconds(2);
    system.write("proc/stat", "cpu  1150 0 550 8180 110 0 60 0 40 0\ncpu0 2 1 1 1\ncpu1 1 1 1 2\n");
    test::FakeProcess server;
    server.number = 20;
    server.name = "server";
    server.state = 'R';
    server.user_ticks = 1230;
    server.system_ticks = 360;
    server.resident_kilobytes = 20 * 1024;
    server.arguments = {"/usr/sbin/server", "-D"};
    system.add(server);
    return sampler.next(reader.read());
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) lines.push_back(line);
    return lines;
}

TEST(TextReport, ShowsAllValues) {
    FakeSystem system;
    const auto snapshot = sample(system);
    const auto lines = lines_of(report::text_report(snapshot, model::arrange(snapshot, {}, {}), {}));
    ASSERT_EQ(lines.size(), 10U);
    EXPECT_EQ(lines[0], "Host      box                        OS      Tiny Linux 3 \"Pine\"");
    EXPECT_EQ(lines[1], "Kernel    6.8.0-31-generic           Up      4d 15:06:40");
    EXPECT_EQ(lines[2], "CPU       52.5%  (2 cores)           Load    1.20 0.80 0.50");
    EXPECT_EQ(lines[3], "Memory    2.0G of 8.0G (25.0%)       Swap    1.0G of 2.0G (50.0%)");
    EXPECT_EQ(lines[4], "Processes 3, running 1");
    EXPECT_EQ(lines[6], "    PID USER     S  CPU%    MEM  MEM%     TIME         AGE COMMAND");
    EXPECT_EQ(lines[7], "     10 anna     S   0.0  30.0M   0.4 00:00:00 4d 15:06:39 /usr/bin/editor notes.txt");
    EXPECT_EQ(lines[8], "     20 root     R  25.0  20.0M   0.2 00:00:15 4d 15:06:39 /usr/sbin/server -D");
    EXPECT_EQ(lines[9], "     30 anna     S   0.0   7.0M   0.1 00:00:00 4d 14:51:40 'my tool' --name 'two words'");
}

TEST(TextReport, MissingValuesAreMarked) {
    model::Snapshot snapshot;
    snapshot.processes.emplace_back();
    snapshot.processes[0].command = "x";
    const std::string text = report::text_report(snapshot, {0}, {});
    EXPECT_NE(text.find("Up      -\n"), std::string::npos);
    EXPECT_NE(text.find("CPU       -"), std::string::npos);
    EXPECT_NE(text.find("\nMemory    -                          Swap    -\n"), std::string::npos) << text;
    EXPECT_NE(text.find("      0 -        -     -      -     -        -        - x\n"), std::string::npos) << text;
}

TEST(TextReport, NeverCutsAndNeverInterprets) {
    FakeSystem system;
    auto snapshot = sample(system);
    const std::string long_text(5000, 'x');
    snapshot.processes[0].command = long_text + "\n\x1b[31m%s%n größe";
    snapshot.processes[0].user = "administrator-of-things";
    const std::string text = report::text_report(snapshot, {0}, {});
    EXPECT_NE(text.find(" administrator-of-things "), std::string::npos);
    EXPECT_NE(text.find(long_text + "␊␛[31m%s%n größe\n"), std::string::npos);
    const std::string ascii = report::text_report(snapshot, {0}, {false, false});
    EXPECT_NE(ascii.find(long_text + "??[31m%s%n gr??e\n"), std::string::npos);
    EXPECT_EQ(lines_of(ascii).size(), lines_of(text).size());
}

TEST(TextReport, CoresAndLimits) {
    FakeSystem system;
    system.write("proc/self/cgroup", "0::/box\n");
    system.write("cgroup/box/cpu.max", "150000 100000\n");
    system.write("cgroup/box/memory.max", "1073741824\n");
    system.write("cgroup/box/memory.current", "536870912\n");
    const std::string text = report::text_report(sample(system), {}, {true, true});
    EXPECT_NE(text.find("Limits    1.5 cores, 512M of 1.0G (50.0%) of memory\n"), std::string::npos) << text;
    EXPECT_NE(text.find("Core 0    100.0%\nCore 1    0.0%\n"), std::string::npos) << text;

    system.write("cgroup/box/cpu.max", "1000 1000000\n");
    const auto small = sample(system);
    EXPECT_NE(report::text_report(small, {}, {}).find("Limits    0.001 cores,"), std::string::npos);
    EXPECT_NE(report::json_report(small, {}).find("\"limits\":{\"cores\":0.001,"), std::string::npos);
}

TEST(JsonReport, HasAllFields) {
    FakeSystem system;
    auto snapshot = sample(system);
    snapshot.time = 1700000000.25;
    const std::string json = report::json_report(snapshot, {1});
    const std::string expected =
        R"({"time":1700000000.250,"host":"box","os":"Tiny Linux 3 \"Pine\"","kernel":"6.8.0-31-generic",)"
        R"("uptime_seconds":400000.00,"cpu":{"percent":52.5,"cores":[100.0,0.0]},"load":[1.20,0.80,0.50],)"
        R"("memory":{"total":8589934592,"used":2147483648,"available":6442450944},)"
        R"("swap":{"total":2147483648,"used":1073741824},"limits":{"cores":null,"memory":null,"memory_used":null},)"
        R"("process_count":3,"running_count":1,"processes":[)";
    EXPECT_EQ(json.substr(0, expected.size()), expected);
    EXPECT_EQ(json.back(), '\n');
    EXPECT_EQ(json.find('\n'), json.size() - 1) << "one object per line";
}

TEST(JsonReport, UnknownValuesAreNull) {
    model::Snapshot snapshot;
    snapshot.processes.emplace_back();
    const std::string json = report::json_report(snapshot, {0});
    EXPECT_NE(json.find(R"("host":null,"os":null,"kernel":null,"uptime_seconds":null,"cpu":{"percent":null,"cores":[]},"load":null)"),
              std::string::npos);
    EXPECT_NE(json.find(R"("user":null,"uid":null,"state":null,"cpu_percent":null,"rss":null,"cpu_seconds":null,"age_seconds":null,"name":null,"args":[]})"),
              std::string::npos);
}

TEST(JsonReport, StringsAreReversible) {
    EXPECT_EQ(report::json_string("a\"\\\n\x7fß"), R"("a\"\\\u000a\u007fß")");
    EXPECT_EQ(report::json_string("\xFFz\xE6\x97"), R"("\udcffz\udce6\udc97")");
    test::ProgramSetup python;
    python.arguments = {"/usr/bin/env", "python3", "-I", "-c",
                        "import json,sys,os; sys.stdout.write(os.fsencode(json.load(sys.stdin)).hex())"};
    python.environment = {{"PATH", "/usr/local/bin:/usr/bin:/bin"}, {"LC_ALL", "C.UTF-8"}};
    std::string bytes;
    std::string expected;
    for (int value = 1; value < 256; ++value) {
        bytes += static_cast<char>(value);
        const char* const digits = "0123456789abcdef";
        expected += digits[value / 16];
        expected += digits[value % 16];
    }
    const auto result = test::run(python, report::json_string(bytes));
    if (result.status == 127) GTEST_SKIP() << "python3 is not installed";
    EXPECT_EQ(result.out, expected) << result.err;
}

}  // namespace
