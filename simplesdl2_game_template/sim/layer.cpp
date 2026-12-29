#include "layer.hpp"

#include <limits>

namespace muster {
namespace {

constexpr int outside = 1 << 20;      // a corner outside the world never becomes usable
constexpr long longestMemory = 64;    // after more changes it is cheaper to look again
constexpr double endless = std::numeric_limits<double>::infinity();
constexpr int noNode = -1;

double distanceTo(const Rect& r, Point p) { return distance(p, clampInto(r, p)); }

// An angle without trigonometry: 0 for the direction (1, 0), 1 for (0, 1), -1 for (0, -1); for directions with a >= 0.
double turnOf(double a, double b) { return b / (a + std::abs(b)); }

}  // namespace

Layer::Layer(const Rect& world, double half) : bounds_(grown(world, -half)), half_(half) {
    cell_ = std::clamp(std::max(world.width(), world.height()) / 64, 64.0, 320.0);
    columns_ = static_cast<int>(bounds_.width() / cell_) + 1;
    rows_ = static_cast<int>(bounds_.height() / cell_) + 1;
    cells_.resize(static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_));
}

template <class Visitor>
void Layer::visitCells(const Rect& area, Visitor&& visit) {
    if (area.left > bounds_.right || area.right < bounds_.left || area.top > bounds_.bottom || area.bottom < bounds_.top) return;
    for (int r = row(area.top); r <= row(area.bottom); ++r)
        for (int c = column(area.left); c <= column(area.right); ++c)
            visit(cells_[static_cast<std::size_t>(r) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(c)]);
}

// Calls visit(node) once for each corner of a living obstacle that lies inside the area. Such a corner and its obstacle are
// listed in the same cell, so only the cells of the area need to be looked at, not all corners.
template <class Visitor>
void Layer::forCornersInside(const Rect& area, Visitor&& visit) {
    if (area.left > bounds_.right || area.right < bounds_.left || area.top > bounds_.bottom || area.bottom < bounds_.top) return;
    for (int r = row(area.top); r <= row(area.bottom); ++r) {
        for (int c = column(area.left); c <= column(area.right); ++c) {
            for (const int number : cellAt(r, c)) {
                for (int node = 4 * number; node < 4 * number + 4; ++node) {
                    const Point p = placeOf(node);
                    if (row(p.y) == r && column(p.x) == c && holdsInside(area, p)) visit(static_cast<std::size_t>(node));
                }
            }
        }
    }
}

void Layer::add(int key, const Rect& obstacle) {
    const Rect area = grown(obstacle, half_);
    const int number = static_cast<int>(obstacles_.size());
    forCornersInside(area, [&](std::size_t node) { ++covered_[node]; });
    obstacles_.push_back({area, true});
    places_.insert(places_.end(), {{area.left, area.top}, {area.right, area.top}, {area.left, area.bottom}, {area.right, area.bottom}});
    ++alive_;
    numberOf_[key] = number;
    memory_.resize(places_.size());
    visited_.push_back(0);
    for (int node = 4 * number; node < 4 * number + 4; ++node) {
        const Point p = placeOf(node);
        int count = 0;
        if (!holds(bounds_, p)) {
            count = outside;
        } else {
            for (const int other : cellAt(row(p.y), column(p.x)))
                count += holdsInside(obstacles_[static_cast<std::size_t>(other)].area, p);
        }
        covered_.push_back(count);
    }
    visitCells(area, [&](std::vector<int>& cell) { cell.push_back(number); });
    changes_.push_back(number);
    regions_.reset();
}

void Layer::remove(int key) {
    const auto found = numberOf_.find(key);
    if (found == numberOf_.end()) return;
    const int number = found->second;
    numberOf_.erase(found);
    const Rect area = obstacles_[static_cast<std::size_t>(number)].area;
    obstacles_[static_cast<std::size_t>(number)].alive = false;
    --alive_;
    visitCells(area, [&](std::vector<int>& cell) { std::erase(cell, number); });
    forCornersInside(area, [&](std::size_t node) { --covered_[node]; });
    for (int node = 4 * number; node < 4 * number + 4; ++node) {
        covered_[static_cast<std::size_t>(node)] += outside;
        memory_[static_cast<std::size_t>(node)] = {};
    }
    changes_.push_back(~number);
    regions_.reset();
}

const Regions& Layer::regions() const {
    if (!regions_) {
        std::vector<Rect> areas;
        areas.reserve(alive_);
        for (const Obstacle& o : obstacles_)
            if (o.alive) areas.push_back(o.area);
        regions_.emplace(bounds_, std::move(areas));
    }
    return *regions_;
}

// Follows the segment through the columns of cells, from a to b, so that an obstacle near a is found early.
bool Layer::sees(Point a, Point b) const {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const int first = column(a.x);
    const int last = column(b.x);
    const int across = last >= first ? 1 : -1;
    const int down = dy >= 0 ? 1 : -1;
    for (int c = first;; c += across) {
        double from = 0;
        double to = 1;
        if (first != last) {
            const double west = bounds_.left + c * cell_;
            const double enter = ((across > 0 ? west : west + cell_) - a.x) / dx;
            const double leave = ((across > 0 ? west + cell_ : west) - a.x) / dx;
            from = std::clamp(enter, 0.0, 1.0);
            to = std::clamp(leave, 0.0, 1.0);
        }
        // Which cells are looked at may be rounded, so take a hair more; the test itself is exact.
        const int start = row(a.y + dy * from - down * 0.01);
        const int end = row(a.y + dy * to + down * 0.01);
        for (int r = start;; r += down) {
            for (const int o : cellAt(r, c))
                if (enters(obstacles_[static_cast<std::size_t>(o)].area, a, b)) return false;
            if (r == end) break;
        }
        if (c == last) return true;
    }
}

bool Layer::isCandidate(int from, Point here, int to) const {
    if (!usable(to)) return false;
    const Point there = placeOf(to);
    const double dx = there.x - here.x;
    const double dy = there.y - here.y;
    if (dx == 0 && dy == 0) return from == noNode;
    return touches(to, dx, dy) && (from == noNode || touches(from, dx, dy));
}

// Behind an obstacle nothing can be seen, in all sectors that it fills completely.
void Layer::shade(Horizon& horizon, Point here, const Rect& area) {
    const double west = area.left - here.x;
    const double east = area.right - here.x;
    const double north = area.top - here.y;
    const double south = area.bottom - here.y;
    // The quarter turn from which all corners are at most one quarter away.
    int quarter = 0;
    double low = 1;
    double high = -1;
    const auto take = [&](double ahead, double aside) {
        if (ahead == 0 && aside == 0) return;
        const double turn = turnOf(ahead, aside);
        low = std::min(low, turn);
        high = std::max(high, turn);
    };
    if (west >= 0) {
        quarter = 0;
        take(west, north), take(west, south), take(east, north), take(east, south);
    } else if (east <= 0) {
        quarter = 2;
        take(-west, -north), take(-west, -south), take(-east, -north), take(-east, -south);
    } else if (north >= 0) {
        quarter = 1;
        take(north, -west), take(north, -east), take(south, -west), take(south, -east);
    } else {
        quarter = 3;
        take(-north, west), take(-north, east), take(-south, west), take(-south, east);
    }
    constexpr double perTurn = sectors / 4;
    const int first = static_cast<int>(std::ceil((quarter + low) * perTurn + 1e-6));
    const int last = static_cast<int>(std::floor((quarter + high) * perTurn - 1e-6)) - 1;
    if (first > last) return;
    const double across = std::max(std::abs(west), std::abs(east));
    const double along = std::max(std::abs(north), std::abs(south));
    const double farthest = std::sqrt(across * across + along * along);
    for (int s = first; s <= last; ++s) {
        double& nearest = horizon[static_cast<std::size_t>((s + sectors) % sectors)];
        nearest = std::min(nearest, farthest);
    }
}

// Looks at the cells around the point, ring after ring, until nothing more can be seen. Returns how far that was.
double Layer::lookAround(int node, Point here, std::vector<int>& links, double& work) const {
    Horizon horizon;
    horizon.fill(endless);
    if (node != noNode) {
        // Two quarters do not matter, see touches().
        for (int s = 0; s < sectors; ++s) {
            const bool sameSigns = (s / (sectors / 4)) % 2 == 0;
            if (sameSigns == (leaningOf(node) > 0)) horizon[static_cast<std::size_t>(s)] = 0;
        }
    }
    const auto sectorOf = [](double dx, double dy) {
        double turn = dx >= 0 ? turnOf(dx, dy) : 2 + turnOf(-dx, -dy);
        if (turn < 0) turn += 4;
        return static_cast<std::size_t>(std::min(static_cast<int>(turn * (sectors / 4)), sectors - 1));
    };

    ++visit_;
    const int r0 = row(here.y);
    const int c0 = column(here.x);
    std::vector<int> found;
    double reach = 0;
    for (int ring = 0;; ++ring) {
        found.clear();
        const auto collect = [&](int r, int c) {
            if (r < 0 || r >= rows_ || c < 0 || c >= columns_) return;
            for (const int o : cellAt(r, c)) {
                unsigned& seen = visited_[static_cast<std::size_t>(o)];
                if (seen == visit_) continue;
                seen = visit_;
                found.push_back(o);
            }
        };
        if (ring == 0) {
            collect(r0, c0);
        } else {
            for (int c = c0 - ring; c <= c0 + ring; ++c) collect(r0 - ring, c), collect(r0 + ring, c);
            for (int r = r0 - ring + 1; r < r0 + ring; ++r) collect(r, c0 - ring), collect(r, c0 + ring);
        }
        for (const int o : found) shade(horizon, here, obstacles_[static_cast<std::size_t>(o)].area);
        work += 0.3 * static_cast<double>(found.size());
        for (const int o : found) {
            for (int to = 4 * o; to < 4 * o + 4; ++to) {
                if (!isCandidate(node, here, to)) continue;
                const Point there = placeOf(to);
                const double dx = there.x - here.x;
                const double dy = there.y - here.y;
                // The axes are the borders of the quarters that were left out above, they do matter.
                if (dx != 0 && dy != 0 && horizon[sectorOf(dx, dy)] < distance(here, there)) continue;
                work += 1;
                if (sees(here, there)) links.push_back(to);
            }
        }
        // Everything within this distance has been looked at. A side at the end of the world does not count.
        reach = endless;
        if (c0 - ring > 0) reach = std::min(reach, here.x - (bounds_.left + (c0 - ring) * cell_));
        if (r0 - ring > 0) reach = std::min(reach, here.y - (bounds_.top + (r0 - ring) * cell_));
        if (c0 + ring < columns_ - 1) reach = std::min(reach, bounds_.left + (c0 + ring + 1) * cell_ - here.x);
        if (r0 + ring < rows_ - 1) reach = std::min(reach, bounds_.top + (r0 + ring + 1) * cell_ - here.y);
        if (reach > *std::max_element(horizon.begin(), horizon.end()) || reach == endless) return reach;
    }
}

std::vector<int> Layer::linksOf(Point place, double& work) const {
    std::vector<int> links;
    lookAround(noNode, place, links, work);
    return links;
}

const std::vector<int>& Layer::linksOf(int node, double& work) {
    Memory& memory = memory_[static_cast<std::size_t>(node)];
    const long now = static_cast<long>(changes_.size());
    if (memory.version == now) return memory.links;
    const Point here = placeOf(node);

    bool valid = memory.version >= 0 && now - memory.version <= longestMemory;
    std::vector<int> came;
    for (long i = memory.version; valid && i < now; ++i) {
        const int change = changes_[static_cast<std::size_t>(i)];
        const Obstacle& o = obstacles_[static_cast<std::size_t>(change >= 0 ? change : ~change)];
        if (change < 0)
            valid = distanceTo(o.area, here) > memory.reach;
        else if (o.alive)
            came.push_back(change);
    }
    memory.version = now;
    if (!valid) {
        memory.links.clear();
        memory.reach = lookAround(node, here, memory.links, work);
        return memory.links;
    }
    work += 0.03 * static_cast<double>(memory.links.size() * came.size());
    std::erase_if(memory.links, [&](int to) {
        if (!usable(to)) return true;
        return std::any_of(came.begin(), came.end(), [&](int o) { return enters(obstacles_[static_cast<std::size_t>(o)].area, here, placeOf(to)); });
    });
    for (const int o : came) {
        for (int to = 4 * o; to < 4 * o + 4; ++to) {
            if (to / 4 == node / 4 || !isCandidate(node, here, to)) continue;
            work += 1;
            if (sees(here, placeOf(to))) memory.links.push_back(to);
        }
    }
    return memory.links;
}

}  // namespace muster
