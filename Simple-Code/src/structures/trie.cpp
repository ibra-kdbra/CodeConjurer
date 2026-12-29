#include "structures/trie.hpp"

#include <algorithm>

namespace algo {

std::vector<int> Trie::wayOf(const std::u32string& text) const {
    std::vector<int> way;
    int at = kRoot;
    for (const char32_t c : text) {
        const auto next = node(at).children.find(c);
        if (next == node(at).children.end()) break;
        at = next->second;
        way.push_back(at);
    }
    return way;
}

bool Trie::contains(const std::u32string& word) const {
    const std::vector<int> way = wayOf(word);
    return !word.empty() && way.size() == word.size() && node(way.back()).endOfWord;
}

bool Trie::insert(const std::u32string& word) {
    if (word.empty() || contains(word)) return false;
    int at = kRoot;
    for (const char32_t c : word) {
        const auto known = node(at).children.find(c);
        if (known != node(at).children.end()) {
            at = known->second;
            continue;
        }
        int place = static_cast<int>(nodes_.size());
        if (unused_.empty()) {
            nodes_.emplace_back();
        } else {
            place = unused_.back();
            unused_.pop_back();
        }
        Node& added = nodes_[static_cast<std::size_t>(place)];
        added.character = c;
        added.parent = at;
        nodes_[static_cast<std::size_t>(at)].children.emplace(c, place);
        at = place;
    }
    nodes_[static_cast<std::size_t>(at)].endOfWord = true;
    ++words_;
    return true;
}

bool Trie::remove(const std::u32string& word) {
    if (!contains(word)) return false;
    int at = wayOf(word).back();
    nodes_[static_cast<std::size_t>(at)].endOfWord = false;
    --words_;
    while (at != kRoot && !node(at).endOfWord && node(at).children.empty()) {
        const int parent = node(at).parent;
        nodes_[static_cast<std::size_t>(parent)].children.erase(node(at).character);
        nodes_[static_cast<std::size_t>(at)] = Node();
        unused_.push_back(at);
        at = parent;
    }
    return true;
}

std::u32string Trie::textOf(int index) const {
    std::u32string text;
    for (; index != kRoot; index = node(index).parent) text += node(index).character;
    std::reverse(text.begin(), text.end());
    return text;
}

std::vector<std::u32string> Trie::wordsWith(const std::u32string& prefix) const {
    const std::vector<int> way = wayOf(prefix);
    if (way.size() != prefix.size()) return {};
    std::vector<std::u32string> words;
    std::vector<int> stack{way.empty() ? kRoot : way.back()};
    while (!stack.empty()) {
        const int index = stack.back();
        stack.pop_back();
        const Node& current = node(index);
        if (current.endOfWord) words.push_back(textOf(index));
        for (auto child = current.children.rbegin(); child != current.children.rend(); ++child)
            stack.push_back(child->second);
    }
    return words;
}

} // namespace algo
