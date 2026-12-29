// Files that are either complete or not there.
#pragma once

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>

namespace trig {

/// Collects what is written and gives it its name only in commit(). Without a successful commit() nothing is left behind, and an older file
/// of the same name stays as it is. The new file gets the permissions of the older one. Devices, pipes and the standard output are written
/// directly.
class OutputFile {
public:
    /// The standard output.
    OutputFile();
    /// Replaces an existing file.
    explicit OutputFile(const std::filesystem::path& target);
    ~OutputFile();
    OutputFile(const OutputFile&) = delete;
    OutputFile& operator=(const OutputFile&) = delete;

    /// False if the file could not be opened or an earlier write failed. Further writes do nothing then.
    bool good() const { return error_.empty(); }
    void write(std::string_view data);
    /// False and a reason if anything went wrong, also earlier.
    bool commit(std::string& error);
    /// The reader of a pipe has gone away. That is normal and needs no message.
    bool readerGone() const { return readerGone_; }

    /// If the user or the system ends the program while a file is not complete, its temporary part is removed first.
    static void tidyUpWhenInterrupted();

    /// Makes a new file called stem + number + ending, with the first number that is not used yet. The file exists from then on, so that two
    /// programs never take the same name.
    static std::filesystem::path reserveName(const std::string& stem, const std::string& ending, std::string& error);

private:
    void fail(int code);

    std::FILE* file_ = nullptr;
    bool standardOutput_ = false;
    bool readerGone_ = false;
    std::filesystem::path target_;
    std::filesystem::path temporary_;  // empty if the target is written directly
    std::string error_;
};

}  // namespace trig
