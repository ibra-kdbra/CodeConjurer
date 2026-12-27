#include <jsonconverter/files.hpp>

#include "file_system.hpp"
#include "limits.hpp"

#include <system_error>
#include <utility>

namespace jsonconverter {

namespace {

std::string name_of(const std::filesystem::path& file) {
    const auto name = file.u8string();  // std::string in C++17, std::u8string in C++20
    return std::string(name.begin(), name.end());
}

[[noreturn]] void fail(ErrorCode code, const std::filesystem::path& file, const std::error_code& reason) {
    Error::Details details;
    details.code = code;
    details.message = (code == ErrorCode::cannot_read ? "cannot read the file: " : "cannot write the file: ") +
                      printable(reason.message());
    details.file = name_of(file);
    throw Error(std::move(details));
}

}  // namespace

std::string load_text(const std::filesystem::path& file, std::size_t max_bytes) {
    try {
        std::string text = file_system::load(file, max_bytes);
        check_size(text.size(), max_bytes);
        return text;
    } catch (const std::system_error& error) {
        fail(ErrorCode::cannot_read, file, error.code());
    } catch (const Error& error) {
        throw Error({error.code(), error.message(), {}, {}, name_of(file)});
    }
}

void save_text(const std::filesystem::path& file, std::string_view text) {
    try {
        file_system::save(file, text);
    } catch (const std::system_error& error) {
        fail(ErrorCode::cannot_write, file, error.code());
    }
}

Value read_file(const std::filesystem::path& file, const ReadOptions& options) {
    const std::string text = load_text(file, options.max_bytes);
    try {
        return read(text, options);
    } catch (const Error& error) {
        throw Error({error.code(), error.message(), error.position(), error.path(), name_of(file)});
    }
}

ReadResult try_read_file(const std::filesystem::path& file, const ReadOptions& options) {
    try {
        return read_file(file, options);
    } catch (const Error& error) {
        return error;
    }
}

void write_file(const std::filesystem::path& file, const Value& value, const WriteOptions& options) {
    const std::string text = write(value, options);
    save_text(file, text);
}

}  // namespace jsonconverter
