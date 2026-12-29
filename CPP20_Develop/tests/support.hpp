// Element types for the tests, and a way to let every single operation fail once.
#ifndef TESTS_SUPPORT_HPP
#define TESTS_SUPPORT_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>

struct planned_failure : std::runtime_error {
    planned_failure() : std::runtime_error("planned failure") {}
};

// Counts its living objects. Each operation that a type may refuse calls step(), which throws when its turn has come.
struct ledger {
    static inline long living = 0;
    static inline long steps_left = -1; // negative: nothing fails
    static void step()
    {
        if (steps_left > 0 && --steps_left == 0) {
            steps_left = -1;
            throw planned_failure();
        }
    }
};

// Copies and comparisons can throw; moves, too, if MovesFail is true. An object that was moved from has the value -1.
template <bool MovesFail> class fragile {
    int value_;
    const fragile* self_ = this; // finds objects that were copied byte by byte, or used after their end

public:
    fragile() : value_(0) { ledger::step(), ++ledger::living; }
    fragile(int value) : value_(value) { ledger::step(), ++ledger::living; }
    fragile(const fragile& other) : value_(other.value()) { ledger::step(), ++ledger::living; }
    fragile(fragile&& other) noexcept(!MovesFail) : value_(other.value())
    {
        if constexpr (MovesFail)
            ledger::step();
        other.value_ = -1;
        ++ledger::living;
    }
    fragile& operator=(const fragile& other)
    {
        ledger::step();
        value();
        value_ = other.value();
        return *this;
    }
    fragile& operator=(fragile&& other) noexcept(!MovesFail)
    {
        if constexpr (MovesFail)
            ledger::step();
        if (this != &other) {
            value_ = other.value();
            other.value_ = -1;
        }
        return *this;
    }
    ~fragile()
    {
        if (self_ != this)
            std::abort();
        self_ = nullptr;
        --ledger::living;
    }
    int value() const
    {
        if (self_ != this)
            std::abort();
        return value_;
    }
    friend bool operator==(const fragile& a, const fragile& b) { return a.value() == b.value(); }
    friend bool operator<(const fragile& a, const fragile& b)
    {
        ledger::step();
        return a.value() < b.value();
    }
    friend std::ostream& operator<<(std::ostream& out, const fragile& each) { return out << each.value_; }
};

struct alignas(64) wide_aligned {
    int value = 0;
    wide_aligned() = default;
    wide_aligned(int number) : value(number) { check(); }
    wide_aligned(const wide_aligned& other) : value(other.value) { check(); }
    wide_aligned& operator=(const wide_aligned&) = default;
    void check() const
    {
        if (reinterpret_cast<std::uintptr_t>(this) % 64 != 0)
            std::abort();
    }
    friend bool operator==(const wide_aligned& a, const wide_aligned& b) { return a.value == b.value; }
    friend bool operator<(const wide_aligned& a, const wide_aligned& b) { return a.value < b.value; }
};

struct only_moves {
    std::unique_ptr<int> value;
    only_moves() : value(std::make_unique<int>(0)) {}
    only_moves(int number) : value(std::make_unique<int>(number)) {}
    friend bool operator==(const only_moves& a, const only_moves& b) { return a.value && b.value ? *a.value == *b.value : a.value == b.value; }
    friend bool operator<(const only_moves& a, const only_moves& b) { return *a.value < *b.value; }
};

struct no_default {
    int value;
    explicit no_default(int number) : value(number) {}
    friend bool operator==(const no_default&, const no_default&) = default;
};

template <class T> T make(int number)
{
    if constexpr (std::is_same_v<T, std::string>)
        return std::string(static_cast<std::size_t>(number % 40), static_cast<char>('a' + number % 26)) + std::to_string(number);
    else
        return T(number);
}

// Runs action() again and again. In the first run the first step fails, then the second one, until nothing fails any more. After each run no
// object may be left. Returns the number of runs that failed.
template <class Action> int fail_everywhere(Action&& action)
{
    for (int turn = 1;; ++turn) {
        ledger::steps_left = turn;
        bool failed = false;
        try {
            action();
        } catch (const planned_failure&) {
            failed = true;
        }
        ledger::steps_left = -1;
        if (ledger::living != 0)
            throw std::logic_error("objects are left, or were destroyed twice: " + std::to_string(ledger::living) + " in turn " + std::to_string(turn));
        if (!failed)
            return turn - 1;
        if (turn > 100000)
            throw std::logic_error("this never ends");
    }
}

#endif
