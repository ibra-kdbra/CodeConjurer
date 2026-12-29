// Reading and writing files. All names are UTF-8.
#pragma once

#include <cstdint>
#include <iosfwd>
#include <stdexcept>
#include <string>
#include <vector>

namespace fm {

// A file that cannot be read or written; the message names it.
struct FileError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

constexpr std::uint64_t kLargestInput = 64u << 20;

// The standard streams, or something else in a test.
struct Streams {
    std::istream& in;
    std::ostream& out;
    std::ostream& err;
};

// The whole file; "-" is the standard input.
std::string readInput(const std::string& name, Streams& streams);

// The name without the directories, as valid UTF-8; for "-" "standard input".
std::string titleOf(const std::string& name);
// The same without any change; for "-" "stdin".
std::string fileNameOf(const std::string& name);
// The name of a file in `directory`; an empty one is the current directory.
std::string joinPath(const std::string& directory, const std::string& file);
std::string directoryOf(const std::string& name);
bool isDirectory(const std::string& name);

// Files that appear together. Each one is first written under another name next to its place;
// when all of them are complete, they are renamed. After an error, existing files are unchanged.
class Outputs {
public:
    // "-" is the standard output.
    void add(const std::string& name, std::string contents);
    // Compares the names, so that no output replaces the input or another output, and looks
    // whether they can be written. Throws FileError or UsageError before anything has been changed.
    void check(const std::string& input, bool keepExisting) const;
    void write(Streams& streams) const;

private:
    struct File {
        std::string name;
        std::string contents;
    };
    std::vector<File> files_;
};

// From now on, Ctrl-C and other signals that stop the program remove the temporary files first.
// For a program, not for a library: this changes what the whole process does with the signals.
void removeTemporaryFilesWhenStopped();

} // namespace fm
