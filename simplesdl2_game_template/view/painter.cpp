#include "painter.hpp"
#include "muster/map.hpp"

#include <SDL.h>
#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <unordered_set>

#include "muster/text.hpp"
#include "strokes.hpp"

namespace muster {
namespace {

constexpr std::uint32_t outsideColour = 0xC4C8CC;
constexpr std::uint32_t groundColour = 0xFFFFFF;
constexpr std::uint32_t wallColour = 0x4A5058;
constexpr std::uint32_t frameColour = 0x000000;
constexpr std::uint32_t signColour = 0xFFFFFF;
constexpr std::uint32_t wayColour = 0x2A9D4B;
constexpr std::uint32_t areaColour = 0x2F6FDE;
constexpr std::uint32_t refusedColour = 0xD9480F;
constexpr std::uint32_t textColour = 0x202428;
constexpr double frameWidth = 4;

constexpr std::array<std::array<const char*, 2>, 18> help{{
    {"LEFT CLICK", "select a unit (shift: add or remove)"},
    {"LEFT DRAG", "select an area (shift: add)"},
    {"DOUBLE CLICK", "select all visible units of this kind"},
    {"CTRL + A", "select all"},
    {"CTRL + 1...9", "store a group, 1...9: call it"},
    {"RIGHT CLICK", "go there (shift: afterwards)"},
    {"ALT + LEFT DRAG", "move a unit by hand"},
    {"S", "stop"},
    {"N", "new unit at the mouse"},
    {"DELETE", "remove the selected units"},
    {"E", "edit walls: left drag draws, right click removes"},
    {"CTRL + S", "save as a map"},
    {"P", "pause"},
    {"ARROWS", "move the view, or drag with the middle button"},
    {"WHEEL", "zoom"},
    {"F1", "this help"},
    {"ESCAPE", "cancel, close"},
    {"ESCAPE TWICE", "end"},
}};

class Painting {
public:
    Painting(SDL_Renderer* renderer, const Commander& commander, const PictureSettings& settings)
        : renderer_(renderer),
          commander_(commander),
          settings_(settings),
          scale_(settings.pixelsPerPoint),
          zoom_(commander.camera().zoom() * scale_),
          brush_(renderer, 2 * scale_) {}

    void ground() {
        const World& world = commander_.world();
        brush_.fill({0, 0, commander_.camera().width() * scale_, commander_.camera().height() * scale_}, outsideColour);
        brush_.fill(toPicture(Rect{0, 0, world.width(), world.height()}), groundColour);
        for (const Wall& wall : world.walls()) brush_.fill(toPicture(wall.area), wallColour);
        if (const auto draft = commander_.draft()) brush_.fill(toPicture(draft->wall), draft->possible ? wallColour : refusedColour, 0.5);
    }

    void ways() {
        for (const UnitId id : commander_.selection()) {
            const auto unit = commander_.world().unit(id);
            if (!unit || !unit->target) continue;
            Point from = toPicture(commander_.shownPlace(*unit));
            for (const Point& corner : commander_.world().way(id)) {
                const Point to = toPicture(corner);
                brush_.line(from, to, wayColour);
                from = to;
            }
            from = toPicture(*unit->target);
            for (const Point& later : unit->further) {
                const Point to = toPicture(later);
                brush_.line(from, to, wayColour, 0.4);
                from = to;
            }
        }
    }

    void units(const Looks& looks) {
        const std::unordered_set<UnitId> selected(commander_.selection().begin(), commander_.selection().end());
        const Rect window = commander_.camera().visible();
        for (const Unit& unit : commander_.unitsFromBelow()) {
            const Point place = commander_.shownPlace(unit);
            const double half = unit.spec.size / 2;
            if (place.x + half < window.left || place.x - half > window.right || place.y + half < window.top || place.y - half > window.bottom) continue;
            const Point centre = toPicture(place);
            const double size = half * zoom_;
            const Rect square{centre.x - size, centre.y - size, centre.x + size, centre.y + size};
            const auto look = looks.find(unit.spec.kind);
            if (look != looks.end())
                look->second(brush_, unit, centre, size);
            else
                brush_.fill(square, unit.spec.colour);
            sign(unit, centre, size);
            if (selected.contains(unit.id)) brush_.frame(square, std::min(std::max(frameWidth * zoom_, 2.0), size / 2), frameColour);
        }
    }

    void orders() {
        if (const auto& mark = commander_.mark(); mark && settings_.now < mark->since + Commander::markTime) {
            const Point at = toPicture(mark->place);
            const double left = 1 - std::clamp((settings_.now - mark->since) / Commander::markTime, 0.0, 1.0);
            const double size = (6 + 14 * left) * scale_;
            const double pen = 2 * scale_;
            for (const double x : {-1.0, 1.0})
                for (const double y : {-1.0, 1.0}) {
                    const Point corner{at.x + x * size, at.y + y * size};
                    brush_.fill({std::min(corner.x, corner.x - x * size / 2), corner.y - pen / 2, std::max(corner.x, corner.x - x * size / 2), corner.y + pen / 2}, wayColour);
                    brush_.fill({corner.x - pen / 2, std::min(corner.y, corner.y - y * size / 2), corner.x + pen / 2, std::max(corner.y, corner.y - y * size / 2)}, wayColour);
                }
        }
        if (const auto area = commander_.area()) {
            const Rect r = toPicture(*area);
            brush_.fill(r, areaColour, 0.15);
            brush_.frame(r, 2 * scale_, areaColour);
        }
    }

    void words() {
        const double margin = 8 * scale_;
        const double line = brush_.lineHeight();
        double y = margin;
        const auto say = [&](const std::string& text) {
            if (text.empty()) return;
            brush_.fill({margin / 2, y - margin / 4, margin * 1.5 + brush_.textWidth(text), y + line - margin / 4}, groundColour, 0.8);
            brush_.text({margin, y}, text, textColour);
            y += line + margin / 4;
        };
        say(settings_.status);
        if (commander_.editing()) say("EDITING WALLS (E: end)");
        if (commander_.paused()) say("PAUSE (P: go on)");
        say(commander_.message(settings_.now));
    }

    void helpTable() {
        if (!commander_.helpIsOpen()) return;
        const double width = commander_.camera().width() * scale_;
        const double height = commander_.camera().height() * scale_;
        std::size_t left = 0;  // letters
        std::size_t right = 0;
        for (const auto& [key, meaning] : help) {
            left = std::max(left, std::strlen(key));
            right = std::max(right, std::strlen(meaning));
        }
        // Small letters in a small window. The empty line and the four letters are the margin and the gap.
        const double most = std::min(width / (static_cast<double>(left + right + 6) * strokes::advance),
                                     height / (static_cast<double>(help.size() + 2) * strokes::lineHeight));
        const double unit = std::clamp(most, scale_, 2 * scale_);
        Brush brush(renderer_, unit);
        const double letter = strokes::advance * unit;
        const Point size{static_cast<double>(left + right + 4) * letter, static_cast<double>(help.size() + 1) * brush.lineHeight()};
        const Point corner{std::max(0.0, (width - size.x) / 2), std::max(0.0, (height - size.y) / 2)};
        const Rect sheet{corner.x, corner.y, corner.x + size.x, corner.y + size.y};
        brush.fill(sheet, groundColour);
        brush.frame(sheet, unit, textColour);
        double y = corner.y + brush.lineHeight() * 0.7;
        for (const auto& [key, meaning] : help) {
            brush.text({corner.x + letter, y}, key, areaColour);
            brush.text({corner.x + static_cast<double>(left + 3) * letter, y}, meaning, textColour);
            y += brush.lineHeight();
        }
    }

private:
    Point toPicture(Point world) const {
        const Point p = commander_.camera().toWindow(world);
        return {p.x * scale_, p.y * scale_};
    }
    Rect toPicture(const Rect& r) const {
        const Point a = toPicture(Point{r.left, r.top});
        const Point b = toPicture(Point{r.right, r.bottom});
        return {a.x, a.y, b.x, b.y};
    }

    // Resting: no sign. Moving: an arrow. Waiting: three dots. Held: a small square.
    void sign(const Unit& unit, Point centre, double size) {
        const double s = size * 0.3;
        if (unit.state == State::Moving) {
            const std::vector<Point> way = commander_.world().way(unit.id);
            Point ahead{0, -1};
            if (!way.empty()) {
                const double length = distance(unit.position, way.front());
                if (length > 0) ahead = {(way.front().x - unit.position.x) / length, (way.front().y - unit.position.y) / length};
            }
            const Point aside{-ahead.y, ahead.x};
            brush_.convex({{centre.x + ahead.x * s * 1.4, centre.y + ahead.y * s * 1.4},
                           {centre.x - ahead.x * s + aside.x * s, centre.y - ahead.y * s + aside.y * s},
                           {centre.x - ahead.x * s - aside.x * s, centre.y - ahead.y * s - aside.y * s}},
                          signColour);
        } else if (unit.state == State::Waiting) {
            for (const double dx : {-1.5, 0.0, 1.5})
                brush_.fill({centre.x + dx * s - s * 0.4, centre.y - s * 0.4, centre.x + dx * s + s * 0.4, centre.y + s * 0.4}, signColour);
        } else if (unit.state == State::Held) {
            brush_.frame({centre.x - s, centre.y - s, centre.x + s, centre.y + s}, s * 0.4, signColour);
        }
    }

    SDL_Renderer* renderer_;
    const Commander& commander_;
    const PictureSettings& settings_;
    double scale_;
    double zoom_;  // pixels of the picture for one of the world
    Brush brush_;
};

struct Release {
    void operator()(SDL_Surface* surface) const { SDL_FreeSurface(surface); }
    void operator()(SDL_Renderer* renderer) const { SDL_DestroyRenderer(renderer); }
};

}  // namespace

void paint(SDL_Renderer* renderer, const Commander& commander, const Looks& looks, const PictureSettings& settings) {
    Painting painting(renderer, commander, settings);
    painting.ground();
    painting.ways();
    painting.units(looks);
    painting.orders();
    painting.words();
    painting.helpTable();
}

void writePicture(const std::string& path, const Commander& commander, const Looks& looks, double now) {
    const int width = commander.camera().width();
    const int height = commander.camera().height();
    const std::unique_ptr<SDL_Surface, Release> surface(SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888));
    if (!surface) throw std::runtime_error(std::string("no memory for a picture: ") + SDL_GetError());
    const std::unique_ptr<SDL_Renderer, Release> renderer(SDL_CreateSoftwareRenderer(surface.get()));
    if (!renderer) throw std::runtime_error(std::string("the picture cannot be drawn: ") + SDL_GetError());
    PictureSettings settings;
    settings.now = now;
    paint(renderer.get(), commander, looks, settings);
    SDL_RenderFlush(renderer.get());

    std::string bytes = "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
    for (int y = 0; y < height; ++y) {
        const auto* row = reinterpret_cast<const Uint32*>(static_cast<const char*>(surface->pixels) + static_cast<std::ptrdiff_t>(y) * surface->pitch);
        for (int x = 0; x < width; ++x)
            for (const int shift : {16, 8, 0}) bytes += static_cast<char>(row[x] >> shift & 255);
    }
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0 || S_ISREG(info.st_mode)) {
        if (const auto error = saveFile(path, bytes)) throw FileError(*error);
        return;
    }
    // A pipe or a device cannot be replaced, it is written to.
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) throw FileError(path + ": " + std::strerror(errno));
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    const int error = errno;
    if (std::fclose(file) == 0 && written) return;
    throw FileError(path + ": " + std::strerror(written ? errno : error));
}

}  // namespace muster
