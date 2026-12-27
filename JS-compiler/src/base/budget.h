#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace jsteps {

constexpr std::size_t kDefaultMemory = std::size_t{1} << 30;

// "1024 MiB" or, if it is no whole number of them, "1000 bytes".
std::string sizeToText(std::size_t bytes);

// Counts the memory that an input needs: tokens, syntax tree, instructions. They
// take up to some hundred times as much as the file, so a large file has to end
// with a message before it uses up the machine. Small and passing amounts are
// not counted.
class Budget {
public:
    explicit Budget(std::size_t limit = kDefaultMemory) : limit_(limit) {}

    // Throws LimitReached if there is not so much left.
    void take(std::size_t bytes) {
        if (bytes > limit_ - used_) {
            usedUp();
        }
        used_ += bytes;
    }
    void giveBack(std::size_t bytes) { used_ -= bytes; }
    std::size_t used() const { return used_; }

    // Appends to a list whose memory is counted here.
    template <class T>
    void append(std::vector<T>& list, T item) {
        if (list.size() == list.capacity()) {
            const std::size_t before = list.capacity();
            const std::size_t wanted = before + before / 2 + 4;
            take(wanted * sizeof(T));
            list.reserve(wanted);
            giveBack(before * sizeof(T));
        }
        list.push_back(std::move(item));
    }

private:
    [[noreturn]] void usedUp() const;

    std::size_t limit_;
    std::size_t used_ = 0;
};

}  // namespace jsteps
