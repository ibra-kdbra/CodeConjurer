// The same questions as in sim/, answered in the simplest way that is certainly right, for whole numbers only. Nothing
// here uses code of the simulation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <queue>
#include <tuple>
#include <utility>
#include <vector>

namespace slow {

struct Spot {
    long x = 0;
    long y = 0;
};
struct Box {
    long left, top, right, bottom;
};

struct Scene {
    Box bounds{};             // for the centre, closed
    std::vector<Box> blocks;  // for the centre, open

    bool isFree(Spot p) const {
        if (p.x < bounds.left || p.x > bounds.right || p.y < bounds.top || p.y > bounds.bottom) return false;
        for (const Box& b : blocks)
            if (p.x > b.left && p.x < b.right && p.y > b.top && p.y < b.bottom) return false;
        return true;
    }

    // Is there a t in [0, 1] with a + t (b - a) inside the box? Every border gives a fraction; they are compared as
    // products of whole numbers.
    static bool cuts(const Box& box, Spot a, Spot b) {
        struct Fraction {
            long up, down;  // down > 0
        };
        const auto less = [](Fraction p, Fraction q) { return p.up * q.down < q.up * p.down; };
        Fraction from{-1, 1000000};  // the segment is closed, so its ends may lie inside: begin a little before 0
        Fraction to{1000001, 1000000};
        for (const auto& [start, step, low, high] : {std::tuple{a.x, b.x - a.x, box.left, box.right}, std::tuple{a.y, b.y - a.y, box.top, box.bottom}}) {
            if (step == 0) {
                if (start <= low || start >= high) return false;
                continue;
            }
            Fraction in{low - start, step};
            Fraction out{high - start, step};
            if (step < 0) {
                in = {start - high, -step};
                out = {start - low, -step};
            }
            if (less(from, in)) from = in;
            if (less(out, to)) to = out;
        }
        // The box is open: a single common point is not enough. It must also not lie completely outside [0, 1].
        return less(from, to) && less(from, {1, 1}) && less({0, 1}, to);
    }
    bool isOpen(Spot a, Spot b) const {
        return std::none_of(blocks.begin(), blocks.end(), [&](const Box& box) { return cuts(box, a, b); });
    }

    // Dijkstra over all corners. Infinite if there is no way.
    double shortest(Spot from, Spot to) const {
        std::vector<Spot> spots{from, to};
        for (const Box& b : blocks)
            for (const Spot corner : {Spot{b.left, b.top}, Spot{b.right, b.top}, Spot{b.left, b.bottom}, Spot{b.right, b.bottom}})
                if (isFree(corner)) spots.push_back(corner);
        std::vector<double> length(spots.size(), std::numeric_limits<double>::infinity());
        std::vector<bool> done(spots.size());
        length[0] = 0;
        while (true) {
            std::size_t next = spots.size();
            for (std::size_t i = 0; i < spots.size(); ++i)
                if (!done[i] && length[i] < std::numeric_limits<double>::infinity() && (next == spots.size() || length[i] < length[next])) next = i;
            if (next == spots.size() || next == 1) return length[1];
            done[next] = true;
            for (std::size_t i = 0; i < spots.size(); ++i) {
                if (done[i]) continue;
                const double all = length[next] + std::hypot(static_cast<double>(spots[i].x - spots[next].x), static_cast<double>(spots[i].y - spots[next].y));
                if (all < length[i] && isOpen(spots[next], spots[i])) length[i] = all;
            }
        }
    }

    // All whole-numbered places that can be reached in steps of 1.
    std::vector<bool> reachable(Spot from) const {
        const long width = bounds.right - bounds.left + 1;
        const long height = bounds.bottom - bounds.top + 1;
        std::vector<bool> seen(static_cast<std::size_t>(width * height));
        const auto at = [&](Spot p) { return static_cast<std::size_t>((p.y - bounds.top) * width + p.x - bounds.left); };
        std::queue<Spot> queue;
        if (isFree(from)) {
            seen[at(from)] = true;
            queue.push(from);
        }
        while (!queue.empty()) {
            const Spot p = queue.front();
            queue.pop();
            for (const Spot next : {Spot{p.x + 1, p.y}, Spot{p.x - 1, p.y}, Spot{p.x, p.y + 1}, Spot{p.x, p.y - 1}}) {
                if (!isFree(next) || seen[at(next)]) continue;
                seen[at(next)] = true;
                queue.push(next);
            }
        }
        return seen;
    }
    // The distance from the wanted place to the nearest one that can be reached; -1 if there is none.
    double nearest(Spot from, Spot wanted) const {
        const std::vector<bool> seen = reachable(from);
        double best = -1;
        std::size_t i = 0;
        for (long y = bounds.top; y <= bounds.bottom; ++y)
            for (long x = bounds.left; x <= bounds.right; ++x, ++i) {
                if (!seen[i]) continue;
                const double d = std::hypot(static_cast<double>(x - wanted.x), static_cast<double>(y - wanted.y));
                if (best < 0 || d < best) best = d;
            }
        return best;
    }
};

}  // namespace slow
