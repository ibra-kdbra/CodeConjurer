#include "json_writer.h"

#include <string>

#include "text.h"

namespace abidump {

void JsonWriter::new_line() { *out_ << '\n' << std::string(2 * has_members_.size(), ' '); }

void JsonWriter::before_value() {
    if (after_key_) {
        after_key_ = false;
        return;
    }
    if (has_members_.empty()) return;
    if (has_members_.back()) *out_ << ',';
    has_members_.back() = true;
    new_line();
}

void JsonWriter::begin(char bracket) {
    before_value();
    *out_ << bracket;
    has_members_.push_back(false);
}

void JsonWriter::end(char bracket) {
    const bool had_members = has_members_.back();
    has_members_.pop_back();
    if (had_members) new_line();
    *out_ << bracket;
    if (has_members_.empty()) *out_ << '\n';
}

void JsonWriter::key(std::string_view name) {
    before_value();
    *out_ << json_string(name) << ": ";
    after_key_ = true;
}

void JsonWriter::text(std::string_view value) {
    before_value();
    *out_ << json_string(value);
}

void JsonWriter::number(std::int64_t value) {
    before_value();
    *out_ << value;
}

void JsonWriter::number(std::uint64_t value) {
    before_value();
    *out_ << value;
}

void JsonWriter::boolean(bool value) {
    before_value();
    *out_ << (value ? "true" : "false");
}

void JsonWriter::null() {
    before_value();
    *out_ << "null";
}

void JsonWriter::address(std::uint64_t value) { text(hex(value)); }

}  // namespace abidump
