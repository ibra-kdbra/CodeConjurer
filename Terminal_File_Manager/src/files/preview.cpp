#include "files/preview.hpp"

#include <algorithm>
#include <cerrno>
#include <string_view>

#include "term/text.hpp"

namespace files {
namespace {

// Lines that are longer than any terminal are not kept in full.
constexpr std::size_t longest_line = 8192;
constexpr std::size_t first_bytes = 4096;

Preview problem(int error) {
    Preview preview;
    preview.kind = Preview::Kind::problem;
    preview.text = Failure{{}, error, {}}.reason();
    return preview;
}

Preview preview_of_directory(Os& os, const PreviewRequest& request) {
    const Handle directory(os.open_at(request.directory->get(), request.entry.name, O_RDONLY | O_DIRECTORY));
    if (!directory) return problem(errno);
    std::vector<std::string> names;
    if (os.list(directory.get(), names) != 0) return problem(errno);
    if (!request.show_hidden) {
        names.erase(std::remove_if(names.begin(), names.end(), [](const std::string& name) { return name[0] == '.'; }),
                    names.end());
    }

    Preview preview;
    preview.kind = Preview::Kind::directory;
    preview.entry_count = names.size();
    // Only the first ones are visible. If the order depends on nothing but the names, the others need not be examined.
    const bool names_suffice = !request.order.directories_first &&
                               (request.order.by == SortBy::name || request.order.by == SortBy::bytes);
    if (names_suffice && names.size() > preview_lines) {
        std::vector<Entry> all;
        all.reserve(names.size());
        for (std::string& name : names) {
            Entry entry;
            entry.name = std::move(name);
            all.push_back(std::move(entry));
        }
        arrange(all, request.order);
        names.clear();
        for (std::size_t index = 0; index < preview_lines; ++index) names.push_back(std::move(all[index].name));
    }
    preview.entries.reserve(names.size());
    for (const std::string& name : names) preview.entries.push_back(examine(os, directory.get(), name));
    arrange(preview.entries, request.order);
    if (preview.entries.size() > preview_lines) preview.entries.resize(preview_lines);
    return preview;
}

void split_lines(const std::string& content, Preview& preview) {
    for (std::size_t begin = 0; begin < content.size();) {
        if (preview.lines.size() == preview_lines) {
            preview.complete = false;
            return;
        }
        std::size_t end = content.find('\n', begin);
        if (end == std::string::npos) end = content.size();
        std::size_t length = end - begin;
        if (length > 0 && content[begin + length - 1] == '\r') --length;
        preview.lines.push_back(content.substr(begin, std::min(length, longest_line)));
        begin = end + 1;
    }
}

Preview preview_of_file(Os& os, const PreviewRequest& request) {
    // O_NONBLOCK: the entry may have become a pipe since it was examined.
    const Handle file(os.open_at(request.directory->get(), request.entry.name, O_RDONLY | O_NONBLOCK | O_NOCTTY));
    if (!file) return problem(errno);
    struct stat info {};
    if (os.stat_file(file.get(), info) != 0) return problem(errno);
    if (!S_ISREG(info.st_mode)) return problem(ESTALE);

    std::string content(preview_bytes, '\0');
    std::size_t used = 0;
    while (used < content.size()) {
        const ssize_t count = os.read_some(file.get(), &content[used], content.size() - used);
        if (count < 0 && used == 0) return problem(errno);
        if (count <= 0) break;
        used += static_cast<std::size_t>(count);
    }
    content.resize(used);

    Preview preview;
    preview.size = static_cast<std::uint64_t>(info.st_size);
    preview.complete = used < preview_bytes;
    if (looks_binary(content.substr(0, first_bytes), used <= first_bytes)) {
        preview.kind = Preview::Kind::binary;
        preview.bytes = content.substr(0, first_bytes);
    } else {
        preview.kind = Preview::Kind::text;
        split_lines(content, preview);
    }
    return preview;
}

}  // namespace

bool looks_binary(const std::string& beginning, bool complete) {
    bool invalid = false;
    bool control = false;
    for (std::size_t at = 0; at < beginning.size();) {
        const auto byte = static_cast<unsigned char>(beginning[at]);
        if (byte == 0) return true;
        const bool usual = byte == '\t' || byte == '\n' || byte == '\r' || byte == '\f' || byte == '\b' || byte == 0x1b;
        if (byte < 0x20 && !usual) control = true;
        const term::CodePoint point = term::decode(beginning, at);
        // A character that was cut by the limit is not invalid.
        if (!point.valid && (complete || at + 4 <= beginning.size())) invalid = true;
        at += point.length;
    }
    return invalid && control;
}

Preview load_preview(Os& os, const PreviewRequest& request) {
    const Entry& entry = request.entry;
    Preview preview;
    const Kind kind = entry.kind == Kind::link ? entry.target_kind.value_or(Kind::unknown) : entry.kind;
    if (entry.is_broken_link()) {
        preview.kind = Preview::Kind::problem;
        preview.text = entry.target_error == ENOENT ? "the target is missing" : "target: " + target_problem(entry);
    } else if (kind == Kind::directory) {
        preview = preview_of_directory(os, request);
    } else if (kind == Kind::file) {
        preview = preview_of_file(os, request);
    } else if (kind == Kind::unknown) {
        preview = problem(entry.error);
    } else {
        preview.kind = Preview::Kind::special;
        preview.text = kind == Kind::pipe ? "pipe" : kind == Kind::socket ? "socket" : "device";
    }
    preview.link_target = entry.target;
    return preview;
}

}  // namespace files
