// The two ways in which a file can fail to be readable.
#pragma once

#include <stdexcept>
#include <string>

namespace abidump {

/// The file contradicts itself or the ELF standard. The text says what is wrong and where.
class DamagedFile : public std::runtime_error {
public:
    explicit DamagedFile(const std::string& what) : std::runtime_error(what) {}
};

/// The file may be fine, but it is of a kind that this program does not understand.
class UnsupportedFile : public std::runtime_error {
public:
    explicit UnsupportedFile(const std::string& what) : std::runtime_error(what) {}
};

}  // namespace abidump
