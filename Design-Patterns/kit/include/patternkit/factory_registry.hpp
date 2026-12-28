#pragma once

/// Factory Method and Abstract Factory as a building block: objects are created by a key that is known at run time.

#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace patternkit {

/// Thrown by create() for a key that nobody has registered.
struct UnknownKey : std::out_of_range {
    using std::out_of_range::out_of_range;
};

template <class Signature, class Key = std::string, class Compare = std::less<>>
class FactoryRegistry;

/// FactoryRegistry<Shape(int, int)> creates objects of classes derived from Shape, each from two numbers.
/// Any key that can be ordered by Compare is possible. Changing the registry needs the usual care with several
/// threads; create() and the questions may be called by several threads at the same time.
/// A function may change the registry while it creates an object, even remove or replace itself.
template <class Product, class... Args, class Key, class Compare>
class FactoryRegistry<Product(Args...), Key, Compare> {
public:
    using Maker = std::function<std::unique_ptr<Product>(Args...)>;

    /// Throws std::invalid_argument if the key is taken or the function is empty; the registry is then unchanged.
    void add(Key key, Maker maker) {
        if (!maker) throw std::invalid_argument("the function that creates the object is empty");
        if (!makers_.try_emplace(std::move(key), std::move(maker)).second) {
            throw std::invalid_argument("this key is registered already");
        }
    }

    /// Registers the constructor of a class.
    template <class Class>
    void add(Key key) {
        static_assert(std::is_base_of_v<Product, Class>, "the class has to be derived from the product");
        add(std::move(key), [](Args... args) -> std::unique_ptr<Product> {
            return std::make_unique<Class>(std::forward<Args>(args)...);
        });
    }

    /// Returns false if the key is not registered.
    template <class AnyKey>
    bool remove(const AnyKey& key) {
        const auto entry = makers_.find(key);
        if (entry == makers_.end()) return false;
        makers_.erase(entry);
        return true;
    }

    /// Throws UnknownKey, or whatever the function or constructor throws.
    template <class AnyKey>
    std::unique_ptr<Product> create(const AnyKey& key, Args... args) const {
        const auto entry = makers_.find(key);
        if (entry == makers_.end()) throw UnknownKey(message(key));
        const std::shared_ptr<const Maker> maker = entry->second.maker;  // the function may remove itself
        return (*maker)(std::forward<Args>(args)...);
    }

    template <class AnyKey>
    bool contains(const AnyKey& key) const {
        return makers_.find(key) != makers_.end();
    }

    /// All keys in their order.
    std::vector<Key> keys() const {
        std::vector<Key> result;
        result.reserve(makers_.size());
        for (const auto& entry : makers_) result.push_back(entry.first);
        return result;
    }

    std::size_t size() const { return makers_.size(); }

private:
    template <class AnyKey>
    static std::string message(const AnyKey& key) {
        if constexpr (std::is_convertible_v<const AnyKey&, std::string_view>) {
            return "nothing is registered under \"" + std::string(std::string_view(key)) + "\"";
        } else {
            static_cast<void>(key);
            return "nothing is registered under this key";
        }
    }

    /// Shared with the calls of create() that are running, but not with copies of the registry.
    struct Entry {
        explicit Entry(Maker m) : maker(std::make_shared<const Maker>(std::move(m))) {}
        Entry(const Entry& other) : Entry(*other.maker) {}
        Entry& operator=(const Entry&) = delete;
        std::shared_ptr<const Maker> maker;
    };

    std::map<Key, Entry, Compare> makers_;
};

}  // namespace patternkit
