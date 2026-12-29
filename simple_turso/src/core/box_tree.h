// Finds the boxes that touch something without looking at all of them.
#pragma once

#include <cstdint>
#include <vector>

#include "lanthorn/math.h"

namespace lanthorn {

// Holds one box for each of a set of numbers. The numbers should be small, because they are places in a table.
class BoxTree {
 public:
  void set(std::uint32_t item, const Box& box);
  void remove(std::uint32_t item);
  void clear() { *this = BoxTree(); }
  // Must be called after changes and before visit().
  void refresh();

  // Calls visit(item) for every item whose box passes the test. The test must pass for a box if it passes for any box inside of it.
  template <typename Test, typename Visit>
  void visit(const Test& test, const Visit& visit) const {
    std::vector<std::uint32_t> open;
    if (!nodes_.empty()) open.push_back(0);
    while (!open.empty()) {
      const std::uint32_t self = open.back();
      open.pop_back();
      const Node& node = nodes_[self];
      if (node.box.empty() || !test(node.box)) continue;
      if (node.count == 0) {
        open.push_back(node.first);
        open.push_back(self + 1);
        continue;
      }
      for (std::uint32_t i = node.first; i < node.first + node.count; ++i) {
        const Entry& entry = entries_[order_[i]];
        if (!entry.box.empty() && test(entry.box)) visit(order_[i]);
      }
    }
    for (const std::uint32_t item : loose_) {
      const Entry& entry = entries_[item];
      if (!entry.box.empty() && test(entry.box)) visit(item);
    }
  }
  const Box& box(std::uint32_t item) const { return entries_[item].box; }

 private:
  static constexpr std::uint32_t kNone = 0xFFFFFFFF;
  struct Entry {
    Box box;                    // empty if the item is not there
    std::uint32_t leaf = kNone;  // its node, or kNone while it waits for the next building of the tree
    bool present = false;
    bool moved = false;
  };
  struct Node {
    Box box;
    std::uint32_t first;  // place in order_ for a leaf, else the second child; the first child follows its parent
    std::uint32_t count;  // 0 for inner nodes
    std::uint32_t parent;
  };
  void build();
  Box fit(std::uint32_t node) const;
  double size() const;

  std::vector<Entry> entries_;
  std::vector<Node> nodes_;
  std::vector<std::uint32_t> order_;
  std::vector<std::uint32_t> loose_;  // items without a place in the tree
  std::vector<std::uint32_t> moved_;
  std::size_t removed_ = 0;
  double built_size_ = 0;
};

}  // namespace lanthorn
