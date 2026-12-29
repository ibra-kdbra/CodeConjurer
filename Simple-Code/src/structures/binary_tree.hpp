// A binary tree of numbers that need not be ordered, its notation, and operations on it.
//
// The nodes are in one list and refer to each other by their place in it. So a tree is copied
// and freed like a list, and no operation needs recursion: a chain of 100000 nodes is as
// harmless as a balanced tree.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/wide.hpp"

namespace algo {

struct TreeError {
    std::size_t position = 0; // in the text, from 1
    std::string message;
};

class BinaryTree {
public:
    static constexpr int kNone = -1;
    struct Node {
        std::int64_t value = 0;
        int left = kNone;
        int right = kNone;
        int parent = kNone;
        int id = 0; // stays the same when the tree is rebuilt
    };

    // Values in level order, separated by commas, with "null" or "#" for a missing child:
    // 9,4,12,null,6,10. The children of a missing node are not listed. Brackets around it are
    // allowed. Returns nothing and fills `error` if the text is not of this form.
    static std::optional<BinaryTree> parse(const std::string& text, TreeError& error);
    // The balanced search tree of an ascending list; of two middle values the left one is the root.
    static BinaryTree fromSorted(const std::vector<std::int64_t>& values);

    std::string toText() const;

    // Gives the nodes the ids from `first` up.
    void numberFrom(int first);

    bool empty() const { return root_ == kNone; }
    int size() const { return static_cast<int>(nodes_.size()); }
    int root() const { return root_; }
    const Node& node(int index) const { return nodes_[static_cast<std::size_t>(index)]; }

    // -- Orders of the nodes -----------------------------------------------------------

    std::vector<int> preOrder() const;
    std::vector<int> inOrder() const;
    std::vector<int> postOrder() const;
    std::vector<int> levelOrder() const;
    std::vector<std::int64_t> values(const std::vector<int>& nodes) const;

    // -- Questions ---------------------------------------------------------------------

    // Nodes on the longest way down from the root.
    int height() const;
    Wide sum() const;
    bool isSearchTree() const; // all values on the left smaller, on the right larger
    bool isBalanced() const;   // the heights of both sides of every node differ by at most 1

    // The first node with the value in level order, or kNone; `count` is how many there are.
    int find(std::int64_t value, int* count = nullptr) const;
    // Nodes of the longest way between two nodes; empty for an empty tree.
    std::vector<int> longestWay() const;
    // The node above which the tree can be cut into two parts with the same sum, or kNone.
    int equalCut() const;
    // The lowest node that has both below it or is one of them.
    int ancestorByClimbing(int a, int b) const;
    int ancestorByCounting(int a, int b) const;
    // Nodes of the way from a to b.
    std::vector<int> way(int a, int b) const;
    // Nodes with a value from low to high.
    std::vector<int> inRange(std::int64_t low, std::int64_t high) const;
    // Nodes whose value also occurs in other.
    std::vector<int> sharedWith(const BinaryTree& other) const;

    // -- New trees ---------------------------------------------------------------------

    BinaryTree subtree(int node) const;
    BinaryTree mirrored() const;
    // The nodes in pre-order as a chain of right children.
    BinaryTree flattened() const;

private:
    int add(std::int64_t value, int id);
    std::vector<int> heights() const; // of the tree below each node

    std::vector<Node> nodes_;
    int root_ = kNone;
};

// The remainder by 1000000007, from 0 up, also for negative numbers.
std::int64_t moduloLargePrime(Wide number);

} // namespace algo
