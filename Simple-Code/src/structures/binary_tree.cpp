#include "structures/binary_tree.hpp"

#include <algorithm>
#include <functional>

#include "core/number.hpp"

namespace algo {
namespace {

bool isSpace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

std::string lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return text;
}

// The part of a text that goes into a message; control characters become '?'.
std::string shortened(const std::string& text) {
    // Cut at the beginning of a character, not inside.
    std::size_t end = std::min<std::size_t>(text.size(), 30);
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    std::string result = text.substr(0, end);
    for (char& c : result)
        if ((c >= 0 && c < 0x20) || c == 0x7F) c = '?';
    return "\"" + result + (end < text.size() ? "...\"" : "\"");
}

} // namespace

int BinaryTree::add(std::int64_t value, int id) {
    Node node;
    node.value = value;
    node.id = id;
    nodes_.push_back(node);
    return size() - 1;
}

// -- Notation ----------------------------------------------------------------------------

std::optional<BinaryTree> BinaryTree::parse(const std::string& text, TreeError& error) {
    const auto fail = [&](std::size_t place, const std::string& message) {
        error = {place + 1, message};
        return std::nullopt;
    };
    std::size_t begin = 0;
    std::size_t end = text.size();
    const auto trim = [&] {
        while (begin < end && isSpace(text[begin])) ++begin;
        while (end > begin && isSpace(text[end - 1])) --end;
    };
    trim();
    const bool opened = begin < end && text[begin] == '[';
    if (opened) {
        if (text[end - 1] != ']' || end - begin < 2) return fail(end, "the closing bracket ] is missing");
        ++begin;
        --end;
        trim();
    }
    BinaryTree tree;
    if (begin == end) return tree;

    int parent = 0;        // the node whose children come next
    bool rightNext = false; // its left child was given already
    bool first = true;
    for (std::size_t at = begin; at <= end;) {
        std::size_t comma = std::min(text.find(',', at), end);
        std::size_t from = at;
        std::size_t to = comma;
        while (from < to && isSpace(text[from])) ++from;
        while (to > from && isSpace(text[to - 1])) --to;
        at = comma + 1;
        const std::string entry = text.substr(from, to - from);
        if (entry.empty()) return fail(comma, "a value is missing");

        const bool missing = entry == "#" || lower(entry) == "null";
        std::int64_t value = 0;
        if (!missing) {
            const NumberState state = parseNumber(entry, value);
            if (state == NumberState::NotANumber) return fail(from, shortened(entry) + " is not a whole number");
            if (state == NumberState::OutOfRange) return fail(from, shortened(entry) + " has more than 64 bits");
        }
        if (first) {
            first = false;
            if (!missing) tree.root_ = tree.add(value, 0);
            continue;
        }
        if (parent >= tree.size()) { // no node is left that could have children
            if (missing) continue;
            return fail(from, "value " + std::to_string(value) + " has no parent");
        }
        if (!missing) {
            const int child = tree.add(value, tree.size());
            tree.nodes_[static_cast<std::size_t>(child)].parent = parent;
            Node& above = tree.nodes_[static_cast<std::size_t>(parent)];
            (rightNext ? above.right : above.left) = child;
        }
        if (rightNext) ++parent;
        rightNext = !rightNext;
    }
    return tree;
}

std::string BinaryTree::toText() const {
    if (empty()) return "null";
    std::string text;
    std::size_t good = 0; // length without the missing entries at the end
    std::vector<int> queue{root_};
    for (std::size_t front = 0; front < queue.size(); ++front) {
        if (front > 0) text += ',';
        if (queue[front] == kNone) {
            text += "null";
            continue;
        }
        const Node& current = node(queue[front]);
        text += std::to_string(current.value);
        good = text.size();
        queue.push_back(current.left);
        queue.push_back(current.right);
    }
    text.resize(good);
    return text;
}

void BinaryTree::numberFrom(int first) {
    for (Node& node : nodes_) node.id = first++;
}

BinaryTree BinaryTree::fromSorted(const std::vector<std::int64_t>& values) {
    struct Part {
        std::size_t begin, end;
        int parent;
        bool right;
    };
    BinaryTree tree;
    // The parts are taken like a queue, so the nodes are created in level order.
    std::vector<Part> parts;
    if (!values.empty()) parts.push_back({0, values.size(), kNone, false});
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const Part part = parts[i];
        const std::size_t middle = part.begin + (part.end - part.begin - 1) / 2;
        const int added = tree.add(values[middle], tree.size());
        tree.nodes_[static_cast<std::size_t>(added)].parent = part.parent;
        if (part.parent == kNone) {
            tree.root_ = added;
        } else {
            Node& above = tree.nodes_[static_cast<std::size_t>(part.parent)];
            (part.right ? above.right : above.left) = added;
        }
        if (part.begin < middle) parts.push_back({part.begin, middle, added, false});
        if (middle + 1 < part.end) parts.push_back({middle + 1, part.end, added, true});
    }
    return tree;
}

// -- Orders ------------------------------------------------------------------------------

std::vector<int> BinaryTree::preOrder() const {
    std::vector<int> order;
    std::vector<int> stack;
    if (!empty()) stack.push_back(root_);
    while (!stack.empty()) {
        const int current = stack.back();
        stack.pop_back();
        order.push_back(current);
        // The right child waits below the left one.
        if (node(current).right != kNone) stack.push_back(node(current).right);
        if (node(current).left != kNone) stack.push_back(node(current).left);
    }
    return order;
}

std::vector<int> BinaryTree::inOrder() const {
    std::vector<int> order;
    std::vector<int> stack;
    int current = root_;
    while (current != kNone || !stack.empty()) {
        for (; current != kNone; current = node(current).left) stack.push_back(current);
        current = stack.back();
        stack.pop_back();
        order.push_back(current);
        current = node(current).right;
    }
    return order;
}

std::vector<int> BinaryTree::postOrder() const {
    // "Node, right, left" is the reverse of "left, right, node".
    std::vector<int> order;
    std::vector<int> stack;
    if (!empty()) stack.push_back(root_);
    while (!stack.empty()) {
        const int current = stack.back();
        stack.pop_back();
        order.push_back(current);
        if (node(current).left != kNone) stack.push_back(node(current).left);
        if (node(current).right != kNone) stack.push_back(node(current).right);
    }
    std::reverse(order.begin(), order.end());
    return order;
}

std::vector<int> BinaryTree::levelOrder() const {
    std::vector<int> order;
    if (!empty()) order.push_back(root_);
    for (std::size_t front = 0; front < order.size(); ++front)
        for (const int child : {node(order[front]).left, node(order[front]).right})
            if (child != kNone) order.push_back(child);
    return order;
}

std::vector<std::int64_t> BinaryTree::values(const std::vector<int>& nodes) const {
    std::vector<std::int64_t> result;
    result.reserve(nodes.size());
    for (const int index : nodes) result.push_back(node(index).value);
    return result;
}

// -- Questions ---------------------------------------------------------------------------

std::vector<int> BinaryTree::heights() const {
    std::vector<int> height(nodes_.size(), 0);
    const auto of = [&](int index) { return index == kNone ? 0 : height[static_cast<std::size_t>(index)]; };
    for (const int index : postOrder())
        height[static_cast<std::size_t>(index)] = 1 + std::max(of(node(index).left), of(node(index).right));
    return height;
}

int BinaryTree::height() const { return empty() ? 0 : heights()[static_cast<std::size_t>(root_)]; }

Wide BinaryTree::sum() const {
    Wide total;
    for (const Node& current : nodes_) total += Wide(current.value);
    return total;
}

bool BinaryTree::isSearchTree() const {
    const std::vector<std::int64_t> ordered = values(inOrder());
    return std::adjacent_find(ordered.begin(), ordered.end(), std::greater_equal<>()) == ordered.end();
}

bool BinaryTree::isBalanced() const {
    const std::vector<int> height = heights();
    const auto of = [&](int index) { return index == kNone ? 0 : height[static_cast<std::size_t>(index)]; };
    return std::all_of(nodes_.begin(), nodes_.end(), [&](const Node& current) {
        const int difference = of(current.left) - of(current.right);
        return difference >= -1 && difference <= 1;
    });
}

int BinaryTree::find(std::int64_t value, int* count) const {
    int found = kNone;
    int number = 0;
    for (const int index : levelOrder()) {
        if (node(index).value != value) continue;
        if (found == kNone) found = index;
        ++number;
    }
    if (count != nullptr) *count = number;
    return found;
}

std::vector<int> BinaryTree::longestWay() const {
    // The longest way has a highest node. Seen from there it goes down to the deepest node on
    // the left and to the deepest one on the right.
    if (empty()) return {};
    const std::vector<int> height = heights();
    const auto of = [&](int index) { return index == kNone ? 0 : height[static_cast<std::size_t>(index)]; };
    int top = root_;
    int longest = -1;
    for (const int index : levelOrder()) {
        const int edges = of(node(index).left) + of(node(index).right);
        if (edges > longest) longest = edges, top = index;
    }
    const auto down = [&](int index) {
        std::vector<int> nodes;
        while (index != kNone) {
            nodes.push_back(index);
            const Node& current = node(index);
            index = of(current.left) >= of(current.right) ? current.left : current.right;
        }
        return nodes;
    };
    std::vector<int> result = down(node(top).left);
    std::reverse(result.begin(), result.end());
    result.push_back(top);
    const std::vector<int> right = down(node(top).right);
    result.insert(result.end(), right.begin(), right.end());
    return result;
}

int BinaryTree::equalCut() const {
    // Cutting above a node leaves the tree below it and the rest. Both are half of the sum.
    const Wide total = sum();
    std::vector<Wide> below(nodes_.size());
    for (const int index : postOrder()) {
        Wide& own = below[static_cast<std::size_t>(index)];
        own += Wide(node(index).value);
        if (index == root_) break;
        if (own + own == total) return index;
        below[static_cast<std::size_t>(node(index).parent)] += own;
    }
    return kNone;
}

int BinaryTree::ancestorByClimbing(int a, int b) const {
    // Climb from the deeper node until both are at the same depth, then from both together.
    const auto depth = [&](int index) {
        int steps = 0;
        for (; node(index).parent != kNone; index = node(index).parent) ++steps;
        return steps;
    };
    int depthA = depth(a);
    int depthB = depth(b);
    for (; depthA > depthB; --depthA) a = node(a).parent;
    for (; depthB > depthA; --depthB) b = node(b).parent;
    while (a != b) {
        a = node(a).parent;
        b = node(b).parent;
    }
    return a;
}

int BinaryTree::ancestorByCounting(int a, int b) const {
    // Count from the leaves upwards how many of the two are in each part. The first node in
    // post-order that has both is the lowest one.
    std::vector<int> count(nodes_.size(), 0);
    for (const int index : postOrder()) {
        int& own = count[static_cast<std::size_t>(index)];
        own += (index == a ? 1 : 0) + (index == b ? 1 : 0);
        if (own == 2) return index;
        if (node(index).parent != kNone) count[static_cast<std::size_t>(node(index).parent)] += own;
    }
    return kNone;
}

std::vector<int> BinaryTree::way(int a, int b) const {
    const int top = ancestorByClimbing(a, b);
    std::vector<int> result;
    for (; a != top; a = node(a).parent) result.push_back(a);
    result.push_back(top);
    const std::ptrdiff_t turn = static_cast<std::ptrdiff_t>(result.size());
    for (; b != top; b = node(b).parent) result.push_back(b);
    std::reverse(result.begin() + turn, result.end());
    return result;
}

std::vector<int> BinaryTree::inRange(std::int64_t low, std::int64_t high) const {
    std::vector<int> result;
    for (const int index : levelOrder())
        if (node(index).value >= low && node(index).value <= high) result.push_back(index);
    return result;
}

std::vector<int> BinaryTree::sharedWith(const BinaryTree& other) const {
    std::vector<std::int64_t> known;
    for (const Node& current : other.nodes_) known.push_back(current.value);
    std::sort(known.begin(), known.end());
    std::vector<int> result;
    for (const int index : levelOrder())
        if (std::binary_search(known.begin(), known.end(), node(index).value)) result.push_back(index);
    return result;
}

std::int64_t moduloLargePrime(Wide number) {
    constexpr std::uint32_t prime = 1000000007;
    const bool negative = number.isNegative();
    if (negative) number = -number;
    const std::uint32_t rest = number.divideBy(prime);
    return negative && rest != 0 ? prime - rest : rest;
}

// -- New trees ---------------------------------------------------------------------------

BinaryTree BinaryTree::subtree(int top) const {
    BinaryTree result;
    if (top == kNone) return result;
    std::vector<int> queue{top};
    result.root_ = result.add(node(top).value, node(top).id);
    for (std::size_t front = 0; front < queue.size(); ++front) {
        const Node source = node(queue[front]);
        for (const bool right : {false, true}) {
            const int child = right ? source.right : source.left;
            if (child == kNone) continue;
            const int copy = result.add(node(child).value, node(child).id);
            Node& parent = result.nodes_[front];
            (right ? parent.right : parent.left) = copy;
            result.nodes_[static_cast<std::size_t>(copy)].parent = static_cast<int>(front);
            queue.push_back(child);
        }
    }
    return result;
}

BinaryTree BinaryTree::mirrored() const {
    BinaryTree result = *this;
    for (Node& current : result.nodes_) std::swap(current.left, current.right);
    return result;
}

BinaryTree BinaryTree::flattened() const {
    BinaryTree result;
    int last = kNone;
    for (const int index : preOrder()) {
        const int added = result.add(node(index).value, node(index).id);
        if (last == kNone) {
            result.root_ = added;
        } else {
            result.nodes_[static_cast<std::size_t>(last)].right = added;
            result.nodes_[static_cast<std::size_t>(added)].parent = last;
        }
        last = added;
    }
    return result;
}

} // namespace algo
