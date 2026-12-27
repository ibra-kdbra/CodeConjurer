#include "support/fake_system.hpp"

#include <stdlib.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace test {

namespace fs = std::filesystem;

FakeSystem::FakeSystem() {
    std::string pattern = (fs::temp_directory_path() / "monitor-test-XXXXXX").string();
    if (!mkdtemp(pattern.data())) throw std::runtime_error("cannot create a temporary directory");
    root_ = pattern;
    write("proc/uptime", "1000.00 3000.00\n");
    write("proc/loadavg", "1.20 0.80 0.50 2/180 4711\n");
    write("proc/meminfo",
          "MemTotal:        8388608 kB\nMemFree:          524288 kB\nMemAvailable:    6291456 kB\n"
          "Buffers:          100000 kB\nCached:          5000000 kB\nSwapTotal:       2097152 kB\n"
          "SwapFree:        1048576 kB\n");
    write("proc/sys/kernel/hostname", "box\n");
    write("proc/sys/kernel/osrelease", "6.8.0-31-generic\n");
    write("etc/os-release", "NAME='Tiny Linux'\nVERSION=\"3 \\\"Pine\\\"\"\nID=tiny\n");
    write("etc/passwd", "root:x:0:0:root:/root:/bin/sh\nanna:x:1000:1000:Anna:/home/anna:/bin/sh\n");
    set_processors(1000, 9000);
}

FakeSystem::~FakeSystem() {
    std::error_code ignored;
    fs::remove_all(root_, ignored);
}

void FakeSystem::write(const std::string& path, const std::string& content) {
    const fs::path target = this->path(path);
    fs::create_directories(target.parent_path());
    // The new content appears at once, so a program that reads at the same moment sees the old or the new one.
    const fs::path temporary = target.string() + "~";
    std::ofstream(temporary, std::ios::binary) << content;
    fs::rename(temporary, target);
}

void FakeSystem::remove(const std::string& path) { fs::remove_all(this->path(path)); }

std::string stat_line(const FakeProcess& process) {
    const auto number = [](std::uint64_t value) { return " " + std::to_string(value); };
    // Fields 5 to 13 and 16 to 21 play no role for the monitor.
    return std::to_string(process.number) + " (" + process.name + ") " + process.state + number(process.parent) +
           " 1 1 0 -1 4194304 17 0 0 0" + number(process.user_ticks) + number(process.system_ticks) + " 0 0 20 0 1 0" +
           number(process.start_ticks) + " 999999999999" + number(process.resident_kilobytes / 4) + " 18446744073709551615 0 0\n";
}

std::string status_text(const FakeProcess& process) {
    std::string text = "Name:\t" + process.name + "\nState:\t" + process.state + "\nPid:\t" + std::to_string(process.number) + "\n";
    if (process.user) {
        const std::string user = std::to_string(*process.user);
        text += "Uid:\t77\t" + user + "\t" + user + "\t" + user + "\n";
    }
    return text + "VmSize:\t51200000 kB\nVmRSS:\t" + std::to_string(process.resident_kilobytes) + " kB\nThreads:\t1\n";
}

void FakeSystem::add(const FakeProcess& process) {
    const std::string directory = "proc/" + std::to_string(process.number) + "/";
    std::string cmdline;
    for (const std::string& argument : process.arguments) cmdline += argument + '\0';
    write(directory + "cmdline", cmdline);
    write(directory + "status", status_text(process));
    write(directory + "stat", stat_line(process));
}

void FakeSystem::set_processors(std::uint64_t busy, std::uint64_t idle, int cores) {
    std::string text;
    const auto line = [&](const std::string& name, std::uint64_t factor) {
        text += name + " " + std::to_string(busy * factor) + " 0 0 " + std::to_string(idle * factor) + " 0 0 0 0 0 0\n";
    };
    line("cpu ", static_cast<std::uint64_t>(cores));
    for (int core = 0; core < cores; ++core) line("cpu" + std::to_string(core), 1);
    write("proc/stat", text + "intr 1 2 3\nctxt 12345\nbtime 1700000000\nprocesses 351426\nprocs_running 2\n");
}

void add_three_processes(FakeSystem& system) {
    FakeProcess editor;
    editor.number = 10;
    editor.name = "editor";
    editor.user = 1000;
    editor.resident_kilobytes = 30 * 1024;
    editor.arguments = {"/usr/bin/editor", "notes.txt"};
    system.add(editor);

    FakeProcess server;
    server.number = 20;
    server.name = "server";
    server.state = 'R';
    server.user_ticks = 1200;
    server.system_ticks = 340;
    server.resident_kilobytes = 20 * 1024;
    server.arguments = {"/usr/sbin/server", "-D"};
    system.add(server);

    FakeProcess tool;
    tool.number = 30;
    tool.name = "my tool";
    tool.user = 1000;
    tool.start_ticks = 90000;
    tool.resident_kilobytes = 7 * 1024;
    tool.arguments = {"my tool", "--name", "two words"};
    system.add(tool);
}

}  // namespace test
