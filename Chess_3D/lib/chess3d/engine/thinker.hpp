// The computer player in a thread of its own.
#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "chess3d/engine/search.hpp"

namespace chess {

/// Somebody who can be asked for a move. There is at most one open question.
class Player {
public:
    virtual ~Player() = default;
    /// Asks for a move in the last position of the game. A question that is still open is withdrawn.
    virtual void ask(std::vector<Position> game, Limits limits) = 0;
    /// Nobody wants to know the answer any more. Returns at once.
    virtual void withdraw() = 0;
    /// The answer to the open question, once, as soon as there is one.
    virtual std::optional<Report> answer() = 0;
};

/// Runs the search in the background.
///
/// Every question has a number. The number of the open question is the only thing both threads look at: the search goes on as long as it is
/// its own, and an answer is kept only if it still is when the answer arrives. So nobody ever waits for the other side to agree to a stop.
class Thinker : public Player {
public:
    /// `wake` is called from the background thread whenever an answer is ready.
    explicit Thinker(std::function<void()> wake = {}, std::size_t tableMegabytes = 32);
    ~Thinker() override;
    Thinker(const Thinker&) = delete;
    Thinker& operator=(const Thinker&) = delete;

    void ask(std::vector<Position> game, Limits limits) override;
    void withdraw() override;
    std::optional<Report> answer() override;

private:
    struct Question {
        std::uint64_t number = 0;
        std::vector<Position> game;
        Limits limits;
    };

    void work();

    std::function<void()> wake_;
    std::mutex mutex_;
    std::condition_variable arrived_;
    std::optional<Question> question_;
    std::optional<Report> answer_;
    std::uint64_t lastNumber_ = 0;
    std::atomic<std::uint64_t> open_{0};  // the number of the open question, 0 for none
    bool closing_ = false;
    std::size_t tableMegabytes_;
    std::thread thread_;  // the last member: it uses all the others
};

}  // namespace chess
