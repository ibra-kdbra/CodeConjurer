// opword/detail/operand.hpp: keeps one operand of an unfinished or finished expression.
//
// A named object is remembered by its address, a temporary object is moved into the holder. So a holder can be copied
// and assigned, and it never refers to a temporary object that is gone.
#ifndef OPWORD_DETAIL_OPERAND_HPP
#define OPWORD_DETAIL_OPERAND_HPP

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

namespace opword::detail {

template <class T>
class operand {  // T is no reference: the operand was a temporary object
public:
    constexpr explicit operand(T&& value) noexcept(std::is_nothrow_move_constructible_v<T>) : value_(std::move(value))
    {
    }
    constexpr T& get() noexcept { return value_; }
    constexpr T const& get() const noexcept { return value_; }

private:
    T value_;
};

template <class T>
class operand<T const> {
public:
    constexpr explicit operand(T const&& value) noexcept(std::is_nothrow_constructible_v<T, T const&&>)
        : value_(std::move(value))
    {
    }
    constexpr T const& get() const noexcept { return value_; }

private:
    T value_;
};

template <class T>
class operand<T&> {
public:
    constexpr explicit operand(T& object) noexcept : object_(std::addressof(object)) {}
    constexpr T& get() const noexcept { return *object_; }

private:
    T* object_;
};

template <class T, std::size_t Size>
class operand<T[Size]> {  // a temporary array
public:
    constexpr explicit operand(T (&&values)[Size]) : operand(std::move(values), std::make_index_sequence<Size>{}) {}
    constexpr T (&get() noexcept)[Size] { return values_; }
    constexpr T const (&get() const noexcept)[Size] { return values_; }

private:
    template <std::size_t... Index>
    constexpr operand(T (&&values)[Size], std::index_sequence<Index...>) : values_{std::move(values[Index])...}
    {
    }
    T values_[Size];
};

template <class T, std::size_t Size>
class operand<T const[Size]> {
public:
    constexpr explicit operand(T const (&&values)[Size]) : operand(values, std::make_index_sequence<Size>{}) {}
    constexpr T const (&get() const noexcept)[Size] { return values_; }

private:
    template <std::size_t... Index>
    constexpr operand(T const (&values)[Size], std::index_sequence<Index...>) : values_{values[Index]...}
    {
    }
    T values_[Size];
};

}  // namespace opword::detail

#endif
