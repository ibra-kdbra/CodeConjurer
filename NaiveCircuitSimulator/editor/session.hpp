#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "canvas.hpp"
#include "sheet.hpp"

namespace nodewise::editor {

enum class Tool { select, erase, resistor, voltage_source, current_source, capacitor, inductor, diode, wire };
inline constexpr int tool_count = 9;

enum class Key { enter, escape, backspace, remove, fit, undo, redo, open, save, save_as };
enum class Button { left, right };

inline constexpr std::size_t longest_path = 1000;  // characters of a file name that is typed in

// Everything the editor does apart from talking to the window system and the disk: it receives what the user does,
// changes the sheet, and draws itself on a canvas.
class Session {
public:
    // Both sizes in pixels.
    Session(int width, int height);

    // ---- what the user does ----
    void resize(int width, int height);
    void pointer_moves(Spot spot);
    void button_down(Spot spot, Button button);
    void button_up(Spot spot, Button button);
    void wheel(Spot spot, int steps);
    void press(Key key);
    void type(std::string_view text);  // UTF-8
    void drop_file(const std::string& path);
    // False once when there are unsaved changes, which the status line then says; true on the second attempt.
    bool may_close();

    // ---- files ----
    struct FileRequest {
        bool save = false;  // otherwise read it and call open()
        std::string path;
    };
    // What the user wants from the disk. The answer is open(), saved() or report().
    std::optional<FileRequest> take_request();
    // Shows a netlist. Returns whether that was possible; if not, the status line tells why and nothing changes.
    bool open(const std::string& path, std::string_view netlist);
    void show(Sheet sheet, const std::string& path);
    void saved(const std::string& path);
    void report(std::string text, bool is_error);
    const std::string& netlist() const { return netlist_; }  // to be saved

    // ---- what there is to see ----
    void draw(Canvas& canvas) const;

    struct Target {  // a part or a point
        std::optional<std::size_t> symbol;
        std::optional<Point> point;
        explicit operator bool() const { return symbol || point; }
    };
    const Sheet& sheet() const { return sheet_; }
    const Answer& answer() const { return answer_; }
    Tool tool() const { return tool_; }
    const Target& selection() const { return selection_; }
    void select(Target target) { selection_ = target; }
    const std::string& path() const { return path_; }
    bool has_changes() const { return netlist_ != saved_netlist_; }
    bool is_asking() const { return entry_.has_value(); }
    std::string status() const;  // the entry with its label, or the last message
    std::string focus_text() const;  // about the part or point under the pointer, or else the selected one
    Spot spot_of(Point point) const;
    Spot tool_spot(Tool tool) const;  // the middle of its button

private:
    struct Entry {  // a line of text that is being typed
        enum class Purpose { value, open, save };
        Purpose purpose = Purpose::value;
        std::string label;
        std::string text;
        std::string refusal;
        std::size_t symbol = 0;
        bool is_cut = false;  // something that was typed is missing in the text
    };
    struct Drag {
        enum class Kind { place, move, pan };
        Kind kind = Kind::pan;
        Button button = Button::left;
        Spot last;              // pan
        Spot grabbed;           // move: on the sheet
        std::size_t symbol = 0;
        Point from;             // place
    };

    Spot on_sheet(Spot spot) const;  // in grid units
    Target target_at(Spot spot) const;
    Target focus() const;
    std::optional<Point> place_target() const;
    Point move_distance() const;
    void act(const std::string& refusal);  // after every attempt to change the sheet
    void refresh();
    void fit();
    void zoom(Spot spot, double factor);
    void command(char letter);
    void ask_for_value();
    void ask_for_path(bool save);
    void finish_entry();
    void change_selected(std::string (Sheet::*change)(std::size_t));

    void draw_sheet(Canvas& canvas) const;
    void draw_tools(Canvas& canvas) const;
    void draw_panel(Canvas& canvas) const;

    Sheet sheet_;
    Answer answer_;
    std::string netlist_;
    std::string saved_netlist_;
    std::string path_;
    std::optional<FileRequest> request_;

    int width_;
    int height_;
    Spot origin_;  // where the grid point (0, 0) is
    double scale_ = 0;

    Tool tool_ = Tool::select;
    Target selection_;
    Spot pointer_{-1, -1};
    std::optional<Drag> drag_;
    std::optional<Entry> entry_;
    std::string message_;
    bool message_is_error_ = false;
    bool warned_about_changes_ = false;
};

}  // namespace nodewise::editor
