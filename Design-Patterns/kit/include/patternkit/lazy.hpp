#pragma once

/// Proxy as a building block: a value that is created when it is needed for the first time.
///
///   Lazy<T>            for one thread
///   ConcurrentLazy<T>  may be asked by several threads at the same time

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>

namespace patternkit {

namespace detail {

struct ForOneThread {
    struct Mutex {
        void lock() {}
        void unlock() {}
    };
    struct Flag {
        bool value = false;
        bool get() const { return value; }
        void set() { value = true; }
    };
    /// Who is creating the value at this moment.
    struct Creator {
        bool busy = false;
        bool is_this_thread() const { return busy; }
        void begin() { busy = true; }
        void end() { busy = false; }
    };
};

struct ForManyThreads {
    using Mutex = std::mutex;
    struct Flag {
        std::atomic<bool> value{false};
        bool get() const { return value.load(std::memory_order_acquire); }
        void set() { value.store(true, std::memory_order_release); }
    };
    struct Creator {
        std::atomic<std::thread::id> thread{std::thread::id()};
        bool is_this_thread() const { return thread.load() == std::this_thread::get_id(); }
        void begin() { thread.store(std::this_thread::get_id()); }
        void end() { thread.store(std::thread::id()); }
    };
};

}  // namespace detail

/// T needs neither a default constructor nor a copy or move constructor. The value is stored in the object
/// itself, whose address must not change; therefore it cannot be copied or moved.
template <class T, class Threads>
class BasicLazy {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>, "T has to be the type of an object, without const");

public:
    using Maker = std::function<T()>;

    /// Throws std::invalid_argument for an empty function.
    explicit BasicLazy(Maker make) : make_(std::move(make)) {
        if (!make_) throw std::invalid_argument("the function that creates the value is empty");
    }
    BasicLazy(const BasicLazy&) = delete;
    BasicLazy& operator=(const BasicLazy&) = delete;
    ~BasicLazy() {
        if (created_.get()) value().~T();
    }

    /// The value; the first call creates it, and other threads wait meanwhile. If the function throws, the
    /// exception goes to the caller, nothing is stored and the next call tries again. A function that asks for the
    /// value it is creating gets a std::logic_error. Two ConcurrentLazy whose functions need each other are a mistake
    /// that is not always noticed: if two threads begin at different ends, both wait for ever.
    T& get() {
        create_once();
        return value();
    }
    const T& get() const {
        create_once();
        return value();
    }
    T& operator*() { return get(); }
    const T& operator*() const { return get(); }
    T* operator->() { return &get(); }
    const T* operator->() const { return &get(); }

    /// Does not create the value.
    bool created() const { return created_.get(); }

private:
    void create_once() const {
        if (created_.get()) return;
        if (creator_.is_this_thread()) throw std::logic_error("the value is needed for its own creation");
        const std::lock_guard<typename Threads::Mutex> lock(mutex_);
        if (created_.get()) return;  // another thread was faster
        const Creation creation(creator_);
        ::new (static_cast<void*>(storage_)) T(make_());
        created_.set();
        make_ = nullptr;  // releases what the function has captured
    }

    struct Creation {
        explicit Creation(typename Threads::Creator& c) : creator(c) { creator.begin(); }
        ~Creation() { creator.end(); }
        Creation(const Creation&) = delete;
        Creation& operator=(const Creation&) = delete;
        typename Threads::Creator& creator;
    };

    T& value() const { return *std::launder(reinterpret_cast<T*>(storage_)); }

    // The creation does not change what the value is, only when it exists; so it may happen in a const function.
    mutable Maker make_;
    alignas(T) mutable unsigned char storage_[sizeof(T)];
    mutable typename Threads::Flag created_;
    mutable typename Threads::Creator creator_;
    mutable typename Threads::Mutex mutex_;
};

template <class T>
using Lazy = BasicLazy<T, detail::ForOneThread>;

template <class T>
using ConcurrentLazy = BasicLazy<T, detail::ForManyThreads>;

}  // namespace patternkit
