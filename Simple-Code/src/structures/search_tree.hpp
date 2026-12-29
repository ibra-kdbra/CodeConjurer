// A binary search tree: all values on the left of a node are smaller, all on the right larger.
//
// A search goes down one way from the root, so it takes O(height). The height is about
// log2(n) if the values come in random order, and n if they come sorted: this tree does not
// balance itself.
//
//   insert   goes down as if searching and hangs the new node where the search ends.
//   remove   a node with at most one child is replaced by this child. A node with two
//            children is replaced by the next larger value: the leftmost node of its right
//            side, which has no left child itself.
//
// The nodes are in one list and refer to each other by their place, as in BinaryTree.
#pragma once

#include <cstdint>
#include <vector>

namespace algo {

class SearchTree {
public:
    static constexpr int kNone = -1;
    struct Node {
        std::int64_t value = 0;
        int left = kNone;
        int right = kNone;
        int id = 0; // belongs to the value and moves with it
    };

    int size() const { return size_; }
    int root() const { return root_; }
    const Node& node(int index) const { return nodes_[static_cast<std::size_t>(index)]; }

    // false if the value is in the tree already.
    bool insert(std::int64_t value, int id);
    // false if the value is not in the tree.
    bool remove(std::int64_t value);
    // The nodes that a search for value looks at, from the root on.
    std::vector<int> searchWay(std::int64_t value) const;
    bool contains(std::int64_t value) const;

    std::vector<int> preOrder() const;
    std::vector<int> inOrder() const;
    std::vector<int> postOrder() const;
    std::vector<int> levelOrder() const;
    // Nodes on the longest way down from the root; 0 for an empty tree.
    int height() const;

private:
    int& linkTo(int parent, int child);

    std::vector<Node> nodes_;
    std::vector<int> unused_; // places of removed nodes
    int root_ = kNone;
    int size_ = 0;
};

} // namespace algo
