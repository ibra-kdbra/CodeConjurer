#include <jsonconverter/error.hpp>
#include <jsonconverter/text_view.hpp>

#include "utf8.hpp"

#include <cstdio>
#include <utility>

namespace jsonconverter {

namespace {

// Longer paths are shortened in the line for people; Error::path() has all of it.
constexpr std::size_t displayed_path_length = 200;

// Characters that have no shape of their own or change the direction or place of others.
bool is_invisible(char32_t character) noexcept {
    struct Range {
        char32_t first;
        char32_t last;
    };
    static constexpr Range ranges[] = {
        {0x0000, 0x001F},   {0x007F, 0x009F},   {0x00AD, 0x00AD}, {0x061C, 0x061C}, {0x180E, 0x180E},
        {0x200B, 0x200F},   {0x2028, 0x202E},   {0x2060, 0x206F}, {0xFEFF, 0xFEFF}, {0xFFF0, 0xFFFB},
        {0xFFFE, 0xFFFF},   {0xE0000, 0xE0FFF},
    };
    for (const Range& range : ranges) {
        if (character >= range.first && character <= range.last) {
            return true;
        }
    }
    return false;
}

std::string line_for_people(const Error::Details& details) {
    std::string line;
    if (!details.file.empty()) {
        line += printable(details.file) + ": ";
    }
    if (details.position) {
        line += "line " + std::to_string(details.position->line) + ", column " +
                std::to_string(details.position->column) + ": ";
    }
    if (details.path && !details.path->empty()) {
        line += printable(*details.path, displayed_path_length) + ": ";
    }
    return line + details.message;
}

}  // namespace

std::string_view to_string(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::no_value: return "no_value";
        case ErrorCode::unexpected_end: return "unexpected_end";
        case ErrorCode::unexpected_character: return "unexpected_character";
        case ErrorCode::invalid_number: return "invalid_number";
        case ErrorCode::number_out_of_range: return "number_out_of_range";
        case ErrorCode::invalid_escape: return "invalid_escape";
        case ErrorCode::invalid_surrogate: return "invalid_surrogate";
        case ErrorCode::control_character: return "control_character";
        case ErrorCode::invalid_utf8: return "invalid_utf8";
        case ErrorCode::repeated_name: return "repeated_name";
        case ErrorCode::too_deep: return "too_deep";
        case ErrorCode::text_after_value: return "text_after_value";
        case ErrorCode::input_too_large: return "input_too_large";
        case ErrorCode::cannot_read: return "cannot_read";
        case ErrorCode::cannot_write: return "cannot_write";
        case ErrorCode::wrong_kind: return "wrong_kind";
        case ErrorCode::not_an_integer: return "not_an_integer";
        case ErrorCode::does_not_fit: return "does_not_fit";
        case ErrorCode::no_such_member: return "no_such_member";
        case ErrorCode::no_such_item: return "no_such_item";
        case ErrorCode::invalid_path: return "invalid_path";
        case ErrorCode::not_finite: return "not_finite";
        case ErrorCode::null_pointer: return "null_pointer";
        case ErrorCode::invalid_table: return "invalid_table";
    }
    return "unknown";
}

struct Error::State {
    Details details;
    std::string line;
};

Error::Error(Details details) {
    std::string line = line_for_people(details);
    state_ = std::make_shared<const State>(State{std::move(details), std::move(line)});
}

Error::Error(const Error&) noexcept = default;
Error& Error::operator=(const Error&) noexcept = default;
Error::~Error() = default;

ErrorCode Error::code() const noexcept { return state_->details.code; }
const std::string& Error::message() const noexcept { return state_->details.message; }
const std::optional<Position>& Error::position() const noexcept { return state_->details.position; }
const std::optional<std::string>& Error::path() const noexcept { return state_->details.path; }
const std::string& Error::file() const noexcept { return state_->details.file; }
const char* Error::what() const noexcept { return state_->line.c_str(); }

std::string printable(std::string_view text, std::size_t max_characters) {
    std::string result;
    std::size_t count = 0;
    const char* const end = text.data() + text.size();
    for (const char* at = text.data(); at != end; ++count) {
        if (count == max_characters) {
            return result + "...";
        }
        const utf8::Decoded next = utf8::decode(at, end);
        char buffer[16];
        if (!next.valid) {
            // One byte at a time, so that each of them can be read off.
            std::snprintf(buffer, sizeof buffer, "\\x%02X", static_cast<unsigned>(static_cast<unsigned char>(*at)));
            result += buffer;
            ++at;
            continue;
        }
        if (is_invisible(next.character)) {
            std::snprintf(buffer, sizeof buffer, next.character > 0xFFFF ? "\\u{%X}" : "\\u%04x",
                          static_cast<unsigned>(next.character));
            result += buffer;
        } else {
            result.append(at, next.length);
        }
        at += next.length;
    }
    return result;
}

TextView::TextView(const char* text) {
    if (text == nullptr) {
        throw Error({ErrorCode::null_pointer, "a null pointer is not a text"});
    }
    view_ = text;
}

}  // namespace jsonconverter
