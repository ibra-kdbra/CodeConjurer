#include "model/units.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "support/pty_program.hpp"

namespace {

using namespace model;
constexpr std::uint64_t kib = 1024;
constexpr std::uint64_t mib = 1024 * kib;
constexpr std::uint64_t gib = 1024 * mib;

TEST(Units, Durations) {
    EXPECT_EQ(duration_text(0), "00:00:00");
    EXPECT_EQ(duration_text(15.9), "00:00:15");
    EXPECT_EQ(duration_text(59), "00:00:59");
    EXPECT_EQ(duration_text(86399), "23:59:59");
    EXPECT_EQ(duration_text(86400), "1d 00:00:00");
    EXPECT_EQ(duration_text(400000), "4d 15:06:40");
    EXPECT_EQ(duration_text(31536000), "365d 00:00:00");
    EXPECT_EQ(duration_text(std::nullopt), "-");
    EXPECT_EQ(duration_text(-1), "-");
    EXPECT_EQ(duration_text(std::nan("")), "-");
    EXPECT_EQ(duration_text(std::numeric_limits<double>::infinity()), "-");
}

TEST(Units, Memory) {
    EXPECT_EQ(memory_text(512 * kib), "512K");
    EXPECT_EQ(memory_text(7 * mib), "7.0M");
    EXPECT_EQ(memory_text(1536 * mib), "1.5G");
    EXPECT_EQ(memory_text(250 * gib), "250G");
    EXPECT_EQ(memory_text(0), "0.0K");
    EXPECT_EQ(memory_text(std::nullopt), "-");
    EXPECT_EQ(memory_text(2048 * gib), "2.0T");
}

TEST(Units, MemoryIsRoundedBeforeTheFormIsChosen) {
    EXPECT_EQ(memory_text(99 * mib + 1000 * kib), "100M");  // 99.98 MiB
    EXPECT_EQ(memory_text(1023 * mib + 1000 * kib), "1.0G");
    EXPECT_EQ(memory_text(1023 * mib), "1023M");
    EXPECT_EQ(memory_text(std::numeric_limits<std::uint64_t>::max()), "16.0E");
}

TEST(Units, UsedAndTotal) {
    EXPECT_EQ(amount_text(512 * mib, 2 * gib), "512M of 2.0G");
    EXPECT_EQ(amount_text(std::nullopt, 2 * gib), "- of 2.0G");
    EXPECT_EQ(amount_text(std::nullopt, std::nullopt), "-");
}

TEST(Units, PercentAndLoad) {
    EXPECT_EQ(percent_text(52.5), "52.5");
    EXPECT_EQ(percent_text(std::nullopt), "-");
    EXPECT_EQ(load_text(std::array<double, 3>{1.2, 0.8, 0.5}), "1.20 0.80 0.50");
    EXPECT_EQ(load_text(std::nullopt), "-");
}

TEST(Units, SmallCoreLimitsDoNotLookLikeNothing) {
    EXPECT_EQ(cores_text(0.01), "0.01 cores");
    EXPECT_EQ(cores_text(0.25), "0.25 cores");
    EXPECT_EQ(cores_text(1), "1 core");
    EXPECT_EQ(cores_text(1.5), "1.5 cores");
    EXPECT_EQ(cores_text(12.5), "12.5 cores");
    EXPECT_EQ(cores_text(1024), "1024 cores");
}

TEST(Command, IsShownTheWayAShellNeedsIt) {
    EXPECT_EQ(command_text({"my tool", "--name", "two words"}, "x"), "'my tool' --name 'two words'");
    EXPECT_EQ(command_text({"python3", "-c", "print(\"a\")"}, "x"), "python3 -c 'print(\"a\")'");
    EXPECT_EQ(command_text({"say", "it's"}, "x"), "say \"it's\"");
    EXPECT_EQ(command_text({"say", "it's $5"}, "x"), "say 'it'\\''s $5'");
    EXPECT_EQ(command_text({"a", "", "b"}, "x"), "a '' b");
    EXPECT_EQ(command_text({"/usr/bin/größe", "--x=1,2:3@4%"}, "x"), "/usr/bin/größe --x=1,2:3@4%");
    EXPECT_EQ(command_text({}, "kworker/0:1"), "[kworker/0:1]");
    EXPECT_EQ(command_text({"sshd: anna [priv]"}, "sshd"), "sshd: anna [priv]");
}

TEST(Command, AShellReadsTheSameArguments) {
    const std::vector<std::string> samples = {"a b", "it's", "\"", "$HOME", "`x`", "\\", "*", "!", "a\nb", "it's \"$x\"", "", "~", "#", "ß"};
    std::string script = "for a in";
    std::string expected;
    for (const std::string& sample : samples) {
        script += " " + quoted_argument(sample);
        expected += "<" + sample + ">";
    }
    script += "; do printf '<%s>' \"$a\"; done";
    test::ProgramSetup setup;
    setup.arguments = {"/bin/sh", "-c", script};
    EXPECT_EQ(test::run(setup).out, expected);
}

}  // namespace
