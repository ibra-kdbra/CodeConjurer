// The beginning of what is behind an entry.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "files/entry.hpp"
#include "files/order.hpp"

namespace files {

struct Preview {
    enum class Kind {
        nothing,    // there is no entry
        loading,
        problem,    // `text` says why nothing can be shown
        directory,
        text,
        binary,
        special,    // pipes, sockets, devices: never opened
    };
    Kind kind = Kind::nothing;
    std::string text;
    std::string link_target;          // for links, in front of what is behind them
    std::vector<Entry> entries;       // of a directory: the first ones in their order
    std::size_t entry_count = 0;      // all of them
    std::vector<std::string> lines;   // of a text, with their original bytes
    bool complete = true;             // false if there is more than was read
    std::string bytes;                // of a binary file: the first ones
    std::uint64_t size = 0;
};

struct PreviewRequest {
    std::shared_ptr<const Handle> directory;
    Entry entry;
    Order order;
    bool show_hidden = true;
};

inline constexpr std::size_t preview_bytes = 256 * 1024;
inline constexpr std::size_t preview_lines = 500;  // as many as the highest terminal has

// True if a zero byte, or invalid UTF-8 together with control characters, is in the first 4096 bytes.
bool looks_binary(const std::string& beginning, bool complete);

Preview load_preview(Os& os, const PreviewRequest& request);

}  // namespace files
