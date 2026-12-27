#include "message_list.hpp"

#include <algorithm>
#include <iterator>

#include "text.hpp"

namespace nodewise {

namespace detail {

void MessageList::insert(Group& group, std::size_t most, std::size_t line, std::size_t offset, Entry entry) {
    ++group.seen;
    group.kept.emplace(std::pair(line, offset), std::move(entry));
    if (group.kept.size() > most) group.kept.erase(std::prev(group.kept.end()));
}

void MessageList::error(std::size_t line, std::size_t offset, ErrorKind kind, std::string text,
                        std::vector<std::string> names) {
    insert(errors_, most_errors, line, offset, {kind, std::move(text), std::move(names)});
}

void MessageList::warning(std::size_t line, std::size_t offset, std::string text, std::vector<std::string> names) {
    insert(warnings_, most_warnings, line, offset, {ErrorKind::invalid_value, std::move(text), std::move(names)});
}

namespace {

// Fills column, excerpt and marker. Every character takes one column, so blanks can stand below the text.
void locate(Message& message, std::string_view line, std::size_t offset) {
    constexpr std::size_t widest = 100;
    std::vector<std::string_view> characters;
    std::size_t before = 0;
    std::size_t at = 0;
    offset = std::min(offset, line.size());
    // Characters far to the left of the place are counted and not kept.
    while (at < line.size() && (at <= offset || characters.size() < before + widest)) {
        const std::size_t length = std::max<std::size_t>(1, character_length(line.substr(at)));
        if (at < offset) ++before;
        characters.push_back(line.substr(at, length));
        at += length;
    }
    message.column = before + 1;
    const std::size_t first = characters.size() > widest && before > widest / 2 ? before - widest / 2 : 0;
    const std::size_t last = std::min(characters.size(), first + widest);
    if (first > 0) message.excerpt = "...";
    for (std::size_t i = first; i < last; ++i) {
        if (characters[i] == "\t") message.excerpt += ' ';
        else if (is_printable(characters[i])) message.excerpt += characters[i];
        else message.excerpt += '?';
    }
    if (last < characters.size() || at < line.size()) message.excerpt += "...";
    message.marker = std::string(before - first + (first > 0 ? 3 : 0), ' ') + "^";
}

}  // namespace

void MessageList::hand_over(ReadResult& result) const {
    result.omitted_errors = errors_.seen - errors_.kept.size();
    result.omitted_warnings = warnings_.seen - warnings_.kept.size();
    auto error = errors_.kept.begin();
    auto warning = warnings_.kept.begin();
    while (error != errors_.kept.end() || warning != warnings_.kept.end()) {
        const bool take_warning = error == errors_.kept.end() ||
                                  (warning != warnings_.kept.end() && warning->first < error->first);
        const auto& [place, entry] = take_warning ? *warning++ : *error++;
        Message message;
        message.is_warning = take_warning;
        message.kind = entry.kind;
        message.text = entry.text;
        message.names = entry.names;
        message.line = place.first;
        if (message.line > 0 && message.line <= lines_.size()) locate(message, lines_[message.line - 1], place.second);
        result.messages.push_back(std::move(message));
    }
}

}  // namespace detail

std::string format_message(const Message& message, std::string_view file) {
    std::string text = detail::printable(file);
    if (message.line > 0) text += ":" + std::to_string(message.line) + ":" + std::to_string(message.column);
    text += message.is_warning ? ": warning: " : ": error: ";
    text += message.text;
    if (message.line > 0) text += "\n" + message.excerpt + "\n" + message.marker;
    return text;
}

}  // namespace nodewise
