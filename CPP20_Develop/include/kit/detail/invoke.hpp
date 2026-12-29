// std::invoke without the header <functional>, which takes longer to compile than most headers of this library.
#ifndef KIT_DETAIL_INVOKE_HPP
#define KIT_DETAIL_INVOKE_HPP

#include <type_traits>
#include <utility>

namespace kit::detail {

// The object that a pointer to a member needs: this one, the one it points to, or the one in a std::reference_wrapper.
template <class Class, class Object> constexpr decltype(auto) object_with_member(Object&& object) noexcept
{
    if constexpr (std::is_same_v<Class, std::remove_cvref_t<Object>> || std::is_base_of_v<Class, std::remove_cvref_t<Object>>)
        return std::forward<Object>(object);
    else if constexpr (requires { *std::forward<Object>(object); })
        return *std::forward<Object>(object);
    else
        return object.get();
}
template <class Class, class Type, class Object, class... Arguments>
constexpr decltype(auto) invoke_member(Type Class::*member, Object&& object, Arguments&&... arguments)
{
    if constexpr (std::is_function_v<Type>)
        return (detail::object_with_member<Class>(std::forward<Object>(object)).*member)(std::forward<Arguments>(arguments)...);
    else
        return (detail::object_with_member<Class>(std::forward<Object>(object)).*member);
}

/// Calls a function, a function object, or a member of the first argument.
template <class Function, class... Arguments>
    requires std::is_invocable_v<Function, Arguments...>
constexpr std::invoke_result_t<Function, Arguments...> invoke(Function&& function, Arguments&&... arguments)
{
    if constexpr (std::is_member_pointer_v<std::remove_cvref_t<Function>>)
        return detail::invoke_member(function, std::forward<Arguments>(arguments)...);
    else
        return std::forward<Function>(function)(std::forward<Arguments>(arguments)...);
}

} // namespace kit::detail

#endif
