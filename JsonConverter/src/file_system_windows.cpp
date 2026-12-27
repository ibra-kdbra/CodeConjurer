#include "file_system.hpp"

#include <algorithm>
#include <optional>
#include <system_error>
#include <utility>

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace jsonconverter::file_system {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t largest_step = std::size_t{1} << 30U;  // sizes are 32-bit numbers here

[[noreturn]] void fail(DWORD reason) { throw std::system_error(static_cast<int>(reason), std::system_category()); }

class Handle {
public:
    explicit Handle(HANDLE handle) : handle_(handle) {
        if (handle_ == INVALID_HANDLE_VALUE) {
            fail(::GetLastError());
        }
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            ::CloseHandle(handle_);
        }
    }

    HANDLE get() const noexcept { return handle_; }

    void close() {
        if (::CloseHandle(std::exchange(handle_, INVALID_HANDLE_VALUE)) == 0) {
            fail(::GetLastError());
        }
    }

private:
    HANDLE handle_;
};

void write_all(HANDLE handle, std::string_view text) {
    while (!text.empty()) {
        DWORD written = 0;
        if (::WriteFile(handle, text.data(), static_cast<DWORD>(std::min(text.size(), largest_step)), &written, nullptr) == 0) {
            fail(::GetLastError());
        }
        text.remove_prefix(written);
    }
}

// A new file in a directory, which disappears again unless it takes the place of the target.
class NewFile {
public:
    explicit NewFile(const fs::path& directory) { create(directory); }
    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;
    ~NewFile() {
        handle_.reset();  // an open file cannot be deleted
        if (!path_.empty()) {
            ::DeleteFileW(path_.c_str());
        }
    }

    void fill(std::string_view text) {
        write_all(handle_->get(), text);
        if (::FlushFileBuffers(handle_->get()) == 0) {
            fail(::GetLastError());
        }
        handle_->close();
    }

    void replace(const fs::path& target, bool exists) {
        // ReplaceFile keeps the attributes and access rights of the old file, but needs one.
        const BOOL done = exists ? ::ReplaceFileW(target.c_str(), path_.c_str(), nullptr, 0, nullptr, nullptr)
                                 : ::MoveFileExW(path_.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH);
        if (done == 0) {
            fail(::GetLastError());
        }
        path_.clear();
    }

private:
    void create(const fs::path& directory) {
        constexpr int attempts = 10000;
        const std::string stem = "~jsonconverter-" + std::to_string(::GetCurrentProcessId()) + "-";
        for (int number = 0; number < attempts; ++number) {
            fs::path candidate = directory / (stem + std::to_string(number));
            const HANDLE handle = ::CreateFileW(candidate.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                                FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle != INVALID_HANDLE_VALUE) {
                handle_.emplace(handle);
                path_ = std::move(candidate);
                return;
            }
            if (::GetLastError() != ERROR_FILE_EXISTS) {
                fail(::GetLastError());
            }
        }
        fail(ERROR_FILE_EXISTS);
    }

    fs::path path_;
    std::optional<Handle> handle_;
};

}  // namespace

std::string load(const fs::path& file, std::size_t max_bytes) {
    const Handle input(::CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    std::string text;
    char buffer[65536];
    while (text.size() <= max_bytes) {
        DWORD count = 0;
        if (::ReadFile(input.get(), buffer, sizeof buffer, &count, nullptr) == 0) {
            if (::GetLastError() == ERROR_BROKEN_PIPE) {
                break;  // the other end of a pipe was closed, which is its end of file
            }
            fail(::GetLastError());
        }
        if (count == 0) {
            break;
        }
        text.append(buffer, count);
    }
    return text;
}

void save(const fs::path& file, std::string_view text) {
    // Only the system knows which names are devices, such as NUL, so it has to open the file. That also
    // shows whether the file may be written at all.
    const HANDLE old = ::CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    const bool exists = old != INVALID_HANDLE_VALUE;
    if (exists) {
        Handle output(old);
        if (::GetFileType(old) != FILE_TYPE_DISK) {
            // A pipe or a device cannot be replaced.
            write_all(output.get(), text);
            output.close();
            return;
        }
    } else if (::GetLastError() != ERROR_FILE_NOT_FOUND) {
        fail(::GetLastError());
    }
    const fs::path target = exists ? fs::canonical(file) : file;
    NewFile replacement(target.has_parent_path() ? target.parent_path() : fs::path("."));
    replacement.fill(text);
    replacement.replace(target, exists);
}

}  // namespace jsonconverter::file_system
