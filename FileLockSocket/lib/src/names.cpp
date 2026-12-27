#include "filelock/names.hpp"

#include "filelock/container.hpp"

#include <cstdint>

namespace filelock {
namespace {

/// Length of the valid UTF-8 sequence at the start of `text` and its code point; length 0 if it is not valid.
struct Decoded {
    std::size_t length = 0;
    std::uint32_t codePoint = 0;
};

Decoded decodeUtf8(std::string_view text)
{
    const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(text[i]); };
    const std::uint8_t lead = byte(0);
    if (lead < 0x80)
        return {1, lead};
    std::size_t length = 0;
    if (lead >= 0xc2 && lead < 0xe0)
        length = 2;
    else if (lead >= 0xe0 && lead < 0xf0)
        length = 3;
    else if (lead >= 0xf0 && lead <= 0xf4)
        length = 4;
    if (length == 0 || text.size() < length)
        return {};
    std::uint32_t codePoint = lead & (0xffu >> (length + 1));
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xc0) != 0x80)
            return {};
        codePoint = codePoint << 6 | (byte(i) & 0x3fu);
    }
    const bool tooLong = codePoint < (length == 4 ? 0x10000u : length == 3 ? 0x800u : 0x80u);
    const bool surrogate = codePoint >= 0xd800 && codePoint < 0xe000;
    if (tooLong || surrogate || codePoint > 0x10ffff)
        return {};
    return {length, codePoint};
}

bool misleads(std::uint32_t c)
{
    return c < 0x20 || (c >= 0x7f && c < 0xa0)     // control characters, also those above ASCII
           || c == 0xad || c == 0x61c || c == 0xfeff // invisible, or changing the direction of the text
           || (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f)
           || (c >= 0xe0000 && c <= 0xe0fff);
}

} // namespace

std::string printable(std::string_view text)
{
    static const char digits[] = "0123456789abcdef";
    std::string shown;
    while (!text.empty()) {
        const Decoded next = decodeUtf8(text);
        const std::size_t length = next.length == 0 ? 1 : next.length;
        if (next.length == 0 || misleads(next.codePoint)) {
            for (const char c : text.substr(0, length)) {
                shown += "\\x";
                shown += digits[static_cast<std::uint8_t>(c) >> 4];
                shown += digits[static_cast<std::uint8_t>(c) & 15];
            }
        } else if (text[0] == '\\') {
            shown += "\\\\";
        } else {
            shown += text.substr(0, length);
        }
        text.remove_prefix(length);
    }
    return shown;
}

std::optional<std::string> componentProblem(std::string_view name)
{
    if (name.empty())
        return "it is empty";
    if (name == "." || name == "..")
        return "it stands for a directory";
    if (name.size() > kMaxNameLength)
        return "it is longer than 255 bytes";
    if (name.find('/') != std::string_view::npos)
        return "it contains a slash";
    if (name.find('\0') != std::string_view::npos)
        return "it contains a zero byte";
    return std::nullopt;
}

std::optional<std::string> offeredNameProblem(std::string_view name)
{
    if (auto problem = componentProblem(name))
        return problem;
    if (name.find('\\') != std::string_view::npos)
        return "it contains a backslash";
    for (const char c : name)
        if (static_cast<std::uint8_t>(c) < 0x20 || c == 0x7f)
            return "it contains a control character";
    if (name[0] == '.')
        return "it starts with a dot";
    if (name[0] == '-')
        return "it starts with a dash";
    return std::nullopt;
}

SplitPath splitPath(std::string_view path)
{
    const std::size_t slash = path.rfind('/');
    if (slash == std::string_view::npos)
        return {".", std::string(path)};
    return {std::string(path.substr(0, slash == 0 ? 1 : slash)), std::string(path.substr(slash + 1))};
}

} // namespace filelock
