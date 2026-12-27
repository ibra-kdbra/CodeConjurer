#pragma once

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>

/// All functions here throw FileFailure when something goes wrong.
namespace ai2048 {

/// Reads a file into memory; larger ones than `most_bytes` are refused.
std::string read_text(const std::filesystem::path& path, std::size_t most_bytes = std::size_t{256} << 20);

/// A file that is complete or not there: everything goes into a temporary file in the same directory, and commit()
/// gives it the right name. Without commit() nothing remains. Devices and pipes are written directly.
class NewFile {
public:
    explicit NewFile(const std::filesystem::path& path);
    ~NewFile();
    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;

    void write(const void* bytes, std::size_t count);
    void write(const std::string& text) { write(text.data(), text.size()); }
    void commit();

private:
    [[noreturn]] void fail(int error);

    std::filesystem::path shown_, target_, temporary_;
    std::FILE* file_ = nullptr;
};

} // namespace ai2048
