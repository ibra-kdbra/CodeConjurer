#include "geometry.hpp"

#include "text.hpp"

#include <algorithm>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>

namespace patterns {

std::ostream& operator<<(std::ostream& out, Point point) {
    // One string, so that a field width set by the caller applies to the point as a whole.
    return out << '(' + text::number(point.x) + ", " + text::number(point.y) + ')';
}

namespace {

bool read_coordinate(std::istream& in, double& value) {
    constexpr std::size_t longest = 64;
    std::string word;
    in >> std::ws;
    for (int next = in.peek(); word.size() < longest; next = in.peek()) {
        if (next == std::istream::traits_type::eof() || next == ',' || next == ')' || next == ' ') break;
        word.push_back(static_cast<char>(in.get()));
    }
    const auto number = text::real_number(word);
    if (number) value = *number;
    return number.has_value();
}

bool read_mark(std::istream& in, char expected) {
    char found = 0;
    return in >> found && found == expected;
}

}  // namespace

std::istream& operator>>(std::istream& in, Point& point) {
    Point read;
    if (read_mark(in, '(') && read_coordinate(in, read.x) && read_mark(in, ',') && read_coordinate(in, read.y) &&
        read_mark(in, ')')) {
        point = read;
    } else {
        in.setstate(std::ios::failbit);
    }
    return in;
}

Rectangle Rectangle::from_size(Point origin, double width, double height) {
    // Written this way round because every comparison with nan is false.
    if (!(width >= 0 && height >= 0)) throw std::invalid_argument("the size of a rectangle must not be negative");
    return {origin, origin + Point{width, height}};
}

Rectangle Rectangle::from_corners(Point a, Point b) {
    return {{std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)}};
}

void Rectangle::move_to(Point origin) { move_by(origin - low_); }

void Rectangle::move_by(Point way) {
    low_ += way;
    high_ += way;
}

bool Rectangle::contains(Point point) const {
    return left() <= point.x && point.x < right() && bottom() <= point.y && point.y < top();
}

Rectangle Rectangle::intersection(const Rectangle& other) const {
    const Point low{std::max(left(), other.left()), std::max(bottom(), other.bottom())};
    const Point high{std::min(right(), other.right()), std::min(top(), other.top())};
    const Rectangle common(low, high);
    return common.empty() ? Rectangle() : common;
}

Rectangle Rectangle::united(const Rectangle& other) const {
    if (empty()) return other;
    if (other.empty()) return *this;
    return {{std::min(left(), other.left()), std::min(bottom(), other.bottom())},
            {std::max(right(), other.right()), std::max(top(), other.top())}};
}

}  // namespace patterns
