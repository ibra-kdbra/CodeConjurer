// The active calls of one thread, as far as they are observed.
#pragma once

#include "dwarf/program.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace calltrace {

struct ActiveCall {
    std::uint64_t slot = 0;  // address of the place that holds the return address
    std::uint64_t returnAddress = 0;
    const Function* function = nullptr;
    Program* program = nullptr;
    std::uint64_t loadBias = 0;
    int depth = 0;
    bool isReported = false;
    bool wasReplaced = false;  // its last action was a jump into another function that returns in its place
    bool hasReturnPoint = false;
    std::uint64_t object = 0;  // first argument, to recognise the object of a constructor
    std::chrono::steady_clock::time_point start;
};

// A caller found by going up the stack.
struct CallerStep {
    std::uint64_t slot = 0;
    std::uint64_t pc = 0;  // an address in the instruction it is executing
};

class CallStack {
public:
    enum class WalkEnd { Outermost, Unknown };
    // Gives one caller after the other, beginning with the direct one. At the end it tells why it ends.
    class Walker {
    public:
        virtual ~Walker() = default;
        virtual std::optional<CallerStep> next() = 0;
        virtual WalkEnd end() const = 0;
    };

    // Prepares for a new call whose return address stands at `slot`. Calls that are no longer active, because an
    // exception or longjmp has ended them or because returns are not observed, are removed and appended to `left`.
    // With `returnsAreSeen` an active call of another function at the same place with the same return address must have
    // ended with a jump to the new one. It stays, because the result of the new call is also its own.
    // Returns the depth of the new call.
    int settle(std::uint64_t slot, std::uint64_t returnAddress, const Function& function, bool returnsAreSeen,
               Walker& walker, std::vector<ActiveCall>& left);
    ActiveCall* innermost() { return calls_.empty() ? nullptr : &calls_.back(); }
    void push(ActiveCall call) { calls_.push_back(std::move(call)); }
    // The calls that end when execution arrives at a return address with the given stack pointer, innermost first.
    // Calls inside of them that did not return are appended to `left`.
    std::vector<ActiveCall> returned(std::uint64_t address, std::uint64_t stackPointer, std::vector<ActiveCall>& left);
    bool isExpecting(std::uint64_t returnAddress) const;
    bool empty() const { return calls_.empty() && parked_.empty(); }
    const std::vector<ActiveCall>& calls() const { return calls_; }
    void clear();
    // All calls, also on other stacks.
    void forEach(const std::function<void(const ActiveCall&)>& visitor) const;

private:
    bool removeUntil(const CallerStep& step, std::vector<ActiveCall>& left);
    int depthOfNext() const { return calls_.empty() ? 0 : calls_.back().depth + 1; }

    std::vector<ActiveCall> calls_;  // innermost last
    // Calls on other stacks, which programs that switch between stacks can come back to.
    std::vector<std::vector<ActiveCall>> parked_;
};

}  // namespace calltrace
