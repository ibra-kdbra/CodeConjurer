#include "core/name.hpp"

#include "core/errors.hpp"
#include "core/text.hpp"

namespace cgen {

namespace {

constexpr std::string_view title_hint = " (--title takes any text for the README)";

bool is_allowed(char c) {
    return is_letter(c) || is_digit(c) || c == ' ' || c == '-' || c == '_' || c == '.';
}

// The first character of a text, complete also if it has several bytes.
std::string_view first_character(std::string_view text) {
    std::size_t length = 1;
    while (length < text.size() && (static_cast<unsigned char>(text[length]) & 0xc0U) == 0x80U) {
        ++length;
    }
    return text.substr(0, length);
}

void check_name(std::string_view name) {
    if (name.empty()) {
        throw UsageError("the name of the project is empty");
    }
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (!is_allowed(name[i])) {
            throw UsageError("the name " + quoted(name.substr(0, 2 * max_name_length)) + " contains " +
                             quoted(first_character(name.substr(i))) +
                             "; letters, digits, space, '-', '_' and '.' are allowed" +
                             std::string(title_hint));
        }
    }
    if (name.size() > max_name_length) {
        throw UsageError("the name has " + std::to_string(name.size()) + " characters; " +
                         std::to_string(max_name_length) + " are allowed" + std::string(title_hint));
    }
    if (!is_letter(name.front())) {
        throw UsageError("the name " + quoted(name) + " begins with " + quoted(name.substr(0, 1)) +
                         "; it must begin with a letter" + std::string(title_hint));
    }
    if (!is_letter(name.back()) && !is_digit(name.back())) {
        throw UsageError("the name " + quoted(name) + " ends with " +
                         quoted(name.substr(name.size() - 1)) +
                         "; it must end with a letter or a digit" + std::string(title_hint));
    }
}

std::string make_identifier(std::string_view name) {
    std::string result;
    for (const char c : to_lower(name)) {
        if (is_letter(c) || is_digit(c)) {
            result += c;
        } else if (result.back() != '_') {  // the first character is always a letter
            result += '_';
        }
    }
    if (is_reserved_identifier(result)) {
        result += '_';
    }
    return result;
}

}  // namespace

ProjectName make_project_name(std::string_view name) {
    check_name(name);

    ProjectName result;
    result.typed = std::string(name);
    result.file_name = result.typed;
    for (char& c : result.file_name) {
        if (c == ' ') {
            c = '-';
        }
    }

    result.identifier = make_identifier(name);
    result.macro = to_upper(result.identifier);
    const std::string separator = result.identifier.back() == '_' ? "" : "_";
    result.function_prefix = result.identifier + separator;
    result.macro_prefix = result.macro + separator;

    // "libfoo" gives libfoo.a and -lfoo. A library called "lib" needs a name after -l.
    const bool has_prefix = result.file_name.size() > 3 && result.file_name.substr(0, 3) == "lib";
    result.library_file = has_prefix ? result.file_name : "lib" + result.file_name;
    result.link_name = result.library_file.substr(3);
    return result;
}

void check_library_name(const ProjectName& name) {
    for (const std::string_view system :
         {"c", "m", "dl", "rt", "pthread", "util", "resolv", "crypt", "nsl", "anl", "gcc", "gcc_s",
          "gcc_eh", "atomic", "asan", "ubsan", "lsan", "tsan", "c_nonshared", "g"}) {
        if (name.link_name == system) {
            throw UsageError("a library with the name " + quoted(name.typed) + " would hide " +
                             name.library_file + " of the system");
        }
    }
    const std::string_view file = name.file_name;
    if (file.size() > 3 && file.substr(file.size() - 3) == ".pc") {
        throw UsageError("a library cannot have the name " + quoted(name.typed) +
                         ", because pkg-config takes a name with .pc for a file");
    }
}

}  // namespace cgen
