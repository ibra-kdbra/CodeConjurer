#include "ground.hpp"

#include <array>

namespace muster {
namespace {

// Two for every size of a unit (with and without the resting units). If there are more, they are built again and again.
constexpr std::size_t layersKept = 96;
constexpr std::size_t changesKept = 4096;

}  // namespace

Ground::Ground(double width, double height)
    : world_{0, 0, width, height}, columns_(static_cast<int>(width / cell_) + 1), rows_(static_cast<int>(height / cell_) + 1) {
    cells_.resize(static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_));
}

std::size_t Ground::cellAt(double x, double y) const {
    const int c = std::clamp(static_cast<int>(x / cell_), 0, columns_ - 1);
    const int r = std::clamp(static_cast<int>(y / cell_), 0, rows_ - 1);
    return static_cast<std::size_t>(r) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(c);
}

// Calls visit(key, area) for all obstacles near the area, some of them more than once, until it returns false.
template <class Visitor>
void Ground::visitNear(const Rect& area, Visitor&& visit) const {
    const std::size_t first = cellAt(area.left, area.top);
    const std::size_t last = cellAt(area.right, area.bottom);
    const auto stride = static_cast<std::size_t>(columns_);
    for (std::size_t r = first / stride; r <= last / stride; ++r)
        for (std::size_t c = first % stride; c <= last % stride; ++c)
            for (const int key : cells_[r * stride + c])
                if (!visit(key, areas_.at(key))) return;
}

void Ground::add(int key, const Rect& area) {
    areas_[key] = area;
    order_.push_back(key);
    const std::size_t first = cellAt(area.left, area.top);
    const std::size_t last = cellAt(area.right, area.bottom);
    const auto stride = static_cast<std::size_t>(columns_);
    for (std::size_t r = first / stride; r <= last / stride; ++r)
        for (std::size_t c = first % stride; c <= last % stride; ++c) cells_[r * stride + c].push_back(key);
    changes_.push_back({key, area, true});
    ++version_;
}

void Ground::remove(int key) {
    const Rect area = areas_.at(key);
    areas_.erase(key);
    std::erase(order_, key);
    const std::size_t first = cellAt(area.left, area.top);
    const std::size_t last = cellAt(area.right, area.bottom);
    const auto stride = static_cast<std::size_t>(columns_);
    for (std::size_t r = first / stride; r <= last / stride; ++r)
        for (std::size_t c = first % stride; c <= last % stride; ++c) std::erase(cells_[r * stride + c], key);
    changes_.push_back({key, area, false});
    ++version_;
    if (changes_.size() > 2 * changesKept) {
        changes_.erase(changes_.begin(), changes_.end() - static_cast<std::ptrdiff_t>(changesKept));
        firstChange_ = version_ - static_cast<long>(changesKept);
    }
}

bool Ground::isFree(Point centre, double half) const {
    if (!holds(boundsFor(half), centre)) return false;
    const Rect square = squareAround(centre, half);
    bool free = true;
    visitNear(square, [&](int, const Rect& area) { return free = !overlaps(square, area); });
    return free;
}

bool Ground::isFreeOfWalls(Point centre, double half) const {
    if (!holds(boundsFor(half), centre)) return false;
    const Rect square = squareAround(centre, half);
    bool free = true;
    visitNear(square, [&](int key, const Rect& area) { return free = !isWall(key) || !overlaps(square, area); });
    return free;
}

Point Ground::nudge(Point centre, double half, bool wallsOnly) const {
    const auto isGood = [&](Point p) { return wallsOnly ? isFreeOfWalls(p, half) : isFree(p, half); };
    if (isGood(centre)) return centre;
    for (int ring = 1; ring <= 3; ++ring) {
        for (int dy = -ring; dy <= ring; ++dy) {
            for (int dx = -ring; dx <= ring; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != ring) continue;
                const Point near{centre.x + dx * tick, centre.y + dy * tick};
                if (isGood(near)) return near;
            }
        }
    }
    return centre;
}

Point Ground::slide(Point from, Point to, double half) const {
    to = clampInto(boundsFor(half), to);
    // The part of the line from p to q that is free: returns the axis of the obstacle (0 = x, 1 = y), or -1 if nothing is met.
    const auto advance = [&](Point& p, Point q) {
        const double dx = q.x - p.x;
        const double dy = q.y - p.y;
        const Rect box{std::min(p.x, q.x) - half, std::min(p.y, q.y) - half, std::max(p.x, q.x) + half, std::max(p.y, q.y) + half};
        double first = 2;
        int axis = -1;
        double edge = 0;
        visitNear(box, [&](int, const Rect& area) {
            const Rect r = grown(area, half);
            if (!enters(r, p, q)) return true;
            const double tx = dx > 0 ? (r.left - p.x) / dx : dx < 0 ? (r.right - p.x) / dx : -1;
            const double ty = dy > 0 ? (r.top - p.y) / dy : dy < 0 ? (r.bottom - p.y) / dy : -1;
            const double t = std::max(tx, ty);
            if (t < first) {
                first = t;
                axis = tx >= ty ? 0 : 1;
                edge = axis == 0 ? (dx > 0 ? r.left : r.right) : (dy > 0 ? r.top : r.bottom);
            }
            return true;
        });
        if (axis < 0) {
            p = q;
            return axis;
        }
        first = std::max(first, 0.0);
        Point hit = axis == 0 ? Point{edge, snap(p.y + dy * first)} : Point{snap(p.x + dx * first), edge};
        hit = nudge(hit, half);
        if (isFree(hit, half)) p = hit;
        return axis;
    };

    Point p = from;
    for (int turn = 0; turn < 200 && !(p == to); ++turn) {
        const Point before = p;
        const int axis = advance(p, to);
        if (axis == 0)
            advance(p, {p.x, to.y});
        else if (axis == 1)
            advance(p, {to.x, p.y});
        if (p == before) break;
    }
    return p;
}

std::shared_ptr<Layer> Ground::build(double half, bool wallsOnly) const {
    auto layer = std::make_shared<Layer>(world_, half);
    for (const int key : order_)
        if (!wallsOnly || isWall(key)) layer->add(key, areas_.at(key));
    return layer;
}

std::shared_ptr<Layer> Ground::layer(double half, bool wallsOnly) {
    auto at = std::find_if(kept_.begin(), kept_.end(), [&](const Kept& k) { return k.half == half && k.wallsOnly == wallsOnly; });
    if (at == kept_.end()) {
        if (kept_.size() >= layersKept)
            kept_.erase(std::min_element(kept_.begin(), kept_.end(), [](const Kept& a, const Kept& b) { return a.used < b.used; }));
        kept_.push_back({half, wallsOnly, version_, 0, build(half, wallsOnly)});
        at = kept_.end() - 1;
    }
    at->used = ++useCounter_;
    if (at->version == version_) return at->layer;

    const std::size_t behind = static_cast<std::size_t>(version_ - at->version);
    const bool tooOld = at->version < firstChange_ || behind > areas_.size() + 64;
    if (tooOld || at->layer->deadObstacles() > at->layer->liveObstacles() + 512) {
        at->layer = build(half, wallsOnly);
    } else {
        for (long v = at->version; v < version_; ++v) {
            const Change& change = changes_[static_cast<std::size_t>(v - firstChange_)];
            if (wallsOnly && !isWall(change.key)) continue;
            if (change.came)
                at->layer->add(change.key, change.area);
            else
                at->layer->remove(change.key);
        }
    }
    at->version = version_;
    return at->layer;
}

}  // namespace muster
