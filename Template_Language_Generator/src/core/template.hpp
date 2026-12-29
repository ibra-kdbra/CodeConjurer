// The template language: {{name}}, {{name|filter}}, {{#name}}...{{/name}}, {{^name}}...{{/name}},
// {{! comment }} and {{lbrace}}.
#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/errors.hpp"

namespace cgen {

constexpr std::size_t max_template_depth = 32;
constexpr std::size_t max_file_size = 1024 * 1024;

// An error in a template, with its place in the message: "FILE:LINE:COLUMN: reason".
class TemplateError : public Failure {
public:
    TemplateError(std::string_view file, std::size_t line, std::size_t column, const std::string& reason);
};

// What a template can use.
class Values {
public:
    using Item = std::map<std::string, std::string, std::less<>>;

    void add_text(const std::string& name, std::string value);       // safe at every place
    void add_free_text(const std::string& name, std::string value);  // needs a filter
    void add_condition(const std::string& name, bool value);
    // Every item has the same fields. The names are given separately, because the list can be empty.
    void add_list(const std::string& name, std::vector<std::string> fields, std::vector<Item> items);

private:
    friend struct TemplateNode;
    friend class TemplateReader;
    friend class TemplateWriter;

    enum class Kind { text, free_text, condition, list };
    struct Value {
        Kind kind = Kind::text;
        std::string text;
        bool is_true = false;
        std::vector<std::string> fields;
        std::vector<Item> items;
    };

    std::map<std::string, Value, std::less<>> values_;
};

// Returns the text with everything inserted. The whole template is checked, also the parts
// that are left out because of a condition. "file" is used in messages only.
std::string expand_template(std::string_view source, std::string_view file, const Values& values);

}  // namespace cgen
