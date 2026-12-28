// The system calls that this program uses for files. Everything that changes something goes through this class, so the
// tests can let any single step fail or behave like another file system.
#pragma once

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <string>
#include <vector>

namespace files {

// All functions behave like the system calls with similar names: -1 and errno in case of an error.
class Os {
public:
    virtual ~Os() = default;

    virtual int open_at(int directory, const std::string& name, int flags, mode_t mode = 0);
    virtual int close_file(int file);
    virtual ssize_t read_some(int file, char* buffer, std::size_t size);
    virtual ssize_t write_some(int file, const char* buffer, std::size_t size);
    virtual off_t seek(int file, off_t offset, int whence);
    virtual int set_size(int file, off_t size);
    virtual int sync(int file);

    virtual int stat_at(int directory, const std::string& name, struct stat& result, bool follow);
    virtual int stat_file(int file, struct stat& result);
    // 0 if the user may add and remove entries in this directory.
    virtual int may_change(int directory);
    // True if another file system, or the same one a second time, is mounted at this open directory. Not every system can
    // tell; then false.
    virtual bool is_mount_point(int directory);
    // The names in a directory without "." and "..".
    virtual int list(int directory, std::vector<std::string>& names);
    virtual ssize_t read_link(int directory, const std::string& name, char* buffer, std::size_t size);

    // Renames, but never replaces anything: EEXIST if the new name is taken, also if another program takes it at the
    // same moment.
    virtual int rename_exclusive(int from, const std::string& old_name, int to, const std::string& new_name);
    // Replaces what has the new name.
    virtual int rename_over(int from, const std::string& old_name, int to, const std::string& new_name);

    virtual int remove(int directory, const std::string& name, bool is_directory);
    virtual int make_directory(int directory, const std::string& name, mode_t mode);
    virtual int make_pipe(int directory, const std::string& name, mode_t mode);
    virtual int make_link(const std::string& target, int directory, const std::string& name);
    // Gives the entry a second name (a hard link), which must be free.
    virtual int add_name(int from, const std::string& old_name, int to, const std::string& new_name);

    virtual int set_mode(int file, mode_t mode);
    virtual int set_mode_at(int directory, const std::string& name, mode_t mode);
    virtual int set_owner(int file, uid_t user, gid_t group);
    virtual int set_owner_at(int directory, const std::string& name, uid_t user, gid_t group);
    virtual int set_times(int file, const struct stat& like);
    virtual int set_times_at(int directory, const std::string& name, const struct stat& like);

    // Extended attributes of an open file. Access control lists are among them.
    virtual int list_attributes(int file, std::vector<std::string>& names);
    virtual int get_attribute(int file, const std::string& name, std::string& value);
    virtual int set_attribute(int file, const std::string& name, const std::string& value);

protected:
    // One attempt with the system call made for this purpose. Not every file system knows it (EINVAL, ENOSYS).
    virtual int rename_if_free(int from, const std::string& old_name, int to, const std::string& new_name);
};

// Owns a file descriptor.
class Handle {
public:
    Handle() = default;
    explicit Handle(int number) : number_(number) {}
    ~Handle() { reset(); }
    Handle(Handle&& other) noexcept : number_(other.release()) {}
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            reset();
            number_ = other.release();
        }
        return *this;
    }

    int get() const { return number_; }
    explicit operator bool() const { return number_ >= 0; }
    int release() {
        const int number = number_;
        number_ = -1;
        return number;
    }
    void reset();

private:
    int number_ = -1;
};

// An operation has failed: the entry it was about and the reason of the system.
struct Failure {
    std::string entry;
    int error = 0;
    std::string note;  // instead of the reason of the system, where that would explain nothing

    std::string reason() const;
};

}  // namespace files
