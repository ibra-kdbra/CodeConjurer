#include "search.hpp"

namespace muster {
namespace {

constexpr double costOfPush = 0.2;
constexpr double costOfLook = 0.05;

double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }
Point minus(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }

}  // namespace

double distance(Point a, Point b) { return std::sqrt(squaredDistance(a, b)); }

// The last rules only decide between ways of the same length; they make the result independent of the order in which the
// obstacles came.
bool Search::Later::operator()(const Entry& a, const Entry& b) const {
    if (a.estimate != b.estimate) return a.estimate > b.estimate;
    if (a.length != b.length) return a.length < b.length;
    if (a.place.y != b.place.y) return a.place.y > b.place.y;
    if (a.place.x != b.place.x) return a.place.x > b.place.x;
    if (a.node != b.node) return a.node > b.node;
    return a.from > b.from;
}

Search::Search(std::shared_ptr<Layer> layer, Point from, Point to) : layer_(std::move(layer)), from_(from), to_(to) {}

Search::Result Search::run(double& budget) {
    if (result_ != Result::Unfinished) return result_;
    work_ = 0;
    visited_.resize(layer_->nodeCount());  // there may be more than at the last call
    result_ = search(budget);
    budget -= work_;
    if (result_ != Result::Unfinished) {
        heap_ = {};
        visited_ = {};
    }
    return result_;
}

void Search::push(int node, int from, double length) {
    const Point place = placeOf(node);
    // Ways of the same length must not differ by rounding errors, or the last rules of Later would never be asked.
    const double estimate = std::nearbyint((length + distance(place, to_)) * 0x1p20) * 0x1p-20;
    heap_.push_back({estimate, length, place, node, from});
    std::push_heap(heap_.begin(), heap_.end(), Later{});
    work_ += costOfPush;
}

void Search::lookFrom(int node) {
    const Point here = layer_->placeOf(node);
    const double length = visited(node).length;
    const Point arrival = minus(here, placeOf(visited(node).from));
    // The way must bend around the obstacle of this corner; a bend to the other side could be cut short.
    const double side = cross(arrival, Layer::inwardOf(node));
    const auto isBend = [&](Point to) { return side * cross(arrival, minus(to, here)) >= 0; };

    if (Layer::touches(node, to_.x - here.x, to_.y - here.y) && isBend(to_)) push(target, node, length + distance(here, to_));
    const std::vector<int>& links = layer_->linksOf(node, work_);
    work_ += costOfLook * static_cast<double>(links.size());
    for (const int next : links) {
        Visited& known = visited(next);
        if (known.closed) continue;
        const Point place = layer_->placeOf(next);
        const double reached = length + distance(here, place);
        if (reached >= known.length || !isBend(place)) continue;
        known.length = reached;
        known.from = node;
        push(next, node, reached);
    }
}

Search::Result Search::search(double budget) {
    if (!started_) {
        started_ = true;
        work_ += 1;
        if (layer_->sees(from_, to_)) {
            if (!(from_ == to_)) way_.push_back(to_);
            return Result::Found;
        }
        for (const int node : layer_->linksOf(from_, work_)) {
            visited(node).length = distance(from_, layer_->placeOf(node));
            push(node, none, visited(node).length);
        }
    }
    while (!heap_.empty()) {
        if (work_ > budget) return Result::Unfinished;
        std::pop_heap(heap_.begin(), heap_.end(), Later{});
        const Entry entry = heap_.back();
        heap_.pop_back();
        if (entry.node == target) {
            work_ += 1;
            if (!layer_->sees(layer_->placeOf(entry.from), to_)) continue;
            finish(entry.from);
            return Result::Found;
        }
        Visited& now = visited(entry.node);
        if (now.closed || !layer_->usable(entry.node)) continue;
        now.closed = true;
        lookFrom(entry.node);
    }
    return Result::Impossible;
}

void Search::finish(int last) {
    std::vector<Point> places{to_};
    for (int node = last; node != none; node = visited(node).from) places.push_back(layer_->placeOf(node));
    places.push_back(from_);
    // From the start to the target, without corners that lie on a straight line.
    for (std::size_t i = places.size() - 1; i-- > 0;) {
        const Point before = way_.empty() ? from_ : way_.back();
        if (i > 0 && cross(minus(places[i], before), minus(places[i - 1], places[i])) == 0) continue;
        way_.push_back(places[i]);
    }
}

}  // namespace muster
