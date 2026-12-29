#include "chess3d/base/image.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "chess3d/base/files.hpp"

namespace base {

namespace {

constexpr std::array<std::uint32_t, 256> makeCrcTable() {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t n = 0; n < 256; ++n) {
        std::uint32_t c = n;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320U ^ (c >> 1) : c >> 1;
        table[n] = c;
    }
    return table;
}

constexpr auto crcTable = makeCrcTable();

void appendNumber(std::string& text, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) text += static_cast<char>((value >> shift) & 255);
}

/// Writes one block of the "deflate" format (RFC 1951) with the fixed codes.
class Deflater {
public:
    Deflater(std::string& out, std::uint32_t& bits, int& count) : out_(out), bits_(bits), count_(count) {}

    void put(std::uint32_t value, int length) {
        bits_ |= value << count_;
        count_ += length;
        while (count_ >= 8) {
            out_ += static_cast<char>(bits_ & 255);
            bits_ >>= 8;
            count_ -= 8;
        }
    }

    void block(const std::vector<std::uint8_t>& data, bool last) {
        put(last ? 1 : 0, 1);
        put(1, 2);  // fixed codes
        constexpr std::size_t shortest = 4;
        constexpr std::size_t longest = 258;
        constexpr std::size_t window = 32768;
        std::vector<std::size_t> seen(1 << 15, data.size());
        std::size_t i = 0;
        while (i < data.size()) {
            std::size_t length = 0;
            std::size_t distance = 0;
            if (i + shortest <= data.size()) {
                const auto byte = [&](std::size_t n) { return static_cast<std::uint32_t>(data[i + n]); };
                const std::uint32_t word = byte(0) | byte(1) << 8 | byte(2) << 16 | byte(3) << 24;
                std::size_t& place = seen[(word * 2654435761U) >> 17];
                const std::size_t candidate = place;
                place = i;
                if (candidate < i && i - candidate <= window) {
                    const std::size_t limit = std::min(longest, data.size() - i);
                    while (length < limit && data[candidate + length] == data[i + length]) ++length;
                    distance = i - candidate;
                }
            }
            if (length >= shortest) {
                match(length, distance);
                i += length;
            } else {
                symbol(data[i]);
                ++i;
            }
        }
        symbol(256);
    }

private:
    /// Codes are written with the highest bit first, all other numbers with the lowest.
    void code(std::uint32_t value, int length) {
        std::uint32_t reversed = 0;
        for (int i = 0; i < length; ++i) reversed |= ((value >> i) & 1) << (length - 1 - i);
        put(reversed, length);
    }

    void symbol(std::uint32_t s) {
        if (s < 144)
            code(0x30 + s, 8);
        else if (s < 256)
            code(0x190 + s - 144, 9);
        else if (s < 280)
            code(s - 256, 7);
        else
            code(0xc0 + s - 280, 8);
    }

    void match(std::size_t length, std::size_t distance) {
        if (length == 258) {
            symbol(285);
        } else {
            // Lengths from 3 on: eight codes without extra bits, then four codes for each number of extra bits.
            const auto rest = static_cast<std::uint32_t>(length - 3);
            int extra = 0;
            while ((rest >> extra) >= 8) ++extra;
            symbol(257 + 4 * static_cast<std::uint32_t>(extra) + (rest >> extra));
            put(rest & ((1U << extra) - 1), extra);
        }
        const auto rest = static_cast<std::uint32_t>(distance - 1);
        int extra = 0;
        while ((rest >> extra) >= 4) ++extra;
        code(2 * static_cast<std::uint32_t>(extra) + (rest >> extra), 5);
        put(rest & ((1U << extra) - 1), extra);
    }

    std::string& out_;
    std::uint32_t& bits_;
    int& count_;
};

std::uint8_t paeth(int left, int above, int corner) {
    const int guess = left + above - corner;
    const int a = std::abs(guess - left);
    const int b = std::abs(guess - above);
    const int c = std::abs(guess - corner);
    return static_cast<std::uint8_t>(a <= b && a <= c ? left : b <= c ? above : corner);
}

}  // namespace

std::uint32_t crc32(std::string_view data, std::uint32_t start) {
    std::uint32_t c = ~start;
    for (char byte : data) c = crcTable[(c ^ static_cast<std::uint8_t>(byte)) & 255] ^ (c >> 8);
    return ~c;
}

ImageWriter::ImageWriter(OutputFile& file, ImageFormat format, int width, int height)
    : file_(file), format_(format), rowBytes_(static_cast<std::size_t>(width) * 3), previous_(rowBytes_, 0) {
    if (format_ == ImageFormat::Ppm) {
        file_.write("P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n");
        return;
    }
    file_.write("\x89PNG\r\n\x1a\n");
    std::string header;
    appendNumber(header, static_cast<std::uint32_t>(width));
    appendNumber(header, static_cast<std::uint32_t>(height));
    header += std::string("\x08\x02\x00\x00\x00", 5);  // 8 bits, red green blue, no interlacing
    chunk("IHDR", header);
    chunk("sRGB", std::string(1, '\0'));
    chunk("IDAT", "\x78\x01");
}

void ImageWriter::chunk(std::string_view type, std::string_view data) {
    std::string text;
    appendNumber(text, static_cast<std::uint32_t>(data.size()));
    text += type;
    text += data;
    appendNumber(text, crc32(std::string_view(text).substr(4)));
    file_.write(text);
}

void ImageWriter::rows(const std::uint8_t* pixels, int count) {
    const std::size_t total = rowBytes_ * static_cast<std::size_t>(count);
    if (format_ == ImageFormat::Ppm) {
        file_.write({reinterpret_cast<const char*>(pixels), total});
        return;
    }
    std::vector<std::uint8_t> filtered;
    filtered.reserve(total + static_cast<std::size_t>(count));
    std::vector<std::uint8_t> candidate(rowBytes_);
    std::vector<std::uint8_t> best(rowBytes_);
    for (int y = 0; y < count; ++y) {
        const std::uint8_t* row = pixels + rowBytes_ * static_cast<std::size_t>(y);
        std::uint8_t bestFilter = 0;
        long bestCost = -1;
        // Take the filter whose differences are smallest; that is the usual guess for the shortest result.
        for (const int filter : {1, 2, 4}) {
            long cost = 0;
            for (std::size_t x = 0; x < rowBytes_; ++x) {
                const int left = x >= 3 ? row[x - 3] : 0;
                const int above = previous_[x];
                const int corner = x >= 3 ? previous_[x - 3] : 0;
                const int guess = filter == 1 ? left : filter == 2 ? above : paeth(left, above, corner);
                candidate[x] = static_cast<std::uint8_t>(row[x] - guess);
                cost += std::abs(static_cast<int>(static_cast<std::int8_t>(candidate[x])));
            }
            if (bestCost < 0 || cost < bestCost) {
                bestCost = cost;
                bestFilter = static_cast<std::uint8_t>(filter);
                best.swap(candidate);
            }
        }
        filtered.push_back(bestFilter);
        filtered.insert(filtered.end(), best.begin(), best.end());
        previous_.assign(row, row + rowBytes_);
    }
    std::uint32_t a = adler_ & 0xffff;
    std::uint32_t b = adler_ >> 16;
    for (std::uint8_t byte : filtered) {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    adler_ = (b << 16) | a;
    std::string compressed;
    Deflater(compressed, bits_, bitCount_).block(filtered, false);
    chunk("IDAT", compressed);
}

void ImageWriter::finish() {
    if (format_ == ImageFormat::Ppm) return;
    std::string end;
    Deflater deflater(end, bits_, bitCount_);
    deflater.block({}, true);
    if (bitCount_ > 0) deflater.put(0, 8 - bitCount_);
    appendNumber(end, adler_);
    chunk("IDAT", end);
    chunk("IEND", {});
}

}  // namespace base
