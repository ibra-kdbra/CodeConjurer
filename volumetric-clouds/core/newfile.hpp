// A file that appears complete or not at all: it is written under another name in the same folder and takes its place at the
// end. What was there before stays until then, also if the program is stopped.
#pragma once

#include <cstdio>
#include <string>

namespace nimbus {

class NewFile {
public:
    // Throws std::system_error, as does commit. Devices and pipes are written directly.
    explicit NewFile(const std::string& path);
    ~NewFile();
    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;

    void write(const void* data, std::size_t size);
    void commit();

private:
    void drop();

    std::string target_;
    std::string fresh_;  // empty for a device
    std::FILE* file_ = nullptr;
};

}  // namespace nimbus
