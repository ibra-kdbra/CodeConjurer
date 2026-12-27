#include "proc/reader.hpp"

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <system_error>

#include "model/sampler.hpp"
#include "support/fake_system.hpp"

namespace {

using test::FakeProcess;
using test::FakeSystem;

const proc::ProcessReading* find(const proc::SystemReading& reading, std::uint64_t number) {
    const auto found = std::find_if(reading.processes.begin(), reading.processes.end(),
                                    [&](const auto& process) { return process.number == number; });
    return found == reading.processes.end() ? nullptr : &*found;
}

TEST(Reader, ReadsAWholeSystem) {
    FakeSystem system;
    test::add_three_processes(system);
    proc::Reader reader(system.places());
    const auto reading = reader.read();
    EXPECT_EQ(reading.host, "box");
    EXPECT_EQ(reading.kernel, "6.8.0-31-generic");
    EXPECT_EQ(reading.system_name, "Tiny Linux 3 \"Pine\"");
    EXPECT_EQ(reading.processors.cores.size(), 4U);
    EXPECT_DOUBLE_EQ(reading.uptime.value(), 1000);
    EXPECT_EQ(reading.processes.size(), 3U) << "existing processes, not the 351426 since the start";
    const auto* tool = find(reading, 30);
    ASSERT_TRUE(tool);
    EXPECT_EQ(tool->user_name, "anna");
    EXPECT_EQ(tool->stat.name, "my tool");
    EXPECT_EQ(tool->resident_bytes, 7U * 1024 * 1024) << "resident, not the reserved 50 GB";
    EXPECT_EQ(tool->arguments, (std::vector<std::string>{"my tool", "--name", "two words"}));
}

TEST(Reader, NothingButTheDirectoryIsNecessary) {
    FakeSystem system;
    for (const char* name : {"proc/uptime", "proc/loadavg", "proc/meminfo", "proc/stat", "proc/sys", "etc/os-release", "etc/passwd"}) {
        system.remove(name);
    }
    proc::Reader reader(system.places());
    const auto reading = reader.read();
    EXPECT_FALSE(reading.uptime);
    EXPECT_FALSE(reading.load);
    EXPECT_FALSE(reading.memory.total);
    EXPECT_FALSE(reading.processors.total);
    EXPECT_EQ(reading.system_name, "Linux");
    EXPECT_EQ(reading.host, "");
    EXPECT_TRUE(reading.processes.empty());
    EXPECT_THROW(proc::Reader({system.path("nothing"), system.path("etc"), system.path("cgroup")}), std::system_error);
}

TEST(Reader, AProcessWithoutItsFirstFileHasEnded) {
    FakeSystem system;
    test::add_three_processes(system);
    system.remove("proc/20/stat");
    proc::Reader reader(system.places());
    const auto reading = reader.read();
    EXPECT_EQ(reading.processes.size(), 2U);
    EXPECT_FALSE(find(reading, 20));
}

TEST(Reader, OtherMissingFilesLeaveTheirFieldsEmpty) {
    FakeSystem system;
    test::add_three_processes(system);
    system.remove("proc/20/status");
    system.remove("proc/30/cmdline");
    system.write("proc/10/cmdline", "");
    proc::Reader reader(system.places());
    const auto reading = reader.read();
    ASSERT_EQ(reading.processes.size(), 3U);
    EXPECT_FALSE(find(reading, 20)->user);
    const auto pages = static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE));
    EXPECT_EQ(find(reading, 20)->resident_bytes, 20U * 1024 / 4 * pages) << "taken from the other file";
    EXPECT_TRUE(find(reading, 30)->arguments.empty());

    model::Sampler sampler({});
    const auto snapshot = sampler.next(reading);
    for (const auto& process : snapshot.processes) {
        if (process.identity.number == 30) {
            EXPECT_EQ(process.command, "[my tool]");
        }
        if (process.identity.number == 10) {
            EXPECT_EQ(process.command, "[editor]");
        }
    }
}

TEST(Reader, OnlyNumbersAreProcesses) {
    FakeSystem system;
    test::add_three_processes(system);
    system.write("proc/self/stat", "x");
    system.write("proc/12abc/stat", "x");
    system.write("proc/99999999999999999999999/stat", "x");
    proc::Reader reader(system.places());
    EXPECT_EQ(reader.read().processes.size(), 3U);
}

TEST(Reader, ListsTheProcessesAnewEachTime) {
    FakeSystem system;
    test::add_three_processes(system);
    proc::Reader reader(system.places());
    EXPECT_EQ(reader.read().processes.size(), 3U);
    system.remove_process(10);
    FakeProcess added;
    added.number = 4194304;
    system.add(added);
    const auto reading = reader.read();
    EXPECT_EQ(reading.processes.size(), 3U);
    EXPECT_FALSE(find(reading, 10));
    EXPECT_TRUE(find(reading, 4194304));
}

TEST(Reader, UnknownUsersKeepTheirNumber) {
    FakeSystem system;
    FakeProcess process;
    process.user = 7005;
    system.add(process);
    proc::Reader reader(system.places());
    model::Sampler sampler({});
    EXPECT_EQ(sampler.next(reader.read()).processes[0].user, "7005");
    EXPECT_EQ(reader.users().number_of("anna"), 1000U);
    EXPECT_EQ(reader.users().number_of("7005"), 7005U);
    EXPECT_FALSE(reader.users().number_of("nobody-here"));
}

TEST(Reader, AVeryLongCommandLineIsLimited) {
    FakeSystem system;
    FakeProcess process;
    process.arguments = {"x", std::string(1000000, 'y')};
    system.add(process);
    proc::Reader reader(system.places());
    const auto reading = reader.read();
    EXPECT_LE(reading.processes[0].arguments[1].size(), 256U * 1024);
}

TEST(Reader, FilesThatMayNotBeReadLeaveOnlyTheirFieldsEmpty) {
    FakeSystem system;
    test::add_three_processes(system);
    chmod(system.path("proc/10/cmdline").c_str(), 0);
    chmod(system.path("proc/20/stat").c_str(), 0);
    chmod(system.path("proc/30").c_str(), 0);
    const bool was_root = geteuid() == 0;
    if (was_root) {
        // Root may read everything, so the files are read as somebody else.
        constexpr uid_t somebody = 65534;
        chmod(system.path().c_str(), 0755);
        if (seteuid(somebody) != 0) GTEST_SKIP() << "root may read everything and cannot be anybody else here";
        if (faccessat(AT_FDCWD, system.path("proc").c_str(), R_OK | X_OK, AT_EACCESS) != 0) {
            ASSERT_EQ(seteuid(0), 0);
            GTEST_SKIP() << "the directory for temporary files is closed for others";
        }
    }
    proc::Reader reader(system.places());
    model::Sampler sampler({});
    const auto snapshot = sampler.next(reader.read());
    if (was_root) {
        ASSERT_EQ(seteuid(0), 0);
    }
    ASSERT_EQ(snapshot.processes.size(), 3U);
    for (const auto& process : snapshot.processes) {
        if (process.identity.number == 10) {
            EXPECT_EQ(process.command, "[editor]");
        }
        if (process.identity.number == 20) {
            EXPECT_FALSE(process.state);
        }
        if (process.identity.number == 30) {
            EXPECT_EQ(process.command, "-");
        }
    }
    chmod(system.path("proc/30").c_str(), 0755);
}

TEST(Reader, FindsTheSmallestLimitOfAContainer) {
    FakeSystem system;
    system.write("proc/self/cgroup", "0::/outer/inner\n");
    system.write("cgroup/outer/cpu.max", "200000 100000\n");
    system.write("cgroup/outer/memory.max", "1073741824\n");
    system.write("cgroup/outer/memory.current", "536870912\n");
    system.write("cgroup/outer/inner/cpu.max", "max 100000\n");
    system.write("cgroup/outer/inner/memory.max", "max\n");
    proc::Reader reader(system.places());
    const auto limits = reader.read().limits;
    EXPECT_DOUBLE_EQ(limits.cores.value(), 2);
    EXPECT_EQ(limits.memory, 1073741824U);
    EXPECT_EQ(limits.memory_used, 536870912U);

    system.write("proc/self/cgroup", "0::/../../etc\n");
    EXPECT_FALSE(reader.read().limits.memory);

    system.write("proc/self/cgroup", "0::/outer\n");
    proc::Places without = system.places();
    without.cgroup.clear();
    EXPECT_FALSE(proc::Reader(without).read().limits.memory) << "a saved state says nothing about limits";
}

TEST(Reader, UsesNoFileHandlesUp) {
    FakeSystem system;
    test::add_three_processes(system);
    proc::Reader reader(system.places());
    const auto next_handle = [] {
        const int handle = dup(0);
        close(handle);
        return handle;
    };
    reader.read();
    const int before = next_handle();
    for (int round = 0; round < 200; ++round) reader.read();
    EXPECT_EQ(next_handle(), before);
}

}  // namespace
