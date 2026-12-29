#include "core/store.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <utility>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/lines.hpp"

namespace marble {
namespace {

constexpr std::size_t largestFile = 1024 * 1024;
constexpr const char* versionKey = "marblemarcher";
constexpr int fileVersion = 1;
constexpr const char* recordsFile = "records.txt";
constexpr const char* settingsFile = "settings.txt";

class Descriptor {
public:
    explicit Descriptor(int number) : number_(number) {}
    ~Descriptor() {
        if (number_ >= 0) ::close(number_);
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    int get() const { return number_; }
    int release() { return std::exchange(number_, -1); }

private:
    int number_;
};

// Holds the lock file as long as it lives. Waits at most two seconds for another program.
class FolderLock {
public:
    explicit FolderLock(const std::string& folder)
        : file_(::open((folder + "/lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644)) {
        for (int i = 0; file_.get() >= 0 && i < 200; ++i) {
            if (::flock(file_.get(), LOCK_EX | LOCK_NB) == 0) {
                held_ = true;
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    bool held() const { return held_; }

private:
    Descriptor file_;
    bool held_ = false;
};

bool makeFolders(const std::string& path) {
    for (std::size_t end = path.find('/', 1);; end = path.find('/', end + 1)) {
        const std::string part = path.substr(0, end);
        if (::mkdir(part.c_str(), 0755) != 0 && errno != EEXIST) {
            return false;
        }
        if (end == std::string::npos) {
            return true;
        }
    }
}

std::string why(const std::string& what) { return what + ": " + std::strerror(errno); }

const std::string* valueOf(const std::vector<std::pair<std::string, std::string>>& lines, const std::string& key) {
    for (const auto& line : lines) {
        if (line.first == key) return &line.second;
    }
    return nullptr;
}

void setValue(std::vector<std::pair<std::string, std::string>>& lines, const std::string& key, const std::string& value) {
    for (auto& line : lines) {
        if (line.first == key) {
            line.second = value;
            return;
        }
    }
    lines.emplace_back(key, value);
}

std::string recordKey(int number, const char* part) { return "level." + std::to_string(number) + "." + part; }

std::string runName(int number) { return "best-run-" + std::to_string(number) + ".replay"; }

}  // namespace

std::string usualDataFolder() {
    // The base directory specification: a relative path in XDG_DATA_HOME is to be ignored.
    const char* data = std::getenv("XDG_DATA_HOME");
    if (data != nullptr && data[0] == '/') {
        return std::string(data) + "/marblemarcher";
    }
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] == '/') {
        return std::string(home) + "/.local/share/marblemarcher";
    }
    return "";
}

std::string replaceFile(const std::string& path, const std::string& text) {
    const std::string fresh = path + ".new-" + std::to_string(::getpid());
    Descriptor file(::open(fresh.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644));
    if (file.get() < 0) {
        return why("cannot write '" + fresh + "'");
    }
    const auto fail = [&] {
        const std::string reason = why("cannot write '" + path + "'");
        ::unlink(fresh.c_str());
        return reason;
    };
    for (std::size_t done = 0; done < text.size();) {
        const ssize_t wrote = ::write(file.get(), text.data() + done, text.size() - done);
        if (wrote < 0 && errno == EINTR) {
            continue;
        }
        if (wrote <= 0) {
            return fail();
        }
        done += static_cast<std::size_t>(wrote);
    }
    if (::fsync(file.get()) != 0 || ::close(file.release()) != 0 || ::rename(fresh.c_str(), path.c_str()) != 0) {
        return fail();
    }
    // The new name is safe only when the folder has been written, too.
    const std::string folder = path.substr(0, path.find_last_of('/') + 1);
    const Descriptor directory(::open(folder.empty() ? "." : folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (directory.get() >= 0) {
        ::fsync(directory.get());
    }
    return "";
}

Store::Store(std::string folder, Access access) : folder_(std::move(folder)), access_(access) {
    if (folder_.empty()) {
        return;
    }
    while (folder_.size() > 1 && folder_.back() == '/') {
        folder_.pop_back();
    }
    if (access_ == Access::readOnly) {
        takeRecords(load(recordsFile).lines);
        takeSettings(load(settingsFile).lines);
        return;
    }
    if (!makeFolders(folder_)) {
        messages_.push_back(why("Nothing will be saved. Cannot create '" + folder_ + "'"));
        folder_.clear();
        return;
    }
    const FolderLock lock(folder_);
    if (!lock.held()) {
        messages_.push_back("Nothing will be saved. Cannot lock '" + folder_ + "'.");
    }
    takeRecords(load(recordsFile).lines);
    takeSettings(load(settingsFile).lines);
    if (!lock.held()) {
        folder_.clear();
    }
}

std::vector<std::string> Store::takeMessages() { return std::exchange(messages_, {}); }

// Reads a file while the lock is held. A damaged file gets another name.
Store::File Store::load(const std::string& name) {
    File file;
    if (::access(path(name).c_str(), F_OK) != 0) {
        return file;
    }
    std::string text;
    std::optional<std::string> unread;
    try {
        text = readWholeFile(path(name), largestFile);
    } catch (const TextError& problem) {
        unread = problem.what();
        if (::access(path(name).c_str(), R_OK) != 0) {  // not damaged, only not for us
            messages_.push_back(problem.what());
            file.readable = false;
            return file;
        }
    }
    try {
        if (unread) {
            struct stat facts {};
            const bool large = ::stat(path(name).c_str(), &facts) == 0 && S_ISREG(facts.st_mode) &&
                               static_cast<std::size_t>(facts.st_size) > largestFile;
            throw TextError(0, large ? "too large: more than " + std::to_string(largestFile) + " bytes" : *unread);
        }
        int number = 0;
        for (const std::string_view raw : textLines(text)) {
            if (const auto line = readKeyLine(raw, ++number)) {
                file.lines.emplace_back(line->key, line->value);
            }
        }
        const auto version = file.lines.empty() || file.lines[0].first != versionKey
                                 ? std::nullopt
                                 : readWhole(file.lines[0].second);
        if (!version || *version < 1) {
            throw TextError(1, std::string("expected '") + versionKey + " = " + std::to_string(fileVersion) + "'");
        }
        if (*version > fileVersion) {
            messages_.push_back("'" + name + "' was written by a newer version of the game. Nothing will be saved in it.");
            file.readable = false;
        }
        return file;
    } catch (const TextError& problem) {
        file.lines.clear();
        if (access_ == Access::readOnly) {
            messages_.push_back("'" + name + "' is damaged (" + problem.what() + ").");
            return file;
        }
        std::string kept;
        for (int i = 1; i < 1000; ++i) {
            kept = name + ".damaged-" + std::to_string(i);
            if (::access(path(kept).c_str(), F_OK) != 0) break;
        }
        if (::rename(path(name).c_str(), path(kept).c_str()) == 0) {
            messages_.push_back("'" + name + "' was damaged (" + problem.what() + "). It is kept as '" + kept + "'.");
        } else {
            messages_.push_back("'" + name + "' is damaged (" + problem.what() + ") and cannot be renamed.");
            file.readable = false;
        }
        return file;
    }
}

// Reads the file again, lets `change` alter the lines and writes it back, all under the lock.
// `saved` is called under the same lock if the file has been written.
template <typename Change, typename Saved>
void Store::update(const std::string& name, Change change, Saved saved) {
    if (!saving()) {
        return;
    }
    const FolderLock lock(folder_);
    if (!lock.held()) {
        messages_.push_back("Not saved: another program keeps '" + folder_ + "' locked.");
        return;
    }
    File file = load(name);
    if (!file.readable) {
        return;
    }
    setValue(file.lines, versionKey, std::to_string(fileVersion));
    change(file.lines);
    std::string text;
    for (const auto& [key, value] : file.lines) {
        text += key + " = " + value + "\n";
    }
    const std::string problem = replaceFile(path(name), text);
    if (!problem.empty()) {
        messages_.push_back("Not saved: " + problem);
        return;
    }
    saved();
}

void Store::takeRecords(const Lines& lines) {
    for (int number = 1; number <= 200; ++number) {
        const std::string* sum = valueOf(lines, recordKey(number, "sum"));
        const std::string* time = valueOf(lines, recordKey(number, "steps"));
        const auto steps = time != nullptr ? readWhole(*time) : std::nullopt;
        if (sum == nullptr || !steps || *steps < stepsPerSecond || *steps > longestRun) {
            continue;
        }
        const auto known = records_.find(number);
        if (known == records_.end() || (known->second.sum == *sum && known->second.steps > *steps)) {
            records_[number] = {*sum, *steps};
        }
    }
}

namespace {

// How the settings are written; one line for each of them.
template <typename Whole, typename Flag, typename Place>
void eachSetting(Whole whole, Flag flag, Place place) {
    whole("music", &Settings::music, 0, 100);
    whole("sounds", &Settings::sounds, 0, 100);
    whole("mouse", &Settings::mouse, 10, 400);
    flag("inverted", &Settings::inverted);
    flag("full_screen", &Settings::fullScreen);
    whole("picture", &Settings::picture, 0, 200);
    flag("frame_rate", &Settings::frameRate);
    flag("calm", &Settings::calm);
    for (const ActionInfo& info : actions()) {
        place(std::string("key.") + info.key, info.action);
    }
}

}  // namespace

void Store::takeSettings(const Lines& lines) {
    const auto read = [&](const std::string& key) {
        const std::string* value = valueOf(lines, key);
        return value != nullptr ? readWhole(*value) : std::nullopt;
    };
    eachSetting(
        [&](const char* key, int Settings::* item, int low, int high) {
            if (const auto value = read(key)) {
                settings_.*item = static_cast<int>(std::clamp<std::int64_t>(*value, low, high));
            }
        },
        [&](const char* key, bool Settings::* item) {
            if (const auto value = read(key)) settings_.*item = *value != 0;
        },
        [&](const std::string& key, Action action) {
            const std::string* value = valueOf(lines, key);
            if (value == nullptr) return;
            const std::size_t gap = std::min(value->find(' '), value->size());
            const auto first = readWhole(trimmedText(std::string_view(*value).substr(0, gap)));
            const auto second = readWhole(trimmedText(std::string_view(*value).substr(gap)));
            const auto good = [](const auto& p) { return p && *p >= 0 && *p <= place::last; };
            if (good(first) && *first > 0 && good(second)) {
                settings_.keys.set(action, static_cast<int>(*first), static_cast<int>(*second));
            }
        });
    if (settings_.picture != 0) {
        settings_.picture = std::max(settings_.picture, 25);
    }
}

void Store::setSettings(const Settings& settings) {
    if (settings == settings_) {
        return;
    }
    settings_ = settings;
    update(settingsFile, [&](Lines& lines) {
        eachSetting([&](const char* key, int Settings::* item, int, int) { setValue(lines, key, std::to_string(settings.*item)); },
                    [&](const char* key, bool Settings::* item) { setValue(lines, key, settings.*item ? "1" : "0"); },
                    [&](const std::string& key, Action action) {
                        setValue(lines, key, std::to_string(settings.keys.place(action, 0)) + " " +
                                                 std::to_string(settings.keys.place(action, 1)));
                    });
    }, [] {});
}

std::optional<std::int64_t> Store::best(int number, const Level& level) const {
    const auto found = records_.find(number);
    if (found == records_.end() || found->second.sum != level.sum) {
        return std::nullopt;
    }
    return found->second.steps;
}

bool Store::finished(int number, const Level& level, std::int64_t steps, const Replay& run) {
    if (steps < stepsPerSecond || steps > longestRun) {
        return false;
    }
    const auto before = best(number, level);
    if (before && *before <= steps) {
        return false;
    }
    records_[number] = {level.sum, steps};
    bool stillBest = true;
    const auto change = [&](Lines& lines) {
        // Everything this game knows goes into the file, in case that somebody has removed or damaged it. Another game
        // may have been faster in the meantime.
        for (auto& [n, record] : records_) {
            const std::string* sum = valueOf(lines, recordKey(n, "sum"));
            const std::string* time = valueOf(lines, recordKey(n, "steps"));
            const auto other = sum != nullptr && time != nullptr ? readWhole(*time) : std::nullopt;
            const bool usable = other && *other >= stepsPerSecond && *other <= longestRun;
            if (usable && *sum == record.sum && *other <= record.steps) {
                stillBest = stillBest && n != number;
                record.steps = *other;
            } else if (!usable || *sum == record.sum || n == number) {
                setValue(lines, recordKey(n, "sum"), record.sum);
                setValue(lines, recordKey(n, "steps"), std::to_string(record.steps));
            }
        }
    };
    // The run is written before the lock is given up, or a slower game could put its own over it.
    update(recordsFile, change, [&] {
        if (stillBest && run.length() > 0) {
            const std::string problem = replaceFile(path(runName(number)), run.text());
            if (!problem.empty()) {
                messages_.push_back("The run is not kept: " + problem);
            }
        }
    });
    return true;
}

std::optional<Replay> Store::bestRun(int number, const Level& level) const {
    if (folder_.empty() || ::access(path(runName(number)).c_str(), R_OK) != 0) {
        return std::nullopt;
    }
    try {
        Replay replay = Replay::readFile(path(runName(number)));
        if (replay.levelSum == level.sum) return replay;
    } catch (const TextError&) {
        // A damaged run is as good as none; the record itself is kept in another file.
    }
    return std::nullopt;
}

bool Store::unlocked(int number, const std::vector<Level>& levels) const {
    const auto done = [&](int n) {
        return n >= 1 && n <= static_cast<int>(levels.size()) && best(n, levels[static_cast<std::size_t>(n - 1)]).has_value();
    };
    return number == 1 || done(number) || done(number - 1);
}

bool Store::allFinished(const std::vector<Level>& levels) const {
    for (std::size_t i = 0; i < levels.size(); ++i) {
        if (!best(static_cast<int>(i) + 1, levels[i])) return false;
    }
    return !levels.empty();
}

}  // namespace marble
