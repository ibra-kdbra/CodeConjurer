// A directory that looks like /proc, /etc and the cgroup file system of a small computer, with content from the test.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "proc/reader.hpp"

namespace test {

struct FakeProcess {
    int number = 1;
    std::string name = "init";
    char state = 'S';
    int parent = 1;
    std::uint64_t user_ticks = 0;
    std::uint64_t system_ticks = 0;
    std::uint64_t start_ticks = 100;
    std::uint64_t resident_kilobytes = 4096;
    std::optional<unsigned> user = 0;
    std::vector<std::string> arguments = {"/sbin/init"};
};

class FakeSystem {
public:
    FakeSystem();  // four cores, 8 GiB of memory, up for 1000 s, no process
    ~FakeSystem();
    FakeSystem(const FakeSystem&) = delete;
    FakeSystem& operator=(const FakeSystem&) = delete;

    void write(const std::string& path, const std::string& content);
    void remove(const std::string& path);
    void add(const FakeProcess& process);
    void remove_process(int number) { remove("proc/" + std::to_string(number)); }
    void set_processors(std::uint64_t busy, std::uint64_t idle, int cores = 4);

    std::string path(const std::string& name = {}) const { return root_ + "/" + name; }
    proc::Places places() const { return {path("proc"), path("etc"), path("cgroup")}; }

private:
    std::string root_;
};

std::string stat_line(const FakeProcess& process);
std::string status_text(const FakeProcess& process);

// Three processes of two users, as many tests need them: 10 anna editor, 20 root server, 30 anna "my tool".
void add_three_processes(FakeSystem& system);

}  // namespace test
