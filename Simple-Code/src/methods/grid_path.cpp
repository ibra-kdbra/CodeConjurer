// Shortest way through a grid (A*).
//
// Idea: breadth first search looks in all directions alike. A* prefers cells that seem to be
// on a short way: it always takes the cell with the smallest
//     moves from the start  +  estimate of the moves to the goal.
// The estimate is the number of rows plus the number of columns to the goal. It is never too
// large, because each move changes only one of them by one; so no shorter way is overlooked.
// And one move changes the estimate by one at most, so a cell that was taken from the queue
// is finished: there is no shorter way to it.
//
// Of cells with the same sum the one that is closer to the goal is taken first. This does not
// change the length, but it saves a lot of looking around on an open field.
//
// Time O(cells * log(cells)), memory O(cells).
#include "methods/grids.hpp"

#include <algorithm>
#include <queue>

namespace algo {

GridWay shortestWay(const Board& board, Place start, Place goal, const Steps& steps) {
    struct Entry {
        std::size_t sum;      // moves so far + estimate
        std::size_t estimate; // smaller means closer to the goal
        Place place;
    };
    const auto later = [](const Entry& a, const Entry& b) {
        return a.sum != b.sum ? a.sum > b.sum : a.estimate > b.estimate;
    };
    const auto estimate = [&](Place p) {
        return (p.row > goal.row ? p.row - goal.row : goal.row - p.row) +
               (p.column > goal.column ? p.column - goal.column : goal.column - p.column);
    };
    enum Origin : char { Unknown, Start, FromAbove, FromBelow, FromLeft, FromRight };

    const std::size_t none = static_cast<std::size_t>(-1);
    GridWay result;
    result.looked.assign(board.cells.size(), 0);
    std::vector<std::size_t> moves(board.cells.size(), none);
    std::vector<char> origin(board.cells.size(), Unknown);
    std::priority_queue<Entry, std::vector<Entry>, decltype(later)> queue(later);

    const auto offer = [&](Place place, std::size_t count, Origin from) {
        const std::size_t cell = board.index(place);
        if (board.cells[cell] != 0 || count >= moves[cell]) return;
        moves[cell] = count;
        origin[cell] = from;
        queue.push({count + estimate(place), estimate(place), place});
    };

    offer(start, 0, Start);
    while (!queue.empty()) {
        const Entry entry = queue.top();
        const Place p = entry.place;
        queue.pop();
        const std::size_t cell = board.index(p);
        if (result.looked[cell] != 0) continue;
        result.looked[cell] = 1;
        if (steps)
            steps("look at " + std::to_string(p.row) + "," + std::to_string(p.column) + ": " +
                  std::to_string(moves[cell]) + " moves, at least " + std::to_string(entry.estimate) + " more, " +
                  std::to_string(queue.size()) + " waiting");
        if (p == goal) break;
        const std::size_t next = moves[cell] + 1;
        if (p.row > 0) offer({p.row - 1, p.column}, next, FromBelow);
        if (p.row + 1 < board.rows) offer({p.row + 1, p.column}, next, FromAbove);
        if (p.column > 0) offer({p.row, p.column - 1}, next, FromRight);
        if (p.column + 1 < board.columns) offer({p.row, p.column + 1}, next, FromLeft);
    }
    if (result.looked[board.index(goal)] == 0) return result;

    for (Place p = goal;;) {
        result.way.push_back(p);
        const char from = origin[board.index(p)];
        if (from == FromAbove) --p.row;
        else if (from == FromBelow) ++p.row;
        else if (from == FromLeft) --p.column;
        else if (from == FromRight) ++p.column;
        else break;
    }
    std::reverse(result.way.begin(), result.way.end());
    return result;
}

} // namespace algo
