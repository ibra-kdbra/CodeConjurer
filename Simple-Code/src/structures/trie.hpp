// A trie: a tree of characters that stores words.
//
// The way from the root to a node spells a beginning; nodes at which a word ends are marked.
// Words with the same beginning share its nodes. Searching for a word or for the node of a
// beginning takes O(length), no matter how many words there are.
//
// Removing a word also removes the nodes that no other word needs.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace algo {

class Trie {
public:
    static constexpr int kRoot = 0;
    struct Node {
        char32_t character = 0;
        bool endOfWord = false;
        int parent = -1;
        std::map<char32_t, int> children; // in the order of the code points
    };

    Trie() : nodes_(1) {}

    int wordCount() const { return words_; }
    // Without the root.
    int nodeCount() const { return static_cast<int>(nodes_.size() - unused_.size()) - 1; }
    const Node& node(int index) const { return nodes_[static_cast<std::size_t>(index)]; }

    // Both return false if nothing was changed. The empty word is never stored.
    bool insert(const std::u32string& word);
    bool remove(const std::u32string& word);

    // The nodes of the longest beginning of text that is in the trie, without the root.
    std::vector<int> wayOf(const std::u32string& text) const;
    bool contains(const std::u32string& word) const;
    // All words with this beginning, in the order of their code points.
    std::vector<std::u32string> wordsWith(const std::u32string& prefix) const;
    // The word that ends at a node.
    std::u32string textOf(int node) const;

private:
    std::vector<Node> nodes_;
    std::vector<int> unused_;
    int words_ = 0;
};

} // namespace algo
