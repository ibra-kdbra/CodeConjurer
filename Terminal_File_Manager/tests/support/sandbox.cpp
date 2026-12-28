#include "support/sandbox.hpp"

#include <gtest/gtest.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace test {
namespace {

void check(bool good, const std::string& what) {
    if (!good) throw std::runtime_error("test preparation: " + what + ": " + std::strerror(errno));
}

void describe(const std::string& path, const std::string& shown, bool with_times, std::vector<std::string>& lines) {
    const struct stat info = status(path);
    char mode[16];
    std::snprintf(mode, sizeof mode, "%04o ", static_cast<unsigned>(info.st_mode & 07777));
    std::string line = shown;
    if (S_ISDIR(info.st_mode)) {
        line += "/ " + std::string(mode);
    } else if (S_ISLNK(info.st_mode)) {
        line += " -> " + std::filesystem::read_symlink(path).string() + " ";
    } else if (S_ISREG(info.st_mode)) {
        line += " " + std::string(mode) + "[" + read_file(path) + "] ";
    } else {
        line += (S_ISFIFO(info.st_mode) ? " pipe " : " special ") + std::string(mode);
    }
    if (with_times) line += std::to_string(info.st_mtim.tv_sec) + "." + std::to_string(info.st_mtim.tv_nsec);
    lines.push_back(line);
    if (!S_ISDIR(info.st_mode)) return;
    std::vector<std::string> names;
    for (const auto& entry : std::filesystem::directory_iterator(path)) names.push_back(entry.path().filename().string());
    std::sort(names.begin(), names.end());
    for (const std::string& name : names) describe(path + "/" + name, shown.empty() ? name : shown + "/" + name, with_times, lines);
}

void remove_everything(const std::string& path) {
    // A test may have taken away the permissions that are needed for this.
    std::error_code error;
    for (int attempt = 0; attempt < 20; ++attempt) {
        std::filesystem::remove_all(path, error);
        if (!error) return;
        for (auto entry = std::filesystem::recursive_directory_iterator(
                 path, std::filesystem::directory_options::skip_permission_denied, error);
             entry != std::filesystem::recursive_directory_iterator(); entry.increment(error)) {
            if (entry->is_directory(error) && !entry->is_symlink(error)) chmod(entry->path().c_str(), 0700);
        }
    }
}

}  // namespace

struct stat status(const std::string& path) {
    struct stat info {};
    check(lstat(path.c_str(), &info) == 0, "lstat " + path);
    return info;
}

void write_file(const std::string& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary);
    file << content;
    file.close();
    check(file.good(), "write " + path);
}

std::string read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return "<missing>";
    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

Sandbox::Sandbox() {
    std::string pattern = (std::filesystem::temp_directory_path() / "tfm-test-XXXXXX").string();
    check(mkdtemp(pattern.data()) != nullptr, "mkdtemp");
    top_ = std::filesystem::canonical(pattern).string();
    directory("/home");
    directory("/work");
    write_file(top_ + "/outside", "must stay as it is");
}

Sandbox::~Sandbox() {
    EXPECT_EQ(read_file(top_ + "/outside"), "must stay as it is");
    std::vector<std::string> beside;
    for (const auto& entry : std::filesystem::directory_iterator(top_)) beside.push_back(entry.path().filename().string());
    for (const std::string& name : beside) {
        // Tests that need more than this put it into directories that begin with "extra".
        EXPECT_TRUE(name == "home" || name == "work" || name == "outside" || name.rfind("extra", 0) == 0) << name;
    }
    remove_everything(top_);
}

std::string Sandbox::path(const std::string& name) const {
    if (!name.empty() && name[0] == '/') return name == "/" ? top_ : top_ + name;
    return name.empty() ? top_ + "/work" : top_ + "/work/" + name;
}

void Sandbox::file(const std::string& name, const std::string& content, mode_t mode) const {
    write_file(path(name), content);
    check(chmod(path(name).c_str(), mode) == 0, "chmod");
}
void Sandbox::directory(const std::string& name, mode_t mode) const {
    check(mkdir(path(name).c_str(), 0700) == 0 && chmod(path(name).c_str(), mode) == 0, "mkdir " + name);
}
void Sandbox::link(const std::string& name, const std::string& target) const {
    check(symlink(target.c_str(), path(name).c_str()) == 0, "symlink " + name);
}
void Sandbox::pipe(const std::string& name) const { check(mkfifo(path(name).c_str(), 0600) == 0, "mkfifo " + name); }

void Sandbox::socket(const std::string& name) const {
    // The path of a socket may be only about 100 bytes long, so its directory is named by a number.
    const files::Handle handle(::socket(AF_UNIX, SOCK_STREAM, 0));
    const files::Handle directory(open(files::parent_of(path(name)).c_str(), O_RDONLY | O_DIRECTORY));
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::string text = "/proc/self/fd/" + std::to_string(directory.get()) + "/" + files::name_of(name);
    check(text.size() < sizeof address.sun_path, "length of " + text);
    text.copy(address.sun_path, sizeof address.sun_path - 1);
    check(bind(handle.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0, "bind " + name);
}

void Sandbox::remove(const std::string& name) const { std::filesystem::remove_all(path(name)); }
std::string Sandbox::read(const std::string& name) const { return read_file(path(name)); }

bool Sandbox::exists(const std::string& name) const {
    struct stat info {};
    return lstat(path(name).c_str(), &info) == 0;
}

std::vector<std::string> Sandbox::names(const std::string& name) const {
    std::vector<std::string> result;
    for (const auto& entry : std::filesystem::directory_iterator(path(name))) result.push_back(entry.path().filename().string());
    std::sort(result.begin(), result.end());
    return result;
}

std::vector<std::string> Sandbox::tree(const std::string& name, bool with_times) const {
    std::vector<std::string> lines;
    describe(path(name), {}, with_times, lines);
    return lines;
}

files::Place Sandbox::place(const std::string& name) const {
    files::Os os;
    return {path(name), std::make_shared<files::Handle>(files::open_directory(os, path(name)))};
}

Unprivileged::Unprivileged() {
    const std::string temporary = std::filesystem::temp_directory_path().string();
    if (geteuid() == 0) check(seteuid(65534) == 0, "seteuid");
    if (eaccess(temporary.c_str(), W_OK | X_OK) != 0) problem = temporary + " is closed for other users";
}

Unprivileged::~Unprivileged() { EXPECT_EQ(seteuid(getuid()), 0); }

}  // namespace test
