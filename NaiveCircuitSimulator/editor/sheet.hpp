#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nodewise/circuit.hpp"
#include "nodewise/simulate.hpp"

namespace nodewise::editor {

struct Point {  // on the grid
    int x = 0;
    int y = 0;
};
inline bool operator==(const Point& a, const Point& b) { return a.x == b.x && a.y == b.y; }
inline bool operator!=(const Point& a, const Point& b) { return !(a == b); }
inline bool operator<(const Point& a, const Point& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; }

inline constexpr std::size_t longest_value = 64;  // characters of a value that is typed in
inline constexpr std::size_t most_symbols = 2000;

// A part on the sheet. The names of its nodes follow from the points, so part.first and part.second stay empty.
struct Symbol {
    Part part;
    Point first;
    Point second;
};

// A circuit as a drawing on a grid. Parts are connected where they share a point, or where their points have the same
// name; the latter keeps files readable whose parts cannot all be drawn side by side.
//
// Every change either happens completely or returns the reason why not, in words for the user. An empty text means
// success. All changes can be taken back.
class Sheet {
public:
    Sheet() = default;
    // Uses the positions in the circuit if every part has one and they fit together; otherwise arranges the parts.
    // Throws Error when there are parts without a symbol (E, G, F, H) or too many.
    explicit Sheet(const Circuit& circuit);

    const std::vector<Symbol>& symbols() const { return drawing_.symbols; }
    std::optional<std::size_t> between(Point a, Point b) const;
    std::optional<std::string> node_at(Point point) const;
    const std::map<Point, std::string>& nodes() const { return drawing_.nodes; }
    bool was_arranged() const { return was_arranged_; }

    std::string place(PartKind kind, Point first, Point second);  // between neighbouring points only
    std::string erase(std::size_t symbol);
    std::string move(std::size_t symbol, int dx, int dy);
    std::string rotate(std::size_t symbol);  // a quarter turn around its first point
    std::string flip(std::size_t symbol);    // exchanges the ends
    std::string set_value(std::size_t symbol, std::string_view text);
    std::string set_reference(Point point);

    bool undo();
    bool redo();

    // The node that is the reference: the one marked, or else the second node of the first source. Empty if neither.
    std::string reference() const;
    // The drawing as a circuit with positions. The reference has the name 0 there.
    Circuit circuit() const;
    std::string name_in_circuit(const std::string& node) const;

private:
    struct Drawing {
        std::vector<Symbol> symbols;
        std::map<Point, std::string> nodes;
        Circuit frame;  // title, options, models, analyses and outputs, without parts
    };

    std::string commit(Drawing changed);
    std::string can_lie(Point first, Point second, std::optional<std::size_t> except) const;
    static void name_points(Drawing& drawing);
    bool use_positions(const Circuit& circuit);
    void arrange(const Circuit& circuit);
    std::string put(std::size_t symbol, Point first, Point second);

    Drawing drawing_;
    std::vector<Drawing> past_;
    std::vector<Drawing> future_;
    bool was_arranged_ = false;
};

// The operating point of the drawing, or the reason why there is none.
struct Answer {
    std::optional<OperatingPoint> point;
    std::string error;
    std::vector<std::string> faulty;  // names of parts and nodes, as in the circuit
};
Answer solve(const Sheet& sheet);

// "4.7 kohm", empty for parts without a value.
std::string value_text(const Part& part);

}  // namespace nodewise::editor
