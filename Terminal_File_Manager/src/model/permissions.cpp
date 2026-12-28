#include "model/permissions.hpp"

#include <algorithm>

namespace model {
namespace {

bool contains(std::string_view text, char c) { return text.find(c) != std::string_view::npos; }

// One part between two commas, for example "go-w".
bool apply(std::string_view part, mode_t& mode, bool is_directory, mode_t mask) {
    mode_t who = 0;
    std::size_t at = 0;
    for (; at < part.size() && contains("ugoa", part[at]); ++at) {
        if (part[at] == 'u' || part[at] == 'a') who |= 04700;
        if (part[at] == 'g' || part[at] == 'a') who |= 02070;
        if (part[at] == 'o' || part[at] == 'a') who |= 01007;
    }
    const mode_t allowed = who != 0 ? 07777 : static_cast<mode_t>(07777 & ~mask);
    if (who == 0) who = 07777;
    if (at == part.size()) return false;
    while (at < part.size()) {
        const char operation = part[at++];
        if (!contains("+-=", operation)) return false;
        const std::size_t end = std::min(part.find_first_of("+-=", at), part.size());
        const std::string_view letters = part.substr(at, end - at);
        at = end;
        mode_t bits = 0;
        if (letters == "u" || letters == "g" || letters == "o") {
            // The permissions of one group of users for others.
            const mode_t source = (mode >> (letters == "u" ? 6 : letters == "g" ? 3 : 0)) & 7;
            bits = source * 0111;
        } else {
            for (const char letter : letters) {
                switch (letter) {
                    case 'r': bits |= 0444; break;
                    case 'w': bits |= 0222; break;
                    case 'x': bits |= 0111; break;
                    case 'X': bits |= is_directory || (mode & 0111) ? 0111 : 0; break;
                    case 's': bits |= 06000; break;
                    case 't': bits |= 01000; break;
                    default: return false;
                }
            }
        }
        // A directory keeps the two bits that pass on its owner and group, unless they are named.
        const mode_t kept = is_directory ? 06000 & ~bits : 0;
        bits &= who & allowed;
        if (operation == '+') mode |= bits;
        if (operation == '-') mode &= ~bits;
        if (operation == '=') mode = (mode & (~who | kept)) | bits;
    }
    return true;
}

}  // namespace

std::optional<mode_t> parse_permissions(std::string_view text, mode_t old_mode, bool is_directory, mode_t mask) {
    if (text.empty()) return std::nullopt;
    if (std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '7'; })) {
        if (text.size() > 4) return std::nullopt;
        mode_t mode = 0;
        for (const char digit : text) mode = mode * 8 + static_cast<mode_t>(digit - '0');
        return is_directory ? mode | (old_mode & 06000) : mode;
    }
    mode_t mode = old_mode & 07777;
    for (std::size_t begin = 0; begin <= text.size();) {
        const std::size_t end = std::min(text.find(',', begin), text.size());
        if (!apply(text.substr(begin, end - begin), mode, is_directory, mask)) return std::nullopt;
        begin = end + 1;
    }
    return mode;
}

}  // namespace model
