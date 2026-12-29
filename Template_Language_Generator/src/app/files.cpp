#include "app/files.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <utility>

#include "app/signals.hpp"
#include "core/errors.hpp"
#include "core/text.hpp"

namespace cgen {

namespace {

constexpr std::size_t max_settings_size = 256 * 1024;
constexpr std::size_t max_directory_depth = 64;
constexpr std::size_t chunk_size = 64 * 1024;

// The reason of the last system call that failed.
std::string system_reason() { return std::strerror(errno); }

Descriptor open_below(int directory, const std::string& name, int flags, mode_t mode = 0) {
    int result = -1;
    do {
        result = openat(directory, name.c_str(), flags | O_CLOEXEC, mode);
    } while (result < 0 && errno == EINTR);
    return Descriptor(result);
}

enum class ReadResult { complete, too_large, failed };

ReadResult read_all(int descriptor, std::size_t limit, std::string& content) {
    char buffer[16384];
    for (;;) {
        const ssize_t count = read(descriptor, buffer, sizeof buffer);
        if (count == 0) {
            return ReadResult::complete;
        }
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN) {  // a pipe whose other end is not ready yet
                pollfd input{descriptor, POLLIN, 0};
                wait_for(&input, 1);
                continue;
            }
            return ReadResult::failed;
        }
        if (content.size() + static_cast<std::size_t>(count) > limit) {
            return ReadResult::too_large;
        }
        content.append(buffer, static_cast<std::size_t>(count));
    }
}

struct CloseDirectory {
    void operator()(DIR* directory) const { closedir(directory); }
};

// The names in a directory, sorted. Returns nothing if it cannot be read (see errno).
std::optional<std::vector<std::string>> list_directory(int directory) {
    Descriptor copy = open_below(directory, ".", O_RDONLY | O_DIRECTORY);
    if (!copy) {
        return std::nullopt;
    }
    const std::unique_ptr<DIR, CloseDirectory> stream(fdopendir(copy.get()));
    if (!stream) {
        return std::nullopt;
    }
    copy.release();  // closedir closes it
    std::vector<std::string> names;
    errno = 0;
    while (const dirent* entry = readdir(stream.get())) {
        const std::string name = entry->d_name;
        if (name != "." && name != "..") {
            names.push_back(name);
        }
        errno = 0;
    }
    if (errno != 0) {
        return std::nullopt;
    }
    std::sort(names.begin(), names.end());
    return names;
}

// Removes a file or a directory with its contents. Links are removed, not followed.
// Returns the path of the first thing that could not be removed.
std::optional<std::string> remove_tree(int parent, const std::string& name, std::size_t depth = 0) {
    if (unlinkat(parent, name.c_str(), 0) == 0 || errno == ENOENT) {
        return std::nullopt;
    }
    const Descriptor directory = open_below(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (!directory || depth > max_directory_depth) {
        return name;
    }
    const auto names = list_directory(directory.get());
    if (!names) {
        return name;
    }
    for (const std::string& child : *names) {
        if (const auto rest = remove_tree(directory.get(), child, depth + 1)) {
            return name + "/" + *rest;
        }
    }
    if (unlinkat(parent, name.c_str(), AT_REMOVEDIR) != 0) {
        return name;
    }
    return std::nullopt;
}

void report_remaining(const std::string& path) {
    std::fprintf(stderr, "cgen: %s cannot be removed and is left behind\n", printable(path).c_str());
}

class TemplateLoader {
public:
    explicit TemplateLoader(std::string root) : root_(std::move(root)) {}

    std::vector<TextFile> load() {
        const Descriptor directory = open_directory(root_);
        load_directory(directory.get(), "", 0);
        return std::move(files_);
    }

private:
    [[noreturn]] void fail(const std::string& path, const std::string& reason) const {
        throw Failure(printable(join_path(root_, path)) + ": " + reason);
    }

    void load_directory(int directory, const std::string& path, std::size_t depth) {
        check_signals();
        if (depth > max_template_depth) {
            fail(path, "more than " + std::to_string(max_template_depth) + " directories inside each other");
        }
        if (++directories_ > max_files) {
            fail(path, "the template set has more than " + std::to_string(max_files) + " directories");
        }
        const auto names = list_directory(directory);
        if (!names) {
            fail(path, "cannot be read: " + system_reason());
        }
        for (const std::string& name : *names) {
            const std::string entry = path.empty() ? name : path + "/" + name;
            if (entry == ".git") {
                continue;  // the set itself is under version control
            }
            struct stat info {};
            if (fstatat(directory, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
                fail(entry, "cannot be read: " + system_reason());
            }
            if (S_ISDIR(info.st_mode)) {
                const Descriptor child = open_below(directory, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
                if (!child) {
                    fail(entry, "cannot be read: " + system_reason());
                }
                load_directory(child.get(), entry, depth + 1);
            } else if (S_ISREG(info.st_mode)) {
                load_file(directory, name, entry);
            } else {
                fail(entry, S_ISLNK(info.st_mode) ? "a template cannot be a symbolic link"
                                                  : "a template must be a file");
            }
        }
    }

    void load_file(int directory, const std::string& name, const std::string& path) {
        if (files_.size() == max_files) {
            fail(path, "the template set has more than " + std::to_string(max_files) + " files");
        }
        const Descriptor file = open_below(directory, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
        TextFile result;
        result.path = path;
        const ReadResult outcome =
            file ? read_all(file.get(), max_file_size, result.content) : ReadResult::failed;
        if (outcome == ReadResult::failed) {
            fail(path, "cannot be read: " + system_reason());
        }
        if (outcome == ReadResult::too_large) {
            fail(path, "the template is larger than " + std::to_string(max_file_size) + " bytes");
        }
        total_size_ += result.content.size();
        if (total_size_ > max_total_size) {
            fail(path, "the template set is larger than " + std::to_string(max_total_size) + " bytes");
        }
        files_.push_back(std::move(result));
    }

    std::string root_;
    std::vector<TextFile> files_;
    std::size_t directories_ = 0;
    std::size_t total_size_ = 0;
};

}  // namespace

std::string join_path(const std::string& directory, const std::string& name) {
    if (name.empty()) {
        return directory;
    }
    if (directory.empty() || directory == ".") {
        return name;
    }
    return directory.back() == '/' ? directory + name : directory + "/" + name;
}

std::optional<std::string> read_settings_file(const std::string& path) {
    const Descriptor file = open_below(AT_FDCWD, path, O_RDONLY | O_NONBLOCK);
    if (!file && (errno == ENOENT || errno == ENOTDIR)) {
        return std::nullopt;
    }
    std::string content;
    const ReadResult outcome = file ? read_all(file.get(), max_settings_size, content) : ReadResult::failed;
    if (outcome == ReadResult::failed) {
        throw UsageError(printable(path) + ": cannot be read: " + system_reason());
    }
    if (outcome == ReadResult::too_large) {
        throw UsageError(printable(path) + ": is larger than " + std::to_string(max_settings_size) + " bytes");
    }
    return content;
}

std::vector<TextFile> load_templates(const std::string& directory) { return TemplateLoader(directory).load(); }

Descriptor open_directory(const std::string& path) {
    Descriptor directory = open_below(AT_FDCWD, path, O_RDONLY | O_DIRECTORY);
    if (!directory) {
        throw UsageError("the directory " + printable(path) + " cannot be opened: " + system_reason());
    }
    return directory;
}

PathState look_at(int parent, const std::string& name, const std::string& shown_path) {
    struct stat info {};
    if (fstatat(parent, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno == ENOENT) {
            return PathState::missing;
        }
        throw Failure(printable(shown_path) + ": " + system_reason());
    }
    if (!S_ISDIR(info.st_mode)) {
        return PathState::occupied;
    }
    const Descriptor directory = open_below(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    const auto names = directory ? list_directory(directory.get()) : std::nullopt;
    return names && names->empty() ? PathState::empty_directory : PathState::occupied;
}

Conflicts find_conflicts(int root, const std::vector<TextFile>& files) {
    Conflicts result;
    std::map<std::string, bool> directories;  // true if it exists
    std::set<std::string> blocked;
    for (const TextFile& file : files) {
        bool parent_exists = true;
        bool parent_blocked = false;
        for (std::size_t slash = file.path.find('/'); slash != std::string::npos && parent_exists && !parent_blocked;
             slash = file.path.find('/', slash + 1)) {
            const std::string directory = file.path.substr(0, slash);
            if (const auto known = directories.find(directory); known != directories.end()) {
                parent_exists = known->second;
                parent_blocked = blocked.count(directory) > 0;
                continue;
            }
            struct stat info {};
            parent_exists = fstatat(root, directory.c_str(), &info, AT_SYMLINK_NOFOLLOW) == 0;
            if (!parent_exists && errno != ENOENT) {
                throw Failure(printable(directory) + ": " + system_reason());
            }
            if (parent_exists && !S_ISDIR(info.st_mode)) {
                parent_blocked = true;
                blocked.insert(directory);
                result.others.push_back(directory);
            }
            directories[directory] = parent_exists;
        }
        if (!parent_exists || parent_blocked) {
            continue;
        }
        struct stat info {};
        if (fstatat(root, file.path.c_str(), &info, AT_SYMLINK_NOFOLLOW) == 0) {
            (S_ISDIR(info.st_mode) ? result.others : result.existing_files).push_back(file.path);
        } else if (errno != ENOENT) {
            throw Failure(printable(file.path) + ": " + system_reason());
        }
    }
    return result;
}

TreeWriter::~TreeWriter() {
    if (kept_) {
        return;
    }
    if (!extra_directory_.empty()) {
        if (const auto rest = remove_tree(root_, extra_directory_)) {
            report_remaining(join_path(shown_path_, *rest));
        }
    }
    for (auto entry = created_.rbegin(); entry != created_.rend(); ++entry) {
        struct stat info {};
        const bool exists = fstatat(root_, entry->path.c_str(), &info, AT_SYMLINK_NOFOLLOW) == 0;
        if (!exists || info.st_dev != entry->device || info.st_ino != entry->number) {
            continue;  // somebody else has removed or replaced it
        }
        if (unlinkat(root_, entry->path.c_str(), entry->is_directory ? AT_REMOVEDIR : 0) != 0) {
            report_remaining(join_path(shown_path_, entry->path));
        }
    }
}

void TreeWriter::remember(int parent, const std::string& name, const std::string& path, bool is_directory) {
    struct stat info {};
    if (fstatat(parent, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) == 0) {
        created_.push_back({path, is_directory, info.st_dev, info.st_ino});
    }
}

// Goes down one directory after the other and never through a symbolic link.
Descriptor TreeWriter::open_parent(const std::string& path) {
    Descriptor current = open_below(root_, ".", O_RDONLY | O_DIRECTORY);
    std::size_t begin = 0;
    for (std::size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', begin)) {
        const std::string name = path.substr(begin, slash - begin);
        const std::string directory = path.substr(0, slash);
        if (current && mkdirat(current.get(), name.c_str(), 0777) == 0) {
            remember(current.get(), name, directory, true);
        } else if (!current || errno != EEXIST) {
            throw Failure(printable(join_path(shown_path_, directory)) + ": cannot be created: " + system_reason());
        }
        current = open_below(current.get(), name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (!current) {
            throw Failure(printable(join_path(shown_path_, directory)) + ": is not a directory: " + system_reason());
        }
        begin = slash + 1;
    }
    if (!current) {
        throw Failure(printable(shown_path_) + ": " + system_reason());
    }
    return current;
}

void TreeWriter::write_file(const TextFile& file) {
    const Descriptor parent = open_parent(file.path);
    const std::size_t slash = file.path.rfind('/');
    const std::string name = slash == std::string::npos ? file.path : file.path.substr(slash + 1);
    const auto fail = [&](const std::string& what) {
        throw Failure(printable(join_path(shown_path_, file.path)) + ": " + what + ": " + system_reason());
    };

    created_.reserve(created_.size() + 1);
    Descriptor target = open_below(parent.get(), name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0666);
    if (!target) {
        fail("cannot be created");
    }
    remember(parent.get(), name, file.path, false);

    std::string_view rest = file.content;
    while (!rest.empty()) {
        check_signals();
        const ssize_t written = ::write(target.get(), rest.data(), std::min(rest.size(), chunk_size));
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            fail("cannot be written");
        }
        rest.remove_prefix(static_cast<std::size_t>(written));
    }
    if (!target.close()) {
        fail("cannot be written");
    }
}

void TreeWriter::write(const std::vector<TextFile>& files) {
    for (const TextFile& file : files) {
        check_signals();
        write_file(file);
    }
}

NewDirectory::NewDirectory(int parent, std::string parent_path, std::string name)
    : parent_(parent), parent_path_(std::move(parent_path)), name_(std::move(name)) {
    // The process number makes the name unique among running programs; the counter steps over
    // directories that a killed program has left behind.
    for (int attempt = 0; attempt < 1000; ++attempt) {
        const std::string candidate = ".cgen-" + std::to_string(getpid()) + "-" + std::to_string(attempt);
        if (mkdirat(parent_, candidate.c_str(), 0777) == 0) {
            hidden_name_ = candidate;
            break;
        }
        if (errno != EEXIST) {
            throw Failure(printable(join_path(parent_path_, name_)) + ": cannot be created: " + system_reason());
        }
    }
    directory_ = open_below(parent_, hidden_name_, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (hidden_name_.empty() || !directory_) {
        const std::string reason = system_reason();
        if (!hidden_name_.empty()) {
            unlinkat(parent_, hidden_name_.c_str(), AT_REMOVEDIR);
        }
        throw Failure(printable(join_path(parent_path_, name_)) + ": cannot be created: " + reason);
    }
}

NewDirectory::~NewDirectory() {
    if (published_) {
        return;
    }
    if (const auto rest = remove_tree(parent_, hidden_name_)) {
        report_remaining(join_path(parent_path_, *rest));
    }
}

void NewDirectory::publish() {
    // An empty directory can be replaced; it passes its permissions on.
    struct stat info {};
    if (fstatat(parent_, name_.c_str(), &info, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(info.st_mode)) {
        fchmod(directory_.get(), info.st_mode & 07777U);
    }
    // This never replaces a file, a link or a directory with contents.
    if (renameat(parent_, hidden_name_.c_str(), parent_, name_.c_str()) != 0) {
        throw Failure(printable(join_path(parent_path_, name_)) + ": cannot be created: " + system_reason());
    }
    published_ = true;
}

}  // namespace cgen
