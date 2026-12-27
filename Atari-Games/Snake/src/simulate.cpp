#include "simulate.h"

#include <ostream>

namespace snake {

Course simulate(const Field& field, std::uint64_t seed, const std::string& steps)
{
    Course course(field, seed);
    for (const char step : steps) {
        if (course.ending() != Ending::none)
            break;
        if (step == 'u')
            course.turn(Direction::up);
        else if (step == 'd')
            course.turn(Direction::down);
        else if (step == 'l')
            course.turn(Direction::left);
        else if (step == 'r')
            course.turn(Direction::right);
        course.step();
    }
    return course;
}

void print_course(const Course& course, std::ostream& output)
{
    const Field& field = course.field();
    std::vector<std::string> rows(static_cast<std::size_t>(field.height),
                                  std::string(static_cast<std::size_t>(field.width), '.'));
    const auto put = [&](Cell cell, char sign) {
        rows[static_cast<std::size_t>(cell.y)][static_cast<std::size_t>(cell.x)] = sign;
    };
    if (course.food())
        put(*course.food(), '*');
    for (const Cell cell : course.body())
        put(cell, 'o');
    put(course.head(), '@');

    const char* const sides[] = {field.open_edges ? ":" : "|", "\n"};
    const std::string line = "+" + std::string(static_cast<std::size_t>(field.width), field.open_edges ? '.' : '-') + "+\n";
    output << line;
    for (const std::string& row : rows)
        output << sides[0] << row << sides[0] << sides[1];
    output << line;

    static const char* const directions[] = {"up", "right", "down", "left"};
    static const char* const endings[] = {"running", "ended at the wall", "ended at the body", "won, the field is full"};
    output << "points " << course.points() << "  length " << course.length() << "  steps " << course.steps()
           << "  direction " << directions[static_cast<int>(course.direction())] << "\n"
           << "game " << endings[static_cast<int>(course.ending())] << "\n";
}

} // namespace snake
