#include "places.hpp"

#include <limits>
#include <tuple>

namespace muster {
namespace {

constexpr double nowhere = std::numeric_limits<double>::infinity();

}  // namespace

PlaceFinder::PlaceFinder(const Regions& regions, std::vector<char> allowed, Point wanted, Point from)
    : regions_(regions), allowed_(std::move(allowed)), wanted_(clampInto(regions.bounds(), wanted)), from_(from) {}

void PlaceFinder::start() {
    started_ = true;
    borders_ = regions_.edges();
    const auto middle = static_cast<std::ptrdiff_t>(borders_.size());
    for (const Rect& b : blocks_) {
        borders_.push_back(b.left);
        borders_.push_back(b.right);
    }
    std::sort(borders_.begin() + middle, borders_.end());
    std::inplace_merge(borders_.begin(), borders_.begin() + middle, borders_.end());
    left_ = right_ = static_cast<std::size_t>(std::lower_bound(borders_.begin(), borders_.end(), wanted_.x) - borders_.begin());
    addLine(wanted_.x);
}

void PlaceFinder::push(Turn turn) {
    turns_.push_back(turn);
    std::push_heap(turns_.begin(), turns_.end(), later);
}

void PlaceFinder::addLine(double x) {
    const Rect& bounds = regions_.bounds();
    if (x < bounds.left || x > bounds.right) return;
    if (!lines_.try_emplace(x).second) return;
    const double dx = x - wanted_.x;
    push({dx * dx, x});
}

// Takes those borders into account that could have the next place.
void PlaceFinder::addBorders() {
    while (true) {
        const double toLeft = left_ > 0 ? wanted_.x - borders_[left_ - 1] : nowhere;
        const double toRight = right_ < borders_.size() ? borders_[right_] - wanted_.x : nowhere;
        const double next = std::min(toLeft, toRight);
        if (next == nowhere || (!turns_.empty() && next * next > turns_.front().key)) return;
        addLine(toLeft <= toRight ? borders_[--left_] : borders_[right_++]);
    }
}

void PlaceFinder::block(const Rect& area) {
    blocks_.push_back(area);
    if (!started_) return;
    for (auto line = lines_.upper_bound(area.left); line != lines_.end() && line->first < area.right; ++line) {
        std::vector<Span>& blocked = line->second.blocked;
        if (line->second.listed) blocked.insert(std::upper_bound(blocked.begin(), blocked.end(), area.top, [](double y, const Span& s) { return y < s.low; }), {area.top, area.bottom});
        line->second.known = false;
    }
    addLine(area.left);
    addLine(area.right);
}

// Finds the nearest free places on the line, returns the square of their distance.
double PlaceFinder::look(double x, Line& line) {
    ++looks_;
    if (!line.listed) {
        line.listed = true;
        for (const Rect& b : blocks_)
            if (b.left < x && b.right > x) line.blocked.push_back({b.top, b.bottom});
        std::sort(line.blocked.begin(), line.blocked.end(), [](const Span& a, const Span& b) { return a.low < b.low; });
    }
    line.known = true;
    line.above.reset();
    line.below.reset();
    // The nearest y in [low, high] that is not blocked, beginning at y and going in one direction. Because of the order of
    // the spans one pass is enough.
    const auto walk = [&](double y, double low, double high, bool down) -> std::optional<double> {
        if (down) {
            for (const Span& b : line.blocked)
                if (b.low < y && b.high > y) y = b.high;
        } else {
            for (auto b = line.blocked.rbegin(); b != line.blocked.rend(); ++b)
                if (b->low < y && b->high > y) y = b->low;
        }
        if (y < low || y > high) return std::nullopt;
        return y;
    };
    regions_.visitIntervals(x, [&](const Regions::Interval& free) {
        if (!allowed_[static_cast<std::size_t>(free.part)]) return;
        if (free.low <= wanted_.y) {  // the intervals come sorted: a later one is nearer
            if (const auto y = walk(std::min(wanted_.y, free.high), free.low, free.high, false)) line.above = y;
        }
        if (free.high >= wanted_.y && !line.below) line.below = walk(std::max(wanted_.y, free.low), free.low, free.high, true);
    });
    double dy = nowhere;
    if (line.above) dy = wanted_.y - *line.above;
    if (line.below) dy = std::min(dy, *line.below - wanted_.y);
    const double dx = x - wanted_.x;
    return dx * dx + dy * dy;
}

std::optional<Point> PlaceFinder::nearest() {
    using Merit = std::tuple<int, double, double, double>;
    std::vector<Turn> equal;
    std::optional<std::pair<Merit, Point>> best;
    double key = nowhere;
    if (!started_) start();
    while (true) {
        addBorders();
        if (turns_.empty() || (best && turns_.front().key > key)) break;
        std::pop_heap(turns_.begin(), turns_.end(), later);
        const Turn turn = turns_.back();
        turns_.pop_back();
        Line& line = lines_.at(turn.x);
        if (!line.known) {
            // Blocks only take room away, so a line without a free place never gets one.
            const double nearer = look(turn.x, line);
            if (nearer < nowhere) push({nearer, turn.x});
            continue;
        }
        key = turn.key;
        for (const std::optional<double>& y : {line.above, line.below}) {
            if (!y) continue;
            const Point place{turn.x, *y};
            if (squaredDistance(place, wanted_) != key) continue;
            int rank = std::numeric_limits<int>::max();
            for (const Preferred& p : preferred_)
                if (p.place == place) rank = std::min(rank, p.rank);
            const Merit merit{rank, squaredDistance(place, from_), place.y, place.x};
            if (!best || merit < best->first) best = {merit, place};
        }
        equal.push_back(turn);
    }
    for (const Turn& turn : equal) push(turn);
    if (!best) return std::nullopt;
    return best->second;
}

}  // namespace muster
