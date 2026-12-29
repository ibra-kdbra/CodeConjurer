#include "box_tree.h"

#include <algorithm>

namespace lanthorn {
namespace {
double extent(const Box& box) {
  if (box.empty()) return 0;
  return (double{box.high.x} - box.low.x) + (double{box.high.y} - box.low.y) + (double{box.high.z} - box.low.z);
}
}  // namespace

void BoxTree::set(std::uint32_t item, const Box& box) {
  if (item >= entries_.size()) entries_.resize(std::size_t{item} + 1);
  Entry& entry = entries_[item];
  if (!entry.present) {
    entry.present = true;
    entry.box = box;
    if (entry.leaf == kNone) {
      loose_.push_back(item);
      return;
    }
    --removed_;  // back in the place that it had before
  } else if (entry.box == box) {
    return;
  }
  entry.box = box;
  if (entry.leaf != kNone && !entry.moved) {
    entry.moved = true;
    moved_.push_back(item);
  }
}

void BoxTree::remove(std::uint32_t item) {
  if (item >= entries_.size() || !entries_[item].present) return;
  Entry& entry = entries_[item];
  entry.present = false;
  entry.box = Box();
  if (entry.leaf == kNone) {
    loose_.erase(std::find(loose_.begin(), loose_.end(), item));
    return;
  }
  ++removed_;
  if (!entry.moved) {
    entry.moved = true;
    moved_.push_back(item);
  }
}

Box BoxTree::fit(std::uint32_t number) const {
  const Node& node = nodes_[number];
  Box box;
  if (node.count == 0) {
    box = nodes_[number + 1].box;
    box.add(nodes_[node.first].box);
  } else {
    for (std::uint32_t i = node.first; i < node.first + node.count; ++i) box.add(entries_[order_[i]].box);
  }
  return box;
}

double BoxTree::size() const {
  double sum = 0;
  for (const Node& node : nodes_) sum += extent(node.box);
  return sum;
}

void BoxTree::refresh() {
  const std::size_t in_tree = order_.size();
  if (loose_.size() > 32 + in_tree / 16 || removed_ > 32 + in_tree / 4) {
    build();
    return;
  }
  if (moved_.empty()) return;
  if (moved_.size() > in_tree / 16) {
    // Children stand behind their parents, so one way from the end to the front meets them first.
    for (auto i = static_cast<std::uint32_t>(nodes_.size()); i > 0; --i) nodes_[i - 1].box = fit(i - 1);
    if (size() > 2 * built_size_ + 1e-6) {
      build();
      return;
    }
  } else {
    for (const std::uint32_t item : moved_) {
      for (std::uint32_t node = entries_[item].leaf; node != kNone; node = nodes_[node].parent) {
        const Box box = fit(node);
        if (box == nodes_[node].box) break;
        nodes_[node].box = box;
      }
    }
  }
  for (const std::uint32_t item : moved_) entries_[item].moved = false;
  moved_.clear();
}

void BoxTree::build() {
  nodes_.clear();
  order_.clear();
  loose_.clear();
  moved_.clear();
  removed_ = 0;
  std::vector<Vec3> centres(entries_.size());
  for (std::uint32_t i = 0; i < entries_.size(); ++i) {
    Entry& entry = entries_[i];
    entry.moved = false;
    entry.leaf = kNone;
    if (!entry.present) continue;
    order_.push_back(i);
    centres[i] = entry.box.empty() ? Vec3{} : entry.box.centre();
  }
  struct Range {
    std::uint32_t begin, end, parent;
  };
  std::vector<Range> open;
  if (!order_.empty()) open.push_back({0, static_cast<std::uint32_t>(order_.size()), kNone});
  while (!open.empty()) {
    const Range range = open.back();
    open.pop_back();
    const auto self = static_cast<std::uint32_t>(nodes_.size());
    if (range.parent != kNone && range.parent + 1 != self) nodes_[range.parent].first = self;
    const std::uint32_t count = range.end - range.begin;
    if (count <= 4) {
      nodes_.push_back({Box(), range.begin, count, range.parent});
      for (std::uint32_t i = range.begin; i < range.end; ++i) entries_[order_[i]].leaf = self;
      continue;
    }
    nodes_.push_back({Box(), 0, 0, range.parent});
    Box around;
    for (std::uint32_t i = range.begin; i < range.end; ++i) around.add(centres[order_[i]]);
    const Vec3 side = around.high - around.low;
    const int axis = side.x >= side.y && side.x >= side.z ? 0 : side.y >= side.z ? 1 : 2;
    const std::uint32_t middle = range.begin + count / 2;
    std::nth_element(order_.begin() + range.begin, order_.begin() + middle, order_.begin() + range.end, [&](std::uint32_t a, std::uint32_t b) {
      return centres[a][axis] != centres[b][axis] ? centres[a][axis] < centres[b][axis] : a < b;
    });
    open.push_back({middle, range.end, self});
    open.push_back({range.begin, middle, self});  // taken next, so it follows its parent
  }
  for (auto i = static_cast<std::uint32_t>(nodes_.size()); i > 0; --i) nodes_[i - 1].box = fit(i - 1);
  built_size_ = size();
}

}  // namespace lanthorn
