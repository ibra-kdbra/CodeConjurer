#pragma once

#include <cstddef>
#include <functional>
#include <tuple>
#include <type_traits>
#include <utility>

#include "crew/errors.hpp"

namespace crew::detail {

template <class T, class = void>
struct is_nullable : std::false_type {};
/// std::function and its relatives: made from nullptr and compared with it. A lambda can be compared with nullptr,
/// too, but not made from it.
template <class T>
struct is_nullable<T, std::void_t<decltype(static_cast<bool>(std::declval<const T&>() == nullptr))>>
    : std::is_constructible<T, std::nullptr_t> {};

/// Throws EmptyJob if there is nothing to call.
template <class Callable>
void refuse_empty(const Callable& callable) {
    using Stored = std::decay_t<const Callable&>;
    if constexpr (std::is_function_v<Callable>) {
        // A function has an address, always.
    } else if constexpr (is_nullable<Stored>::value) {
        if (callable == nullptr) throw EmptyJob();
    }
}

/// A callable and its arguments, stored by value and used once, the way std::thread does it.
template <class Callable, class... Args>
class Bound {
public:
    static_assert(std::is_invocable_v<Callable, Args...>, "the job cannot be called with these arguments");
    using Result = std::invoke_result_t<Callable, Args...>;

    template <class C, class... As>
    explicit Bound(std::in_place_t, C&& callable, As&&... args)
        : parts_(std::forward<C>(callable), std::forward<As>(args)...) {}

    Result operator()() {
        return std::apply([](auto&... parts) -> Result { return std::invoke(std::move(parts)...); }, parts_);
    }

private:
    std::tuple<Callable, Args...> parts_;
};

template <class Callable, class... Args>
using BoundOf = Bound<std::decay_t<Callable>, std::decay_t<Args>...>;

} // namespace crew::detail
