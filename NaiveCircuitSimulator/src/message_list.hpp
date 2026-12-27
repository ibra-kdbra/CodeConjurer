#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nodewise/netlist.hpp"

namespace nodewise::detail {

// Collects the problems of a text in any order and hands them out in the order of the text. It keeps only as many as
// will be shown, because a large broken file can contain millions.
class MessageList {
public:
    explicit MessageList(const std::vector<std::string_view>& lines) : lines_(lines) {}

    // `offset` in bytes from the start of the line; `line` counted from 1, or 0 for the whole text.
    void error(std::size_t line, std::size_t offset, ErrorKind kind, std::string text, std::vector<std::string> names = {});
    void warning(std::size_t line, std::size_t offset, std::string text, std::vector<std::string> names = {});

    std::size_t errors() const { return errors_.seen; }
    void hand_over(ReadResult& result) const;

private:
    struct Entry {
        ErrorKind kind;
        std::string text;
        std::vector<std::string> names;
    };
    struct Group {
        std::multimap<std::pair<std::size_t, std::size_t>, Entry> kept;  // by line and offset
        std::size_t seen = 0;
    };

    static void insert(Group& group, std::size_t most, std::size_t line, std::size_t offset, Entry entry);

    const std::vector<std::string_view>& lines_;
    Group errors_;
    Group warnings_;
};

}  // namespace nodewise::detail
