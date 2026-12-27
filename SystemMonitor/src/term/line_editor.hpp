// A line of text that is being typed. The text consists of bytes; editing works on what is seen as one character.
#pragma once

#include <string>
#include <string_view>

#include "term/keys.hpp"

namespace term {

class LineEditor {
public:
    explicit LineEditor(std::string text = {}) : text_(std::move(text)), cursor_(text_.size()) {}

    const std::string& text() const { return text_; }
    std::size_t cursor() const { return cursor_; }
    void replace(std::string text);
    void insert(std::string_view bytes);

    // Returns false for keys that do not edit, for example Enter.
    bool handle(const Key& key);

    // The part of the line that fits into the columns; the cursor is always inside.
    struct View {
        std::string shown;
        int cursor_column = 0;
    };
    View view(int columns, std::string_view mark) const;

private:
    std::size_t before_cursor() const;
    std::size_t after_cursor() const;

    std::string text_;
    std::size_t cursor_ = 0;
};

}  // namespace term
