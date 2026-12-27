#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "message_list.hpp"

namespace nodewise::detail {

struct Token {
    enum class Kind : std::uint8_t {
        word,       // a name, number or keyword
        equals,     // =
        open,       // (
        close,      // )
        comma,      // ,
        parameter,  // {name}, the text is the name
        text        // the rest of a .title line
    };
    std::string_view text;
    std::uint32_t line;    // counted from 1
    std::uint32_t offset;  // in bytes
    Kind kind;
};

// A statement is one line with its continuation lines, as a range of tokens.
struct Statement {
    std::size_t first;
    std::size_t last;  // one past the end; there is always at least one token
    bool unreadable = false;  // something in it was reported already
};

struct StatementList {
    std::vector<Token> tokens;
    std::vector<Statement> statements;
};

// First step of reading: cuts lines into tokens, removes comments, joins continuation lines and stops at .end.
StatementList split_statements(const std::vector<std::string_view>& lines, std::size_t longest_line,
                               MessageList& messages);

}  // namespace nodewise::detail
