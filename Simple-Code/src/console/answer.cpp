#include "console/answer.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>

#include "console/errors.hpp"

namespace algo {
namespace {

[[noreturn]] void writeFailed() {
    throw FileError(std::string("cannot write to standard output: ") + std::strerror(errno));
}

} // namespace

void writeOut(const std::string& text) {
    if (std::fwrite(text.data(), 1, text.size(), stdout) != text.size()) writeFailed();
}

void finishOut() {
    if (std::fflush(stdout) != 0 || std::ferror(stdout) != 0) writeFailed();
}

std::string jsonString(const std::string& text) {
    static const char* const digits = "0123456789abcdef";
    std::string result = "\"";
    for (const char c : text) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') result += {'\\', c};
        else if (byte < 0x20) result += {'\\', 'u', '0', '0', digits[byte >> 4], digits[byte & 15]};
        else result += c;
    }
    return result + '"';
}

void Answer::print() const {
    if (json_) {
        writeOut("{\"problem\":" + jsonString(problem_) + entries_ + "}\n");
    } else if (quiet_) {
        writeOut(text_.substr(0, text_.find('\n') + 1));
    } else {
        writeOut(text_);
    }
}

} // namespace algo
