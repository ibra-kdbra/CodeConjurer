#include "model/text.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>

#ifdef FM_WITH_ICONV
#include <cerrno>
#include <iconv.h>
#endif

namespace fm {
namespace {

// The characters for 0x01 to 0x1F: what the screen of a PC showed for them.
const char16_t kLow[31] = {
    0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640,
    0x266A, 0x266B, 0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191,
    0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC};

// The characters for 0x7F to 0xFF.
const char16_t kHigh[129] = {
    0x2302, 0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8,
    0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5, 0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB,
    0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192, 0x00E1, 0x00ED, 0x00F3,
    0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB,
    0x00BB, 0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551,
    0x2557, 0x255D, 0x255C, 0x255B, 0x2510, 0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E,
    0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567, 0x2568, 0x2564, 0x2565,
    0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590,
    0x2580, 0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9,
    0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229, 0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7,
    0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0};

} // namespace

std::string encodeUtf8(char32_t c) {
    const auto tail = [&](int shift) { return static_cast<char>(0x80 | ((c >> shift) & 0x3F)); };
    if (c < 0x80) return {static_cast<char>(c)};
    if (c < 0x800) return {static_cast<char>(0xC0 | (c >> 6)), tail(0)};
    if (c < 0x10000) return {static_cast<char>(0xE0 | (c >> 12)), tail(6), tail(0)};
    return {static_cast<char>(0xF0 | (c >> 18)), tail(12), tail(6), tail(0)};
}

std::string fromCodePage437(const std::string& bytes) {
    std::string result;
    for (const char c : bytes) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (byte >= 0x7F) result += encodeUtf8(kHigh[byte - 0x7F]);
        else if (byte >= 0x20) result += c;
        else if (byte >= 0x01) result += encodeUtf8(kLow[byte - 1]);
    }
    return result;
}

std::string withoutCharacters(std::string text, const std::string& unwanted) {
    for (char& c : text) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7F || unwanted.find(c) != std::string::npos) c = '_';
    }
    return text;
}

std::size_t findInvalidUtf8(const std::string& text, std::size_t from) {
    const auto at = [&](std::size_t i) { return static_cast<unsigned>(i < text.size() ? static_cast<unsigned char>(text[i]) : 0); };
    for (std::size_t i = from; i < text.size();) {
        const unsigned lead = at(i);
        const std::size_t size = lead < 0x80 ? 1 : lead >= 0xC2 && lead < 0xE0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : lead >= 0xF0 && lead < 0xF5 ? 4 : 0;
        if (size == 0) return i;
        for (std::size_t k = 1; k < size; ++k)
            if ((at(i + k) & 0xC0) != 0x80) return i;
        // Too long, a surrogate, or behind U+10FFFF
        if ((lead == 0xE0 && at(i + 1) < 0xA0) || (lead == 0xED && at(i + 1) >= 0xA0) || (lead == 0xF0 && at(i + 1) < 0x90) ||
            (lead == 0xF4 && at(i + 1) >= 0x90))
            return i;
        i += size;
    }
    return std::string::npos;
}

std::string asValidUtf8(std::string text) {
    for (std::size_t i = 0; (i = findInvalidUtf8(text, i)) != std::string::npos;) text[i] = '_';
    return text;
}

namespace {

// The characters for 0x80 to 0x9F; 0 where there is none.
const char16_t kWindows[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
    0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

std::string fromUtf16(const std::string& bytes, bool bigEndian) {
    std::string result;
    const auto unit = [&](std::size_t i) {
        const unsigned first = static_cast<unsigned char>(bytes[i]);
        const unsigned second = static_cast<unsigned char>(bytes[i + 1]);
        return static_cast<char32_t>(bigEndian ? first << 8 | second : second << 8 | first);
    };
    for (std::size_t i = 0; i < bytes.size(); i += 2) {
        if (i + 1 >= bytes.size()) throw InvalidText{result};
        char32_t c = unit(i);
        if (c >= 0xD800 && c < 0xE000) {
            const char32_t low = c < 0xDC00 && i + 3 < bytes.size() ? unit(i + 2) : 0;
            if (low < 0xDC00 || low >= 0xE000) throw InvalidText{result};
            c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
            i += 2;
        }
        result += encodeUtf8(c);
    }
    return result;
}

#ifdef FM_WITH_ICONV
std::string withIconv(const std::string& bytes, const std::string& name) {
    const iconv_t converter = iconv_open("UTF-8", name.c_str());
    if (converter == reinterpret_cast<iconv_t>(-1)) throw UnknownEncoding();
    std::string result;
    std::string input = bytes;
    char* from = input.empty() ? nullptr : &input[0];
    std::size_t left = input.size();
    bool good = true;
    while (left > 0 && good) {
        char part[4096];
        char* to = part;
        std::size_t space = sizeof part;
        good = iconv(converter, &from, &left, &to, &space) != static_cast<std::size_t>(-1) || errno == E2BIG;
        result.append(part, sizeof part - space);
    }
    iconv_close(converter);
    if (!good) throw InvalidText{result};
    return result;
}
#endif

} // namespace

std::string toUtf8(const std::string& bytes, const std::string& name) {
    std::string plain; // "UTF-8", "utf8" and "utf_8" are the same
    for (const char c : name)
        if (c != '-' && c != '_' && c != ' ') plain += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    const auto isOneOf = [&](std::initializer_list<const char*> names) {
        return std::any_of(names.begin(), names.end(), [&](const char* known) { return plain == known; });
    };

    if (plain.empty()) throw UnknownEncoding(); // iconv would take the one of the system
    if (isOneOf({"utf8"})) {
        const std::size_t bad = findInvalidUtf8(bytes);
        if (bad != std::string::npos) throw InvalidText{bytes.substr(0, bad)};
        return bytes;
    }
    if (isOneOf({"utf16"})) return fromUtf16(bytes, bytes.compare(0, 2, "\xFE\xFF") == 0);
    if (isOneOf({"utf16le"})) return fromUtf16(bytes, false);
    if (isOneOf({"utf16be"})) return fromUtf16(bytes, true);
    const bool windows = isOneOf({"windows1252", "cp1252"});
    const bool latin = isOneOf({"latin1", "iso88591"});
    const bool ascii = isOneOf({"ascii", "usascii"});
    const bool dos = isOneOf({"cp437", "ibm437"});
    if (windows || latin || ascii || dos) {
        std::string result;
        for (const char c : bytes) {
            const unsigned char byte = static_cast<unsigned char>(c);
            char32_t character = byte;
            if (byte >= 0x80 && dos) character = kHigh[byte - 0x7F];
            else if (byte >= 0x80 && ascii) throw InvalidText{result};
            else if (byte >= 0x80 && byte < 0xA0 && windows) {
                character = kWindows[byte - 0x80];
                if (character == 0) throw InvalidText{result};
            }
            result += encodeUtf8(character);
        }
        return result;
    }
#ifdef FM_WITH_ICONV
    return withIconv(bytes, name);
#else
    throw UnknownEncoding();
#endif
}

} // namespace fm
