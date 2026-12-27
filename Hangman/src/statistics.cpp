#include "statistics.h"

#include "unicode.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <thread>
#include <tuple>
#include <utility>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hangman {
namespace {

constexpr std::string_view kTitle = "hangman statistics 1";
constexpr std::size_t kOpenWords = 500;
constexpr std::size_t kFileBytes = 256 * 1024;

// Directories of the XDG base directory specification have to be absolute, others are to be ignored.
std::string baseDirectory(const char* variable, const char* belowHome) {
    const char* value = std::getenv(variable);
    if (value != nullptr && value[0] == '/') {
        return value;
    }
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] == '/') {
        return std::string(home) + belowHome;
    }
    return {};
}

std::optional<std::uint64_t> number(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
    }
    return value;
}

void addWithoutOverflow(std::uint64_t& sum, std::uint64_t amount) {
    sum = sum > std::numeric_limits<std::uint64_t>::max() - amount ? std::numeric_limits<std::uint64_t>::max()
                                                                  : sum + amount;
}

class Descriptor {
public:
    explicit Descriptor(int fd) : fd_(fd) {}
    ~Descriptor() { closeNow(); }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    int get() const { return fd_; }
    bool closeNow() {
        const int fd = std::exchange(fd_, -1);
        return fd < 0 || close(fd) == 0;
    }

private:
    int fd_;
};

// Holds a lock on the directory while a round is added, so that two games do not overwrite each other's result.
// After `longestWait` the caller has to go on without the lock.
class DirectoryLock {
public:
    DirectoryLock(const std::string& directory, std::chrono::milliseconds longestWait)
        : descriptor_(open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)) {
        const auto end = std::chrono::steady_clock::now() + longestWait;
        while (descriptor_.get() >= 0) {
            isHeld_ = flock(descriptor_.get(), LOCK_EX | LOCK_NB) == 0;
            if (isHeld_ || errno != EWOULDBLOCK || std::chrono::steady_clock::now() >= end) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    bool isHeld() const { return isHeld_; }

private:
    Descriptor descriptor_; // closing it releases the lock
    bool isHeld_ = false;
};

bool makeDirectories(const std::string& path) {
    for (std::size_t slash = path.find('/', 1);; slash = path.find('/', slash + 1)) {
        const std::string part = path.substr(0, slash);
        if (mkdir(part.c_str(), 0700) != 0 && errno != EEXIST) {
            return false;
        }
        if (slash == std::string::npos) {
            return true;
        }
    }
}

bool writeAll(int fd, std::string_view text) {
    while (!text.empty()) {
        const ssize_t count = write(fd, text.data(), text.size());
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            return false;
        }
        text.remove_prefix(static_cast<std::size_t>(count));
    }
    return true;
}

} // namespace

void Statistics::add(const std::string& word, bool isWon, int roundPoints) {
    openWords.erase(std::remove(openWords.begin(), openWords.end(), word), openWords.end());
    if (isWon) {
        addWithoutOverflow(won, 1);
        addWithoutOverflow(series, 1);
        bestSeries = std::max(bestSeries, series);
        addWithoutOverflow(points, static_cast<std::uint64_t>(std::max(roundPoints, 0)));
        return;
    }
    addWithoutOverflow(lost, 1);
    series = 0;
    openWords.push_back(word);
    if (openWords.size() > kOpenWords) {
        openWords.erase(openWords.begin());
    }
}

std::string Statistics::toText() const {
    std::string text(kTitle);
    const auto line = [&text](const char* name, std::uint64_t value) {
        text += std::string("\n") + name + ' ' + std::to_string(value);
    };
    line("won", won);
    line("lost", lost);
    line("series", series);
    line("best", bestSeries);
    line("points", points);
    for (const std::string& word : openWords) {
        text += "\nopen " + word;
    }
    // The last line shows that nothing is missing.
    text += "\nend\n";
    return text;
}

std::optional<Statistics> Statistics::fromText(std::string_view text) {
    std::vector<std::string_view> lines;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        lines.push_back(text.substr(0, end));
        text.remove_prefix(end + 1);
    }
    Statistics result;
    const std::pair<std::string_view, std::uint64_t*> numbers[] = {
        {"won ", &result.won},          {"lost ", &result.lost},     {"series ", &result.series},
        {"best ", &result.bestSeries},  {"points ", &result.points},
    };
    if (lines.size() < std::size(numbers) + 2 || lines.front() != kTitle || lines.back() != "end") {
        return std::nullopt;
    }
    std::size_t at = 1;
    for (const auto& [name, target] : numbers) {
        const std::string_view line = lines[at++];
        const auto value = line.substr(0, name.size()) == name ? number(line.substr(name.size())) : std::nullopt;
        if (!value) {
            return std::nullopt;
        }
        *target = *value;
    }
    if (result.series > result.bestSeries || result.bestSeries > result.won) {
        return std::nullopt;
    }
    for (; at + 1 < lines.size(); ++at) {
        constexpr std::string_view kOpen = "open ";
        const std::string_view line = lines[at];
        const std::string_view word = line.substr(0, kOpen.size()) == kOpen ? line.substr(kOpen.size()) : "";
        if (word.empty() || result.openWords.size() == kOpenWords || !decodeUtf8(word)) {
            return std::nullopt;
        }
        result.openWords.emplace_back(word);
    }
    return result;
}

bool operator==(const Statistics& a, const Statistics& b) {
    return std::tie(a.won, a.lost, a.series, a.bestSeries, a.points, a.openWords) ==
           std::tie(b.won, b.lost, b.series, b.bestSeries, b.points, b.openWords);
}

std::string statisticsDirectory() {
    const std::string base = baseDirectory("XDG_DATA_HOME", "/.local/share");
    return base.empty() ? base : base + "/hangman";
}

std::string personalWordList() {
    const std::string base = baseDirectory("XDG_CONFIG_HOME", "/.config");
    return base.empty() ? base : base + "/hangman/words.csv";
}

StatisticsFile::StatisticsFile(std::string directory, std::chrono::milliseconds longestWait)
    : directory_(std::move(directory)), longestWait_(longestWait) {
    if (!directory_.empty()) {
        load("counting starts again");
    }
}

void StatisticsFile::giveUpSaving(const std::string& what) {
    messages_.push_back(printable(path()) + ": " + what + "; the statistics are not saved");
    directory_.clear();
    failed_ = true;
}

void StatisticsFile::load(const char* afterDamage) {
    const Descriptor file(open(path().c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
    if (file.get() < 0) {
        if (errno != ENOENT && errno != ENOTDIR) {
            giveUpSaving(std::strerror(errno));
        }
        return;
    }
    std::string text(kFileBytes + 1, '\0');
    std::size_t length = 0;
    while (length < text.size()) {
        const ssize_t count = read(file.get(), &text[length], text.size() - length);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count < 0) {
            giveUpSaving(std::strerror(errno));
            return;
        }
        if (count == 0) {
            break;
        }
        length += static_cast<std::size_t>(count);
    }
    text.resize(length);

    const auto parsed = length <= kFileBytes ? Statistics::fromText(text) : std::nullopt;
    if (parsed) {
        statistics_ = *parsed;
        return;
    }
    std::string aside;
    for (int i = 1; i <= 1000; ++i) {
        aside = path() + ".damaged-" + std::to_string(i);
        struct stat existing {};
        if (lstat(aside.c_str(), &existing) != 0) {
            break;
        }
    }
    if (std::rename(path().c_str(), aside.c_str()) != 0) {
        giveUpSaving(std::string("damaged, and cannot be renamed: ") + std::strerror(errno));
        return;
    }
    messages_.push_back(printable(path()) + ": damaged, renamed to " + printable(aside) + "; " + afterDamage);
}

bool StatisticsFile::save(bool isLocked) {
    // One name is enough for all games that hold the lock, and what a killed game leaves behind is used again.
    const std::string fresh = path() + (isLocked ? ".new" : ".new-" + std::to_string(getpid()));
    Descriptor file(open(fresh.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
    if (file.get() < 0) {
        return false;
    }
    const bool written = writeAll(file.get(), statistics_.toText()) && fsync(file.get()) == 0 && file.closeNow() &&
                         std::rename(fresh.c_str(), path().c_str()) == 0;
    if (!written) {
        const int reason = errno;
        unlink(fresh.c_str());
        errno = reason;
    }
    return written;
}

void StatisticsFile::record(const std::string& word, bool isWon, int roundPoints) {
    if (directory_.empty()) {
        statistics_.add(word, isWon, roundPoints);
        return;
    }
    if (!makeDirectories(directory_)) {
        giveUpSaving(std::strerror(errno));
        statistics_.add(word, isWon, roundPoints);
        return;
    }
    const DirectoryLock lock(directory_, longestWait_);
    load("counting goes on from the last known state");
    statistics_.add(word, isWon, roundPoints);
    if (!directory_.empty() && !save(lock.isHeld())) {
        giveUpSaving(std::strerror(errno));
    }
}

std::vector<std::string> StatisticsFile::takeMessages() {
    return std::exchange(messages_, {});
}

} // namespace hangman
