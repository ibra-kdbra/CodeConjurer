#include "trace/call_stack.h"

#include <algorithm>

namespace calltrace {

namespace {

constexpr int mostSteps = 2000;
constexpr std::size_t mostParkedStacks = 256;
// Two addresses further apart than this are not on the same stack.
constexpr std::uint64_t largestStack = std::uint64_t{64} << 20;

bool matches(const ActiveCall& call, const CallerStep& step) {
    return call.slot == step.slot && call.function->contains(step.pc - call.loadBias);
}

bool isNear(std::uint64_t a, std::uint64_t b) { return (a > b ? a - b : b - a) < largestStack; }

}  // namespace

bool CallStack::removeUntil(const CallerStep& step, std::vector<ActiveCall>& left) {
    const auto find = [&](std::vector<ActiveCall>& calls) {
        return std::find_if(calls.rbegin(), calls.rend(),
                            [&](const ActiveCall& call) { return !call.wasReplaced && matches(call, step); });
    };
    auto found = find(calls_);
    if (found == calls_.rend()) {
        for (auto& other : parked_) {
            if (other.empty() || !isNear(other.back().slot, step.slot)) continue;
            if (find(other) == other.rend()) continue;
            std::swap(calls_, other);
            if (other.empty()) parked_.erase(parked_.begin() + (&other - parked_.data()));
            found = find(calls_);
            break;
        }
    }
    if (found == calls_.rend()) return false;
    while (&calls_.back() != &*found) {
        left.push_back(std::move(calls_.back()));
        calls_.pop_back();
    }
    return true;
}

int CallStack::settle(std::uint64_t slot, std::uint64_t returnAddress, const Function& function, bool returnsAreSeen,
                      Walker& walker, std::vector<ActiveCall>& left) {
    if (empty()) return 0;
    const auto removeInnermost = [&] {
        left.push_back(std::move(calls_.back()));
        calls_.pop_back();
    };
    if (returnsAreSeen && !calls_.empty() && calls_.back().slot == slot &&
        calls_.back().returnAddress == returnAddress && calls_.back().function != &function) {
        calls_.back().wasReplaced = true;
        return calls_.back().depth;
    }
    // Whatever stood at this place or below is over, unless it is on another stack.
    while (!calls_.empty() && calls_.back().slot <= slot && isNear(calls_.back().slot, slot)) removeInnermost();
    if (empty()) return 0;

    for (int i = 0; i < mostSteps; ++i) {
        const auto step = walker.next();
        if (!step) break;
        if (removeUntil(*step, left)) return depthOfNext();
    }
    if (walker.end() == WalkEnd::Unknown) return depthOfNext();  // the addresses alone must be enough
    // The whole stack is known, and none of the calls is on it.
    if (!calls_.empty() && isNear(calls_.back().slot, slot)) {
        while (!calls_.empty()) removeInnermost();
    } else if (!calls_.empty()) {
        if (parked_.size() >= mostParkedStacks) parked_.erase(parked_.begin());
        parked_.push_back(std::move(calls_));
        calls_.clear();
    }
    return 0;
}

std::vector<ActiveCall> CallStack::returned(std::uint64_t address, std::uint64_t stackPointer,
                                            std::vector<ActiveCall>& left) {
    std::vector<ActiveCall> ended;
    const auto isThis = [&](const ActiveCall& call) {
        return call.returnAddress == address && call.slot + 8 == stackPointer;
    };
    if (std::none_of(calls_.begin(), calls_.end(), isThis)) {
        const auto other = std::find_if(parked_.begin(), parked_.end(), [&](const std::vector<ActiveCall>& calls) {
            return std::any_of(calls.begin(), calls.end(), isThis);
        });
        if (other == parked_.end()) return ended;
        std::swap(calls_, *other);
        if (other->empty()) parked_.erase(other);
    }
    while (!isThis(calls_.back())) {
        left.push_back(std::move(calls_.back()));
        calls_.pop_back();
    }
    while (!calls_.empty() && isThis(calls_.back())) {
        ended.push_back(std::move(calls_.back()));
        calls_.pop_back();
    }
    return ended;
}

bool CallStack::isExpecting(std::uint64_t returnAddress) const {
    bool found = false;
    forEach([&](const ActiveCall& call) { found = found || call.returnAddress == returnAddress; });
    return found;
}

void CallStack::clear() {
    calls_.clear();
    parked_.clear();
}

void CallStack::forEach(const std::function<void(const ActiveCall&)>& visitor) const {
    for (const ActiveCall& call : calls_) visitor(call);
    for (const auto& calls : parked_)
        for (const ActiveCall& call : calls) visitor(call);
}

}  // namespace calltrace
