#include "history.hpp"

namespace nimbus {

void History::add(const Settings& before, const Settings& after, double now) {
    Change change{{}, before.terrainFile, after.terrainFile};
    for (const Setting& s : allSettings())
        if (before[s.id] != after[s.id]) change.values.push_back({s.id, before[s.id], after[s.id]});
    const bool sameFile = change.fileBefore == change.fileAfter;
    if (change.values.empty() && sameFile) return;

    changes_.resize(done_);
    const bool isNear = now - last_ < together;
    last_ = now;
    if (isNear && sameFile && change.values.size() == 1 && !changes_.empty()) {
        Change& previous = changes_.back();
        if (previous.fileBefore == previous.fileAfter && previous.values.size() == 1 && previous.values[0].id == change.values[0].id) {
            previous.values[0].after = change.values[0].after;
            return;
        }
    }
    if (changes_.size() == longest) changes_.erase(changes_.begin());
    changes_.push_back(std::move(change));
    done_ = changes_.size();
}

void History::undo(Settings& settings) {
    if (!canUndo()) return;
    const Change& change = changes_[--done_];
    for (const Value& v : change.values) settings.set(v.id, v.before);
    if (change.fileBefore != change.fileAfter) settings.terrainFile = change.fileBefore;
    last_ = -1e9;
}

void History::redo(Settings& settings) {
    if (!canRedo()) return;
    const Change& change = changes_[done_++];
    for (const Value& v : change.values) settings.set(v.id, v.after);
    if (change.fileBefore != change.fileAfter) settings.terrainFile = change.fileAfter;
    last_ = -1e9;
}

}  // namespace nimbus
