#include "regions.hpp"

#include <numeric>

namespace muster {
namespace {

class Unions {
public:
    int add() {
        parent_.push_back(static_cast<int>(parent_.size()));
        return parent_.back();
    }
    int rootOf(int i) {
        while (parent_[static_cast<std::size_t>(i)] != i) {
            int& up = parent_[static_cast<std::size_t>(i)];
            up = parent_[static_cast<std::size_t>(up)];
            i = up;
        }
        return i;
    }
    void join(int a, int b) {
        a = rootOf(a);
        b = rootOf(b);
        if (a < b) std::swap(a, b);
        parent_[static_cast<std::size_t>(a)] = b;
    }

private:
    std::vector<int> parent_;
};

}  // namespace

Regions::Regions(const Rect& bounds, std::vector<Rect> obstacles) : bounds_(bounds) {
    // An open rectangle that only touches the bounds from outside takes nothing away.
    std::erase_if(obstacles, [&](const Rect& r) {
        return r.left >= bounds.right || r.right <= bounds.left || r.top >= bounds.bottom || r.bottom <= bounds.top;
    });

    edges_ = {bounds.left, bounds.right};
    for (const Rect& r : obstacles) {
        if (r.left > bounds.left) edges_.push_back(r.left);
        if (r.right < bounds.right) edges_.push_back(r.right);
    }
    std::sort(edges_.begin(), edges_.end());
    edges_.erase(std::unique(edges_.begin(), edges_.end()), edges_.end());

    std::vector<int> byLeft(obstacles.size());
    std::iota(byLeft.begin(), byLeft.end(), 0);
    std::vector<int> byRight = byLeft;
    const auto rect = [&](int i) -> const Rect& { return obstacles[static_cast<std::size_t>(i)]; };
    std::sort(byLeft.begin(), byLeft.end(), [&](int a, int b) { return rect(a).left < rect(b).left; });
    std::sort(byRight.begin(), byRight.end(), [&](int a, int b) { return rect(a).right < rect(b).right; });

    // The obstacles that cover the present column, sorted by their upper edge.
    std::vector<int> active;
    const auto higher = [&](int a, int b) { return rect(a).top != rect(b).top ? rect(a).top < rect(b).top : a < b; };
    std::size_t entering = 0;
    std::size_t leaving = 0;
    const auto letIn = [&](auto&& condition) {
        for (; entering < byLeft.size() && condition(rect(byLeft[entering])); ++entering) {
            const int i = byLeft[entering];
            active.insert(std::lower_bound(active.begin(), active.end(), i, higher), i);
        }
    };

    Unions unions;
    std::vector<int> cells;     // of the present column
    std::vector<int> previous;  // of the one before
    const auto addInterval = [&](double low, double high, std::size_t& at) {
        while (at < previous.size() && cells_[static_cast<std::size_t>(previous[at])].high < low) ++at;
        int cell = -1;
        if (at < previous.size()) {
            const Cell& same = cells_[static_cast<std::size_t>(previous[at])];
            if (same.low == low && same.high == high) cell = previous[at];
        }
        if (cell < 0) {
            cell = unions.add();
            cells_.push_back({low, high, -1});
            for (std::size_t i = at; i < previous.size(); ++i) {
                if (cells_[static_cast<std::size_t>(previous[i])].low > high) break;
                unions.join(cell, previous[i]);
            }
        }
        cells.push_back(cell);
    };
    const auto closeColumn = [&] {
        cells.clear();
        std::size_t at = 0;
        double low = bounds.top;
        for (const int i : active) {
            const Rect& r = rect(i);
            if (r.top >= low) addInterval(low, r.top, at);
            low = std::max(low, r.bottom);
        }
        if (low <= bounds.bottom) addInterval(low, bounds.bottom, at);
        starts_.push_back(cellOf_.size());
        cellOf_.insert(cellOf_.end(), cells.begin(), cells.end());
        previous.swap(cells);
    };

    letIn([&](const Rect& r) { return r.left < bounds.left; });
    for (std::size_t e = 0; e < edges_.size(); ++e) {
        const double x = edges_[e];
        for (; leaving < byRight.size() && rect(byRight[leaving]).right <= x; ++leaving)
            active.erase(std::lower_bound(active.begin(), active.end(), byRight[leaving], higher));
        closeColumn();  // the line at x
        if (e + 1 == edges_.size()) break;
        letIn([&](const Rect& r) { return r.left <= x; });
        closeColumn();  // the strip to the right of it
    }
    starts_.push_back(cellOf_.size());

    std::vector<int> partOfRoot(cells_.size(), -1);
    const auto columns = static_cast<std::size_t>(starts_.size() - 1);
    for (std::size_t column = 0; column < columns; ++column) {
        const double x = column % 2 == 0 ? edges_[column / 2] : edges_[column / 2] + tick / 2;
        for (std::size_t i = starts_[column]; i < starts_[column + 1]; ++i) {
            Cell& cell = cells_[static_cast<std::size_t>(cellOf_[i])];
            if (cell.part >= 0) continue;
            int& part = partOfRoot[static_cast<std::size_t>(unions.rootOf(cellOf_[i]))];
            if (part < 0) {
                part = static_cast<int>(samples_.size());
                samples_.push_back({x, cell.low});
            }
            cell.part = part;
        }
    }
}

std::size_t Regions::columnAt(double x) const {
    const auto at = std::lower_bound(edges_.begin(), edges_.end(), x);
    const auto index = static_cast<std::size_t>(at - edges_.begin());
    return *at == x ? 2 * index : 2 * index - 1;
}

int Regions::partAt(Point p) const {
    if (!holds(bounds_, p)) return -1;
    const std::size_t column = columnAt(p.x);
    const auto begin = cellOf_.begin() + static_cast<std::ptrdiff_t>(starts_[column]);
    const auto end = cellOf_.begin() + static_cast<std::ptrdiff_t>(starts_[column + 1]);
    const auto at = std::lower_bound(begin, end, p.y, [&](int cell, double y) { return cells_[static_cast<std::size_t>(cell)].high < y; });
    if (at == end) return -1;
    const Cell& cell = cells_[static_cast<std::size_t>(*at)];
    return cell.low <= p.y ? cell.part : -1;
}

}  // namespace muster
