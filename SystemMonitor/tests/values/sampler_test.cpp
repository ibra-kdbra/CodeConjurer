#include "model/sampler.hpp"

#include <gtest/gtest.h>

#include <limits>

namespace {

using namespace model;
using proc::parse_processors;
using std::chrono::milliseconds;

constexpr std::uint64_t most = std::numeric_limits<std::uint64_t>::max();
const proc::TimePoint start = proc::TimePoint() + std::chrono::hours(1);

proc::ProcessorTimes times(const std::string& line) { return *parse_processors(line + "\n").total; }

proc::ProcessReading process(std::uint64_t number, std::uint64_t user, std::uint64_t system, std::uint64_t started,
                             proc::TimePoint time) {
    proc::ProcessReading reading;
    reading.number = number;
    reading.time = time;
    reading.stat.name = "p";
    reading.stat.state = 'S';
    reading.stat.user_ticks = user;
    reading.stat.system_ticks = system;
    reading.stat.start_ticks = started;
    return reading;
}

proc::SystemReading reading_of(std::vector<proc::ProcessReading> processes, double uptime = 1000) {
    proc::SystemReading reading;
    reading.uptime = uptime;
    reading.processes = std::move(processes);
    return reading;
}

TEST(ProcessorUse, IsTheShareOfTheDifferences) {
    const auto before = times("cpu 1000 0 500 8000 100 0 50 0 0 0");
    const auto now = times("cpu 1150 0 550 8180 110 0 60 0 40 0");
    EXPECT_DOUBLE_EQ(busy_percent(before, now).value(), 52.5);
}

TEST(ProcessorUse, StealCountsAsBusyAndGuestTimeIsNotAddedTwice) {
    EXPECT_DOUBLE_EQ(busy_percent(times("cpu 0 0 0 0 0 0 0 0 0 0"), times("cpu 0 0 0 50 0 0 0 50 0 0")).value(), 50);
    EXPECT_DOUBLE_EQ(busy_percent(times("cpu 0 0 0 0 0 0 0 0 0 0"), times("cpu 50 0 0 50 0 0 0 0 50 50")).value(), 50);
}

TEST(ProcessorUse, CountersThatRunBackwardsCountAsZero) {
    const auto percent = busy_percent(times("cpu 100 0 0 100 900 0 0 70"), times("cpu 150 0 0 150 0 0 0 60"));
    EXPECT_DOUBLE_EQ(percent.value(), 50);
    EXPECT_FALSE(busy_percent(times("cpu 9 9 9 9"), times("cpu 1 1 1 1")));
}

TEST(ProcessorUse, StaysBetweenZeroAndHundredAtTheLimitOfTheNumbers) {
    proc::ProcessorTimes zero;
    proc::ProcessorTimes full;
    full.ticks.fill(most);
    const double percent = busy_percent(zero, full).value();
    EXPECT_GE(percent, 0);
    EXPECT_LE(percent, 100);
}

TEST(Sampler, KeepsTheLastValueIfNothingHasChanged) {
    Sampler sampler({});
    const auto next = [&](const std::string& stat) {
        proc::SystemReading reading;
        reading.processors = parse_processors(stat);
        return sampler.next(reading);
    };
    EXPECT_FALSE(next("cpu 0 0 0 0\ncpu0 0 0 0 0\n").cpu_percent);
    EXPECT_DOUBLE_EQ(next("cpu 50 0 0 50\ncpu0 50 0 0 50\n").cpu_percent.value(), 50);
    const Snapshot same = next("cpu 50 0 0 50\ncpu0 50 0 0 50\n");
    EXPECT_DOUBLE_EQ(same.cpu_percent.value(), 50);
    EXPECT_DOUBLE_EQ(same.cores.at(0).value(), 50);
}

TEST(Sampler, CoresMayAppearAndDisappear) {
    Sampler sampler({});
    const auto next = [&](const std::string& stat) {
        proc::SystemReading reading;
        reading.processors = parse_processors(stat);
        return sampler.next(reading).cores;
    };
    next("cpu0 0 0 0 0\ncpu1 0 0 0 0\n");
    EXPECT_EQ(next("cpu0 1 0 0 0\ncpu1 0 0 0 1\n").size(), 2U);
    EXPECT_EQ(next("cpu0 2 0 0 0\n").size(), 1U);
    const auto again = next("cpu0 3 0 0 0\ncpu1 1000 0 0 0\n");
    EXPECT_FALSE(again.at(1)) << "the time in between is unknown";
    EXPECT_DOUBLE_EQ(again.at(0).value(), 100);
}

TEST(Sampler, ProcessUseIsRelativeToOneCore) {
    Sampler sampler({});
    sampler.next(reading_of({process(5, 1200, 340, 0, start)}));
    const Snapshot snapshot = sampler.next(reading_of({process(5, 1230, 360, 0, start + milliseconds(2000))}));
    EXPECT_DOUBLE_EQ(snapshot.processes[0].cpu_percent.value(), 25);
    EXPECT_DOUBLE_EQ(snapshot.processes[0].cpu_seconds.value(), 15.9);
}

TEST(Sampler, ProcessUseCanBeRelativeToTheComputer) {
    SamplerSettings settings;
    settings.relative_to_computer = true;
    Sampler sampler(settings);
    const auto with_cores = [](proc::SystemReading reading) {
        reading.processors = parse_processors("cpu0 1 1 1 1\ncpu1 1 1 1 1\n");
        return reading;
    };
    sampler.next(with_cores(reading_of({process(5, 0, 0, 0, start)})));
    const Snapshot snapshot = sampler.next(with_cores(reading_of({process(5, 200, 0, 0, start + milliseconds(1000))})));
    EXPECT_DOUBLE_EQ(snapshot.processes[0].cpu_percent.value(), 100);
}

TEST(Sampler, UserAndSystemTimeAreAddedAsNumbers) {
    Sampler sampler({});
    EXPECT_DOUBLE_EQ(sampler.next(reading_of({process(5, 11, 37, 0, start)})).processes[0].cpu_seconds.value(), 0.48);
}

TEST(Sampler, ANewProcessShowsItsAverageOnceItIsOldEnough) {
    Sampler sampler({});
    const Snapshot snapshot = sampler.next(reading_of({
        process(1, 100, 0, 99800, start),   // 2 s old, 1 s used
        process(2, 10, 0, 99970, start),    // 0.3 s old
        process(3, 10, 0, 100010, start),   // starts 0.1 s after the up time was read
        process(4, 10, 0, 900000, start),   // the numbers do not belong together
    }));
    EXPECT_DOUBLE_EQ(snapshot.processes[0].cpu_percent.value(), 50);
    EXPECT_FALSE(snapshot.processes[1].cpu_percent);
    EXPECT_NEAR(snapshot.processes[1].age_seconds.value(), 0.3, 1e-6);
    EXPECT_DOUBLE_EQ(snapshot.processes[2].age_seconds.value(), 0);
    EXPECT_FALSE(snapshot.processes[2].cpu_percent);
    EXPECT_FALSE(snapshot.processes[3].age_seconds);
    EXPECT_FALSE(snapshot.processes[3].cpu_percent);
}

TEST(Sampler, AProcessNumberUsedAgainIsAnotherProcess) {
    Sampler sampler({});
    sampler.next(reading_of({process(5, 90000, 0, 1000, start)}));
    const Snapshot snapshot = sampler.next(reading_of({process(5, 3, 0, 99980, start + milliseconds(1000))}));
    EXPECT_FALSE(snapshot.processes[0].cpu_percent);
}

TEST(Sampler, ProcessorTimeNeverRunsBackwards) {
    Sampler sampler({});
    sampler.next(reading_of({process(5, 100, 100, 0, start)}));
    const Snapshot snapshot = sampler.next(reading_of({process(5, 100, 90, 0, start + milliseconds(1000))}));
    EXPECT_DOUBLE_EQ(snapshot.processes[0].cpu_percent.value(), 0);
}

TEST(Sampler, TwoReadingsAtTheSameMomentKeepTheValue) {
    Sampler sampler({});
    sampler.next(reading_of({process(5, 0, 0, 0, start)}));
    sampler.next(reading_of({process(5, 50, 0, 0, start + milliseconds(1000))}));
    const Snapshot snapshot = sampler.next(reading_of({process(5, 50, 0, 0, start + milliseconds(1000))}));
    EXPECT_DOUBLE_EQ(snapshot.processes[0].cpu_percent.value(), 50);
}

TEST(Sampler, InASavedStateTheAverageStays) {
    Sampler sampler({});
    sampler.next(reading_of({process(5, 30000, 0, 0, start)}));
    // Real time passes, but the up time of the saved state does not.
    const Snapshot still = sampler.next(reading_of({process(5, 30000, 0, 0, start + milliseconds(500))}));
    EXPECT_DOUBLE_EQ(still.processes[0].cpu_percent.value(), 30);
    const Snapshot later = sampler.next(reading_of({process(5, 30000, 0, 0, start + milliseconds(1000))}, 1000.5));
    EXPECT_DOUBLE_EQ(later.processes[0].cpu_percent.value(), 0) << "in a system that lives, the process was idle";
}

TEST(Sampler, HugeNumbersLeaveTheFieldEmptyOrAreLimited) {
    Sampler sampler({});
    const Snapshot snapshot = sampler.next(reading_of({process(5, most, 1, 0, start)}));
    EXPECT_FALSE(snapshot.processes[0].cpu_seconds);
    EXPECT_FALSE(snapshot.processes[0].cpu_percent);

    const auto with_cores = [](proc::SystemReading reading) {
        reading.processors = parse_processors("cpu0 1 1 1 1\ncpu1 1 1 1 1\n");
        return reading;
    };
    Sampler limited({});
    limited.next(with_cores(reading_of({process(5, 0, 0, 0, start)})));
    const Snapshot jump = limited.next(with_cores(reading_of({process(5, most, 0, 0, start + milliseconds(1000))})));
    EXPECT_DOUBLE_EQ(jump.processes[0].cpu_percent.value(), 200);
}

TEST(Sampler, MemoryWithoutTheFileCache) {
    Sampler sampler({});
    proc::SystemReading reading;
    reading.memory = proc::parse_memory("MemTotal: 8388608 kB\nMemFree: 524288 kB\nMemAvailable: 6291456 kB\n");
    const Snapshot snapshot = sampler.next(reading);
    EXPECT_DOUBLE_EQ(share(snapshot.memory_used, snapshot.memory_total).value(), 25);
    EXPECT_FALSE(share(1, 0));
    EXPECT_FALSE(share(std::nullopt, 5));

    reading.memory = proc::parse_memory("MemTotal: 100 kB\nMemAvailable: 200 kB\nSwapTotal: 5 kB\nSwapFree: 9 kB\n");
    const Snapshot odd = sampler.next(reading);
    EXPECT_EQ(odd.memory_used, 0U);
    EXPECT_EQ(odd.swap_used, 0U);
}

TEST(Sampler, ManyProcesses) {
    std::vector<proc::ProcessReading> processes;
    for (std::uint64_t number = 1; number <= 100000; ++number) processes.push_back(process(number, number, 0, 0, start));
    Sampler sampler({});
    sampler.next(reading_of(processes));
    const Snapshot snapshot = sampler.next(reading_of(processes));
    EXPECT_EQ(snapshot.processes.size(), 100000U);
}

}  // namespace
