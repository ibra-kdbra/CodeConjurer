// A* over the corners of a layer.
#pragma once

#include <limits>
#include <memory>
#include <vector>

#include "layer.hpp"

namespace muster {

// Finds a shortest way between two free places. The work can be spread: run() stops when the budget is used up and goes on
// with the next call. One unit of the budget is about the work for testing one line of sight.
class Search {
public:
    enum class Result { Found, Impossible, Unfinished };

    Search(std::shared_ptr<Layer> layer, Point from, Point to);
    Result run(double& budget);

    // The corners and the target, without the start. If obstacles have changed since the start of the search, the way can
    // be blocked by one of them.
    const std::vector<Point>& way() const { return way_; }

private:
    struct Entry {
        double estimate;  // length of the way so far and straight on to the target
        double length;
        Point place;
        int node;
        int from;
    };
    struct Later {
        bool operator()(const Entry& a, const Entry& b) const;
    };
    struct Visited {
        double length = std::numeric_limits<double>::infinity();
        int from = none;
        bool closed = false;
    };
    static constexpr int none = -1;  // in place of a node
    static constexpr int target = -2;

    Result search(double budget);
    void push(int node, int from, double length);
    void lookFrom(int node);
    void finish(int last);
    Visited& visited(int node) { return visited_[static_cast<std::size_t>(node)]; }
    Point placeOf(int node) const { return node == none ? from_ : node == target ? to_ : layer_->placeOf(node); }

    std::shared_ptr<Layer> layer_;
    Point from_;
    Point to_;
    bool started_ = false;
    Result result_ = Result::Unfinished;
    double work_ = 0;
    std::vector<Entry> heap_;
    std::vector<Visited> visited_;
    std::vector<Point> way_;
};

}  // namespace muster
