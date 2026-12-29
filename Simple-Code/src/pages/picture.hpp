// Picture: a drawing of a structure as plain data.
//
// The pages calculate pictures; the window, the image files and the tests only read them. A
// picture knows nothing about colours or fonts. It gets a function that measures texts, so
// every node is wide enough for its text.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace algo {

enum class Shape {
    Box,    // rectangle with round corners
    Circle, // ellipse
    Cell,   // rectangle, for arrays
    Empty,  // dashed rectangle: a place without an element
    Button, // can be pressed
    Digit   // the digit that a wheel shows
};

struct PictureNode {
    int id = 0; // the same element keeps its id in the next picture, so that it can move there
    Shape shape = Shape::Box;
    double x = 0; // center
    double y = 0;
    double width = 0;
    double height = 0;
    std::string text;
    std::string tip;
    bool strong = false; // drawn with a double border, for example at the end of a word
};

enum class LinkShape { Line, Arrow, Bend }; // Bend: an arrow to the beginning of the next row

struct PictureLink {
    int from = 0;
    int to = 0;
    LinkShape shape = LinkShape::Line;
};

struct PictureLabel {
    double x = 0; // center
    double y = 0;
    double width = 0;
    std::string text;
    bool strong = false;
};

struct Rect {
    double left = 0, top = 0, right = 0, bottom = 0;
};

struct Picture {
    std::vector<PictureNode> nodes;
    std::vector<PictureLink> links;
    std::vector<PictureLabel> labels;

    // Everything lies inside, with a margin.
    Rect bounds() const;
};

// What is special about a node at the moment. The kinds differ in their border and in a sign
// at the node, not only in colour.
enum class Mark { Current, Visited, Found, First, Second, Refused };

struct NodeMark {
    int id = 0;
    Mark mark = Mark::Current;
    std::string sign; // a short text at the node: "3", "A"
};

// Width of a text, in the units of the picture.
using TextWidth = std::function<double(const std::string&)>;

constexpr double kNodeHeight = 34;
constexpr double kLabelHeight = 20;

double nodeWidth(const TextWidth& width, const std::string& text);

void addLabel(Picture& picture, const TextWidth& width, double x, double y, const std::string& text,
              bool strong = false);

// A tree for the layout: children in their order; for binary trees kGap stands for a missing one.
struct TreeShape {
    static constexpr int kGap = -1;
    std::vector<PictureNode> nodes;         // width and text are set; the place is calculated
    std::vector<std::vector<int>> children; // positions in nodes
    int root = kGap;
};

// Each node gets a column of its own in the order left side, node, right side. So left children
// are always on the left, and no two nodes can overlap.
void placeBinaryTree(Picture& picture, TreeShape shape, double left, double top);

// For any number of children: each node stands above the middle of its children, and the parts
// below two nodes stand side by side.
void placeWideTree(Picture& picture, TreeShape shape, double left, double top);

} // namespace algo
