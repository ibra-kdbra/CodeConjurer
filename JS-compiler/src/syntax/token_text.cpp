#include "base/numbers.h"
#include "base/quote.h"
#include "base/unicode.h"
#include "syntax/token.h"

namespace jsteps {

namespace {

std::string padded(std::string text, std::size_t width) {
    if (text.size() < width) {
        text.append(width - text.size(), ' ');
    }
    return text + ' ';
}

}  // namespace

void printTokens(const SourceText& source, const TokenList& list, Output& output) {
    std::string out;
    for (const Token& token : list.tokens) {
        output.write(out);
        out.clear();
        out += padded(std::to_string(token.start.line) + ":" + std::to_string(token.start.column), 7);
        if (token.kind == TokenKind::End) {
            out += "end\n";
            continue;
        }
        const std::string_view written = source.text().substr(token.offset, token.length);
        out += padded(kindName(token.kind), 10);
        out += quotedUtf8(written);
        if (token.kind == TokenKind::Number) {
            const std::string value = numberToText(token.number);
            if (value != written) {
                out += "  = " + value;
            }
        } else if (token.kind == TokenKind::String || token.kind == TokenKind::Template) {
            out += "  = " + quoted(token.text->units);
        }
        out += '\n';
    }
    output.write(out);
}

void printTokensAsJson(const SourceText& source, const TokenList& list, Output& output) {
    std::string out = "[";
    const char* separator = "\n";
    for (const Token& token : list.tokens) {
        output.write(out);
        out.clear();
        out += separator;
        separator = ",\n";
        out += "{\"kind\":\"";
        out += kindName(token.kind);
        out += "\",\"text\":" + quotedUtf8(source.text().substr(token.offset, token.length)) + ",\"value\":";
        if (token.kind == TokenKind::Number) {
            // JSON has no infinity; 1e999 is read back as one.
            const std::string value = numberToText(token.number);
            out += value == "Infinity" ? "1e999" : value;
        } else if (token.kind == TokenKind::String || token.kind == TokenKind::Template) {
            out += quoted(token.text->units);
        } else {
            out += "null";
        }
        out += ",\"line\":" + std::to_string(token.start.line) + ",\"column\":" + std::to_string(token.start.column) +
               "}";
    }
    output.write(out + "\n]\n");
}

}  // namespace jsteps
