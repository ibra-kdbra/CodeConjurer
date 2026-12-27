#include "proc/reader.hpp"

#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <system_error>

namespace proc {
namespace {

// Limits for files that are larger than expected. A command line may be long; everything else is small.
constexpr std::size_t largest_system_file = 4 * 1024 * 1024;  // /proc/stat of a computer with very many interrupts
constexpr std::size_t largest_process_file = 64 * 1024;
constexpr std::size_t longest_command_line = 256 * 1024;

class Descriptor {
public:
    explicit Descriptor(int number) : number_(number) {}
    ~Descriptor() {
        if (number_ >= 0) close(number_);
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    int get() const { return number_; }

private:
    int number_;
};

// Reads a file into `content` and returns the error number, 0 if all is well.
int read_file(int directory, const char* path, std::string& content, std::size_t limit) {
    content.clear();
    const Descriptor file(openat(directory, path, O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK));
    if (file.get() < 0) return errno;
    char chunk[16384];
    while (content.size() < limit) {
        const ssize_t count = ::read(file.get(), chunk, std::min(sizeof chunk, limit - content.size()));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) {
            const int error = errno;
            content.clear();
            return error;
        }
        if (count == 0) break;
        content.append(chunk, static_cast<std::size_t>(count));
    }
    return 0;
}

std::string read_system_file(const std::string& path) {
    std::string content;
    read_file(AT_FDCWD, path.c_str(), content, largest_system_file);
    return content;
}

std::string first_line(const std::string& content) { return content.substr(0, content.find('\n')); }

std::uint64_t page_size() {
    const long size = sysconf(_SC_PAGESIZE);
    return size > 0 ? static_cast<std::uint64_t>(size) : 4096;
}

}  // namespace

UserNames::UserNames() = default;
UserNames::UserNames(std::map<std::uint32_t, std::string> users) : list_(std::move(users)) {}

std::string UserNames::name_of(std::uint32_t user, TimePoint now) {
    if (list_) {
        const auto found = list_->find(user);
        return found == list_->end() ? std::string() : found->second;
    }
    constexpr auto lifetime = std::chrono::minutes(5);
    const auto known = answers_.find(user);
    if (known != answers_.end() && now < known->second.until) return known->second.name;

    std::string name;
    std::vector<char> buffer(1024);
    passwd entry{};
    passwd* result = nullptr;
    int error = 0;
    while ((error = getpwuid_r(user, &entry, buffer.data(), buffer.size(), &result)) == ERANGE &&
           buffer.size() < 1024 * 1024) {
        buffer.resize(buffer.size() * 2);
    }
    if (error == 0 && result) name = result->pw_name;
    answers_[user] = {name, now + lifetime};
    return name;
}

std::optional<std::uint32_t> UserNames::number_of(const std::string& name) const {
    if (list_) {
        for (const auto& [number, user] : *list_) {
            if (user == name) return number;
        }
    } else if (const passwd* entry = getpwnam(name.c_str())) {
        return entry->pw_uid;
    }
    const auto number = parse_number(name);
    if (number && *number <= std::numeric_limits<std::uint32_t>::max()) return static_cast<std::uint32_t>(*number);
    return std::nullopt;
}

Reader::Reader(Places places, Clock clock)
    : places_(std::move(places)), clock_(std::move(clock)), page_size_(page_size()) {
    directory_.reset(opendir(places_.proc.c_str()));
    if (!directory_) throw std::system_error(errno, std::generic_category(), places_.proc);

    const bool own_etc = places_.etc == "/etc";
    if (!own_etc) users_ = UserNames(parse_users(read_system_file(places_.etc + "/passwd")));

    std::string release;
    const std::string etc_file = places_.etc + "/os-release";
    if (read_file(AT_FDCWD, etc_file.c_str(), release, largest_system_file) != 0 && own_etc) {
        release = read_system_file("/usr/lib/os-release");
    }
    system_name_ = parse_system_name(release);

    utsname names{};
    if (places_.is_live() && uname(&names) == 0) {
        host_ = names.nodename;
        kernel_ = names.release;
    } else {
        host_ = first_line(read_system_file(places_.proc + "/sys/kernel/hostname"));
        kernel_ = first_line(read_system_file(places_.proc + "/sys/kernel/osrelease"));
    }
}

SystemReading Reader::read() {
    SystemReading reading;
    reading.host = host_;
    reading.kernel = kernel_;
    reading.system_name = system_name_;
    reading.processors = parse_processors(read_system_file(places_.proc + "/stat"));
    reading.memory = parse_memory(read_system_file(places_.proc + "/meminfo"));
    reading.uptime = parse_uptime(read_system_file(places_.proc + "/uptime"));
    reading.load = parse_load(read_system_file(places_.proc + "/loadavg"));
    reading.limits = read_limits();

    rewinddir(directory_.get());
    errno = 0;
    while (const dirent* entry = readdir(directory_.get())) {
        const auto number = parse_number(entry->d_name);
        if (number && *number > 0) {
            if (auto process = read_process(entry->d_name, *number)) reading.processes.push_back(std::move(*process));
        }
        errno = 0;
    }
    if (errno != 0) throw std::system_error(errno, std::generic_category(), places_.proc);
    return reading;
}

std::optional<ProcessReading> Reader::read_process(const char* name, std::uint64_t number) {
    // The files are opened relative to the directory of the process. It stays the one of this process, even if the
    // process ends and its number is given to another one at this moment.
    const Descriptor directory(openat(dirfd(directory_.get()), name, O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (directory.get() < 0) {
        if (errno != EACCES && errno != EPERM && errno != EMFILE && errno != ENFILE) return std::nullopt;
        ProcessReading unreadable;
        unreadable.number = number;
        unreadable.time = clock_();
        return unreadable;
    }

    const auto has_ended = [](int error) { return error == ENOENT || error == ESRCH; };
    ProcessReading process;
    process.number = number;
    process.time = clock_();
    const int stat_error = read_file(directory.get(), "stat", buffer_, largest_process_file);
    if (has_ended(stat_error)) return std::nullopt;
    process.stat = parse_process_stat(buffer_);

    const int status_error = read_file(directory.get(), "status", buffer_, largest_process_file);
    const ProcessStatus status = parse_process_status(buffer_);
    const int arguments_error = read_file(directory.get(), "cmdline", buffer_, longest_command_line);
    process.arguments = parse_arguments(buffer_);
    if (has_ended(status_error) || has_ended(arguments_error)) {
        // Either these files do not exist here, or the process has ended after its first file was read.
        struct stat entry{};
        if (places_.is_live() || fstatat(directory.get(), "stat", &entry, 0) != 0) return std::nullopt;
    }

    process.user = status.effective_user;
    if (process.user) process.user_name = users_.name_of(*process.user, process.time);
    process.resident_bytes = status.resident_bytes;
    if (!process.resident_bytes && process.stat.resident_pages &&
        *process.stat.resident_pages <= std::numeric_limits<std::uint64_t>::max() / page_size_) {
        process.resident_bytes = *process.stat.resident_pages * page_size_;
    }
    return process;
}

ContainerLimits Reader::read_limits() const {
    ContainerLimits limits;
    if (places_.cgroup.empty()) return limits;
    const auto path = parse_cgroup_path(read_system_file(places_.proc + "/self/cgroup"));
    if (!path || path->find("/..") != std::string::npos) return limits;
    // A limit of any group above applies as well, so the smallest one counts.
    for (std::string group = *path;;) {
        while (!group.empty() && group.back() == '/') group.pop_back();
        const std::string directory = places_.cgroup + group + "/";
        const auto cores = parse_core_limit(read_system_file(directory + "cpu.max"));
        if (cores && (!limits.cores || *cores < *limits.cores)) limits.cores = cores;
        const auto memory = parse_byte_count(read_system_file(directory + "memory.max"));
        if (memory && (!limits.memory || *memory < *limits.memory)) {
            limits.memory = memory;
            limits.memory_used = parse_byte_count(read_system_file(directory + "memory.current"));
        }
        if (group.empty()) return limits;
        group.erase(group.rfind('/'));
    }
}

}  // namespace proc
