#pragma once

/// Prototype as a building block: a value that holds an object of any derived class and copies all of it.

#include <memory>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>
#include <utility>

namespace patternkit {

/// The classes need a copy constructor, but no clone() and no virtual destructor. A const value gives access to a
/// const object only. Different values never share an object, so they may be used by different threads.
template <class Base>
class Cloneable {
public:
    Cloneable() = default;

    /// Takes over a copy of the object. Throws std::invalid_argument if the object is really of a class derived from
    /// `Derived`, because the copy would lose the rest of it.
    template <class Derived, class = std::enable_if_t<std::is_base_of_v<Base, std::decay_t<Derived>> &&
                                                      !std::is_same_v<std::decay_t<Derived>, Cloneable>>>
    Cloneable(Derived&& object) {  // NOLINT(google-explicit-constructor): meant to be used like a value
        using Class = std::decay_t<Derived>;
        if constexpr (std::is_polymorphic_v<Class>) {
            const Class& reference = object;
            if (typeid(reference) != typeid(Class)) {
                throw std::invalid_argument("the object is of a more special class than its type says");
            }
        }
        *this = make<Class>(std::forward<Derived>(object));
    }

    /// Creates the object in place from the arguments of its constructor.
    template <class Derived, class... Args>
    static Cloneable make(Args&&... args) {
        static_assert(std::is_base_of_v<Base, Derived>, "the class has to be derived from the base");
        static_assert(std::is_copy_constructible_v<Derived>, "the class needs a copy constructor");
        Cloneable result;
        auto holder = std::make_unique<HolderOf<Derived>>(std::forward<Args>(args)...);
        result.object_ = &holder->object;
        result.holder_ = std::move(holder);
        return result;
    }

    Cloneable(const Cloneable& other) {
        if (other.holder_ != nullptr) *this = other.holder_->copy();
    }
    Cloneable(Cloneable&& other) noexcept
        : holder_(std::move(other.holder_)), object_(std::exchange(other.object_, nullptr)) {}
    /// If copying throws, this value keeps its object.
    Cloneable& operator=(const Cloneable& other) {
        Cloneable copy(other);
        return *this = std::move(copy);
    }
    Cloneable& operator=(Cloneable&& other) noexcept {
        // First out of the other value: that may be this one, or a part of the object that is given up here.
        Cloneable taken(std::move(other));
        std::swap(holder_, taken.holder_);
        std::swap(object_, taken.object_);
        return *this;
    }
    ~Cloneable() = default;

    /// False for a value that was default constructed or moved from.
    bool has_value() const noexcept { return object_ != nullptr; }
    explicit operator bool() const noexcept { return has_value(); }

    /// Throw std::logic_error if there is no object.
    Base& operator*() { return *checked(); }
    const Base& operator*() const { return *checked(); }
    Base* operator->() { return checked(); }
    const Base* operator->() const { return checked(); }

private:
    struct Holder {
        virtual ~Holder() = default;
        virtual Cloneable copy() const = 0;
    };

    template <class Derived>
    struct HolderOf final : Holder {
        template <class... Args>
        explicit HolderOf(Args&&... args) : object(std::forward<Args>(args)...) {}
        Cloneable copy() const override { return make<Derived>(object); }
        Derived object;
    };

    Base* checked() const {
        if (object_ == nullptr) throw std::logic_error("this value holds no object");
        return object_;
    }

    std::unique_ptr<Holder> holder_;
    Base* object_ = nullptr;  // the object in the holder
};

}  // namespace patternkit
