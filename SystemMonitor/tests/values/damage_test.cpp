// Files that are cut off or changed must never lead to a crash or to an impossible value.
#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <random>

#include "model/arrangement.hpp"
#include "model/sampler.hpp"
#include "report/json_report.hpp"
#include "report/text_report.hpp"
#include "screen/view.hpp"
#include "support/fake_system.hpp"
#include "term/text.hpp"

namespace {

using Files = std::map<std::string, std::string>;

Files good_files(int step) {
    test::FakeProcess process;
    process.number = 30;
    process.name = "my (tool) x";
    process.state = 'R';
    process.user_ticks = 1200 + 30 * static_cast<std::uint64_t>(step);
    process.system_ticks = 340;
    process.start_ticks = 5000;
    return {
        {"stat", step == 0 ? "cpu  1000 0 500 8000 100 0 50 0 0 0\ncpu0 1000 0 500 8000 100 0 50 0 0 0\nintr 9\n"
                           : "cpu  1150 0 550 8180 110 0 60 0 40 0\ncpu0 1150 0 550 8180 110 0 60 0 40 0\nintr 9\n"},
        {"meminfo", "MemTotal: 8388608 kB\nMemFree: 524288 kB\nMemAvailable: 6291456 kB\nCached: 50 kB\nSwapTotal: 0 kB\nSwapFree: 0 kB\n"},
        {"uptime", "1000.50 3000.00\n"},
        {"loadavg", "1.20 0.80 0.50 2/180 4711\n"},
        {"os-release", "NAME='Tiny Linux'\nVERSION=\"3 \\\"Pine\\\"\"\n"},
        {"passwd", "root:x:0:0::/:/bin/sh\nanna:x:1000:1000::/:/bin/sh\n"},
        {"process stat", test::stat_line(process)},
        {"process status", test::status_text(process)},
        {"cmdline", std::string("my tool\0--name\0two words\0", 25)},
        {"cpu.max", "200000 100000\n"},
        {"memory.max", "1073741824\n"},
    };
}

proc::SystemReading read(const Files& files, int step) {
    proc::SystemReading reading;
    reading.system_name = proc::parse_system_name(files.at("os-release"));
    reading.processors = proc::parse_processors(files.at("stat"));
    reading.memory = proc::parse_memory(files.at("meminfo"));
    reading.uptime = proc::parse_uptime(files.at("uptime"));
    reading.load = proc::parse_load(files.at("loadavg"));
    reading.limits.cores = proc::parse_core_limit(files.at("cpu.max"));
    reading.limits.memory = proc::parse_byte_count(files.at("memory.max"));
    proc::ProcessReading process;
    process.number = 30;
    process.time = proc::TimePoint() + std::chrono::seconds(100 + 2 * step);
    process.stat = proc::parse_process_stat(files.at("process stat"));
    const auto status = proc::parse_process_status(files.at("process status"));
    process.user = status.effective_user;
    process.resident_bytes = status.resident_bytes;
    if (process.user) process.user_name = proc::parse_users(files.at("passwd"))[*process.user];
    process.arguments = proc::parse_arguments(files.at("cmdline"));
    reading.processes.push_back(process);
    return reading;
}

void expect_possible_values(const model::Snapshot& snapshot) {
    const auto in_range = [](std::optional<double> value, double most) { return !value || (*value >= 0 && *value <= most); };
    ASSERT_TRUE(in_range(snapshot.cpu_percent, 100));
    ASSERT_TRUE(in_range(model::share(snapshot.memory_used, snapshot.memory_total), 100));
    for (const auto& [core, percent] : snapshot.cores) ASSERT_TRUE(in_range(percent, 100)) << core;
    const model::Process& process = snapshot.processes.front();
    const double most = snapshot.cores.empty() ? 1e300 : 100.0 * static_cast<double>(snapshot.cores.size());
    ASSERT_TRUE(in_range(process.cpu_percent, most));
    ASSERT_TRUE(in_range(process.memory_percent, 100));
    ASSERT_TRUE(in_range(process.age_seconds, 1e300));

    const std::vector<std::size_t> all{0};
    const std::string text = report::text_report(snapshot, all, {});
    ASSERT_TRUE(term::is_valid_utf8(text));
    for (const char* wrong : {" inf", " nan", "-nan", "\x1b"}) ASSERT_EQ(text.find(wrong), std::string::npos) << text;
    const std::string json = report::json_report(snapshot, all);
    ASSERT_TRUE(term::is_valid_utf8(json));
    ASSERT_EQ(json.find(":nan"), std::string::npos);
    ASSERT_EQ(json.find(":inf"), std::string::npos);
}

void damage(const std::function<void(std::string&, std::mt19937&)>& change) {
    std::mt19937 random(2024);
    const Files first = good_files(0);
    const Files second = good_files(1);
    std::vector<std::string> names;
    for (const auto& [name, content] : first) names.push_back(name);
    for (int round = 0; round < 10000; ++round) {
        Files damaged = second;
        std::string& content = damaged[names[random() % names.size()]];
        change(content, random);
        model::Sampler sampler({});
        const bool damaged_first = random() % 2 == 0;
        sampler.next(read(damaged_first ? damaged : first, 0));
        const model::Snapshot snapshot = sampler.next(read(damaged_first ? second : damaged, 1));
        ASSERT_NO_FATAL_FAILURE(expect_possible_values(snapshot)) << "round " << round;
        if (round % 20 == 0) {
            screen::State state;
            state.snapshot = snapshot;
            state.shown = {0};
            screen::draw(state, 24, 80);
        }
    }
}

TEST(Damage, FilesThatEndInTheMiddle) {
    damage([](std::string& content, std::mt19937& random) { content.resize(random() % (content.size() + 1)); });
}

TEST(Damage, FilesWithAChangedByte) {
    damage([](std::string& content, std::mt19937& random) {
        const char likely[] = " \n()0123456789:\"'\\\0-";
        const char byte = random() % 2 == 0 ? likely[random() % sizeof likely] : static_cast<char>(random());
        content[random() % content.size()] = byte;
    });
}

TEST(Damage, FilesWithADoubledLine) {
    damage([](std::string& content, std::mt19937& random) {
        const std::size_t begin = random() % content.size();
        const std::size_t end = std::min(content.find('\n', begin), content.size() - 1) + 1;
        content.insert(random() % (content.size() + 1), content.substr(begin, end - begin));
    });
}

TEST(Damage, NumbersReplacedByHugeOnes) {
    damage([](std::string& content, std::mt19937& random) {
        const char* const huge[] = {"18446744073709551615", "18446744073709551616", "99999999999999999999999999", "0"};
        const std::size_t digit = content.find_first_of("0123456789", random() % content.size());
        if (digit != std::string::npos) content.replace(digit, 1, huge[random() % 4]);
    });
}

}  // namespace
