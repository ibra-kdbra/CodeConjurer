// Reading and writing of files. Nothing here overwrites a file that exists.
#pragma once

#include <sys/types.h>

#include <optional>
#include <string>
#include <vector>

#include "app/descriptor.hpp"
#include "core/project.hpp"

namespace cgen {

// "directory/name" for messages and output; without "./" if the directory is empty.
std::string join_path(const std::string& directory, const std::string& name);

// Reads a small text file. Returns nothing if it does not exist. Throws UsageError.
std::optional<std::string> read_settings_file(const std::string& path);

// Reads all files below a directory as templates. A directory ".git" at the top is left out.
// Throws UsageError if there is no such directory, Failure for links, special files and limits.
std::vector<TextFile> load_templates(const std::string& directory);

// Opens an existing directory. Throws UsageError if this is not possible.
Descriptor open_directory(const std::string& path);

enum class PathState { missing, empty_directory, occupied };

// What stands at the path of a new project. A symbolic link is never followed.
PathState look_at(int parent, const std::string& name, const std::string& shown_path);

// The paths of the files that cannot be created because something is in the way: the file
// itself, or a file or link where a directory is needed.
struct Conflicts {
    std::vector<std::string> existing_files;  // regular files that could be kept
    std::vector<std::string> others;
};
Conflicts find_conflicts(int root, const std::vector<TextFile>& files);

// Creates files below a directory and can take them back.
class TreeWriter {
public:
    // "shown_path" is the path of the directory in messages.
    TreeWriter(int root, std::string shown_path) : root_(root), shown_path_(std::move(shown_path)) {}
    TreeWriter(const TreeWriter&) = delete;
    TreeWriter& operator=(const TreeWriter&) = delete;
    // Removes everything that was created, except after keep().
    ~TreeWriter();

    void write(const std::vector<TextFile>& files);
    // Also removes this directory with its contents, if the files are taken back.
    void also_remove(const std::string& directory) { extra_directory_ = directory; }
    void keep() { kept_ = true; }

private:
    struct Created {
        std::string path;
        bool is_directory;
        dev_t device;
        ino_t number;
    };

    Descriptor open_parent(const std::string& path);
    void write_file(const TextFile& file);
    void remember(int parent, const std::string& name, const std::string& path, bool is_directory);

    int root_;
    std::string shown_path_;
    std::vector<Created> created_;
    std::string extra_directory_;
    bool kept_ = false;
};

// A directory that is filled under a hidden name and gets its real name at the end.
class NewDirectory {
public:
    // "parent_path" is used in messages.
    NewDirectory(int parent, std::string parent_path, std::string name);
    NewDirectory(const NewDirectory&) = delete;
    NewDirectory& operator=(const NewDirectory&) = delete;
    // Removes the directory with its contents, except after publish().
    ~NewDirectory();

    int descriptor() const { return directory_.get(); }
    void publish();

private:
    int parent_;
    std::string parent_path_;
    std::string name_;
    std::string hidden_name_;
    Descriptor directory_;
    bool published_ = false;
};

}  // namespace cgen
