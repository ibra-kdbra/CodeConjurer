#include "proc/formats.hpp"

#include <gtest/gtest.h>

namespace {

using namespace proc;
using Times = ProcessorTimes;

TEST(Numbers, FitIntoSixtyFourBitsOrHaveNoValue) {
    EXPECT_EQ(parse_number("0"), 0U);
    EXPECT_EQ(parse_number("18446744073709551615"), 18446744073709551615U);
    EXPECT_FALSE(parse_number("18446744073709551616"));
    EXPECT_FALSE(parse_number("99999999999999999999999"));
    for (const char* wrong : {"", "-1", "+1", " 1", "1 ", "1.5", "0x10", "abc"}) EXPECT_FALSE(parse_number(wrong)) << wrong;
}

TEST(Processors, TotalAndCores) {
    const auto table = parse_processors("cpu  1 2 3 4 5 6 7 8 9 10\ncpu0 1 1 1 1 1 1 1 1 1 1\ncpu12 2 2 2 2\nintr 5\n");
    ASSERT_TRUE(table.total);
    EXPECT_EQ(table.total->ticks, (std::array<std::uint64_t, 8>{1, 2, 3, 4, 5, 6, 7, 8}));
    ASSERT_EQ(table.cores.size(), 2U);
    EXPECT_EQ(table.cores.at(12).ticks[Times::idle], 2U);
    EXPECT_EQ(table.cores.at(12).ticks[Times::steal], 0U);
}

TEST(Processors, OldKernelsHaveFewerFields) {
    for (const char* line : {"cpu 1 2 3 4\n", "cpu 1 2 3 4 5 6 7\n", "cpu 1 2 3 4 5 6 7 8\n", "cpu 1 2 3 4 5 6 7 8 9\n"}) {
        const auto table = parse_processors(line);
        ASSERT_TRUE(table.total) << line;
        EXPECT_EQ(table.total->ticks[Times::idle], 4U);
    }
}

TEST(Processors, DamagedLinesAreLeftOut) {
    EXPECT_FALSE(parse_processors("").total);
    EXPECT_FALSE(parse_processors("cpu 1 2 3\n").total);
    EXPECT_FALSE(parse_processors("cpu 1 2 x 4\n").total);
    EXPECT_FALSE(parse_processors("cpu 1 2 3 99999999999999999999\n").total);
    EXPECT_FALSE(parse_processors("cpu 1 2 3 4 5 6 7 8").total) << "the end of the line is missing";
    EXPECT_TRUE(parse_processors("cpufreq 1 2 3 4\ncpu-1 1 2 3 4\n").cores.empty());
}

TEST(Memory, AvailableMemoryIsTakenFromTheKernel) {
    const auto memory = parse_memory("MemTotal: 8000 kB\nMemFree: 500 kB\nMemAvailable:   6000 kB\nSwapTotal: 0 kB\nSwapFree: 0 kB\n");
    EXPECT_EQ(memory.total, 8000U * 1024);
    EXPECT_EQ(memory.available, 6000U * 1024);
    EXPECT_EQ(memory.swap_total, 0U);
}

TEST(Memory, AvailableMemoryIsEstimatedForOldKernels) {
    const auto memory = parse_memory(
        "MemTotal: 8000 kB\nMemFree: 1000 kB\nBuffers: 100 kB\nCached: 2000 kB\nShmem: 300 kB\nSReclaimable: 50 kB\n");
    EXPECT_EQ(memory.available, (1000U + 100 + 2000 + 50 - 300) * 1024);
    EXPECT_FALSE(memory.swap_total);
}

TEST(Memory, SimilarNamesAndDamagedValuesAreNotConfused) {
    const auto memory = parse_memory("SwapCached: 7 kB\nMemTotal: x kB\nMemAvailable: 18446744073709551615 kB\nSwapTotal\nSwapFree:\n");
    EXPECT_FALSE(memory.total);
    EXPECT_FALSE(memory.available);
    EXPECT_FALSE(memory.swap_total);
    EXPECT_FALSE(memory.swap_free);
}

TEST(CutOffFiles, HalfANumberIsNotANumber) {
    const auto memory = parse_memory("MemTotal: 8388608 kB\nMemAvailable: 62");
    EXPECT_TRUE(memory.total);
    EXPECT_FALSE(memory.available) << "the line may have gone on with more digits";
    EXPECT_FALSE(parse_process_status("Uid:\t0\t7005\t0\t0\nVmRSS:\t71").resident_bytes);
    const auto table = parse_processors("cpu  10 20 30 40 50 60\ncpu0 10 20 30 40 5");
    EXPECT_TRUE(table.total);
    EXPECT_TRUE(table.cores.empty());
}

TEST(UptimeAndLoad, AreReadWithDecimals) {
    EXPECT_DOUBLE_EQ(parse_uptime("400000.25 1200.00\n").value(), 400000.25);
    EXPECT_FALSE(parse_uptime(""));
    EXPECT_FALSE(parse_uptime("4000")) << "may be the beginning of a longer number";
    EXPECT_FALSE(parse_uptime("abc 1\n"));
    const auto load = parse_load("1.20 0.80 0.50 2/180 4711\n");
    ASSERT_TRUE(load);
    EXPECT_DOUBLE_EQ((*load)[1], 0.8);
    EXPECT_FALSE(parse_load("1.20 0.80\n"));
}

TEST(ProcessStat, NameEndsAtTheLastParenthesis) {
    const std::string rest = " 1 77 77 0 -1 0 0 0 0 0 11 37 0 0 20 0 1 0 500 1000 7 0\n";
    for (const std::string name : {"a b", ")", "(", "a) S 1 (b", "VmRSS:", "Uid: 0", "               ", "%s%n", "a\nb", "\xFF\xFE", ""}) {
        const auto stat = parse_process_stat("77 (" + name + ") R" + rest);
        EXPECT_EQ(stat.name, name);
        EXPECT_EQ(stat.state, 'R');
        EXPECT_EQ(stat.parent, 1U);
        EXPECT_EQ(stat.user_ticks, 11U);
        EXPECT_EQ(stat.system_ticks, 37U);
        EXPECT_EQ(stat.start_ticks, 500U);
        EXPECT_EQ(stat.resident_pages, 7U);
    }
}

TEST(ProcessStat, ACutOffLineKeepsWhatIsCertain) {
    const auto stat = parse_process_stat("77 (x) S 1 77 77 0 -1 0 0 0 0 0 11 37");
    EXPECT_EQ(stat.user_ticks, 11U);
    EXPECT_FALSE(stat.system_ticks) << "37 may be the beginning of 3700";
    EXPECT_FALSE(stat.start_ticks);
    EXPECT_FALSE(parse_process_stat("").state);
    EXPECT_FALSE(parse_process_stat("77 (x").state);
    EXPECT_FALSE(parse_process_stat("77 )x( S 1 2\n").state);
    const auto huge = parse_process_stat("77 (x) S 1 1 1 0 -1 0 0 0 0 0 18446744073709551616 37 0 0 20 0 1 0 5 1 7 0\n");
    EXPECT_FALSE(huge.user_ticks);
    EXPECT_EQ(huge.system_ticks, 37U);
}

TEST(ProcessStatus, FieldsAreRecognisedOnlyAtTheStartOfALine) {
    // The kernel writes a line break in a name as \n, so the name stays in its line.
    const auto status = parse_process_status(
        "Name:\tx\\nUid:\\t9\\t9\nUmask:\t0022\nUid:\t1000\t7005\t0\t0\nVmSize:\t51200000 kB\nVmRSS:\t   7168 kB\n");
    EXPECT_EQ(status.effective_user, 7005U);
    EXPECT_EQ(status.resident_bytes, 7U * 1024 * 1024);
    const auto odd = parse_process_status("Name:\tVmRSS: 5 kB\n");
    EXPECT_FALSE(odd.resident_bytes);
    EXPECT_FALSE(odd.effective_user);
    EXPECT_FALSE(parse_process_status("Uid:\t0\n").effective_user);
    EXPECT_FALSE(parse_process_status("Uid:\t0\t4294967296\t0\t0\n").effective_user);
}

TEST(Arguments, AreSeparatedByZeroBytes) {
    using List = std::vector<std::string>;
    const auto parse = [](const char* text, std::size_t size) { return parse_arguments({text, size}); };
    EXPECT_EQ(parse("python3\0-c\0print(1)\0", 20), (List{"python3", "-c", "print(1)"}));
    EXPECT_EQ(parse("a\0\0b\0", 5), (List{"a", "", "b"}));
    EXPECT_EQ(parse("a\0\0", 3), (List{"a", ""}));
    EXPECT_EQ(parse("cut off", 7), (List{"cut off"}));
    EXPECT_EQ(parse("", 0), List{});
    EXPECT_EQ(parse("\0\0\0", 3), List{});
    EXPECT_EQ(parse("sshd: anna [priv]\0\0\0\0", 21), (List{"sshd: anna [priv]"}));
}

TEST(SystemName, FollowsTheRulesOfTheShell) {
    const std::string text =
        "# comment\nNAME='Tiny Linux'\nVERSION=\"3 \\\"Pine\\\"\"\nID=tiny\n\nBUG_REPORT_URL=\"https://example.org/?a=b\"\n";
    EXPECT_EQ(parse_system_name(text), "Tiny Linux 3 \"Pine\"");
    EXPECT_EQ(parse_system_name(text + "PRETTY_NAME=Tiny_Linux\n"), "Tiny_Linux");
    EXPECT_EQ(parse_system_name(text + "PRETTY_NAME=\"\"\n"), "Tiny Linux 3 \"Pine\"");
    EXPECT_EQ(parse_system_name("PRETTY_NAME=\"a \\$b \\`c\\` \\\\ \\x\""), "a $b `c` \\ \\x");
    EXPECT_EQ(parse_system_name("PRETTY_NAME='a \\\"b'"), "a \\\"b");
    EXPECT_EQ(parse_system_name("PRETTY_NAME=a\\ b"), "a b");
    EXPECT_EQ(parse_system_name("NAME=Only"), "Only");
    EXPECT_EQ(parse_system_name("VERSION=5"), "Linux");
    EXPECT_EQ(parse_system_name("MY_PRETTY_NAME=x\n#PRETTY_NAME=y\nPRETTY_NAME"), "Linux");
    EXPECT_EQ(parse_system_name("NAME=A\nPRETTY_NAME=\"cut o"), "A") << "a quote that is not closed";
    EXPECT_EQ(parse_system_name(""), "Linux");
}

TEST(Users, ComeFromTheThirdField) {
    const std::string longest(32, 'n');
    const auto users = parse_users("root:x:0:0:root:/root:/bin/sh\n"
                                   "nopass::12:12::/:/bin/sh\n"
                                   "comment:x:13:13:room 1000:/:/bin/sh\n" +
                                   longest + ":x:14:14:::\nsecond:x:0:0:::\n:x:15:1::\nbroken:x\nword:x:abc:1::\n");
    EXPECT_EQ(users.at(0), "root");
    EXPECT_EQ(users.at(12), "nopass");
    EXPECT_EQ(users.at(13), "comment");
    EXPECT_EQ(users.at(14), longest);
    EXPECT_EQ(users.count(1000), 0U);
    EXPECT_EQ(users.size(), 4U);
}

TEST(ContainerLimits, AreReadFromCgroupFiles) {
    EXPECT_EQ(parse_cgroup_path("1:name=systemd:/x\n0::/user.slice/a\n"), "/user.slice/a");
    EXPECT_FALSE(parse_cgroup_path("4:memory:/x\n"));
    EXPECT_DOUBLE_EQ(parse_core_limit("150000 100000\n").value(), 1.5);
    EXPECT_FALSE(parse_core_limit("max 100000\n"));
    EXPECT_FALSE(parse_core_limit("100000 0\n"));
    EXPECT_FALSE(parse_core_limit(""));
    EXPECT_EQ(parse_byte_count("536870912\n"), 536870912U);
    EXPECT_FALSE(parse_byte_count("max\n"));
}

}  // namespace
