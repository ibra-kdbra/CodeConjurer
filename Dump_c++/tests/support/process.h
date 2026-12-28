// Runs the finished program and collects everything it does. Only for systems with fork().
#pragma once

#include <string>
#include <vector>

namespace abidump::test {

struct RunResult {
    int status = -1;        ///< exit status, -1 if a signal ended the program
    int signal = 0;
    std::string out, err;
    double seconds = 0;     ///< processor time
    long memory = 0;        ///< highest use of memory in kilobytes
};

struct RunOptions {
    std::string input;                ///< for standard input, through a pipe
    std::string out_file;             ///< standard output goes to this file instead of `out`
    bool closed_output = false;       ///< standard output is a pipe that nobody reads
    bool no_output = false;           ///< standard output is not open at all
    unsigned processor_seconds = 60;  ///< the program is stopped by a signal behind this limit
    std::string folder;               ///< working directory
};

/// The path of the program under test.
std::string program_path();
/// Runs it with these arguments.
RunResult run_program(const std::vector<std::string>& arguments, const RunOptions& options = {});
/// Runs any program that is found through PATH.
RunResult run_command(const std::vector<std::string>& command, const RunOptions& options = {});

/// True if the tests were compiled with a sanitizer, which needs more time and address space.
bool with_sanitizer();

/// A folder that disappears with the object.
class TemporaryFolder {
public:
    TemporaryFolder();
    ~TemporaryFolder();
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;

    std::string path(const std::string& name) const { return path_ + "/" + name; }
    std::string write(const std::string& name, const std::vector<unsigned char>& bytes) const;
    std::string write(const std::string& name, const std::string& text) const;

private:
    std::string path_;
};

std::vector<unsigned char> read_file(const std::string& path);

}  // namespace abidump::test
