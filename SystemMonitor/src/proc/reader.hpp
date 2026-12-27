// Reads the state of a Linux system from its /proc directory, or from a copy of one.
#pragma once

#include <dirent.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "proc/formats.hpp"

namespace proc {

using TimePoint = std::chrono::steady_clock::time_point;
using Clock = std::function<TimePoint()>;

struct ProcessReading {
    TimePoint time;  // when the numbers of this process were read
    std::uint64_t number = 0;
    ProcessStat stat;
    std::optional<std::uint32_t> user;
    std::string user_name;  // empty if there is none
    std::optional<std::uint64_t> resident_bytes;
    std::vector<std::string> arguments;
};

struct ContainerLimits {
    std::optional<double> cores;
    std::optional<std::uint64_t> memory;
    std::optional<std::uint64_t> memory_used;
};

struct SystemReading {
    std::string host;  // empty if unknown, like the next one
    std::string kernel;
    std::string system_name;
    ProcessorTable processors;
    MemoryNumbers memory;
    std::optional<double> uptime;
    std::optional<std::array<double, 3>> load;
    ContainerLimits limits;
    std::vector<ProcessReading> processes;
};

struct Places {
    std::string proc = "/proc";
    std::string etc = "/etc";
    std::string cgroup = "/sys/fs/cgroup";  // empty: limits are not asked for

    // True if this is the running system and not a copy of a state.
    bool is_live() const { return proc == "/proc"; }
};

// Names for user numbers. The database of the system may be a server in the network, so an answer is kept for a while.
class UserNames {
public:
    // Asks the running system.
    UserNames();
    // Uses a list, for example from the passwd file of another system.
    explicit UserNames(std::map<std::uint32_t, std::string> users);

    std::string name_of(std::uint32_t user, TimePoint now);
    // The number for a name or for a number written in digits.
    std::optional<std::uint32_t> number_of(const std::string& name) const;

private:
    struct Answer {
        std::string name;
        TimePoint until;
    };
    std::optional<std::map<std::uint32_t, std::string>> list_;
    std::unordered_map<std::uint32_t, Answer> answers_;
};

class Reader {
public:
    // Throws std::system_error if the directory of processes cannot be opened.
    explicit Reader(Places places, Clock clock = [] { return std::chrono::steady_clock::now(); });

    // Reads everything. A process that ends in the meantime is left out. Throws std::system_error if the directory
    // cannot be listed any more; every other missing file leaves its values empty.
    SystemReading read();

    UserNames& users() { return users_; }
    const Places& places() const { return places_; }

private:
    std::optional<ProcessReading> read_process(const char* name, std::uint64_t number);
    ContainerLimits read_limits() const;

    struct CloseDirectory {
        void operator()(DIR* directory) const { closedir(directory); }
    };
    Places places_;
    Clock clock_;
    std::unique_ptr<DIR, CloseDirectory> directory_;
    UserNames users_;
    std::string host_;
    std::string kernel_;
    std::string system_name_;
    std::uint64_t page_size_;
    std::string buffer_;
};

}  // namespace proc
