#include "files.h"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>

#include "../core/archive.h"
#include "../core/byte_view.h"
#include "../core/text.h"

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

namespace abidump {
namespace {

// A pipe can go on for ever.
constexpr std::uint64_t max_stream_size = std::uint64_t{4} << 30;

bool is_interesting(const std::vector<unsigned char>& start) {
    const ByteView view(start.data(), start.size());
    return starts_with(view.as_text(), "\x7F" "ELF") || is_archive(view);
}

std::string reason_of(int error) { return std::strerror(error); }

}  // namespace

std::vector<unsigned char> read_input(const std::string& path) {
    std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(nullptr, [](std::FILE* f) { return f == stdin ? 0 : std::fclose(f); });
    std::uint64_t expected = 0;
    if (path == "-") {
#if defined(_WIN32)
        _setmode(_fileno(stdin), _O_BINARY);
#endif
        file.reset(stdin);
    } else {
        std::error_code error;
        const std::filesystem::file_status status = std::filesystem::status(path, error);
        if (std::filesystem::is_directory(status)) throw InputError("this is a directory");
        errno = 0;
        file.reset(std::fopen(path.c_str(), "rb"));
        if (!file) throw InputError("cannot be opened: " + reason_of(errno));
        if (std::filesystem::is_regular_file(status)) {
            const std::uintmax_t size = std::filesystem::file_size(path, error);
            if (!error) expected = size;
        }
    }

    std::vector<unsigned char> bytes;
    std::size_t block = 4096;  // the first block is small: it decides whether the rest matters
    for (;;) {
        const std::size_t used = bytes.size();
        // One byte more than the size of the file is asked for, because only then the end is noticed.
        if (used != 0) block = expected > used ? static_cast<std::size_t>(expected - used) + 1 : std::size_t{1} << 20;
        bytes.resize(used + block);
        errno = 0;
        const std::size_t got = std::fread(bytes.data() + used, 1, block, file.get());
        const int error = errno;
        bytes.resize(used + got);
        if (std::ferror(file.get()) != 0) throw InputError("cannot be read: " + reason_of(error));
        if (used == 0 && !is_interesting(bytes)) return bytes;
        if (got < block) return bytes;
        if (expected == 0 && bytes.size() > max_stream_size) throw InputError("the input is larger than 4 GiB");
    }
}

OutputBuffer::OutputBuffer(std::FILE* file) : file_(file), buffer_(std::size_t{1} << 16) {
    setp(buffer_.data(), buffer_.data() + buffer_.size());
}

bool OutputBuffer::write_out() {
    const std::size_t size = static_cast<std::size_t>(pptr() - pbase());
    setp(buffer_.data(), buffer_.data() + buffer_.size());
    if (error_ != 0) return false;
    errno = 0;
    if (std::fwrite(buffer_.data(), 1, size, file_) != size) error_ = errno != 0 ? errno : EIO;
    return error_ == 0;
}

OutputBuffer::int_type OutputBuffer::overflow(int_type character) {
    if (!write_out()) return traits_type::eof();
    if (traits_type::eq_int_type(character, traits_type::eof())) return traits_type::not_eof(character);
    return sputc(traits_type::to_char_type(character));
}

int OutputBuffer::sync() { return write_out() ? 0 : -1; }

bool OutputBuffer::finish() {
    write_out();
    errno = 0;
    if (error_ == 0 && std::fflush(file_) != 0) error_ = errno != 0 ? errno : EIO;
    return error_ == 0;
}

}  // namespace abidump
