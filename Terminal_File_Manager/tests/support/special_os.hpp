// A file system with properties that the one of the test computer may not have, and with faults on demand.
#pragma once

#include <atomic>
#include <cerrno>
#include <functional>
#include <set>
#include <string>

#include "files/os.hpp"

namespace test {

class SpecialOs : public files::Os {
public:
    // The system knows no renaming without replacing, as on some network file systems.
    bool no_exclusive_rename = false;
    // And no second names for a file.
    bool no_hard_links = false;
    // Every call to rename between two directories fails as between two file systems.
    bool directories_are_file_systems = false;
    // "readme" and "README" are the same entry.
    bool ignores_case = false;
    // Another file system is mounted at every entry with this name.
    std::string mounted;
    // Only the administrator may give files away.
    bool cannot_give_away = false;
    // Times are stored in steps of two seconds, as on FAT.
    bool coarse_times = false;
    // What arrives on the disk is not what was written.
    bool damages_what_is_written = false;

    // Counts the calls that change or read something and lets the one with this number fail, counted from 1.
    int fail_at = 0;
    int error = EIO;
    std::atomic<int> calls{0};
    std::string last_call() const { return last_call_.load(); }
    // Called before each such call.
    std::function<void(int)> before_call;
    // Called with the name before something is opened.
    std::function<void(const std::string&)> before_open;
    // Calls that fail always, by name.
    std::set<std::string> broken;

    int open_at(int directory, const std::string& name, int flags, mode_t mode) override;
    int close_file(int file) override;
    ssize_t read_some(int file, char* buffer, std::size_t size) override;
    ssize_t write_some(int file, const char* buffer, std::size_t size) override;
    off_t seek(int file, off_t offset, int whence) override;
    int set_size(int file, off_t size) override;
    int sync(int file) override;
    int stat_at(int directory, const std::string& name, struct stat& result, bool follow) override;
    int stat_file(int file, struct stat& result) override;
    int list(int directory, std::vector<std::string>& names) override;
    ssize_t read_link(int directory, const std::string& name, char* buffer, std::size_t size) override;
    int rename_over(int from, const std::string& old_name, int to, const std::string& new_name) override;
    int remove(int directory, const std::string& name, bool is_directory) override;
    int make_directory(int directory, const std::string& name, mode_t mode) override;
    int make_pipe(int directory, const std::string& name, mode_t mode) override;
    int make_link(const std::string& target, int directory, const std::string& name) override;
    int add_name(int from, const std::string& old_name, int to, const std::string& new_name) override;
    int may_change(int directory) override;
    int get_attribute(int file, const std::string& name, std::string& value) override;
    int set_attribute(int file, const std::string& name, const std::string& value) override;
    int set_owner(int file, uid_t user, gid_t group) override;
    int set_mode(int file, mode_t mode) override;
    int set_times(int file, const struct stat& like) override;

protected:
    int rename_if_free(int from, const std::string& old_name, int to, const std::string& new_name) override;

private:
    std::atomic<const char*> last_call_{""};

    bool fails(const char* call);
    bool crosses(int from, int to);
    std::string real_name(int directory, const std::string& name);
};

}  // namespace test
