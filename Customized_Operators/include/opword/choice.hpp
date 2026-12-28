// opword/choice.hpp: a choice by value that is an expression.
//
//     std::string size = match(n)
//         |when| 0          |then| [] { return "none"s; }
//         |when| 1 |when| 2 |then| [] { return "few"s; }
//         |otherwise|              [] { return "many"s; };
//
// The branches are examined from left to right. The first one with a matching value runs its function, no other function
// runs. After |when| stands a value (compared with <is>), a condition (a function from the value to bool) or a set such
// as one_of(1, 2). After |then| and |otherwise| stands a function without parameters or with one, which gets the value.
//
// With |otherwise| the expression is the result itself. Without it the expression is an object that may hold a result
// and is used like std::optional.
#ifndef OPWORD_CHOICE_HPP
#define OPWORD_CHOICE_HPP

#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <opword/comparison.hpp>
#include <opword/core.hpp>
#include <opword/detail/range.hpp>

namespace opword {

namespace detail {

struct no_branch {};     // no |then| so far
struct never_returns {};  // only branches that throw so far

template <class Function>
struct never_function {
    Function function;

    template <class... Arguments, class = decltype(std::declval<Function&>()(std::declval<Arguments>()...))>
    never_returns operator()(Arguments&&... arguments)
    {
        static_cast<void>(function(std::forward<Arguments>(arguments)...));
        std::terminate();  // it did return
    }
    template <class... Arguments, class = decltype(std::declval<Function const&>()(std::declval<Arguments>()...))>
    never_returns operator()(Arguments&&... arguments) const
    {
        static_cast<void>(function(std::forward<Arguments>(arguments)...));
        std::terminate();
    }
};

struct make_never {
    template <class Function>
    constexpr auto operator()(Function&& function) const
    {
        return never_function<std::decay_t<Function>>{std::forward<Function>(function)};
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// The type of the result

// No reference to a temporary object, and only the truth value of a comparison, which may refer to the variables of the
// function.
template <class T>
using result_of_branch = std::conditional_t<is_comparison<bare<T>>::value, bool,
                                            std::conditional_t<std::is_lvalue_reference_v<T>, T, bare<T>>>;

template <class A, class B, class = void>
struct has_common_type : std::false_type {};
template <class A, class B>
struct has_common_type<A, B, std::void_t<std::common_type_t<A, B>>> : std::true_type {};

template <class T>
struct type_is {
    using type = T;
};

// A std::string by value and a std::string_view: the common type of C++ is the view, but its text would be gone.
template <class Text, class View>
struct is_owner_of_text : std::false_type {};
template <class Character, class Traits, class Allocator>
struct is_owner_of_text<std::basic_string<Character, Traits, Allocator>, std::basic_string_view<Character, Traits>>
    : std::true_type {};

// Would the result be a view, such as std::span, of a container that the branch returns by value? A range that can be
// copied like plain bytes does not own its elements, unless they are a part of it as in std::array.
template <class Result, class Branch>
constexpr bool loses_elements() noexcept
{
    if constexpr (std::is_lvalue_reference_v<Branch> || !std::is_class_v<Result> || !std::is_class_v<Branch>)
        return false;
    else if constexpr (is_range<Result>::value && is_range<Branch>::value)
        return std::is_trivially_copyable_v<Result> && !std::is_trivially_copyable_v<Branch>;
    else
        return false;
}

template <class FirstBranch, class OtherBranch, class Result>
struct check_view {
    static_assert(!loses_elements<Result, FirstBranch>() && !loses_elements<Result, OtherBranch>(),
                  "opword: one branch of match returns a container by value and another one a view, so the result would "
                  "refer to a container that is gone");
};

template <class FirstBranch, class OtherBranch>
struct check_branches {
    static_assert(std::is_void_v<FirstBranch> == std::is_void_v<OtherBranch>,
                  "opword: one branch of match returns a value and another one returns nothing");
    static_assert(std::is_void_v<FirstBranch> || std::is_void_v<OtherBranch> ||
                      has_common_type<FirstBranch, OtherBranch>::value,
                  "opword: the branches of match return types without a common type");
};

template <class A, class B>
constexpr auto combine() noexcept
{
    if constexpr (std::is_same_v<A, no_branch> || std::is_same_v<A, never_returns>) {
        return type_is<B>{};
    } else if constexpr (std::is_same_v<B, never_returns> || std::is_same_v<A, B>) {
        return type_is<A>{};
    } else if constexpr (std::is_lvalue_reference_v<A> && std::is_lvalue_reference_v<B> &&
                         std::is_same_v<bare<A>, bare<B>>) {
        using a = std::remove_reference_t<A>;
        using b = std::remove_reference_t<B>;
        using with_const = std::conditional_t<std::is_const_v<a> || std::is_const_v<b>, bare<a> const, bare<a>>;
        return type_is<std::conditional_t<std::is_volatile_v<a> || std::is_volatile_v<b>, with_const volatile,
                                          with_const>&>{};
    } else if constexpr (std::is_same_v<bare<A>, bare<B>> && !std::is_array_v<bare<A>>) {
        return type_is<bare<A>>{};
    } else if constexpr (is_owner_of_text<A, bare<B>>::value) {
        return type_is<A>{};
    } else if constexpr (is_owner_of_text<B, bare<A>>::value) {
        return type_is<B>{};
    } else {
        static_cast<void>(check_branches<A, B>{});
        if constexpr (has_common_type<A, B>::value) {
            static_cast<void>(check_view<A, B, std::common_type_t<A, B>>{});
            return type_is<std::common_type_t<A, B>>{};
        } else {
            return type_is<A>{};
        }
    }
}

template <class A, class B>
using combined = typename decltype(combine<A, result_of_branch<B>>())::type;

// ---------------------------------------------------------------------------------------------------------------------
// Calling the functions of the branches

template <class Function, class = void>
struct callable_without_value : std::false_type {};
template <class Function>
struct callable_without_value<Function, std::void_t<decltype(std::declval<Function>()())>> : std::true_type {};

template <class Function, class Value, class = void>
struct callable_with : std::false_type {};
template <class Function, class Value>
struct callable_with<Function, Value, std::void_t<decltype(std::declval<Function>()(std::declval<Value>()))>>
    : std::true_type {};

template <class Function, class Subject>
constexpr decltype(auto) call_branch(Function&& function, Subject&& subject)
{
    if constexpr (callable_without_value<Function>::value)
        return std::forward<Function>(function)();
    else if constexpr (callable_with<Function, Subject>::value)
        return std::forward<Function>(function)(std::forward<Subject>(subject));
    else if constexpr (callable_with<Function, Subject&>::value)
        return std::forward<Function>(function)(subject);
    else
        static_assert(never_true<Function>,
                      "opword: after |then| and |otherwise| stands a function that can be called without arguments or "
                      "with the matched value");
}

template <class Function, class Subject>
using branch_result = decltype(call_branch(std::declval<Function>(), std::declval<Subject>()));

// ---------------------------------------------------------------------------------------------------------------------
// An unfinished expression. It is only ever seen through references to these empty classes, which cannot be copied, so
// `auto h = match(n) |when| 0;` does not compile.

enum class needs { a_value_after_when, then_or_another_when, a_function_after_then, a_function_after_otherwise };

template <needs What, class Choice>
class unfinished_match_expression {
public:
    unfinished_match_expression(unfinished_match_expression const&) = delete;
    unfinished_match_expression& operator=(unfinished_match_expression const&) = delete;

protected:
    constexpr unfinished_match_expression() noexcept = default;
    ~unfinished_match_expression() = default;
};

// The empty base classes. A copy of a choice does not copy them.
template <class Choice>
class stages : public unfinished_match_expression<needs::a_value_after_when, Choice>,
               public unfinished_match_expression<needs::then_or_another_when, Choice>,
               public unfinished_match_expression<needs::a_function_after_then, Choice>,
               public unfinished_match_expression<needs::a_function_after_otherwise, Choice> {
protected:
    constexpr stages() noexcept = default;
    constexpr stages(stages const&) noexcept : stages() {}
    constexpr stages& operator=(stages const&) noexcept { return *this; }
    ~stages() = default;
};

// Compares the matched value with what stands after |when|.
template <class Subject, class Candidate>
constexpr bool fits(Subject& subject, Candidate& candidate)
{
    if constexpr (is_value_set<std::remove_cv_t<Candidate>>::value)
        return candidate.ask([&](auto& one) { return fits(subject, one); });
    else if constexpr (callable_with<Candidate&, Subject&>::value)
        return static_cast<bool>(candidate(subject));
    else
        return is.definition().template holds<angle, names::is>(subject, candidate);
}

}  // namespace detail

// ---------------------------------------------------------------------------------------------------------------------
// The object that may hold a result

template <class T>
class maybe {
public:
    using value_type = T;

    constexpr maybe() noexcept = default;
    constexpr explicit maybe(std::optional<T> value) noexcept(std::is_nothrow_move_constructible_v<T>)
        : value_(std::move(value))
    {
    }

    constexpr bool has_value() const noexcept { return value_.has_value(); }
    constexpr explicit operator bool() const noexcept { return value_.has_value(); }

    // Undefined without a result, like std::optional.
    constexpr T& operator*() & noexcept { return *value_; }
    constexpr T const& operator*() const& noexcept { return *value_; }
    constexpr T&& operator*() && noexcept { return *std::move(value_); }
    constexpr T* operator->() noexcept { return &*value_; }
    constexpr T const* operator->() const noexcept { return &*value_; }

    // Throws std::bad_optional_access without a result.
    constexpr T& value() & { return value_.value(); }
    constexpr T const& value() const& { return value_.value(); }
    constexpr T&& value() && { return std::move(value_).value(); }

    template <class Default>
    constexpr T value_or(Default&& other) const&
    {
        return value_ ? *value_ : static_cast<T>(std::forward<Default>(other));
    }
    template <class Default>
    constexpr T value_or(Default&& other) &&
    {
        return value_ ? *std::move(value_) : static_cast<T>(std::forward<Default>(other));
    }

    constexpr std::optional<T> const& as_optional() const& noexcept { return value_; }
    constexpr std::optional<T>&& as_optional() && noexcept { return std::move(value_); }
    constexpr operator std::optional<T>() const& { return value_; }
    constexpr operator std::optional<T>() && { return std::move(value_); }

private:
    std::optional<T> value_;
};

template <class T>
class maybe<T&> {
public:
    using value_type = T&;

    constexpr maybe() noexcept = default;
    constexpr explicit maybe(T* object) noexcept : object_(object) {}

    constexpr bool has_value() const noexcept { return object_ != nullptr; }
    constexpr explicit operator bool() const noexcept { return object_ != nullptr; }
    constexpr T& operator*() const noexcept { return *object_; }
    constexpr T* operator->() const noexcept { return object_; }
    constexpr T& value() const
    {
        if (!object_)
            throw std::bad_optional_access();
        return *object_;
    }
    template <class Default>
    constexpr std::remove_cv_t<T> value_or(Default&& other) const
    {
        return object_ ? *object_ : static_cast<std::remove_cv_t<T>>(std::forward<Default>(other));
    }

private:
    T* object_ = nullptr;
};

// The functions return nothing. What remains is the answer whether one of them ran.
template <>
class maybe<void> {
public:
    constexpr maybe() noexcept = default;
    constexpr explicit maybe(bool ran) noexcept : ran_(ran) {}

    constexpr bool has_value() const noexcept { return ran_; }
    constexpr explicit operator bool() const noexcept { return ran_; }

private:
    bool ran_ = false;
};

template <class A, class B>
constexpr auto operator==(maybe<A> const& a, maybe<B> const& b) -> decltype(static_cast<bool>(*a == *b))
{
    return a.has_value() == b.has_value() && (!a.has_value() || static_cast<bool>(*a == *b));
}
constexpr bool operator==(maybe<void> const& a, maybe<void> const& b) noexcept
{
    return a.has_value() == b.has_value();
}
template <class A, class B>
constexpr auto operator!=(maybe<A> const& a, maybe<B> const& b) -> decltype(static_cast<bool>(*a == *b))
{
    return !(a == b);
}
constexpr bool operator!=(maybe<void> const& a, maybe<void> const& b) noexcept { return !(a == b); }

namespace detail {

template <class T>
void is_maybe_test(maybe<T> const*);
template <class T, class = void>
struct is_maybe : std::false_type {};
template <class T>
struct is_maybe<T, std::void_t<decltype(is_maybe_test(static_cast<T const*>(nullptr)))>> : std::true_type {};

}  // namespace detail

template <class A, class B, std::enable_if_t<!detail::is_maybe<B>::value, int> = 0>
constexpr auto operator==(maybe<A> const& a, B const& b) -> decltype(static_cast<bool>(*a == b))
{
    return a.has_value() && static_cast<bool>(*a == b);
}
template <class A, class B, std::enable_if_t<!detail::is_maybe<A>::value, int> = 0>
constexpr auto operator==(A const& a, maybe<B> const& b) -> decltype(static_cast<bool>(a == *b))
{
    return b.has_value() && static_cast<bool>(a == *b);
}
template <class A, class B, std::enable_if_t<!detail::is_maybe<B>::value, int> = 0>
constexpr auto operator!=(maybe<A> const& a, B const& b) -> decltype(static_cast<bool>(*a == b))
{
    return !(a == b);
}
template <class A, class B, std::enable_if_t<!detail::is_maybe<A>::value, int> = 0>
constexpr auto operator!=(A const& a, maybe<B> const& b) -> decltype(static_cast<bool>(a == *b))
{
    return !(a == b);
}

// ---------------------------------------------------------------------------------------------------------------------
// The expression

namespace detail {

struct nothing_chosen_yet {};

template <class Result>
using result_object =
    std::conditional_t<std::is_same_v<Result, no_branch>, nothing_chosen_yet,
                       maybe<std::conditional_t<std::is_same_v<Result, never_returns>, void, Result>>>;

// `match(value)` with the branches so far. `Subject` is a reference if the value is a named object. The value is not
// copied; it is used only while the expression is evaluated.
template <class Subject, class Result>
class choice : public result_object<Result>, public stages<choice<Subject, Result>> {
    using object = result_object<Result>;
    static constexpr bool holds_result =
        !std::is_same_v<Result, no_branch> && !std::is_same_v<Result, never_returns> && !std::is_void_v<Result>;

public:
    constexpr explicit choice(Subject&& subject) noexcept : subject_(std::addressof(subject)) {}

    template <class Candidate>
    constexpr void examine(Candidate& candidate)
    {
        if (!done_ && !hit_)
            hit_ = fits(*subject_, candidate);
    }

    template <class Function>
    constexpr auto then(Function&& function) &&
    {
        using branch = branch_result<Function, Subject>;
        return choice<Subject, combined<Result, branch>>(std::move(*this), std::forward<Function>(function));
    }

    template <class Function>
    constexpr decltype(auto) otherwise(Function&& function) &&
    {
        using branch = result_of_branch<branch_result<Function, Subject>>;
        using all = combined<Result, branch>;
        using result = std::conditional_t<std::is_same_v<all, never_returns>, void, all>;
        return std::move(*this).template finish<result, std::is_same_v<branch, never_returns>>(
            std::forward<Function>(function));
    }

private:
    template <class, class>
    friend class choice;

    // The state after another |then|.
    template <class Before, class Function>
    constexpr choice(choice<Subject, Before>&& so_far, Function&& function)
        : object(next_object(so_far, std::forward<Function>(function))),
          subject_(so_far.subject_),
          done_(so_far.done_ || so_far.hit_)
    {
    }

    template <class Before, class Function>
    static constexpr object next_object(choice<Subject, Before>& so_far, Function&& function)
    {
        using branch = result_of_branch<branch_result<Function, Subject>>;
        auto const run = [&]() -> decltype(auto) {
            return call_branch(std::forward<Function>(function), static_cast<Subject&&>(*so_far.subject_));
        };
        if constexpr (std::is_same_v<branch, never_returns>) {
            if (so_far.hit_)
                static_cast<void>(run());
        }
        if constexpr (std::is_same_v<Result, never_returns>) {
            return object();
        } else if constexpr (std::is_void_v<Result>) {
            if constexpr (std::is_void_v<branch>) {
                if (so_far.hit_)
                    run();
            }
            return object(so_far.done_ || so_far.hit_);
        } else if constexpr (std::is_lvalue_reference_v<Result>) {
            if constexpr (choice<Subject, Before>::holds_result) {
                if (so_far.done_)
                    return object(so_far.operator->());
            }
            if constexpr (!std::is_same_v<branch, never_returns>) {
                if (so_far.hit_)
                    return object(std::addressof(run()));
            }
            return object();
        } else {
            if constexpr (choice<Subject, Before>::holds_result) {
                if (so_far.done_)
                    return object(std::optional<Result>(std::in_place, *std::move(so_far)));
            }
            if constexpr (!std::is_same_v<branch, never_returns>) {
                if (so_far.hit_)
                    return object(std::optional<Result>(std::in_place, run()));
            }
            return object();
        }
    }

    template <class All, bool NeverReturns, class Function>
    constexpr All finish(Function&& function) &&
    {
        if constexpr (std::is_void_v<All>) {
            if (!done_)
                static_cast<void>(
                    call_branch(std::forward<Function>(function), static_cast<Subject&&>(*subject_)));
        } else {
            if constexpr (holds_result) {
                if (done_)
                    return static_cast<All>(*static_cast<object&&>(*this));
            }
            if constexpr (NeverReturns) {
                static_cast<void>(
                    call_branch(std::forward<Function>(function), static_cast<Subject&&>(*subject_)));
                std::terminate();
            } else {
                return static_cast<All>(
                    call_branch(std::forward<Function>(function), static_cast<Subject&&>(*subject_)));
            }
        }
    }

    std::remove_reference_t<Subject>* subject_;
    bool done_ = false;  // did a branch run?
    bool hit_ = false;   // did a value after the last |when| fit?
};

template <class T>
struct is_part_of_match : std::false_type {};
template <class Subject, class Result>
struct is_part_of_match<choice<Subject, Result>> : std::true_type {};
template <needs What, class Choice>
struct is_part_of_match<unfinished_match_expression<What, Choice>> : std::true_type {};

struct match_function {
    template <class T>
    constexpr choice<T, no_branch> operator()(T&& value) const noexcept
    {
        return choice<T, no_branch>(std::forward<T>(value));
    }
};

struct when_word {};
struct then_word {};
struct otherwise_word {};

template <class T>
inline constexpr bool is_match_word = std::is_same_v<bare<T>, when_word> || std::is_same_v<bare<T>, then_word> ||
                                      std::is_same_v<bare<T>, otherwise_word>;

// ---------------------------------------------------------------------------------------------------------------------
// The steps of the expression. Each unfinished step returns a reference to the choice itself.

// The result of a wrong step. It takes the rest of the expression, so that one mistake gives one message.
struct mistake {};
template <class T>
constexpr mistake operator|(mistake, T&&) noexcept
{
    return {};
}

template <class Subject, class Result>
[[nodiscard]] constexpr auto operator|(choice<Subject, Result>&& so_far, when_word)
    -> unfinished_match_expression<needs::a_value_after_when, choice<Subject, Result>>&&
{
    return std::move(so_far);
}

template <class Subject, class Result>
[[nodiscard]] constexpr auto operator|(choice<Subject, Result>&& so_far, otherwise_word)
    -> unfinished_match_expression<needs::a_function_after_otherwise, choice<Subject, Result>>&&
{
    return std::move(so_far);
}

template <class Subject, class Result, class Other>
constexpr mistake operator|(choice<Subject, Result>&&, Other&&)
{
    static_assert(never_true<Other>,
                  "opword: |then| needs a |when| with a value before it; a branch is followed by |when| or |otherwise|");
    return {};
}

template <class Choice, class Candidate>
[[nodiscard]] constexpr auto operator|(unfinished_match_expression<needs::a_value_after_when, Choice>&& open,
                                       Candidate&& candidate)
    -> unfinished_match_expression<needs::then_or_another_when, Choice>&&
{
    static_assert(!is_match_word<Candidate>, "opword: after |when| stands a value, a condition or a set of values");
    auto& so_far = static_cast<Choice&>(open);
    if constexpr (!is_match_word<Candidate>)
        so_far.examine(candidate);
    return std::move(so_far);
}

template <class Choice>
[[nodiscard]] constexpr auto operator|(unfinished_match_expression<needs::then_or_another_when, Choice>&& open,
                                       when_word)
    -> unfinished_match_expression<needs::a_value_after_when, Choice>&&
{
    return std::move(static_cast<Choice&>(open));
}

template <class Choice>
[[nodiscard]] constexpr auto operator|(unfinished_match_expression<needs::then_or_another_when, Choice>&& open,
                                       then_word)
    -> unfinished_match_expression<needs::a_function_after_then, Choice>&&
{
    return std::move(static_cast<Choice&>(open));
}

template <class Choice, class Other>
constexpr mistake operator|(unfinished_match_expression<needs::then_or_another_when, Choice>&&, Other&&)
{
    static_assert(never_true<Other>, "opword: a value after |when| is followed by |then| or by another |when|");
    return {};
}

template <class Choice, class Function>
constexpr auto operator|(unfinished_match_expression<needs::a_function_after_then, Choice>&& open, Function&& function)
{
    return std::move(static_cast<Choice&>(open)).then(std::forward<Function>(function));
}

template <class Choice, class Function>
constexpr decltype(auto) operator|(unfinished_match_expression<needs::a_function_after_otherwise, Choice>&& open,
                                   Function&& function)
{
    return std::move(static_cast<Choice&>(open)).otherwise(std::forward<Function>(function));
}

// Everything else in front of one of the words is a mistake.
template <class T, class Word,
          std::enable_if_t<is_match_word<Word> && !std::is_same_v<bare<T>, mistake> &&
                               !(is_part_of_match<bare<T>>::value && !std::is_reference_v<T>),
                           int> = 0>
constexpr mistake operator|(T&&, Word const&)
{
    static_assert(never_true<T>, "opword: |when|, |then| and |otherwise| belong to an expression that begins with "
                                 "match(value), and nothing can follow the function after |otherwise|");
    return {};
}

}  // namespace detail

inline namespace words {

inline constexpr detail::match_function match{};
inline constexpr detail::when_word when{};
inline constexpr detail::then_word then{};
inline constexpr detail::otherwise_word otherwise{};

// never(function) marks a function that never returns, for example because it throws. Its return type does not count
// for the result of match. If it returns nevertheless, std::terminate is called.
inline constexpr detail::make_never never{};

}  // namespace words

}  // namespace opword

#endif
