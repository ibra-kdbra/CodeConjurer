#include "archive.h"

#include <optional>

#include "errors.h"
#include "text.h"

namespace abidump {
namespace {

constexpr std::string_view magic = "!<arch>\n", thin_magic = "!<thin>\n";
constexpr std::size_t header_size = 60, max_name_length = 4096;

/// A decimal number that is filled up with spaces.
std::optional<std::uint64_t> decimal(std::string_view text) {
    std::uint64_t value = 0;
    std::size_t digits = 0;
    while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') {
        if (value > UINT64_MAX / 10 - 1) return std::nullopt;
        value = value * 10 + static_cast<std::uint64_t>(text[digits++] - '0');
    }
    if (digits == 0 || text.find_first_not_of(' ', digits) != std::string_view::npos) return std::nullopt;
    return value;
}

std::string_view without_end(std::string_view text, char filler) {
    while (!text.empty() && text.back() == filler) text.remove_suffix(1);
    return text;
}

}  // namespace

bool is_archive(ByteView bytes) { return starts_with(bytes.as_text(), magic) || starts_with(bytes.as_text(), thin_magic); }

std::vector<ArchiveMember> read_archive(ByteView bytes) {
    const std::string_view all = bytes.as_text();
    if (starts_with(all, thin_magic)) {
        throw UnsupportedFile("a thin archive holds only the names of its files; use the files themselves");
    }
    std::vector<ArchiveMember> members;
    std::string_view long_names;
    for (std::size_t at = magic.size(); at < all.size();) {
        if (all.size() - at < header_size) throw DamagedFile("the archive ends inside the header at " + hex(at));
        const std::string_view header = all.substr(at, header_size);
        const auto size = decimal(header.substr(48, 10));
        if (header.substr(58, 2) != "`\n" || !size) throw DamagedFile("there is no valid header of an archive member at " + hex(at));
        const std::size_t start = at + header_size;
        if (!bytes.contains(start, *size)) {
            throw DamagedFile("the archive member at " + hex(at) + " ends at " + hex(start + *size) + ", but the file has only " +
                              hex(all.size()) + " bytes");
        }
        std::string_view name = without_end(header.substr(0, 16), ' ');
        ByteView content = bytes.part(start, *size);
        at = start + static_cast<std::size_t>(*size);
        at += at % 2;  // members start at even positions

        if (name == "//") {
            long_names = content.as_text();
            continue;
        }
        if (name == "/" || name == "/SYM64/") continue;  // the index
        if (starts_with(name, "#1/")) {                    // BSD: the name is in front of the content
            const auto length = decimal(name.substr(3));
            if (!length || *length > content.size()) throw DamagedFile("the archive member at " + hex(start - header_size) + " has no valid name");
            name = without_end(content.as_text().substr(0, static_cast<std::size_t>(*length)), '\0');
            content = content.part(*length, content.size() - *length);
        } else if (name.size() > 1 && name[0] == '/') {  // GNU: the name is in a table
            const auto position = decimal(name.substr(1));
            if (!position || *position >= long_names.size()) {
                throw DamagedFile("the archive member at " + hex(start - header_size) + " has no valid name");
            }
            name = long_names.substr(static_cast<std::size_t>(*position));
            name = name.substr(0, name.find('\n'));
            if (!name.empty() && name.back() == '/') name.remove_suffix(1);
        } else if (!name.empty() && name.back() == '/') {
            name.remove_suffix(1);
        }
        if (starts_with(name, "__.SYMDEF")) continue;  // the index of BSD
        // Every member could name the same long text, so the length has a limit.
        if (name.size() > max_name_length) throw DamagedFile("the archive member at " + hex(start - header_size) + " has no valid name");
        members.push_back({std::string(name), content});
    }
    return members;
}

}  // namespace abidump
