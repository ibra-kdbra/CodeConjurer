#include <jsonconverter/formats.hpp>

#include "limits.hpp"
#include "numbers.hpp"
#include "parser.hpp"
#include "position.hpp"
#include "utf8.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace jsonconverter {

namespace {

[[noreturn]] void fail_at(std::string_view text, std::size_t offset, ErrorCode code, std::string message) {
    Error::Details details;
    details.code = code;
    details.message = std::move(message);
    details.position = position_at(text, offset);
    throw Error(std::move(details));
}

[[noreturn]] void fail_in(std::string path, ErrorCode code, std::string message) {
    Error::Details details;
    details.code = code;
    details.message = std::move(message);
    details.path = std::move(path);
    throw Error(std::move(details));
}

[[noreturn]] void fail_kind(std::string path, std::string_view wanted, const Value& found) {
    fail_in(std::move(path), ErrorCode::wrong_kind,
            "expected " + std::string(wanted) + ", found " + std::string(to_string(found.kind())));
}

std::size_t mark_size(std::string_view text) noexcept {
    return text.substr(0, byte_order_mark.size()) == byte_order_mark ? byte_order_mark.size() : 0;
}

// Splits CSV text into records.
class CsvReader {
public:
    explicit CsvReader(std::string_view text) : text_(text), at_(mark_size(text)) {
        if (const std::size_t invalid = utf8::find_invalid(text); invalid != std::string_view::npos) {
            fail_at(text, invalid, ErrorCode::invalid_utf8, "the text is not UTF-8: " + describe(text, invalid));
        }
    }

    /// The next record that is not an empty line; false at the end of the text.
    bool next(std::vector<std::string>& fields) {
        while (at_ != text_.size() && line_break() > 0) {
            at_ += line_break();
        }
        if (at_ == text_.size()) {
            return false;
        }
        start_ = at_;
        fields.clear();
        places_.clear();
        for (;;) {
            places_.push_back(at_);
            fields.push_back(text_.substr(at_, 1) == "\"" ? quoted() : plain());
            if (at_ == text_.size()) {
                return true;
            }
            if (const std::size_t length = line_break(); length > 0) {
                at_ += length;
                return true;
            }
            ++at_;  // the comma
        }
    }

    /// Where the record begins, and where one of its fields does.
    std::size_t start() const noexcept { return start_; }
    std::size_t start_of_field(std::size_t column) const noexcept { return places_[column]; }

private:
    // The length of the line break at the current place, or 0.
    std::size_t line_break() const noexcept {
        if (text_.substr(at_, 2) == "\r\n") {
            return 2;
        }
        return text_.substr(at_, 1) == "\n" ? 1 : 0;
    }

    std::string plain() {
        const std::size_t start = at_;
        while (at_ != text_.size() && text_[at_] != ',' && line_break() == 0) {
            if (text_[at_] == '"') {
                fail_at(text_, at_, ErrorCode::invalid_table,
                        "a field with a quote in it must be in quotes, and the quote must be doubled");
            }
            if (text_[at_] == '\r') {
                fail_at(text_, at_, ErrorCode::invalid_table, "a carriage return without a line feed must be in quotes");
            }
            ++at_;
        }
        return std::string(text_.substr(start, at_ - start));
    }

    std::string quoted() {
        const std::size_t opening = at_;
        std::string field;
        for (;;) {
            const std::size_t quote = text_.find('"', at_ + 1);
            if (quote == std::string_view::npos) {
                fail_at(text_, opening, ErrorCode::invalid_table, "this quote is never closed");
            }
            field += text_.substr(at_ + 1, quote - at_ - 1);
            at_ = quote + 1;
            if (text_.substr(at_, 1) != "\"") {
                break;
            }
            field += '"';
        }
        if (at_ != text_.size() && text_[at_] != ',' && line_break() == 0) {
            fail_at(text_, at_, ErrorCode::invalid_table,
                    "expected ',' or the end of the line after the quoted field but found " + describe(text_, at_));
        }
        return field;
    }

    std::string_view text_;
    std::size_t at_;
    std::size_t start_ = 0;
    std::vector<std::size_t> places_;
};

Value field_value(std::string&& field, const CsvOptions& options, std::string_view text, std::size_t place) {
    if (options.numbers && is_number(field)) {
        ReadOptions reading;
        reading.huge_integers = options.huge_integers;
        ReadResult number = try_read(field, reading);
        if (number) {
            return std::move(number).value();
        }
        // It is too large. A floating point number stays a string, which loses nothing.
        if (options.huge_integers == HugeIntegers::refuse && field.find_first_of(".eE") == std::string::npos) {
            fail_at(text, place, number.error().code(), number.error().message());
        }
    }
    return Value(std::move(field));
}

// Adds a value as a field. `only_column` tells that nothing else stands on the line.
void append_field(std::string& out, const Value& value, bool only_column) {
    if (!value.is_string()) {
        if (!value.is_null()) {
            out += write(value);
        } else if (only_column) {
            out += "\"\"";  // an empty line would be skipped when it is read
        }
        return;
    }
    const std::string& text = value.as_string();
    if (utf8::find_invalid(text) != std::string_view::npos) {
        throw Error({ErrorCode::invalid_utf8, "the string is not UTF-8"});
    }
    // U+FEFF at the start of the table would be taken for a byte order mark and skipped.
    const bool looks_like_a_mark = out.empty() && mark_size(text) > 0;
    if (text.find_first_of(",\"\r\n") == std::string_view::npos && !(only_column && text.empty()) && !looks_like_a_mark) {
        out += text;
        return;
    }
    out += '"';
    for (const char character : text) {
        out.append(character == '"' ? 2 : 1, character);
    }
    out += '"';
}

}  // namespace

Value read_lines(TextView text, const ReadOptions& options) {
    const std::string_view view = text.view();
    check_size(view.size(), options.max_bytes);
    Array values;
    std::size_t number = 1;
    for (std::size_t start = mark_size(view); start < view.size(); ++number) {
        const std::size_t line_feed = std::min(view.find('\n', start), view.size());
        const std::string_view line = view.substr(start, line_feed - start);
        if (line.find_first_not_of(" \t\r") != std::string_view::npos) {
            try {
                values.append(Parser(line, 0, options).run());
            } catch (const Error& error) {
                if (error.code() == ErrorCode::no_value) {
                    // Only a comment. That is as good as an empty line.
                    start = line_feed + 1;
                    continue;
                }
                Error::Details details;
                details.code = error.code();
                details.message = error.message();
                details.position = error.position();
                details.position->line = number;
                details.position->offset += start;
                throw Error(std::move(details));
            }
        }
        start = line_feed + 1;
    }
    return values;
}

std::string write_lines(const Value& array, const WriteOptions& options) {
    if (!array.is_array()) {
        fail_kind("", "array", array);
    }
    WriteOptions line_options = options;
    line_options.layout = Layout::compact;
    line_options.final_line_break = true;
    std::string text;
    for (std::size_t index = 0; index < array.size(); ++index) {
        try {
            text += write(array[index], line_options);
        } catch (const Error& error) {
            fail_in(path_part(std::to_string(index)) + error.path().value_or(""), error.code(), error.message());
        }
    }
    return text;
}

Value read_csv(TextView text, const CsvOptions& options) {
    CsvReader reader(text.view());
    std::vector<std::string> names;
    Array rows;
    if (!reader.next(names)) {
        return rows;
    }
    Object known;
    for (const std::string& name : names) {
        if (known.contains(name)) {
            fail_at(text.view(), reader.start(), ErrorCode::repeated_name,
                    "the column name \"" + printable(name, 40) + "\" is repeated");
        }
        known.set(name, nullptr);
    }
    std::vector<std::string> fields;
    while (reader.next(fields)) {
        if (fields.size() != names.size()) {
            fail_at(text.view(), reader.start(), ErrorCode::invalid_table,
                    "expected " + std::to_string(names.size()) + " fields, as in the first line, but found " +
                        std::to_string(fields.size()));
        }
        Object row;
        row.reserve(names.size());
        for (std::size_t column = 0; column < names.size(); ++column) {
            row.set(names[column],
                    field_value(std::move(fields[column]), options, text.view(), reader.start_of_field(column)));
        }
        rows.append(std::move(row));
    }
    return rows;
}

std::string write_csv(const Value& table) {
    if (!table.is_array()) {
        fail_kind("", "array", table);
    }
    const Array& rows = table.as_array();
    Object columns;  // used as a list of names without repetition
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const std::string path = path_part(std::to_string(index));
        if (!rows[index].is_object()) {
            fail_kind(path, "object", rows[index]);
        }
        for (const auto& [name, value] : rows[index].as_object()) {
            if (value.is_array() || value.is_object()) {
                fail_kind(path + path_part(name), "a value without parts", value);
            }
            columns[name];
        }
    }
    if (columns.empty()) {
        if (!rows.empty()) {
            fail_in("", ErrorCode::invalid_table, "objects without members have no columns");
        }
        return "";
    }

    const bool only_column = columns.size() == 1;
    std::string text;
    const auto end_line = [&text] {
        text.pop_back();  // the comma after the last field
        text += "\r\n";
    };
    for (const auto& [name, unused] : columns) {
        append_field(text, name, only_column);
        text += ',';
    }
    end_line();
    const Value missing;
    for (std::size_t index = 0; index < rows.size(); ++index) {
        for (const auto& [name, unused] : columns) {
            const Value* const value = rows[index].find(name);
            try {
                append_field(text, value != nullptr ? *value : missing, only_column);
            } catch (const Error& error) {
                fail_in(path_part(std::to_string(index)) + path_part(name), error.code(), error.message());
            }
            text += ',';
        }
        end_line();
    }
    return text;
}

}  // namespace jsonconverter
