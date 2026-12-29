#include "pages/sketch.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace algo {
namespace {

using Kind = SketchItem::Kind;

Rect around(double x, double y, double width, double height) {
    return {x - width / 2, y - height / 2, x + width / 2, y + height / 2};
}

SketchItem lineItem(Point from, Point to, Colour colour) {
    SketchItem item;
    item.kind = Kind::Line;
    item.area = {from.x, from.y, to.x, to.y};
    item.stroke = colour;
    item.strokeWidth = 1.8;
    return item;
}

SketchItem textItem(double x, double y, double width, const std::string& text, Colour colour, double size, bool bold) {
    SketchItem item;
    item.kind = Kind::Text;
    item.area = around(x, y, width, size * 1.4);
    item.fill = colour;
    item.text = text;
    item.fontSize = size;
    item.bold = bold;
    return item;
}

// Where the line from the middle of the node towards a point leaves the node.
Point borderPoint(const PictureNode& node, Point towards) {
    const double dx = towards.x - node.x;
    const double dy = towards.y - node.y;
    if (dx == 0 && dy == 0) return {node.x, node.y};
    const double x = std::abs(dx) / (node.width / 2);
    const double y = std::abs(dy) / (node.height / 2);
    const double scale = 1 / (node.shape == Shape::Circle ? std::hypot(x, y) : std::max(x, y));
    return {node.x + dx * scale, node.y + dy * scale};
}

void addArrow(std::vector<SketchItem>& items, Point from, Point to, Colour colour) {
    const double length = std::hypot(to.x - from.x, to.y - from.y);
    if (length < 1) return;
    constexpr double headLength = 11;
    constexpr double headHalf = 5.5;
    const double ux = (to.x - from.x) / length;
    const double uy = (to.y - from.y) / length;
    const Point neck{to.x - ux * headLength, to.y - uy * headLength};
    if (length > headLength) items.push_back(lineItem(from, neck, colour));
    SketchItem head;
    head.kind = Kind::Triangle;
    head.corners = {to, Point{neck.x - uy * headHalf, neck.y + ux * headHalf}, Point{neck.x + uy * headHalf, neck.y - ux * headHalf}};
    head.area = {std::min({to.x, head.corners[1].x, head.corners[2].x}), std::min({to.y, head.corners[1].y, head.corners[2].y}),
                 std::max({to.x, head.corners[1].x, head.corners[2].x}), std::max({to.y, head.corners[1].y, head.corners[2].y})};
    head.filled = true;
    head.fill = colour;
    items.push_back(head);
}

void addNode(std::vector<SketchItem>& items, const PictureNode& node, const NodeMark* mark, const Theme& theme) {
    SketchItem body;
    body.kind = node.shape == Shape::Circle ? Kind::Ellipse : Kind::Box;
    body.area = around(node.x, node.y, node.width, node.height);
    body.radius = node.shape == Shape::Cell ? 0 : node.shape == Shape::Button ? 5 : 7;
    body.filled = node.shape != Shape::Empty;
    body.fill = node.shape == Shape::Button ? theme.button : theme.node;
    body.stroke = node.shape == Shape::Empty ? theme.emptyNode : theme.nodeBorder;
    body.strokeWidth = 1.5;
    if (node.shape == Shape::Empty) body.dash = Dash::Dashed;
    Colour text = node.shape == Shape::Button ? theme.buttonText : theme.nodeText;
    if (mark != nullptr) {
        body.filled = true;
        body.fill = theme.mark[static_cast<std::size_t>(mark->mark)];
        body.stroke = theme.markBorder;
        text = theme.markText;
        // The kinds of marks also differ in their border.
        switch (mark->mark) {
        case Mark::Current: body.strokeWidth = 4; break;
        case Mark::Visited: body.strokeWidth = 1.5; break;
        case Mark::Found: body.strokeWidth = 3; break;
        case Mark::First: body.strokeWidth = 3; body.dash = Dash::Dashed; break;
        case Mark::Second: body.strokeWidth = 3; body.dash = Dash::Dotted; break;
        case Mark::Refused: body.strokeWidth = 4; body.dash = Dash::Dashed; break;
        }
    }
    items.push_back(body);
    if (node.strong) {
        SketchItem inner = body;
        inner.area = around(node.x, node.y, node.width - 8, node.height - 8);
        inner.filled = false;
        inner.dash = Dash::Solid;
        inner.strokeWidth = node.shape == Shape::Digit ? 3 : 1.5;
        items.push_back(inner);
    }
    if (!node.text.empty()) {
        const double size = node.shape == Shape::Digit ? 30 : node.shape == Shape::Button ? 20 : kFontSize;
        items.push_back(textItem(node.x, node.y, node.width - 12, node.text, text, size, node.shape == Shape::Digit));
    }
}

void addSign(std::vector<SketchItem>& items, const PictureNode& node, const NodeMark& mark, const Theme& theme) {
    if (mark.sign.empty()) return;
    // The signs are digits and small letters, so their length says enough about their width.
    const double width = 10 + 7.5 * static_cast<double>(mark.sign.size());
    SketchItem box;
    box.kind = Kind::Box;
    box.area = around(node.x + node.width / 2, node.y - node.height / 2 - 2, width, 17);
    box.radius = 5;
    box.filled = true;
    box.fill = theme.markText;
    box.stroke = theme.canvas;
    box.strokeWidth = 1;
    items.push_back(box);
    items.push_back(textItem(node.x + node.width / 2, node.y - node.height / 2 - 2, width - 6, mark.sign,
                             theme.mark[static_cast<std::size_t>(mark.mark)], 12, true));
}

} // namespace

Sketch makeSketch(const Picture& picture, const std::vector<NodeMark>& marks, const Theme& theme) {
    Sketch sketch;
    sketch.bounds = picture.bounds();
    sketch.background = theme.canvas;
    std::unordered_map<int, const PictureNode*> nodes;
    for (const PictureNode& node : picture.nodes) nodes[node.id] = &node;
    std::unordered_map<int, const NodeMark*> marked;
    for (const NodeMark& mark : marks) marked[mark.id] = &mark; // the last one counts

    for (const PictureLink& link : picture.links) {
        const PictureNode& from = *nodes.at(link.from);
        const PictureNode& to = *nodes.at(link.to);
        if (link.shape == LinkShape::Bend) {
            const Point begin{from.x, from.y + from.height / 2};
            const Point end{to.x, to.y - to.height / 2};
            const double middle = (begin.y + end.y) / 2;
            sketch.items.push_back(lineItem(begin, {begin.x, middle}, theme.label));
            sketch.items.push_back(lineItem({begin.x, middle}, {end.x, middle}, theme.label));
            addArrow(sketch.items, {end.x, middle}, end, theme.label);
        } else if (link.shape == LinkShape::Arrow) {
            addArrow(sketch.items, borderPoint(from, {to.x, to.y}), borderPoint(to, {from.x, from.y}), theme.label);
        } else {
            sketch.items.push_back(lineItem({from.x, from.y}, {to.x, to.y}, theme.label));
        }
    }
    for (const PictureNode& node : picture.nodes) {
        const auto mark = marked.find(node.id);
        addNode(sketch.items, node, mark == marked.end() ? nullptr : mark->second, theme);
    }
    for (const PictureLabel& label : picture.labels)
        sketch.items.push_back(textItem(label.x, label.y, label.width, label.text, theme.label, kFontSize, label.strong));
    // The signs are on top of everything.
    for (const PictureNode& node : picture.nodes) {
        const auto mark = marked.find(node.id);
        if (mark != marked.end()) addSign(sketch.items, node, *mark->second, theme);
    }
    return sketch;
}

Picture between(const Picture& from, const Picture& to, double progress) {
    std::unordered_map<int, const PictureNode*> old;
    for (const PictureNode& node : from.nodes) old[node.id] = &node;
    Picture picture = to;
    for (PictureNode& node : picture.nodes) {
        const auto before = old.find(node.id);
        if (before == old.end()) continue;
        node.x = before->second->x + (node.x - before->second->x) * progress;
        node.y = before->second->y + (node.y - before->second->y) * progress;
    }
    return picture;
}

// -- SVG ---------------------------------------------------------------------------------

namespace {

std::string number(double value) {
    // Two digits behind the point; written by hand, because printf follows the locale.
    const long long hundredths = std::llround(value * 100);
    const long long size = hundredths < 0 ? -hundredths : hundredths;
    std::string text = (hundredths < 0 ? "-" : "") + std::to_string(size / 100);
    if (size % 100 != 0) text += size % 100 < 10 ? ".0" + std::to_string(size % 100) : "." + std::to_string(size % 100);
    return text;
}

std::string colourText(Colour colour) {
    std::string text = "#";
    for (int shift = 20; shift >= 0; shift -= 4) text += "0123456789abcdef"[(colour >> shift) & 0xF];
    return text;
}

std::string attribute(const std::string& name, const std::string& value) { return " " + name + "=\"" + value + "\""; }

std::string escaped(const std::string& text) {
    std::string result;
    for (const char c : text) {
        if (c == '&') result += "&amp;";
        else if (c == '<') result += "&lt;";
        else if (c == '>') result += "&gt;";
        else if (c == '"') result += "&quot;";
        else result += c;
    }
    return result;
}

std::string border(const SketchItem& item) {
    if (item.strokeWidth == 0) return "";
    std::string text = attribute("stroke", colourText(item.stroke)) + attribute("stroke-width", number(item.strokeWidth));
    if (item.dash == Dash::Dashed) text += attribute("stroke-dasharray", number(item.strokeWidth * 3) + " " + number(item.strokeWidth * 2));
    if (item.dash == Dash::Dotted) text += attribute("stroke-dasharray", number(item.strokeWidth) + " " + number(item.strokeWidth));
    return text;
}

} // namespace

std::string toSvg(const Sketch& sketch) {
    const Rect& box = sketch.bounds;
    const std::string width = number(box.right - box.left);
    const std::string height = number(box.bottom - box.top);
    std::string svg = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\"" +
                      attribute("width", width) + attribute("height", height) +
                      attribute("viewBox", number(box.left) + " " + number(box.top) + " " + width + " " + height) +
                      attribute("font-family", "sans-serif") + attribute("text-anchor", "middle") + ">\n<rect" +
                      attribute("x", number(box.left)) + attribute("y", number(box.top)) + attribute("width", width) +
                      attribute("height", height) + attribute("fill", colourText(sketch.background)) + "/>\n";
    for (const SketchItem& item : sketch.items) {
        const Rect& a = item.area;
        const std::string fill = attribute("fill", item.filled ? colourText(item.fill) : "none");
        switch (item.kind) {
        case Kind::Box:
            svg += "<rect" + attribute("x", number(a.left)) + attribute("y", number(a.top)) + attribute("width", number(a.right - a.left)) +
                   attribute("height", number(a.bottom - a.top)) + (item.radius > 0 ? attribute("rx", number(item.radius)) : "") + fill +
                   border(item) + "/>\n";
            break;
        case Kind::Ellipse:
            svg += "<ellipse" + attribute("cx", number((a.left + a.right) / 2)) + attribute("cy", number((a.top + a.bottom) / 2)) +
                   attribute("rx", number((a.right - a.left) / 2)) + attribute("ry", number((a.bottom - a.top) / 2)) + fill + border(item) + "/>\n";
            break;
        case Kind::Line:
            svg += "<line" + attribute("x1", number(a.left)) + attribute("y1", number(a.top)) + attribute("x2", number(a.right)) +
                   attribute("y2", number(a.bottom)) + border(item) + "/>\n";
            break;
        case Kind::Triangle: {
            std::string points;
            for (const Point& point : item.corners) points += (points.empty() ? "" : " ") + number(point.x) + "," + number(point.y);
            svg += "<polygon" + attribute("points", points) + fill + "/>\n";
            break;
        }
        case Kind::Text:
            // The middle of small letters is a third of the font size above the base line.
            svg += "<text" + attribute("x", number((a.left + a.right) / 2)) +
                   attribute("y", number((a.top + a.bottom) / 2 + item.fontSize * 0.35)) + attribute("font-size", number(item.fontSize)) +
                   (item.bold ? attribute("font-weight", "bold") : "") + attribute("fill", colourText(item.fill)) + ">" + escaped(item.text) +
                   "</text>\n";
            break;
        }
    }
    return svg + "</svg>\n";
}

} // namespace algo
