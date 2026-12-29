// A queue made of two stacks.
//
// New elements go onto the input stack. Elements leave from the output stack. When it is
// empty, the whole input stack is moved over, which turns its order around: the oldest
// element is on top then.
//
// Each element is moved at most once, so an operation takes O(1) on average, even though a
// single one may have to move everything.
#pragma once

#include <optional>
#include <utility>
#include <vector>

namespace algo {

template <typename T>
class TwoStackQueue {
public:
    TwoStackQueue() = default;
    // The last element of each list is on top.
    TwoStackQueue(std::vector<T> input, std::vector<T> output) : input_(std::move(input)), output_(std::move(output)) {}

    std::size_t size() const { return input_.size() + output_.size(); }
    const std::vector<T>& input() const { return input_; }
    const std::vector<T>& output() const { return output_; }

    void enqueue(T value) { input_.push_back(std::move(value)); }

    // Moves the input stack over if the output stack is empty. Returns true if something was moved.
    bool prepare() {
        if (!output_.empty() || input_.empty()) return false;
        while (!input_.empty()) {
            output_.push_back(std::move(input_.back()));
            input_.pop_back();
        }
        return true;
    }
    std::optional<T> dequeue() {
        prepare();
        if (output_.empty()) return std::nullopt;
        std::optional<T> value = std::move(output_.back());
        output_.pop_back();
        return value;
    }
    // From the oldest to the newest.
    std::vector<T> values() const {
        std::vector<T> result(output_.rbegin(), output_.rend());
        result.insert(result.end(), input_.begin(), input_.end());
        return result;
    }

private:
    std::vector<T> input_;
    std::vector<T> output_;
};

} // namespace algo
