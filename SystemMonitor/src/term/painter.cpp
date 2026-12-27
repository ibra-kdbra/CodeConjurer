#include "term/painter.hpp"

namespace term {
namespace {

std::string move_to(int row, int column) {
    return "\x1b[" + std::to_string(row + 1) + ";" + std::to_string(column + 1) + "H";
}

bool is_blank(const Cell& cell) { return cell.glyph == " " && cell.style == Style{}; }

// True for characters of several parts and for emoji. Some terminals join them with their neighbours, for example a
// thumb with the skin colour behind it, and others do not.
bool may_be_joined(const Cell& cell) {
    if (cell.glyph.empty()) return false;
    const auto first = static_cast<unsigned char>(cell.glyph[0]);
    const std::size_t length = first < 0x80 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
    return length == 4 || cell.glyph.size() > length;
}

}  // namespace

std::string Painter::style_sequence(const Style& style) const {
    std::string sequence = "\x1b[0";
    if (style.bold) sequence += ";1";
    if (style.dim) sequence += ";2";
    if (style.underline) sequence += ";4";
    if (style.reverse) sequence += ";7";
    if (depth_ != ColorDepth::none && style.color != Color::standard) {
        const bool extended = depth_ == ColorDepth::extended;
        switch (style.color) {
            case Color::standard: break;
            case Color::red: sequence += ";31"; break;
            case Color::green: sequence += ";32"; break;
            case Color::yellow: sequence += ";33"; break;
            case Color::orange: sequence += extended ? ";38;5;172" : ";33"; break;
            case Color::blue: sequence += ";34"; break;
            case Color::magenta: sequence += ";35"; break;
            case Color::cyan: sequence += ";36"; break;
        }
    }
    return sequence + "m";
}

std::string Painter::show(const Canvas& canvas) {
    std::string out;
    const bool everything = !shown_ || shown_->rows() != canvas.rows() || shown_->columns() != canvas.columns();
    if (everything) {
        out += "\x1b[0m\x1b[H\x1b[2J";
        shown_.emplace(canvas.rows(), canvas.columns());
    }

    Style style;  // every picture starts and ends with the standard style
    int pen_row = -1;
    int pen_column = -1;
    const auto go_to = [&](int row, int column) {
        if (pen_row != row || pen_column != column) out += move_to(row, column);
        pen_row = row;
        pen_column = column;
    };
    const auto use = [&](Style wanted) {
        if (depth_ == ColorDepth::none) wanted.color = Color::standard;
        if (style != wanted) out += style_sequence(wanted);
        style = wanted;
    };

    for (int row = 0; row < canvas.rows(); ++row) {
        bool changed = false;
        bool uncertain = false;
        for (int column = 0; column < canvas.columns(); ++column) {
            changed = changed || canvas.at(row, column) != shown_->at(row, column);
            uncertain = uncertain || may_be_joined(canvas.at(row, column)) || may_be_joined(shown_->at(row, column));
        }
        if (!changed) continue;
        if (uncertain) {
            // Nobody knows which cells such a row really covers, so old characters could remain between the new ones.
            go_to(row, 0);
            use({});
            out += "\x1b[K";
            shown_->fill(row, 0, canvas.columns(), " ");
        }

        int content_end = canvas.columns();
        while (content_end > 0 && is_blank(canvas.at(row, content_end - 1))) --content_end;

        for (int column = 0; column < content_end; ++column) {
            const Cell& cell = canvas.at(row, column);
            if (cell.width == 0 || cell == shown_->at(row, column)) continue;
            go_to(row, column);
            use(cell.style);
            out += cell.glyph;
            pen_column += cell.width;
            // Terminals do not agree on the width of every character. After an unusual one the position is set anew, so
            // that a disagreement cannot shift the rest of the line.
            if (static_cast<unsigned char>(cell.glyph[0]) >= 0x80) pen_row = -1;
        }
        for (int column = content_end; column < canvas.columns(); ++column) {
            if (is_blank(shown_->at(row, column))) continue;
            go_to(row, content_end);
            use({});
            out += "\x1b[K";
            break;
        }
    }
    use({});

    const auto same_place = [](const std::optional<Position>& a, const std::optional<Position>& b) {
        return a.has_value() == b.has_value() && (!a || (a->row == b->row && a->column == b->column));
    };
    if (canvas.cursor) {
        if (!out.empty() || !same_place(canvas.cursor, shown_->cursor)) {
            out += move_to(canvas.cursor->row, canvas.cursor->column) + "\x1b[?25h";
        }
    } else if (everything || shown_->cursor) {
        out += "\x1b[?25l";
    }
    shown_ = canvas;
    return out;
}

}  // namespace term
