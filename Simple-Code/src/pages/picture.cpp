#include "pages/picture.hpp"

#include <algorithm>

namespace algo {
namespace {

constexpr double kLevelHeight = 74;
constexpr double kColumnGap = 14;

void copyTree(Picture& picture, const TreeShape& shape, const std::vector<int>& order) {
    for (const int index : order) {
        const std::size_t i = static_cast<std::size_t>(index);
        for (const int child : shape.children[i])
            if (child != TreeShape::kGap)
                picture.links.push_back({shape.nodes[i].id, shape.nodes[static_cast<std::size_t>(child)].id,
                                         LinkShape::Line});
    }
    for (const int index : order) picture.nodes.push_back(shape.nodes[static_cast<std::size_t>(index)]);
}

} // namespace

Rect Picture::bounds() const {
    constexpr double margin = 26;
    Rect box;
    bool first = true;
    const auto include = [&](double x, double y, double width, double height) {
        const Rect own{x - width / 2, y - height / 2, x + width / 2, y + height / 2};
        if (first) box = own;
        first = false;
        box.left = std::min(box.left, own.left);
        box.top = std::min(box.top, own.top);
        box.right = std::max(box.right, own.right);
        box.bottom = std::max(box.bottom, own.bottom);
    };
    for (const PictureNode& node : nodes) include(node.x, node.y, node.width, node.height);
    for (const PictureLabel& label : labels) include(label.x, label.y, label.width, kLabelHeight);
    // The margin also has room for the signs at the nodes.
    return {box.left - margin, box.top - margin, box.right + margin, box.bottom + margin};
}

double nodeWidth(const TextWidth& width, const std::string& text) { return std::max(42.0, width(text) + 22); }

void addLabel(Picture& picture, const TextWidth& width, double x, double y, const std::string& text, bool strong) {
    picture.labels.push_back({x, y, width(text) * (strong ? 1.15 : 1.0), text, strong});
}

void placeBinaryTree(Picture& picture, TreeShape shape, double left, double top) {
    struct Visit {
        int node;
        int level;
    };
    std::vector<Visit> stack;
    std::vector<int> order;
    Visit next{shape.root, 0};
    double x = left;
    while (next.node != TreeShape::kGap || !stack.empty()) {
        while (next.node != TreeShape::kGap) {
            stack.push_back(next);
            next = {shape.children[static_cast<std::size_t>(next.node)][0], next.level + 1};
        }
        const Visit current = stack.back();
        stack.pop_back();
        PictureNode& node = shape.nodes[static_cast<std::size_t>(current.node)];
        node.x = x + node.width / 2;
        node.y = top + current.level * kLevelHeight + node.height / 2;
        x += node.width + kColumnGap;
        order.push_back(current.node);
        next = {shape.children[static_cast<std::size_t>(current.node)][1], current.level + 1};
    }
    copyTree(picture, shape, order);
}

void placeWideTree(Picture& picture, TreeShape shape, double left, double top) {
    if (shape.root == TreeShape::kGap) return;
    const auto at = [](int index) { return static_cast<std::size_t>(index); };
    std::vector<int> order{shape.root}; // by level
    std::vector<int> level(shape.nodes.size(), 0);
    for (std::size_t front = 0; front < order.size(); ++front)
        for (const int child : shape.children[at(order[front])]) {
            level[at(child)] = level[at(order[front])] + 1;
            order.push_back(child);
        }
    // Width of the part below each node, from the leaves up, then the places from the root down.
    std::vector<double> children(shape.nodes.size(), 0);
    std::vector<double> whole(shape.nodes.size(), 0);
    for (std::size_t i = order.size(); i-- > 0;) {
        const std::size_t node = at(order[i]);
        for (const int child : shape.children[node]) children[node] += whole[at(child)];
        whole[node] = std::max(children[node], shape.nodes[node].width + kColumnGap);
    }
    std::vector<double> begin(shape.nodes.size(), left);
    for (const int index : order) {
        PictureNode& node = shape.nodes[at(index)];
        node.x = begin[at(index)] + whole[at(index)] / 2;
        node.y = top + level[at(index)] * kLevelHeight + node.height / 2;
        double x = node.x - children[at(index)] / 2;
        for (const int child : shape.children[at(index)]) {
            begin[at(child)] = x;
            x += whole[at(child)];
        }
    }
    copyTree(picture, shape, order);
}

} // namespace algo
