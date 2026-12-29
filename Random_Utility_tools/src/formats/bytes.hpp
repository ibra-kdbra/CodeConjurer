// Little endian numbers in a file that is in memory.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>

namespace fm {

inline std::uint8_t byteAt(const std::string& data, std::size_t offset) { return static_cast<std::uint8_t>(data[offset]); }
inline std::uint32_t wordAt(const std::string& data, std::size_t offset) {
    return static_cast<std::uint32_t>(byteAt(data, offset) | byteAt(data, offset + 1) << 8);
}
inline std::uint32_t longAt(const std::string& data, std::size_t offset) { return wordAt(data, offset) | wordAt(data, offset + 2) << 16; }

inline void addByte(std::string& data, unsigned value) { data += static_cast<char>(static_cast<unsigned char>(value)); }
inline void addBytes(std::string& data, std::initializer_list<std::uint8_t> values) {
    for (const std::uint8_t value : values) addByte(data, value);
}
inline void addWord(std::string& data, unsigned value) {
    addByte(data, value & 0xFF);
    addByte(data, value >> 8 & 0xFF);
}
inline void addLong(std::string& data, std::uint32_t value) {
    addWord(data, value & 0xFFFF);
    addWord(data, value >> 16);
}

// "offset 0x1C", for messages
inline std::string offsetText(std::uint64_t offset) {
    char text[40];
    std::snprintf(text, sizeof text, "offset 0x%llX", static_cast<unsigned long long>(offset));
    return text;
}

// A name in a field of fixed size: up to the first zero byte, without blanks at the end.
inline std::string nameAt(const std::string& data, std::size_t offset, std::size_t size) {
    std::string name = data.substr(offset, size);
    name.resize(name.find('\0') == std::string::npos ? name.size() : name.find('\0'));
    while (!name.empty() && name.back() == ' ') name.pop_back();
    return name;
}
inline void addName(std::string& data, const std::string& name, std::size_t size) {
    const std::string cut = name.substr(0, size);
    data += cut + std::string(size - cut.size(), '\0');
}

} // namespace fm
