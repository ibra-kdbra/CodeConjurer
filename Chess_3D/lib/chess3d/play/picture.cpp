#include "chess3d/play/picture.hpp"

#include <algorithm>

#include "chess3d/base/numbers.hpp"
#include "chess3d/scene/lettering.hpp"

namespace play {

using chess::Color;
using chess::Kind;
using chess::noSquare;
using chess::Square;
using scene::Rect;
using scene::Vec3;

namespace {

constexpr ColorValue panelColor{0.11F, 0.12F, 0.15F, 1};
constexpr ColorValue textColor{0.93F, 0.93F, 0.90F, 1};
constexpr ColorValue softText{0.70F, 0.72F, 0.76F, 1};
constexpr ColorValue accent{0.98F, 0.80F, 0.36F, 1};
constexpr ColorValue buttonColor{0.21F, 0.23F, 0.28F, 1};
constexpr ColorValue buttonHover{0.32F, 0.36F, 0.44F, 1};
constexpr ColorValue whiteChip{0.90F, 0.86F, 0.76F, 1};
constexpr ColorValue blackChip{0.05F, 0.05F, 0.06F, 1};

constexpr ColorValue selectionGreen{0.25F, 0.90F, 0.40F, 1};
constexpr ColorValue targetBlue{0.30F, 0.65F, 1.0F, 1};
constexpr ColorValue targetTint{0.05F, 0.40F, 1.0F, 1};
constexpr ColorValue dangerRed{1.0F, 0.22F, 0.18F, 1};
constexpr float strokeWidth = 0.95F;  // of letters, in units of the letter grid

ColorValue faded(ColorValue c, float cover) {
    c[3] *= cover;
    return c;
}

std::array<float, 3> packed(Vec3 v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }

/// Draws on a plane that is given by an origin and the directions "right" and "down".
class Pen {
public:
    Pen(std::vector<Shape>& shapes, Vec3 origin, Vec3 right, Vec3 down) : shapes_(shapes), origin_(origin), right_(right), down_(down) {}

    void box(const Rect& r, ColorValue color, double radius = 0, double border = 0) {
        add(r.x + r.width / 2, r.y + r.height / 2, 1, 0, r.width / 2, r.height / 2, radius, border, color);
    }
    void disc(double x, double y, double radius, ColorValue color, double border = 0) { add(x, y, 1, 0, radius, radius, radius, border, color); }
    void line(double x0, double y0, double x1, double y1, double width, ColorValue color) {
        const double dx = x1 - x0;
        const double dy = y1 - y0;
        const double length = std::hypot(dx, dy);
        const double c = length > 0 ? dx / length : 1;
        const double s = length > 0 ? dy / length : 0;
        add((x0 + x1) / 2, (y0 + y1) / 2, c, s, (length + width) / 2, width / 2, width / 2, 0, color);
    }
    /// The text begins at x; the base line is at y.
    void text(std::string_view text, double x, double y, double size, ColorValue color) {
        const double unit = size / scene::unitsPerSize;
        while (!text.empty()) {
            const scene::Glyph& glyph = scene::glyphFor(scene::nextCharacter(text));
            for (const scene::Stroke& s : glyph.strokes)
                line(x + s.x0 * unit, y - s.y0 * unit, x + s.x1 * unit, y - s.y1 * unit, strokeWidth * unit, color);
            x += (glyph.width + scene::letterGap) * unit;
        }
    }
    void centredText(std::string_view content, const Rect& r, double size, ColorValue color) {
        const double width = scene::textWidth(content, size);
        text(content, r.x + (r.width - width) / 2, r.y + r.height / 2 + scene::capitalHeight / 2 * size / scene::unitsPerSize, size, color);
    }

private:
    void add(double x, double y, double c, double s, double halfLength, double halfWidth, double radius, double border, ColorValue color) {
        Shape shape;
        shape.centre = packed(origin_ + right_ * x + down_ * y);
        shape.along = packed(right_ * c + down_ * s);
        shape.across = packed(down_ * c - right_ * s);
        shape.halfLength = static_cast<float>(halfLength);
        shape.halfWidth = static_cast<float>(halfWidth);
        shape.radius = static_cast<float>(std::min({radius, halfLength, halfWidth}));
        shape.border = static_cast<float>(border);
        shape.color = color;
        shapes_.push_back(shape);
    }

    std::vector<Shape>& shapes_;
    Vec3 origin_;
    Vec3 right_;
    Vec3 down_;
};

double baseLine(double top, double size) { return top + size * (scene::lineDistance + 0.62) / 2; }

/// Several lines from the top of an area. If they are too many, the middle is left out, because a path has its name at the end.
void paragraph(Pen& pen, std::string_view text, const Rect& area, double size, ColorValue color) {
    const double step = size * scene::lineDistance;
    auto lines = scene::wrapText(text, size, area.width);
    const auto fit = static_cast<std::size_t>(std::max(1.0, std::floor(area.height / step + 1e-6)));
    if (lines.size() > fit) {
        const std::size_t first = fit / 2;
        lines[first] = scene::fitText(lines[first] + " ...", size, area.width);
        lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(first) + 1, lines.end() - static_cast<std::ptrdiff_t>(fit - first - 1));
    }
    double y = area.y;
    for (const std::string& line : lines) {
        pen.text(line, area.x, baseLine(y, size), size, color);
        y += step;
    }
}

void drawButton(Pen& pen, const scene::Button& button, double size, bool active, bool current = false) {
    pen.box(button.area, current ? ColorValue{0.25F, 0.42F, 0.32F, 1} : active ? buttonHover : buttonColor, size * 0.35);
    if (button.id == scene::ButtonId::FileRow) {
        pen.text(button.label, button.area.x + size * 0.5, button.area.y + button.area.height / 2 + size * 0.35, size, textColor);
        return;
    }
    const double textSize = scene::buttonTextSize(button, size);
    const double keySize = textSize * 0.8;
    const double gap = button.key.empty() ? 0 : textSize * 0.6;
    const double label = scene::textWidth(button.label, textSize);
    const double total = label + gap + scene::textWidth(button.key, keySize);
    const double x = button.area.x + (button.area.width - total) / 2;
    const double y = button.area.y + button.area.height / 2 + textSize * 0.35;
    pen.text(button.label, x, y, textSize, textColor);
    pen.text(button.key, x + label + gap, y, keySize, accent);
}

void drawCaptured(Pen& pen, const Session& session, const scene::Layout& layout) {
    const Rect& area = layout.captured;
    const double chip = area.height / 2 * 0.82;
    const int balance = session.materialBalance();
    double y = area.y;
    for (Color owner : {Color::Black, Color::White}) {
        // The first row shows what White has taken, the second what Black has taken.
        const auto pieces = session.captured(owner);
        const std::string ahead = owner == Color::Black ? (balance > 0 ? "+" + std::to_string(balance) : "") : (balance < 0 ? "+" + std::to_string(-balance) : "");
        const double textSpace = ahead.empty() ? 0 : scene::textWidth(ahead, layout.size) + chip * 0.4;
        const double step = std::min(chip * 1.08, pieces.empty() ? chip : (area.width - textSpace - chip) / std::max<double>(1, static_cast<double>(pieces.size()) - 1));
        double x = area.x;
        for (Kind kind : pieces) {
            const Rect r{x, y, chip, chip};
            pen.box(r, owner == Color::White ? whiteChip : blackChip, chip * 0.2);
            pen.box(r, faded(softText, 0.6F), chip * 0.2, std::max(1.0, chip * 0.05));
            pen.centredText(std::string(1, letterOf(kind)), r, chip * 0.75, owner == Color::White ? blackChip : whiteChip);
            x += step;
        }
        if (!ahead.empty()) pen.text(ahead, pieces.empty() ? area.x : x - step + chip * 1.3, y + chip / 2 + layout.size * 0.35, layout.size, textColor);
        y += area.height / 2;
    }
}

void drawMoves(Pen& pen, const Session& session, const scene::Layout& layout) {
    const Rect& area = layout.moves;
    if (area.width <= 0 || area.height <= 0) return;
    pen.box(area, {0.07F, 0.08F, 0.10F, 1}, layout.size * 0.3);
    const chess::Game& game = session.game();
    const double step = layout.size * scene::lineDistance;
    const double pad = layout.size * 0.4;
    const auto rows = static_cast<int>((area.height - pad) / step);
    const int offset = index(game.start().turn());
    const int total = (game.plyCount() + offset + 1) / 2;
    const int first = std::max(0, total - rows);
    const double numberWidth = scene::textWidth("888.", layout.size) + pad;
    const double column = (area.width - pad * 2 - numberWidth) / 2;
    for (int row = first; row < total; ++row) {
        const double y = baseLine(area.y + pad / 2 + (row - first) * step, layout.size);
        const std::string number = std::to_string(game.start().moveNumber() + row) + ".";
        const double numberSize = std::min(layout.size, layout.size * (numberWidth - pad) / std::max(1e-9, scene::textWidth(number, layout.size)));
        pen.text(number, area.x + pad, y, numberSize, softText);
        for (int side = 0; side < 2; ++side) {
            const int ply = row * 2 + side - offset;
            const double x = area.x + pad + numberWidth + side * column;
            if (ply == -1) pen.text("...", x, y, layout.size, softText);
            if (ply < 0 || ply >= game.plyCount()) continue;
            const std::string& san = game.plies()[static_cast<std::size_t>(ply)].san;
            const double size = std::min(layout.size, layout.size * (column - pad / 2) / scene::textWidth(san, layout.size));
            pen.text(san, x, y, size, ply + 1 == game.plyCount() ? accent : textColor);
        }
    }
}

void drawBox(Pen& pen, const Session& session, const scene::Layout& layout, const scene::BoxLayout& box, double width, double height,
             const Pointer& pointer) {
    pen.box({0, 0, width, height}, {0, 0, 0, 0.45F});
    pen.box(box.box, {0.14F, 0.155F, 0.19F, 1}, box.size * 0.6);
    pen.box(box.box, faded(accent, 0.55F), box.size * 0.6, std::max(1.0, box.size * 0.09));
    const double titleSize = std::min(box.size * 1.15, layout.size * 1.15);
    paragraph(pen, session.question(), box.title, titleSize, accent);
    const auto& help = scene::helpLines();
    for (std::size_t i = 0; i < box.lines.size(); ++i) {
        const Rect& line = box.lines[i];
        pen.text(help[i].keys, line.x, baseLine(line.y, box.size), box.size, textColor);
        pen.text(help[i].text, line.x + line.width * 0.36, baseLine(line.y, box.size), box.size, softText);
    }
    for (const scene::Button& button : box.buttons) {
        const bool current = button.id == scene::ButtonId::FileRow && static_cast<std::size_t>(button.row) == session.fileNumber();
        drawButton(pen, button, box.size, button.area.contains(pointer.x, pointer.y), current);
    }
}

/// The letters and numbers on the frame, turned towards the side from which the board is seen.
void drawCoordinates(std::vector<Shape>& marks, bool fromBlack) {
    const double sign = fromBlack ? -1 : 1;
    Pen pen(marks, {0, 0.004, 0}, {sign, 0, 0}, {0, 0, sign});
    constexpr ColorValue color{0.93F, 0.86F, 0.70F, 1};
    constexpr double size = 0.42;
    const double edge = 4 + scene::frameWidth / 2;
    for (int i = 0; i < 8; ++i) {
        const int seen = fromBlack ? 7 - i : i;
        const std::string file(1, static_cast<char>('a' + seen));
        const std::string rank(1, static_cast<char>('1' + seen));
        for (double side : {-1.0, 1.0}) {
            pen.centredText(file, {i - 4.0, side * edge - 0.5, 1, 1}, size, color);
            pen.centredText(rank, {side * edge - 0.5, 3.0 - i, 1, 1}, size, color);
        }
    }
}

void drawMarks(std::vector<Shape>& marks, const Session& session, const Pointer& pointer) {
    Pen pen(marks, {0, 0.003, 0}, {1, 0, 0}, {0, 0, 1});
    const auto square = [](Square s) {
        const Vec3 c = scene::centreOf(s);
        return Rect{c.x - 0.5, c.z - 0.5, 1, 1};
    };
    const chess::Game& game = session.game();
    if (!game.plies().empty()) {
        const chess::Move last = game.plies().back().move;
        for (Square s : {last.from(), last.to()}) {
            pen.box(square(s), {0.96F, 0.80F, 0.18F, 0.30F});
            Rect r = square(s);
            r = {r.x + 0.02, r.y + 0.02, r.width - 0.04, r.height - 0.04};
            pen.box(r, {1.0F, 0.86F, 0.25F, 0.95F}, 0.05, 0.05);
        }
    }
    if (session.selected() != noSquare) pen.box(square(session.selected()), faded(selectionGreen, 0.45F));
    for (chess::SquareSet set = session.targets(); set;) {
        const Square s = chess::popLowest(set);
        const Vec3 c = scene::centreOf(s);
        const bool under = s == pointer.square || s == session.marker();
        // The whole square is tinted, because the dot in its middle can be hidden behind the selected piece.
        pen.box(square(s), faded(targetTint, under ? 0.60F : 0.32F));
        if (!game.position().at(s)) pen.disc(c.x, c.z, under ? 0.22 : 0.15, faded(targetBlue, 0.95F));
    }
    if (session.marker() != noSquare) {
        Rect r = square(session.marker());
        r = {r.x + 0.05, r.y + 0.05, r.width - 0.1, r.height - 0.1};
        pen.box(r, {1, 1, 1, 0.95F}, 0.08, 0.06);
    }
}

}  // namespace

std::optional<scene::BoxLayout> boxFor(const Session& session, const scene::Layout& layout, double width, double height) {
    using scene::Button;
    using scene::ButtonId;
    switch (session.dialog()) {
        case Dialog::None: return std::nullopt;
        case Dialog::Help: return scene::layoutHelp(layout, width, height);
        case Dialog::Files: {
            std::vector<std::string> names;
            for (const auto& path : session.files()) names.push_back(path.filename().string());
            return scene::layoutFiles(layout, width, height, names, session.fileNumber());
        }
        case Dialog::Promotion:
            return scene::layoutQuestion(layout, width, height, session.question(),
                                         {{ButtonId::Queen, {}, "Queen", "1", 0},
                                          {ButtonId::Rook, {}, "Rook", "2", 0},
                                          {ButtonId::Bishop, {}, "Bishop", "3", 0},
                                          {ButtonId::Knight, {}, "Knight", "4", 0}});
        default:
            return scene::layoutQuestion(layout, width, height, session.question(),
                                         {{ButtonId::Yes, {}, "Yes", "Y", 0}, {ButtonId::No, {}, "No", "N", 0}});
    }
}

Picture compose(const Session& session, const scene::Layout& layout, const scene::View& view, double width, double height,
                const Pointer& pointer, bool softShadows) {
    Picture picture;
    const chess::Position& position = session.game().position();
    const auto flights = session.flights();
    const chess::Move waiting = session.promotion();
    const Square dragged = session.dragging() && pointer.draggedFar && pointer.surface ? session.selected() : noSquare;

    const auto add = [&](chess::Piece piece, Vec3 place, std::optional<ColorValue> outline) { picture.pieces.push_back({piece, place, outline}); };
    for (chess::SquareSet set = position.occupied(); set;) {
        const Square s = chess::popLowest(set);
        const chess::Piece piece = position.at(s);
        const bool flying = std::any_of(flights.begin(), flights.end(), [s](const Flight& f) { return f.to == s; });
        if (flying || (waiting && (s == waiting.from() || s == waiting.to()))) continue;
        std::optional<ColorValue> outline;
        if (piece.kind == Kind::King && piece.color == position.turn() && position.inCheck()) outline = dangerRed;
        if (session.targets() & chess::bit(s)) outline = s == pointer.square || s == session.marker() ? ColorValue{0.65F, 0.85F, 1, 1} : targetBlue;
        if (s == session.selected()) outline = selectionGreen;
        Vec3 place = scene::centreOf(s);
        if (s == dragged) {
            const double reach = 4;  // farther out it would leave the space between the near and the far limit of the view
            place = {std::clamp(pointer.surface->x, -reach, reach), 0.25, std::clamp(pointer.surface->z, -reach, reach)};
        }
        add(piece, place, outline);
    }
    if (waiting) add(position.at(waiting.from()), scene::centreOf(waiting.to()), selectionGreen);
    for (const Flight& f : flights) {
        const double t = f.progress * f.progress * (3 - 2 * f.progress);
        Vec3 place = scene::centreOf(f.from) * (1 - t) + scene::centreOf(f.to) * t;
        place.y = scene::flightHeight * 4 * t * (1 - t);
        add(f.piece, place, std::nullopt);
        if (f.captured && f.progress < 0.85) add(f.captured, scene::centreOf(f.capturedOn), std::nullopt);
    }

    drawCoordinates(picture.marks, view.eye().z < 0);
    if (softShadows) {
        Pen pen(picture.marks, {0, 0.002, 0}, {1, 0, 0}, {0, 0, 1});
        for (const PieceDrawing& piece : picture.pieces) {
            const float cover = static_cast<float>(0.75 / (1 + 2 * piece.place.y));
            pen.disc(piece.place.x, piece.place.z, 0.6, {0, 0, 0, cover}, -1);
        }
    }
    drawMarks(picture.marks, session, pointer);

    Pen pen(picture.flat, {0, 0, 0}, {1, 0, 0}, {0, 1, 0});
    pen.box(layout.panel, panelColor);
    std::string headline = session.headline();
    if (session.thinking()) headline += " " + base::formatDecimal(session.thinkingSeconds(), 1) + " s";
    const bool alarm = session.game().over() || position.inCheck();
    const double headlineSize = scene::sizeThatFits(headline, layout.headline.width, layout.headline.height, layout.size * 1.25, layout.size * 0.7);
    paragraph(pen, headline, layout.headline, headlineSize, alarm ? accent : textColor);
    const double noticeSize = scene::sizeThatFits(session.notice(), layout.notice.width, layout.notice.height, layout.size * 0.85, layout.size * 0.6);
    paragraph(pen, session.notice(), layout.notice, noticeSize, softText);
    drawCaptured(pen, session, layout);
    drawMoves(pen, session, layout);
    for (const scene::Button& button : layout.buttons)
        drawButton(pen, button, layout.size, session.dialog() == Dialog::None && button.area.contains(pointer.x, pointer.y));
    pen.centredText(session.twoPlayers() ? "Two players" : "Level " + std::to_string(session.level()), layout.level, layout.size, textColor);

    if (const auto box = boxFor(session, layout, width, height)) drawBox(pen, session, layout, *box, width, height, pointer);
    return picture;
}

}  // namespace play
