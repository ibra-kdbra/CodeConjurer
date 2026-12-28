#include "bridge.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"

#include <algorithm>
#include <cmath>
#include <ostream>
#include <stdexcept>

namespace patterns::bridge {

namespace {

void check_size(int columns, int rows) {
    if (columns < 1 || rows < 1 || columns > 1000 || rows > 1000) {
        throw std::invalid_argument("a picture has 1 to 1000 columns and rows");
    }
}

/// Where a line from (a0, b0) to (a1, b1) is at `a`. In floating point, because the product of two
/// distances can be larger than any whole number.
int between(int a, int a0, int b0, int a1, int b1) {
    const double part = (static_cast<double>(a) - a0) / (static_cast<double>(a1) - a0);
    return static_cast<int>(std::lround(b0 + part * (static_cast<double>(b1) - b0)));
}

}  // namespace

TextCanvas::TextCanvas(int columns, int rows) : columns_(columns), rows_(rows) {
    check_size(columns, rows);
    lines_.assign(static_cast<std::size_t>(rows), std::string(static_cast<std::size_t>(columns), '.'));
}

void TextCanvas::put(int column, int row, char mark) {
    if (column < 0 || row < 0 || column >= columns_ || row >= rows_) return;
    lines_[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)] = mark;
}

void TextCanvas::segment(Cell from, Cell to) {
    const auto column_distance = std::abs(static_cast<long long>(to.column) - from.column);
    const auto row_distance = std::abs(static_cast<long long>(to.row) - from.row);
    trace::say("the text canvas draws a segment");
    const char mark = row_distance == 0 ? '-' : column_distance == 0 ? '|' : '*';
    // Goes over the canvas instead of the line, which may be much longer.
    if (column_distance >= row_distance) {
        const int last = std::min(std::max(from.column, to.column), columns_ - 1);
        for (int column = std::max(std::min(from.column, to.column), 0); column <= last; ++column) {
            const int row = column_distance == 0 ? from.row : between(column, from.column, from.row, to.column, to.row);
            put(column, row, mark);
        }
    } else {
        const int last = std::min(std::max(from.row, to.row), rows_ - 1);
        for (int row = std::max(std::min(from.row, to.row), 0); row <= last; ++row) {
            put(between(row, from.row, from.column, to.row, to.column), row, mark);
        }
    }
}

void TextCanvas::clear(Cell low, Cell high) {
    for (int row = std::max(low.row, 0); row <= std::min(high.row, rows_ - 1); ++row) {
        for (int column = std::max(low.column, 0); column <= std::min(high.column, columns_ - 1); ++column) {
            put(column, row, ' ');
        }
    }
}

std::string TextCanvas::text() const {
    std::string result;
    for (const std::string& line : lines_) result += line + '\n';
    return result;
}

SvgPicture::SvgPicture(int columns, int rows) : columns_(columns), rows_(rows) { check_size(columns, rows); }

void SvgPicture::segment(Cell from, Cell to) {
    trace::say("the SVG picture writes a line");
    elements_ += "  <line x1=\"" + std::to_string(from.column) + "\" y1=\"" + std::to_string(from.row) + "\" x2=\"" +
                 std::to_string(to.column) + "\" y2=\"" + std::to_string(to.row) + "\"/>\n";
}

void SvgPicture::clear(Cell low, Cell high) {
    elements_ += "  <rect x=\"" + std::to_string(low.column) + "\" y=\"" + std::to_string(low.row) + "\" width=\"" +
                 std::to_string(static_cast<long long>(high.column) - low.column) + "\" height=\"" +
                 std::to_string(static_cast<long long>(high.row) - low.row) + "\" fill=\"white\" stroke=\"none\"/>\n";
}

std::string SvgPicture::text() const {
    return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"-0.5 -0.5 " + std::to_string(columns_) + ' ' +
           std::to_string(rows_) + "\" stroke=\"black\" stroke-width=\"0.1\" stroke-linecap=\"square\">\n" + elements_ +
           "</svg>\n";
}

Rectangle::Rectangle(Target& target, Cell a, Cell b)
    : Shape(target),
      low_{std::min(a.column, b.column), std::min(a.row, b.row)},
      high_{std::max(a.column, b.column), std::max(a.row, b.row)} {}

void Rectangle::draw() const {
    const trace::Step step("the rectangle asks its target to clear its place and to draw four segments and corners");
    const Cell right_of_low{high_.column, low_.row};
    const Cell below_low{low_.column, high_.row};
    target().clear(low_, high_);
    target().segment(low_, right_of_low);
    target().segment(right_of_low, high_);
    target().segment(below_low, high_);
    target().segment(low_, below_low);
    for (const Cell corner : {low_, right_of_low, below_low, high_}) target().corner(corner);
}

void Line::draw() const {
    const trace::Step step("the line asks its target for one segment");
    target().segment(from_, to_);
}

std::vector<Option> options() {
    return {Option::text("target", "NAME", "text or svg; without it both, one after another")};
}

void run(const Options& options, Console& console) {
    const std::string name = options.given("target") ? options.text("target") : "";
    if (options.given("target") && name != "text" && name != "svg") {
        throw InputError("unknown target " + text::quoted(name) + "; known are text, svg");
    }

    TextCanvas first_canvas(9, 5);
    TextCanvas second_canvas(9, 5);
    Rectangle rectangle(first_canvas, {1, 1}, {7, 3});
    Line line(second_canvas, {0, 0}, {8, 4});
    if (name != "svg") {
        rectangle.draw();
        line.draw();
        console.out << first_canvas.text() << '\n' << second_canvas.text();
    }
    if (name.empty()) console.out << '\n';
    if (name != "text") {
        // The same shapes; only the other side of the bridge is exchanged.
        SvgPicture picture(9, 5);
        rectangle.set_target(picture);
        line.set_target(picture);
        rectangle.draw();
        line.draw();
        console.out << picture.text();
    }
}

}  // namespace patterns::bridge
