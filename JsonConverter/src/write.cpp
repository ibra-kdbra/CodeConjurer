#include <jsonconverter/write.hpp>

#include "numbers.hpp"
#include "utf8.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ostream>
#include <utility>
#include <vector>

namespace jsonconverter {

namespace {

// Turns one value into text, with a list of open containers instead of recursion.
class Writer {
public:
    Writer(std::string& out, const WriteOptions& options) : out_(out), options_(options) {}

    void run(const Value& root) {
        value(root);
        while (!open_.empty()) {
            Open& last = open_.back();
            if (last.next == last.size) {
                const bool is_array = last.array != nullptr;
                open_.pop_back();
                new_line();
                out_ += is_array ? ']' : '}';
                continue;
            }
            if (last.next > 0) {
                out_ += ',';
            }
            new_line();
            ++last.next;
            if (last.array != nullptr) {
                value((*last.array)[last.next - 1]);
            } else {
                last.member = last.sorted.empty() ? &*last.next_member++ : last.sorted[last.next - 1];
                string(last.member->name());
                out_ += options_.layout == Layout::compact ? ":" : ": ";
                value(last.member->value());
            }
        }
        if (options_.final_line_break) {
            out_ += '\n';
        }
    }

private:
    struct Open {
        const Array* array;
        std::size_t size;
        Object::const_iterator next_member;
        std::vector<const Member*> sorted;  // empty if the members are written in their own order
        std::size_t next = 0;               // items or members begun so far
        const Member* member = nullptr;     // the member being written
    };

    [[noreturn]] void fail(ErrorCode code, std::string message) const {
        std::string path;
        for (const Open& open : open_) {
            path += open.array != nullptr ? path_part(std::to_string(open.next - 1)) : path_part(open.member->name());
        }
        Error::Details details;
        details.code = code;
        details.message = std::move(message);
        details.path = std::move(path);
        throw Error(std::move(details));
    }

    void new_line() {
        if (options_.layout == Layout::compact) {
            return;
        }
        out_ += '\n';
        if (options_.layout == Layout::tabs) {
            out_.append(open_.size(), '\t');
        } else {
            out_.append(open_.size() * options_.indent_width, ' ');
        }
    }

    void value(const Value& value) {
        switch (value.kind()) {
            case Kind::array: array(value.as_array()); break;
            case Kind::object: object(value.as_object()); break;
            default: scalar(value); break;
        }
    }

    void check_depth() const {
        if (open_.size() >= options_.max_depth) {
            fail(ErrorCode::too_deep,
                 "more than " + std::to_string(options_.max_depth) + " levels of arrays and objects");
        }
    }

    void array(const Array& items) {
        check_depth();
        if (items.empty()) {
            out_ += "[]";
        } else if (!on_one_line(items)) {
            out_ += '[';
            open_.push_back({&items, items.size(), {}, {}});
        }
    }

    void object(const Object& members) {
        check_depth();
        if (members.empty()) {
            out_ += "{}";
            return;
        }
        std::vector<const Member*> sorted;
        if (options_.sort_names) {
            sorted.reserve(members.size());
            for (const Member& member : members) {
                sorted.push_back(&member);
            }
            // The order of UTF-8 bytes is the order of the code points.
            std::sort(sorted.begin(), sorted.end(),
                      [](const Member* left, const Member* right) { return left->name() < right->name(); });
        }
        out_ += '{';
        open_.push_back({nullptr, members.size(), members.begin(), std::move(sorted)});
    }

    // Tries to write a simple array behind what is already on the line. Gives up, and takes back
    // what it wrote, as soon as the line gets too long.
    bool on_one_line(const Array& items) {
        if (options_.one_line_width == 0 || options_.layout == Layout::compact) {
            return false;
        }
        if (std::any_of(items.begin(), items.end(), [](const Value& item) { return item.is_array() || item.is_object(); })) {
            return false;
        }
        const std::size_t start = out_.size();
        const std::size_t line_feed = out_.rfind('\n');
        std::size_t measured = line_feed == std::string::npos ? 0 : line_feed + 1;
        std::size_t width = 1;  // for the closing bracket
        const auto fits = [&] {
            for (; measured < out_.size(); ++measured) {
                width += utf8::is_continuation(out_[measured]) ? 0 : 1;
            }
            return width <= options_.one_line_width;
        };

        out_ += '[';
        open_.push_back({&items, items.size(), {}, {}});  // so that an error finds its path
        for (const Value& item : items) {
            if (open_.back().next++ > 0) {
                out_ += ", ";
            }
            scalar(item);
            if (!fits()) {
                break;
            }
        }
        const bool complete = width <= options_.one_line_width;
        open_.pop_back();
        if (complete) {
            out_ += ']';
        } else {
            out_.resize(start);
        }
        return complete;
    }

    void scalar(const Value& value) {
        switch (value.kind()) {
            case Kind::boolean: out_ += value.as<bool>() ? "true" : "false"; break;
            case Kind::integer:
                if (const auto number = value.try_as<std::int64_t>()) {
                    out_ += std::to_string(*number);
                } else {
                    out_ += std::to_string(value.as<std::uint64_t>());
                }
                break;
            case Kind::floating: floating(value.as<double>()); break;
            case Kind::string: string(value.as_string()); break;
            default: out_ += "null"; break;
        }
    }

    void floating(double number) {
        if (std::isfinite(number)) {
            append_double(out_, number);
        } else if (options_.non_finite_as_null) {
            out_ += "null";
        } else {
            fail(ErrorCode::not_finite, std::string("JSON has no notation for ") +
                                            (std::isnan(number) ? "not-a-number" : "infinity"));
        }
    }

    void string(std::string_view text) {
        out_ += '"';
        const char* const end = text.data() + text.size();
        for (const char* at = text.data(); at != end;) {
            const char* const start = at;
            while (at != end && is_plain(*at)) {
                ++at;
            }
            out_.append(start, at);
            if (at == end) {
                break;
            }
            const utf8::Decoded next = utf8::decode(at, end);
            if (!next.valid && !options_.replace_invalid_utf8) {
                char byte[8];
                std::snprintf(byte, sizeof byte, "0x%02X", static_cast<unsigned>(static_cast<unsigned char>(*at)));
                fail(ErrorCode::invalid_utf8, std::string("the string is not UTF-8: byte ") + byte + " at offset " +
                                                  std::to_string(at - text.data()));
            }
            character(next.character);
            at += next.length;
        }
        out_ += '"';
    }

    bool is_plain(char character) const noexcept {
        const auto byte = static_cast<unsigned char>(character);
        const bool for_html = options_.escape_for_html && (byte == '<' || byte == '>' || byte == '&');
        return byte >= 0x20 && byte < 0x80 && byte != '"' && byte != '\\' && !for_html;
    }

    void character(char32_t character) {
        switch (character) {
            case '"': out_ += "\\\""; return;
            case '\\': out_ += "\\\\"; return;
            case '\b': out_ += "\\b"; return;
            case '\f': out_ += "\\f"; return;
            case '\n': out_ += "\\n"; return;
            case '\r': out_ += "\\r"; return;
            case '\t': out_ += "\\t"; return;
            default: break;
        }
        const bool line_separator = character == 0x2028 || character == 0x2029;
        if (character >= 0x80 && !options_.ascii_only && !(options_.escape_for_html && line_separator)) {
            utf8::append(out_, character);
        } else if (character > 0xFFFF) {
            escape(0xD800 + ((character - 0x10000) >> 10U));
            escape(0xDC00 + ((character - 0x10000) & 0x3FFU));
        } else {
            escape(character);
        }
    }

    void escape(char32_t unit) {
        char buffer[8];
        std::snprintf(buffer, sizeof buffer, "\\u%04x", static_cast<unsigned>(unit) & 0xFFFFU);
        out_ += buffer;
    }

    std::string& out_;
    const WriteOptions& options_;
    std::vector<Open> open_;
};

}  // namespace

std::string write(const Value& value, const WriteOptions& options) {
    std::string text;
    Writer(text, options).run(value);
    return text;
}

void write(std::ostream& stream, const Value& value, const WriteOptions& options) {
    // The whole text first: a value that cannot be written must not leave half a document behind.
    const std::string text = write(value, options);
    const auto failure = [](const std::string& reason) {
        return Error({ErrorCode::cannot_write, "the stream cannot be written" + reason});
    };
    try {
        // Unformatted output takes no notice of the settings of the stream.
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        stream.flush();
    } catch (const std::ios_base::failure& reason) {
        throw failure(": " + printable(reason.what()));
    }
    if (!stream) {
        throw failure("");
    }
}

std::ostream& operator<<(std::ostream& stream, const Value& value) {
    const std::string text = write(value);
    return stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

}  // namespace jsonconverter
