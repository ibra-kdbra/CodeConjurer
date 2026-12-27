#pragma once

#include "random.h"

#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace snake {

/// Column and row of a cell; (0, 0) is the upper left one.
struct Cell {
    int x = 0;
    int y = 0;
};

inline bool operator==(Cell a, Cell b) { return a.x == b.x && a.y == b.y; }
inline bool operator!=(Cell a, Cell b) { return !(a == b); }

enum class Direction { up, right, down, left };

enum class Ending {
    none,
    wall, ///< the head would have left the field
    body, ///< the head would have entered the body
    full  ///< no free cell is left: the game is won
};

struct Field {
    static constexpr int smallest = 5;
    static constexpr int largest = 200;

    int width = 40;
    int height = 40;
    bool open_edges = false; ///< the snake comes back on the other side
};

/// One game. It knows nothing about time: step() is called whenever a step is due.
class Course {
public:
    static constexpr int points_per_food = 10;
    static constexpr int first_length = 4;

    /// A new game: the snake lies in the middle and looks to the right.
    Course(Field field, std::uint64_t seed);

    /// A game that has already begun. `body` starts with the head; its cells must be different ones inside the field.
    Course(Field field, std::uint64_t seed, std::vector<Cell> body, Direction direction, Cell food);

    /// Asks for a turn. Turns are carried out one per step, in the order in which they came. A turn into the opposite
    /// direction of the one before it is ignored.
    void turn(Direction direction);

    /// Moves the snake by one cell. Does nothing after the end.
    void step();

    const Field& field() const { return field_; }
    const std::deque<Cell>& body() const { return body_; }
    Cell head() const { return body_.front(); }
    /// There is no food when the field is full.
    std::optional<Cell> food() const { return food_; }
    /// The cell that the end of the tail has left in the last step, if it has.
    std::optional<Cell> left_behind() const { return left_behind_; }
    Direction direction() const { return direction_; }
    Ending ending() const { return ending_; }
    int length() const { return static_cast<int>(body_.size()); }
    long long points() const { return points_; }
    long long steps() const { return steps_; }

private:
    static constexpr std::size_t longest_queue = 8;

    bool inside(Cell cell) const;
    char& taken(Cell cell);
    void place_food();

    Field field_;
    Random random_;
    std::deque<Cell> body_;
    std::vector<char> taken_; // one per cell: part of the snake
    std::optional<Cell> food_;
    std::optional<Cell> left_behind_;
    Direction direction_ = Direction::right;
    std::deque<Direction> turns_;
    Ending ending_ = Ending::none;
    long long points_ = 0;
    long long steps_ = 0;
};

/// Turns passing time into steps.
class Pace {
public:
    /// Longer than this (seconds) counts as an interruption, for example a sleeping computer.
    static constexpr double interruption = 0.25;

    /// Returns how many steps are due. After an interruption it is never more than one.
    int pass(double seconds, double steps_per_second);

    /// How much of the next step has passed, from 0 to 1.
    double progress() const { return waiting_; }
    /// Makes the next step due at once.
    void start() { waiting_ = 1; }

private:
    double waiting_ = 0; // in steps
};

} // namespace snake
