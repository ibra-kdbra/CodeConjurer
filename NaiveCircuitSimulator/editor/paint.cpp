// How the editor looks: Session::draw() and what it needs.

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

#include "layout.hpp"
#include "nodewise/quantity.hpp"
#include "session.hpp"

namespace nodewise::editor {

namespace {

constexpr Color sheet_color{18, 33, 44};
constexpr Color strip_color{27, 47, 61};
constexpr Color button_color{46, 78, 97};
constexpr Color dot_color{70, 98, 114};
constexpr Color part_color{226, 221, 205};
constexpr Color label_color{168, 190, 200};
constexpr Color voltage_color{140, 214, 165};
constexpr Color focus_color{255, 190, 80};
constexpr Color fault_color{255, 110, 100};
constexpr Color current_color{110, 190, 255};

constexpr double smallest_scale_with_texts = 48;
constexpr std::size_t longest_label = 14;

std::string shortened(const std::string& text) {
    return text.size() <= longest_label ? text : text.substr(0, longest_label - 2) + "..";
}

// Coordinates along a part: `t` from -1 at one end of its body to 1 at the other, `s` across.
class PartFrame {
public:
    PartFrame(Spot first, Spot second) : middle_{(first.x + second.x) / 2, (first.y + second.y) / 2} {
        const double length = std::max(1.0, std::hypot(second.x - first.x, second.y - first.y));
        half_ = std::min(length * 0.3, 30.0);
        along_ = {(second.x - first.x) / length, (second.y - first.y) / length};
    }
    Spot at(double t, double s) const {
        return {middle_.x + half_ * (t * along_.x - s * along_.y), middle_.y + half_ * (t * along_.y + s * along_.x)};
    }
    double half() const { return half_; }
    Spot along() const { return along_; }

private:
    Spot middle_;
    Spot along_;
    double half_;
};

void draw_symbol(Canvas& canvas, PartKind kind, Spot first, Spot second, double thickness, Color color) {
    const PartFrame frame(first, second);
    const auto stroke = [&](std::initializer_list<std::pair<double, double>> places) {
        std::vector<Spot> spots;
        for (const auto& [t, s] : places) spots.push_back(frame.at(t, s));
        canvas.path(spots, thickness, color);
    };
    double body = 1;  // where the leads end
    switch (kind) {
        case PartKind::resistor: stroke({{-1, -0.36}, {1, -0.36}, {1, 0.36}, {-1, 0.36}, {-1, -0.36}}); break;
        case PartKind::capacitor:
            body = 0.2;
            stroke({{-0.2, -0.75}, {-0.2, 0.75}});
            stroke({{0.2, -0.75}, {0.2, 0.75}});
            break;
        case PartKind::inductor: {
            std::vector<Spot> spots;
            constexpr int steps = 48;
            for (int i = 0; i <= steps; ++i) {
                const double turn = 4.0 * i / steps;  // four half circles
                spots.push_back(frame.at(-1 + turn / 2, -0.45 * std::fabs(std::sin(turn * 3.14159265358979))));
            }
            canvas.path(spots, thickness, color);
            break;
        }
        case PartKind::diode:
            body = 0.5;
            stroke({{-0.5, -0.6}, {-0.5, 0.6}, {0.5, 0}, {-0.5, -0.6}});
            stroke({{0.5, -0.6}, {0.5, 0.6}});
            break;
        case PartKind::voltage_source:
            body = 0.8;
            canvas.ring(frame.at(0, 0), 0.8 * frame.half(), thickness, color);
            stroke({{-0.6, 0}, {-0.2, 0}});
            stroke({{-0.4, -0.2}, {-0.4, 0.2}});
            stroke({{0.4, -0.2}, {0.4, 0.2}});
            break;
        case PartKind::current_source:
            body = 0.8;
            canvas.ring(frame.at(0, 0), 0.8 * frame.half(), thickness, color);
            stroke({{-0.45, 0}, {0.45, 0}});
            stroke({{0.15, -0.25}, {0.45, 0}, {0.15, 0.25}});
            break;
        default: body = 0; break;
    }
    canvas.line(first, frame.at(-body, 0), thickness, color);
    canvas.line(frame.at(body, 0), second, thickness, color);
}

// How far a symbol extends to its sides, relative to half the length of its body.
double breadth_of(PartKind kind) {
    switch (kind) {
        case PartKind::resistor: return 0.36;
        case PartKind::inductor: return 0.45;
        case PartKind::diode: return 0.6;
        case PartKind::capacitor: return 0.75;
        case PartKind::voltage_source:
        case PartKind::current_source: return 0.8;
        default: return 0.1;
    }
}

bool is_upright(Spot first, Spot second) { return std::fabs(first.y - second.y) > 0.3 * std::fabs(first.x - second.x); }

// An arrow beside the part, left of it or below, because the name is on the other side.
void draw_current(Canvas& canvas, Spot first, Spot second, bool forward) {
    const PartFrame frame(first, second);
    const double d = forward ? 1 : -1;
    const double side = (is_upright(first, second) ? second.y > first.y : second.x > first.x) ? 1.15 : -1.15;
    canvas.line(frame.at(-d, side), frame.at(d, side), 2.5, current_color);
    canvas.path({frame.at(0.6 * d, side - 0.25), frame.at(d, side), frame.at(0.6 * d, side + 0.25)}, 2.5, current_color);
}

std::vector<std::string> wrapped(const std::string& text, std::size_t width) {
    std::vector<std::string> lines;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t length = std::min(width, text.size() - at);
        if (at + length < text.size()) {
            const std::size_t blank = text.rfind(' ', at + length);
            if (blank != std::string::npos && blank > at) length = blank - at;
        }
        lines.push_back(text.substr(at, length));
        at += length;
        while (at < text.size() && text[at] == ' ') ++at;
    }
    return lines;
}

}  // namespace

void Session::draw(Canvas& canvas) const {
    canvas.fill(sheet_color);
    draw_sheet(canvas);
    draw_tools(canvas);
    draw_panel(canvas);
}

void Session::draw_sheet(Canvas& canvas) const {
    const Spot upper_left = on_sheet({layout::strip_width, 0});
    const Spot lower_right = on_sheet({static_cast<double>(width_), static_cast<double>(height_ - layout::panel_height)});
    for (double y = std::floor(upper_left.y); y <= lower_right.y; ++y) {
        for (double x = std::floor(upper_left.x); x <= lower_right.x; ++x)
            canvas.disc({origin_.x + x * scale_, origin_.y + y * scale_}, 1.5, dot_color);
    }

    std::set<std::string> faulty;
    for (const std::string& name : answer_.faulty) faulty.insert(fold_node(name));
    const Target focus = this->focus();
    const bool with_texts = scale_ >= smallest_scale_with_texts;
    const double size = std::clamp(scale_ / 11, 6.0, 12.0);
    const auto is_visible = [&](Spot a, Spot b) {
        return std::max(a.x, b.x) >= 0 && std::max(a.y, b.y) >= 0 && std::min(a.x, b.x) <= width_ && std::min(a.y, b.y) <= height_;
    };

    const auto& symbols = sheet_.symbols();
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        const Symbol& symbol = symbols[i];
        const Spot first = spot_of(symbol.first);
        const Spot second = spot_of(symbol.second);
        if (!is_visible(first, second)) continue;
        const bool has_focus = focus.symbol == i;
        const bool is_faulty = faulty.count(fold_name(symbol.part.name)) != 0;
        const Color color = is_faulty ? fault_color : (has_focus ? focus_color : part_color);
        draw_symbol(canvas, symbol.part.kind, first, second, has_focus || is_faulty ? 3 : 2, color);
        if (selection_.symbol == i) canvas.ring({(first.x + second.x) / 2, (first.y + second.y) / 2}, scale_ * 0.4, 1, focus_color);
        if (has_focus && answer_.point) {
            const double current = answer_.point->current(symbol.part.name);
            if (current != 0) draw_current(canvas, first, second, current > 0);
        }
        if (!with_texts) continue;
        const std::string name = shortened(symbol.part.name);
        const std::string value = shortened(value_text(symbol.part));
        const Spot middle{(first.x + second.x) / 2, (first.y + second.y) / 2};
        const PartFrame frame(first, second);
        const Spot along = frame.along();
        const double breadth = breadth_of(symbol.part.kind);
        // How far the symbol reaches to the side where the name is.
        const double room = 7 + frame.half() * (is_upright(first, second) ? std::fabs(along.x) + breadth * std::fabs(along.y)
                                                                          : std::fabs(along.y) + breadth * std::fabs(along.x));
        if (is_upright(first, second)) {
            canvas.text({middle.x + room, middle.y - size * 1.4}, size, name, color);
            canvas.text({middle.x + room, middle.y + size * 0.2}, size, value, label_color);
        } else {
            const std::string label = value.empty() ? name : name + " " + value;
            const double left = middle.x - Canvas::text_width(size, label) / 2;
            canvas.text({left, middle.y - room - size}, size, name, color);
            canvas.text({left + Canvas::text_width(size, name + " "), middle.y - room - size}, size, value, label_color);
        }
    }

    const std::string reference = sheet_.reference();
    for (const auto& [point, node] : sheet_.nodes()) {
        const Spot spot = spot_of(point);
        if (!is_visible(spot, spot)) continue;
        const std::string name = sheet_.name_in_circuit(node);
        const bool is_faulty = faulty.count(fold_node(name)) != 0;
        const bool has_focus = focus.point == point || selection_.point == point;
        const Color color = is_faulty ? fault_color : (has_focus ? focus_color : part_color);
        canvas.disc(spot, has_focus ? 6 : 4, color);
        if (fold_node(node) == fold_node(reference)) {
            // Three shorter and shorter lines below the point.
            canvas.line(spot, {spot.x, spot.y + 14}, 2, color);
            for (int bar = 0; bar < 3; ++bar) {
                const double half = 10 - 3.5 * bar;
                canvas.line({spot.x - half, spot.y + 14 + 4 * bar}, {spot.x + half, spot.y + 14 + 4 * bar}, 2, color);
            }
        }
        if (!with_texts) continue;
        const Spot corner{spot.x + 13, spot.y + 7};
        canvas.text(corner, size, shortened(node), is_faulty ? fault_color : label_color);
        if (answer_.point)
            canvas.text({corner.x, corner.y + size * 1.6}, size, format_engineering(answer_.point->voltage(name), "V", 4), voltage_color);
    }

    if (!drag_) return;
    if (drag_->kind == Drag::Kind::place) {
        const Spot from = spot_of(drag_->from);
        canvas.disc(from, 5, focus_color);
        if (const std::optional<Point> target = place_target())
            draw_symbol(canvas, layout::kind_of(tool_), from, spot_of(*target), 2, focus_color);
    } else if (drag_->kind == Drag::Kind::move) {
        const Point distance = move_distance();
        const Symbol& symbol = symbols[drag_->symbol];
        draw_symbol(canvas, symbol.part.kind, spot_of({symbol.first.x + distance.x, symbol.first.y + distance.y}),
                    spot_of({symbol.second.x + distance.x, symbol.second.y + distance.y}), 1.5, focus_color);
    }
}

void Session::draw_tools(Canvas& canvas) const {
    canvas.rectangle({0, 0}, layout::strip_width, height_, strip_color);
    for (int i = 0; i < tool_count; ++i) {
        const double top = i * layout::tool_height;
        const bool is_active = tool_ == static_cast<Tool>(i);
        if (is_active) canvas.rectangle({4, top + 3}, layout::strip_width - 8, layout::tool_height - 6, button_color);
        const Color color = is_active ? focus_color : part_color;
        const layout::ToolText& tool = layout::tools[i];
        canvas.text({9, top + 8}, 12, std::string(1, tool.key), color);
        const Spot left{28, top + 14};
        const Spot right{64, top + 14};
        if (static_cast<Tool>(i) == Tool::select) {
            canvas.path({{42, top + 6}, {42, top + 22}, {46, top + 18}, {53, top + 17}, {42, top + 6}}, 1.5, color);
        } else if (static_cast<Tool>(i) == Tool::erase) {
            canvas.line({40, top + 8}, {52, top + 20}, 2, color);
            canvas.line({52, top + 8}, {40, top + 20}, 2, color);
        } else {
            draw_symbol(canvas, layout::kind_of(static_cast<Tool>(i)), left, right, 1.5, color);
        }
        const double width = Canvas::text_width(6, tool.name);
        canvas.text({(layout::strip_width - width) / 2, top + 29}, 6, tool.name, is_active ? focus_color : label_color);
    }
}

void Session::draw_panel(Canvas& canvas) const {
    const double top = height_ - layout::panel_height;
    constexpr double size = 8;
    constexpr double line = 18;
    canvas.rectangle({0, top}, width_, layout::panel_height, strip_color);
    const auto columns = static_cast<std::size_t>(std::max(10.0, (width_ - 20) / Canvas::text_width(size, " ")));

    const std::string focus = focus_text();
    const std::string hint = "drag from point to point to place a part; select a part to see its values";
    canvas.text({10, top + 9}, size, focus.empty() ? hint : focus, focus.empty() ? label_color : part_color);

    // What was just done or is being typed comes first, then the reason why there is no solution.
    constexpr std::size_t rows = 3;
    std::size_t row = 0;
    const auto show = [&](const std::string& text, Color color, bool is_end_important) {
        const std::vector<std::string> lines = wrapped(text, columns);
        const std::size_t hidden = is_end_important && lines.size() > rows ? lines.size() - rows : 0;
        for (std::size_t i = hidden; i < lines.size() && row < rows; ++i)
            canvas.text({10, top + 9 + line * static_cast<double>(++row)}, size, lines[i], color);
    };
    // The cursor and the reason of a refusal are at the end of an entry, which can be longer than the panel.
    if (entry_) show(status(), entry_->refusal.empty() ? focus_color : fault_color, true);
    else show(message_, message_is_error_ ? fault_color : voltage_color, false);
    show(answer_.error, fault_color, false);
    canvas.text({10, top + 9 + line * (rows + 1)}, 7, "Enter value  T turn  F flip  G reference  Del erase  ^Z ^Y undo  ^O ^S file  Home fit", label_color);
}

}  // namespace nodewise::editor
