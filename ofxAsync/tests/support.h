// Helpers of the tests. A test decides itself when a task goes on, by means of gates; the only time that matters is
// the one after which a test gives up.
#pragma once

#include "background.h"

#include <gtest/gtest.h>

namespace testing_support {

using namespace std::chrono_literals;

constexpr auto patience = 100s;

// Closed at first. Threads wait in front of it until somebody opens it, which is for ever.
class Gate {
public:
    void open() {
        const std::lock_guard<std::mutex> lock(mutex_);
        isOpen_ = true;
        opened_.notify_all();
    }
    void wait() {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!opened_.wait_for(lock, patience, [this] { return isOpen_; })) {
            ADD_FAILURE() << "nobody has opened the gate";
            throw std::runtime_error("nobody has opened the gate");
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable opened_;
    bool isOpen_ = false;
};

// Counts its copies, and remembers the thread that has destroyed the last one with a value.
class Tracked {
public:
    struct Record {
        std::atomic<int> living{0};
        std::atomic<std::thread::id> destroyedBy{};
    };

    explicit Tracked(std::shared_ptr<Record> record) : record_(std::move(record)) { ++record_->living; }
    Tracked(const Tracked& other) : record_(other.record_) {
        if (record_) ++record_->living;
    }
    Tracked(Tracked&& other) noexcept : record_(std::move(other.record_)) {}
    Tracked& operator=(const Tracked&) = delete;
    ~Tracked() {
        if (!record_) return;
        record_->destroyedBy = std::this_thread::get_id();
        --record_->living;
    }

private:
    std::shared_ptr<Record> record_;
};

// Runs a function in another thread and passes its exceptions on.
template <typename F>
void inOtherThread(F function) {
    std::exception_ptr error;
    std::thread([&] {
        try {
            function();
        } catch (...) {
            error = std::current_exception();
        }
    }).join();
    if (error) std::rethrow_exception(error);
}

// The message of the expected exception, for a comparison.
template <typename Exception, typename F>
std::string messageOfThrown(F function) {
    try {
        function();
    } catch (const Exception& error) {
        return error.what();
    } catch (const std::exception& error) {
        return std::string("another exception: ") + error.what();
    }
    return "no exception";
}

}  // namespace testing_support
