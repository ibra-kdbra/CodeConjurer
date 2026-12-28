// The trash of the desktop, after the specification of freedesktop.org (version 1.0): every file manager that follows it
// can show and restore what is thrown away here.
#pragma once

#include <string>

#include "files/os.hpp"

namespace files {

// Where something that was thrown away is now.
struct Trashed {
    std::string directory;  // the directory "files" of a trash
    std::string name;
    std::string note;       // the path of the file that says where it came from
};

class Trash {
public:
    // `home` is the trash of the user, usually ~/.local/share/Trash. It is created when it is needed. An empty path
    // means that there is none.
    Trash(Os& os, std::string home) : os_(os), home_(std::move(home)) {}

    // Moves an entry into the trash of its file system. `path` is the path of the directory. Throws Failure, and then
    // the entry is still where it was. Failure::error is EXDEV if there is no trash that can be used.
    Trashed put(int directory, const std::string& path, const std::string& name);

    // Forgets the note about an entry that was moved out of the trash again.
    void forget(const Trashed& trashed);

private:
    struct Place {
        std::string path;
        std::string origin;  // the directory of the entry as it is written into the note
        Handle files;
        Handle info;
    };
    Place open_place(const std::string& path, const std::string& origin);
    Place place_for(int directory, const std::string& path);
    std::string top_directory(int directory, const std::string& real);

    Os& os_;
    std::string home_;
};

// %-encoding for the paths in the notes.
std::string percent_encoded(const std::string& path);

}  // namespace files
