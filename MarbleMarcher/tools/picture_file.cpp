#include "tools/picture_file.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace marble {
namespace {

using Bytes = std::vector<std::uint8_t>;

void putBig(Bytes& to, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) to.push_back(static_cast<std::uint8_t>(value >> shift));
}

std::uint32_t crc(const Bytes& bytes, std::size_t from) {
    std::uint32_t rest = 0xffffffffu;
    for (std::size_t i = from; i < bytes.size(); ++i) {
        rest ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) rest = rest >> 1 ^ (rest & 1 ? 0xedb88320u : 0u);
    }
    return ~rest;
}

void putPart(Bytes& file, const char* name, const Bytes& data) {
    putBig(file, static_cast<std::uint32_t>(data.size()));
    const std::size_t from = file.size();
    file.insert(file.end(), name, name + 4);
    file.insert(file.end(), data.begin(), data.end());
    putBig(file, crc(file, from));
}

}  // namespace

void savePng(const std::string& path, const Bytes& pixels, int width, int height, int channels) {
    const std::size_t row = static_cast<std::size_t>(width) * static_cast<std::size_t>(channels);
    Bytes raw;
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);  // no filter
        const auto from = pixels.begin() + static_cast<std::ptrdiff_t>(row * static_cast<std::size_t>(y));
        raw.insert(raw.end(), from, from + static_cast<std::ptrdiff_t>(row));
    }

    Bytes packed{0x78, 0x01};  // zlib head, then stored blocks of at most 65535 bytes
    for (std::size_t at = 0; at < raw.size();) {
        const std::size_t size = std::min<std::size_t>(raw.size() - at, 65535);
        const bool last = at + size == raw.size();
        for (const std::size_t v : {std::size_t{last}, size & 255, size >> 8, ~size & 255, ~size >> 8 & 255}) {
            packed.push_back(static_cast<std::uint8_t>(v));
        }
        packed.insert(packed.end(), raw.begin() + static_cast<std::ptrdiff_t>(at), raw.begin() + static_cast<std::ptrdiff_t>(at + size));
        at += size;
    }
    std::uint32_t a = 1, b = 0;
    for (const std::uint8_t byte : raw) {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    putBig(packed, b << 16 | a);

    Bytes file{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    Bytes head;
    putBig(head, static_cast<std::uint32_t>(width));
    putBig(head, static_cast<std::uint32_t>(height));
    head.insert(head.end(), {8, static_cast<std::uint8_t>(channels == 4 ? 6 : 2), 0, 0, 0});
    putPart(file, "IHDR", head);
    putPart(file, "IDAT", packed);
    putPart(file, "IEND", {});

    std::FILE* out = std::fopen(path.c_str(), "wb");
    if (out == nullptr) throw std::runtime_error("cannot write '" + path + "'");
    const bool good = std::fwrite(file.data(), 1, file.size(), out) == file.size();
    if (std::fclose(out) != 0 || !good) throw std::runtime_error("cannot write '" + path + "'");
}

}  // namespace marble
