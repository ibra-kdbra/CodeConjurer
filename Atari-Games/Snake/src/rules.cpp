#include "rules.h"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace snake {

namespace {

Cell neighbour(Cell cell, Direction direction)
{
    switch (direction) {
    case Direction::up:
        return {cell.x, cell.y - 1};
    case Direction::right:
        return {cell.x + 1, cell.y};
    case Direction::down:
        return {cell.x, cell.y + 1};
    case Direction::left:
        return {cell.x - 1, cell.y};
    }
    return cell;
}

bool opposite(Direction a, Direction b)
{
    return (static_cast<int>(a) + 2) % 4 == static_cast<int>(b);
}

/// The snake of a new game, head first.
std::vector<Cell> snake_in_the_middle(const Field& field)
{
    std::vector<Cell> body;
    const int tail = (field.width - Course::first_length) / 2;
    for (int i = Course::first_length - 1; i >= 0; --i)
        body.push_back({tail + i, field.height / 2});
    return body;
}

} // namespace

Course::Course(Field field, std::uint64_t seed)
    : Course(field, seed, snake_in_the_middle(field), Direction::right, {0, 0})
{
    place_food();
}

Course::Course(Field field, std::uint64_t seed, std::vector<Cell> body, Direction direction, Cell food)
    : field_(field), random_(seed), body_(body.begin(), body.end()), food_(food), direction_(direction)
{
    if (field.width < Field::smallest || field.height < Field::smallest || field.width > Field::largest
        || field.height > Field::largest)
        throw std::invalid_argument("the field must have 5x5 to 200x200 cells");
    taken_.assign(static_cast<std::size_t>(field.width) * static_cast<std::size_t>(field.height), 0);
    if (body_.empty())
        throw std::invalid_argument("the snake needs a head");
    for (const Cell cell : body_) {
        if (!inside(cell) || taken(cell))
            throw std::invalid_argument("the snake must lie on different cells of the field");
        taken(cell) = 1;
    }
    if (!inside(food))
        throw std::invalid_argument("the food must lie on the field");
}

bool Course::inside(Cell cell) const
{
    return cell.x >= 0 && cell.x < field_.width && cell.y >= 0 && cell.y < field_.height;
}

char& Course::taken(Cell cell)
{
    return taken_[static_cast<std::size_t>(cell.y) * static_cast<std::size_t>(field_.width)
                  + static_cast<std::size_t>(cell.x)];
}

void Course::place_food()
{
    const std::size_t free_cells = taken_.size() - body_.size();
    if (free_cells == 0) {
        food_.reset();
        ending_ = Ending::full;
        return;
    }
    // Counting to a random free cell is exactly fair, however little room is left.
    std::size_t rest = static_cast<std::size_t>(random_.below(free_cells));
    std::size_t index = 0;
    while (taken_[index] || rest > 0) {
        if (!taken_[index])
            --rest;
        ++index;
    }
    const auto width = static_cast<std::size_t>(field_.width);
    food_ = Cell{static_cast<int>(index % width), static_cast<int>(index / width)};
}

void Course::turn(Direction direction)
{
    const Direction before = turns_.empty() ? direction_ : turns_.back();
    if (direction == before || opposite(direction, before) || turns_.size() == longest_queue)
        return;
    turns_.push_back(direction);
}

void Course::step()
{
    if (ending_ != Ending::none)
        return;
    if (!turns_.empty()) {
        direction_ = turns_.front();
        turns_.pop_front();
    }
    Cell target = neighbour(head(), direction_);
    if (!inside(target)) {
        if (!field_.open_edges) {
            ending_ = Ending::wall;
            return;
        }
        target.x = (target.x + field_.width) % field_.width;
        target.y = (target.y + field_.height) % field_.height;
    }
    const bool grows = food_ && target == *food_;
    const Cell tail = body_.back();
    // The end of the tail moves away in the same step, unless the snake grows.
    if (taken(target) && (grows || target != tail)) {
        ending_ = Ending::body;
        return;
    }
    left_behind_.reset();
    if (!grows) {
        taken(tail) = 0;
        body_.pop_back();
        left_behind_ = tail;
    }
    taken(target) = 1;
    body_.push_front(target);
    ++steps_;
    if (grows) {
        points_ += points_per_food;
        place_food();
    }
}

int Pace::pass(double seconds, double steps_per_second)
{
    if (!(seconds > 0))
        return 0;
    waiting_ += seconds * steps_per_second;
    const double due = std::floor(waiting_);
    if (seconds > interruption && due > 1) {
        waiting_ = 0;
        return 1;
    }
    waiting_ -= due;
    return static_cast<int>(due);
}

} // namespace snake
