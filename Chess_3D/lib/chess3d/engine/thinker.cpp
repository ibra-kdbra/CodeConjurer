#include "chess3d/engine/thinker.hpp"

namespace chess {

Thinker::Thinker(std::function<void()> wake, std::size_t tableMegabytes)
    : wake_(std::move(wake)), tableMegabytes_(tableMegabytes), thread_([this] { work(); }) {}

Thinker::~Thinker() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        closing_ = true;
        open_ = 0;
        question_.reset();
    }
    arrived_.notify_one();
    thread_.join();
}

void Thinker::ask(std::vector<Position> game, Limits limits) {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        answer_.reset();
        question_ = Question{++lastNumber_, std::move(game), limits};
        open_ = lastNumber_;
    }
    arrived_.notify_one();
}

void Thinker::withdraw() {
    const std::lock_guard<std::mutex> lock(mutex_);
    open_ = 0;
    question_.reset();
    answer_.reset();
}

std::optional<Report> Thinker::answer() {
    const std::lock_guard<std::mutex> lock(mutex_);
    std::optional<Report> result;
    result.swap(answer_);
    if (result) open_ = 0;
    return result;
}

void Thinker::work() {
    Search search(tableMegabytes_);
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        arrived_.wait(lock, [this] { return closing_ || question_; });
        if (closing_) return;
        const Question question = std::move(*question_);
        question_.reset();
        lock.unlock();
        const Report report = search.run(question.game, question.limits, [&] { return open_.load() != question.number; });
        lock.lock();
        if (open_.load() != question.number) continue;
        answer_ = report;
        if (wake_) {
            lock.unlock();
            wake_();
            lock.lock();
        }
    }
}

}  // namespace chess
