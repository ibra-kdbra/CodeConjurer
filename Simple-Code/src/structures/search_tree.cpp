#include "structures/search_tree.hpp"

#include <algorithm>

namespace algo {

std::vector<int> SearchTree::searchWay(std::int64_t value) const {
    std::vector<int> way;
    for (int at = root_; at != kNone;) {
        way.push_back(at);
        const Node& current = node(at);
        if (current.value == value) break;
        at = value < current.value ? current.left : current.right;
    }
    return way;
}

bool SearchTree::contains(std::int64_t value) const {
    const std::vector<int> way = searchWay(value);
    return !way.empty() && node(way.back()).value == value;
}

// The place where the tree refers to child: in its parent, or the root.
int& SearchTree::linkTo(int parent, int child) {
    if (parent == kNone) return root_;
    Node& above = nodes_[static_cast<std::size_t>(parent)];
    return above.left == child ? above.left : above.right;
}

bool SearchTree::insert(std::int64_t value, int id) {
    const std::vector<int> way = searchWay(value);
    if (!way.empty() && node(way.back()).value == value) return false;

    int place = static_cast<int>(nodes_.size());
    if (unused_.empty()) {
        nodes_.emplace_back();
    } else {
        place = unused_.back();
        unused_.pop_back();
    }
    nodes_[static_cast<std::size_t>(place)] = Node{value, kNone, kNone, id};
    if (way.empty()) {
        root_ = place;
    } else {
        Node& parent = nodes_[static_cast<std::size_t>(way.back())];
        (value < parent.value ? parent.left : parent.right) = place;
    }
    ++size_;
    return true;
}

bool SearchTree::remove(std::int64_t value) {
    const std::vector<int> way = searchWay(value);
    if (way.empty() || node(way.back()).value != value) return false;
    int doomed = way.back();
    int parent = way.size() > 1 ? way[way.size() - 2] : kNone;

    if (node(doomed).left != kNone && node(doomed).right != kNone) {
        // The next larger value takes this place; its old node, which has no left child, goes.
        int next = node(doomed).right;
        parent = doomed;
        while (node(next).left != kNone) {
            parent = next;
            next = node(next).left;
        }
        Node& target = nodes_[static_cast<std::size_t>(doomed)];
        target.value = node(next).value;
        target.id = node(next).id;
        doomed = next;
    }
    const int child = node(doomed).left != kNone ? node(doomed).left : node(doomed).right;
    linkTo(parent, doomed) = child;
    unused_.push_back(doomed);
    --size_;
    return true;
}

std::vector<int> SearchTree::preOrder() const {
    std::vector<int> order;
    std::vector<int> stack;
    if (root_ != kNone) stack.push_back(root_);
    while (!stack.empty()) {
        const Node& current = node(stack.back());
        order.push_back(stack.back());
        stack.pop_back();
        if (current.right != kNone) stack.push_back(current.right);
        if (current.left != kNone) stack.push_back(current.left);
    }
    return order;
}

std::vector<int> SearchTree::inOrder() const {
    std::vector<int> order;
    std::vector<int> stack;
    int current = root_;
    while (current != kNone || !stack.empty()) {
        for (; current != kNone; current = node(current).left) stack.push_back(current);
        order.push_back(stack.back());
        current = node(stack.back()).right;
        stack.pop_back();
    }
    return order;
}

std::vector<int> SearchTree::postOrder() const {
    // "Node, right, left" is the reverse of "left, right, node".
    std::vector<int> order;
    std::vector<int> stack;
    if (root_ != kNone) stack.push_back(root_);
    while (!stack.empty()) {
        const Node& current = node(stack.back());
        order.push_back(stack.back());
        stack.pop_back();
        if (current.left != kNone) stack.push_back(current.left);
        if (current.right != kNone) stack.push_back(current.right);
    }
    std::reverse(order.begin(), order.end());
    return order;
}

std::vector<int> SearchTree::levelOrder() const {
    std::vector<int> order;
    if (root_ != kNone) order.push_back(root_);
    for (std::size_t front = 0; front < order.size(); ++front)
        for (const int child : {node(order[front]).left, node(order[front]).right})
            if (child != kNone) order.push_back(child);
    return order;
}

int SearchTree::height() const {
    int levels = 0;
    std::vector<int> level;
    if (root_ != kNone) level.push_back(root_);
    while (!level.empty()) {
        ++levels;
        std::vector<int> next;
        for (const int index : level)
            for (const int child : {node(index).left, node(index).right})
                if (child != kNone) next.push_back(child);
        level.swap(next);
    }
    return levels;
}

} // namespace algo
