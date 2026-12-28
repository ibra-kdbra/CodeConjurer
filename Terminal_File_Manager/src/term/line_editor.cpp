#include "term/line_editor.hpp"

#include <vector>

#include "term/text.hpp"

namespace term {

void LineEditor::replace(std::string text) {
    text_ = std::move(text);
    cursor_ = text_.size();
}

void LineEditor::insert(std::string_view bytes) {
    text_.insert(cursor_, bytes);
    cursor_ += bytes.size();
}

std::size_t LineEditor::before_cursor() const {
    std::size_t begin = 0;
    UnitReader reader(text_);
    while (const auto unit = reader.next()) {
        if (unit->end >= cursor_) return unit->begin;
        begin = unit->begin;
    }
    return begin;
}

std::size_t LineEditor::after_cursor() const {
    UnitReader reader(text_);
    while (const auto unit = reader.next()) {
        if (unit->end > cursor_) return unit->end;
    }
    return text_.size();
}

bool LineEditor::handle(const Key& key) {
    using Name = Key::Name;
    switch (key.name) {
        case Name::character: insert(key.text); return true;
        case Name::paste: {
            // A line break at the end of pasted text is not meant, one in the middle separates words.
            std::string text = key.text;
            text.erase(text.find_last_not_of("\r\n") + 1);
            for (char& c : text) {
                if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
            }
            insert(text);
            return true;
        }
        case Name::left: cursor_ = cursor_ == 0 ? 0 : before_cursor(); return true;
        case Name::right: cursor_ = after_cursor(); return true;
        case Name::home: cursor_ = 0; return true;
        case Name::end: cursor_ = text_.size(); return true;
        case Name::backspace:
            if (cursor_ > 0) {
                const std::size_t begin = before_cursor();
                text_.erase(begin, cursor_ - begin);
                cursor_ = begin;
            }
            return true;
        case Name::erase: text_.erase(cursor_, after_cursor() - cursor_); return true;
        case Name::control:
            if (key.text == "a") {
                cursor_ = 0;
            } else if (key.text == "e") {
                cursor_ = text_.size();
            } else if (key.text == "u") {
                text_.erase(0, cursor_);
                cursor_ = 0;
            } else if (key.text == "w") {
                std::size_t begin = cursor_;
                while (begin > 0 && text_[begin - 1] == ' ') --begin;
                while (begin > 0 && text_[begin - 1] != ' ') --begin;
                text_.erase(begin, cursor_ - begin);
                cursor_ = begin;
            } else {
                return false;
            }
            return true;
        default: return false;
    }
}

LineEditor::View LineEditor::view(int columns, std::string_view mark) const {
    if (columns <= 0) return {};
    if (columns == 1) return {" ", 0};

    std::vector<Unit> units;
    std::size_t cursor_unit = 0;
    UnitReader reader(text_);
    while (const auto unit = reader.next()) {
        units.push_back(*unit);
        if (unit->end <= cursor_) cursor_unit = units.size();
    }

    // One column is kept for the cursor behind the last character, or for the mark that more follows.
    const int room = columns - 1;
    std::size_t first = 0;
    int before = cursor_unit < units.size() ? units[cursor_unit].width : 0;
    for (std::size_t index = 0; index < cursor_unit; ++index) before += units[index].width;
    View view;
    if (before > room) {
        view.shown = clip(mark, 1);
        view.cursor_column = 1;
        while (first < cursor_unit && before > room - 1) before -= units[first++].width;
    }
    int used = view.cursor_column;
    for (std::size_t index = first; index < units.size(); ++index) {
        if (used + units[index].width > room) {
            view.shown += clip(mark, 1);
            break;
        }
        view.shown += units[index].shown;
        used += units[index].width;
        if (index < cursor_unit) view.cursor_column = used;
    }
    return view;
}

}  // namespace term
