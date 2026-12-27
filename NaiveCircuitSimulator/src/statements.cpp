#include "statements.hpp"

#include <algorithm>
#include <string>

#include "nodewise/circuit.hpp"
#include "text.hpp"

namespace nodewise::detail {

namespace {

bool is_separator(char c) {
    return is_blank(c) || std::string_view("=(),{}").find(c) != std::string_view::npos;
}

std::size_t skip_blanks(std::string_view line, std::size_t at) {
    while (at < line.size() && is_blank(line[at])) ++at;
    return at;
}

class Splitter {
public:
    Splitter(const std::vector<std::string_view>& lines, std::size_t longest_line, MessageList& messages)
        : lines_(lines), longest_line_(longest_line), messages_(messages) {}

    StatementList run() {
        for (line_ = 1; line_ <= lines_.size(); ++line_) {
            const std::string_view line = lines_[line_ - 1];
            if (line.size() > longest_line_) {
                messages_.error(line_, 0, ErrorKind::limit_exceeded,
                                "the line is longer than " + std::to_string(longest_line_) + " bytes, the limit");
                continue;
            }
            const std::string_view content = without_comment(line);
            const std::size_t start = skip_blanks(content, 0);
            if (ended_) {
                if (start == content.size()) continue;
                messages_.warning(line_, start, "everything after .end is ignored");
                break;
            }
            if (!is_valid_text(line)) continue;
            if (start < content.size()) read_line(content, start);
        }
        return std::move(list_);
    }

private:
    static std::string_view without_comment(std::string_view line) {
        const std::size_t start = skip_blanks(line, 0);
        if (start < line.size() && line[start] == '*') return {};
        return line.substr(0, line.find_first_of(";#"));
    }

    bool is_valid_text(std::string_view line) {
        for (std::size_t at = 0; at < line.size();) {
            const std::size_t length = character_length(line.substr(at));
            if (length == 0 || line[at] == '\0') {
                messages_.error(line_, at, ErrorKind::syntax,
                                length == 0 ? "the text is not valid UTF-8" : "the text contains a NUL byte");
                return false;
            }
            at += length;
        }
        return true;
    }

    void read_line(std::string_view line, std::size_t at) {
        if (line[at] == '+') {
            if (list_.statements.empty()) {
                messages_.error(line_, at, ErrorKind::syntax, "'+' continues a statement, but there is none before it");
                return;
            }
            ++at;
        } else {
            list_.statements.push_back({list_.tokens.size(), list_.tokens.size()});
        }
        const bool begins = list_.statements.back().first == list_.tokens.size();
        if (begins && !read_token(line, at)) {
            list_.statements.pop_back();
            return;
        }
        const Token& keyword = list_.tokens[list_.statements.back().first];
        const bool directive = keyword.kind == Token::Kind::word && keyword.text.front() == '.';
        const std::string folded = directive ? fold_name(keyword.text) : std::string();
        if (folded == ".end" && begins) {
            ended_ = true;
            const std::size_t rest = skip_blanks(line, at);
            if (rest < line.size()) messages_.warning(line_, rest, "everything after .end is ignored");
            list_.tokens.pop_back();
            list_.statements.pop_back();
            return;
        }
        if (folded == ".title") {
            at = skip_blanks(line, at);
            std::size_t end = line.size();
            while (end > at && is_blank(line[end - 1])) --end;
            if (end > at) push(Token::Kind::text, line.substr(at, end - at), at);
        } else {
            const std::size_t errors = messages_.errors();
            while (read_token(line, at)) {
            }
            if (messages_.errors() > errors) list_.statements.back().unreadable = true;
        }
        list_.statements.back().last = list_.tokens.size();
    }

    // False at the end of the line, or when the rest of it is unreadable.
    bool read_token(std::string_view line, std::size_t& at) {
        at = skip_blanks(line, at);
        if (at == line.size()) return false;
        const std::size_t start = at;
        switch (line[at]) {
            case '=': return push(Token::Kind::equals, line.substr(at++, 1), start);
            case '(': return push(Token::Kind::open, line.substr(at++, 1), start);
            case ')': return push(Token::Kind::close, line.substr(at++, 1), start);
            case ',': return push(Token::Kind::comma, line.substr(at++, 1), start);
            case '{': {
                const std::size_t end = line.find('}', at);
                if (end == std::string_view::npos) {
                    messages_.error(line_, at, ErrorKind::syntax, "'{' without '}'");
                    at = line.size();
                    return false;
                }
                std::size_t first = skip_blanks(line, at + 1);
                std::size_t last = end;
                while (last > first && is_blank(line[last - 1])) --last;
                at = end + 1;
                return push(Token::Kind::parameter, line.substr(first, last - first), start);
            }
            case '}':
                messages_.error(line_, at, ErrorKind::syntax, "'}' without '{'");
                at = line.size();
                return false;
            default: break;
        }
        while (at < line.size() && !is_separator(line[at])) ++at;
        return push(Token::Kind::word, line.substr(start, at - start), start);
    }

    bool push(Token::Kind kind, std::string_view text, std::size_t offset) {
        list_.tokens.push_back({text, static_cast<std::uint32_t>(line_), static_cast<std::uint32_t>(offset), kind});
        return true;
    }

    const std::vector<std::string_view>& lines_;
    std::size_t longest_line_;
    MessageList& messages_;
    StatementList list_;
    std::size_t line_ = 0;
    bool ended_ = false;
};

}  // namespace

StatementList split_statements(const std::vector<std::string_view>& lines, std::size_t longest_line,
                               MessageList& messages) {
    return Splitter(lines, longest_line, messages).run();
}

}  // namespace nodewise::detail
