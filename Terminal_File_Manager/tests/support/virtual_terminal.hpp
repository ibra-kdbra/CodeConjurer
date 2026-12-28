// A small terminal in memory. It understands the control sequences the program is allowed to send and remembers
// everything else as an error, so a test notices when text from outside reaches the terminal unfiltered.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace test {

class VirtualTerminal {
public:
    VirtualTerminal(int rows, int columns);

    void feed(std::string_view bytes);
    // The new picture is full of '#': a program that relies on what was there before is found out.
    void resize(int rows, int columns);

    // From now on emoji are joined with a skin colour or a joiner before them, as many terminals do it.
    void join_emoji() { joins_ = true; }

    int rows() const { return rows_; }
    int columns() const { return columns_; }
    std::string line(int row) const;              // without spaces at the end
    std::string styled_line(int row) const;       // with attributes as {1;7} in front of the cells they begin at
    std::vector<std::string> lines() const;
    std::vector<std::string> styled_lines() const;
    std::string all() const;                      // all lines, joined by line breaks
    bool shows(std::string_view text) const { return all().find(text) != std::string::npos; }

    bool alternative_screen() const { return alternative_; }
    bool cursor_visible() const { return cursor_visible_; }
    bool wraps() const { return wraps_; }
    bool marks_paste() const { return marks_paste_; }
    int cursor_row() const { return row_; }
    int cursor_column() const { return column_; }
    bool style_is_standard() const { return style_.empty(); }
    // Sequences and characters that must not be sent.
    const std::vector<std::string>& errors() const { return errors_; }
    // Text or cursor outside the picture. Right after a change of size this is normal: the program may still have been
    // writing for the old one.
    const std::vector<std::string>& misplaced() const { return misplaced_; }
    std::size_t bytes_received() const { return received_; }

private:
    struct Cell {
        std::string glyph = " ";
        int width = 1;
        std::string style;
    };
    using Grid = std::vector<std::vector<Cell>>;

    Grid blank_grid(const std::string& glyph) const;
    void put(const std::string& glyph, int width);
    bool join(const std::string& glyph, char32_t value);
    void sequence(const std::string& parameters, char final);
    void set_style(const std::string& parameters);

    int rows_;
    int columns_;
    Grid grid_;
    Grid hidden_;
    int row_ = 0;
    int column_ = 0;
    std::string style_;
    bool alternative_ = false;
    bool cursor_visible_ = true;
    bool wraps_ = true;
    bool marks_paste_ = false;
    bool joins_ = false;
    std::string pending_;
    std::vector<std::string> errors_;
    std::vector<std::string> misplaced_;
    std::size_t received_ = 0;
};

}  // namespace test
