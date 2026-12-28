#pragma once

/// Flyweight as a building block: equal values share one object, and objects that nobody uses are released.
///
///   SharedStore<T>            for one thread, which also has to release the handles
///   ConcurrentSharedStore<T>  for several threads

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace patternkit {

namespace detail {

struct NoMutex {
    void lock() {}
    void unlock() {}
};

}  // namespace detail

/// Hash and Equal decide which values are the same. They must not use the store. They may throw in get(), but not
/// when the last handle of an object goes away: nobody could catch that, and the program would end.
template <class T, class Hash, class Equal, class Mutex>
class BasicSharedStore {
public:
    /// The shared object. It must not be changed, because others use it as well. It lives as long as
    /// somebody has a handle, even if the store is gone.
    using Handle = std::shared_ptr<const T>;

    BasicSharedStore() : state_(std::make_shared<State>()) {}
    BasicSharedStore(const BasicSharedStore&) = delete;
    BasicSharedStore& operator=(const BasicSharedStore&) = delete;

    /// The one object that is equal to `value`; the value is copied (or moved) only if there is none yet.
    /// If an exception is thrown, the store is unchanged.
    Handle get(const T& value) { return share(value); }
    Handle get(T&& value) { return share(std::move(value)); }

    /// Number of different values that somebody uses at this moment.
    std::size_t size() const {
        const std::lock_guard<Mutex> lock(state_->mutex);
        return state_->objects.size();
    }

    /// How often get() was called successfully, and how many of these calls had to create an object.
    std::size_t requests() const {
        const std::lock_guard<Mutex> lock(state_->mutex);
        return state_->requests;
    }
    std::size_t created() const {
        const std::lock_guard<Mutex> lock(state_->mutex);
        return state_->created;
    }

private:
    // The keys are the shared objects themselves, compared by their values. So nothing is stored twice.
    struct HashOfObject : Hash {
        std::size_t operator()(const T* object) const { return Hash::operator()(*object); }
    };
    struct EqualObjects : Equal {
        bool operator()(const T* a, const T* b) const { return Equal::operator()(*a, *b); }
    };

    struct State {
        mutable Mutex mutex;
        std::unordered_map<const T*, std::weak_ptr<const T>, HashOfObject, EqualObjects> objects;
        std::size_t requests = 0;
        std::size_t created = 0;

        /// Null if there is no such object, or if its last handle is just going away in another thread.
        Handle find(const T& value) {
            const auto entry = objects.find(&value);
            Handle found = entry == objects.end() ? nullptr : entry->second.lock();
            if (found != nullptr) ++requests;
            return found;
        }

        void insert(const Handle& handle) {
            const auto expired = objects.find(handle.get());
            if (expired != objects.end()) objects.erase(expired);
            objects.emplace(handle.get(), handle);
            ++requests;
            ++created;
        }

        void forget(const T* object) {
            const std::lock_guard<Mutex> lock(mutex);
            const auto entry = objects.find(object);
            // An equal object may have taken the place in the meantime.
            if (entry != objects.end() && entry->first == object) objects.erase(entry);
        }
    };

    /// Called when the last handle goes away.
    struct Release {
        std::weak_ptr<State> state;
        void operator()(const T* object) const {
            if (const auto alive = state.lock()) alive->forget(object);
            delete object;
        }
    };

    template <class Value>
    Handle share(Value&& value) {
        {
            const std::lock_guard<Mutex> lock(state_->mutex);
            if (Handle found = state_->find(value)) return found;
        }
        // Without the lock: the constructor of T may take long, and the release of `fresh` needs the lock itself.
        auto created = std::make_unique<const T>(std::forward<Value>(value));
        const Handle fresh(created.release(), Release{state_});  // if this throws, Release has deleted the object
        const std::lock_guard<Mutex> lock(state_->mutex);
        if (Handle found = state_->find(*fresh)) return found;  // another thread was faster
        state_->insert(fresh);
        return fresh;
    }

    std::shared_ptr<State> state_;
};

template <class T, class Hash = std::hash<T>, class Equal = std::equal_to<T>>
using SharedStore = BasicSharedStore<T, Hash, Equal, detail::NoMutex>;

/// All functions may be called, and handles released, by several threads at the same time.
template <class T, class Hash = std::hash<T>, class Equal = std::equal_to<T>>
using ConcurrentSharedStore = BasicSharedStore<T, Hash, Equal, std::mutex>;

}  // namespace patternkit
