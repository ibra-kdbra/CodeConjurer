// opword/comparison.hpp: comparisons that can be chained and combined with several values.
//
//     a <is> b      a <is_not> b     equal, not equal
//     a <less> b    a <less>= b      also: lt, before
//     a <more> b    a <more>= b      also: gt, after
//     a <le> b      a <ge> b         the same as <less>= and <more>=
//     a <not_less> b ...             true whenever the positive word gives false; also written a <!less> b
//
//     1 <lt>= x <lt> 5               both links hold
//     x <is> 1 or 4 or 9             x is one of them
//     x <is> one_of(1, 4, 9)         the same without the pitfalls of `or`
//
// Integers of different types are compared by value, literals and pointers to characters as texts, everything else with
// the operator of the types (==, <, >, <= or >=, whichever the word names).
#ifndef OPWORD_COMPARISON_HPP
#define OPWORD_COMPARISON_HPP

#include <cstddef>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>

#include <opword/core.hpp>
#include <opword/detail/operand.hpp>
#include <opword/detail/values.hpp>

namespace opword {

// ---------------------------------------------------------------------------------------------------------------------
// Names of the words, as they appear in error messages, and their negations

namespace names {
struct is;
struct is_not;
struct less;
struct not_less;
struct more;
struct not_more;
struct le;
struct not_le;
struct ge;
struct not_ge;
template <class Name>
struct negated;
}  // namespace names

namespace detail {

template <class Name>
struct opposite {
    using type = names::negated<Name>;
};
template <class Name>
struct opposite<names::negated<Name>> {
    using type = Name;
};

// For the headers of the library: `a` and `b` are the names of a word and its negation.
#define OPWORD_DETAIL_OPPOSITES(a, b)                                                                                  \
    template <>                                                                                                        \
    struct opposite<names::a> {                                                                                        \
        using type = names::b;                                                                                         \
    };                                                                                                                 \
    template <>                                                                                                        \
    struct opposite<names::b> {                                                                                        \
        using type = names::a;                                                                                         \
    }

OPWORD_DETAIL_OPPOSITES(is, is_not);
OPWORD_DETAIL_OPPOSITES(less, not_less);
OPWORD_DETAIL_OPPOSITES(more, not_more);
OPWORD_DETAIL_OPPOSITES(le, not_le);
OPWORD_DETAIL_OPPOSITES(ge, not_ge);

}  // namespace detail

template <class Shape, class Word, class Left, class Right>
class comparison;

namespace detail {

// Objects that stand for a single `bool`: std::atomic<bool> and std::true_type name their value_type, the references to
// the bits of std::vector<bool> and std::bitset can be flipped.
template <class T, class = void>
struct holds_bool : std::false_type {};
template <class T>
struct holds_bool<T, std::void_t<typename T::value_type>> : std::is_same<typename T::value_type, bool> {};
template <class T, class = void>
struct can_be_flipped : std::false_type {};
template <class T>
struct can_be_flipped<T, std::void_t<decltype(std::declval<T&>().flip())>> : std::true_type {};

}  // namespace detail

// A type of which the values are treated as `bool` on the right side of `and` and `or`. Specialise it for own types
// that stand for a truth value.
template <class T>
struct is_truth
    : std::disjunction<std::is_same<std::remove_cv_t<T>, bool>,
                       std::conjunction<std::is_class<T>, std::is_convertible<T const&, bool>,
                                        std::disjunction<detail::holds_bool<T>, detail::can_be_flipped<T>>>> {};
template <class Shape, class Word, class Left, class Right>
struct is_truth<comparison<Shape, Word, Left, Right>> : std::true_type {};

namespace detail {

template <class T>
struct is_comparison : std::false_type {};
template <class Shape, class Word, class Left, class Right>
struct is_comparison<comparison<Shape, Word, Left, Right>> : std::true_type {};

struct closed {};  // takes the place of the right operand after `or` and `and`: there is nothing to chain with

// ---------------------------------------------------------------------------------------------------------------------
// Sets of values with a quantifier

enum class quantifier { any, all, none };

template <quantifier Quantifier, class... Values>
class value_set {
public:
    constexpr explicit value_set(Values&&... values) : values_(operand<Values>(std::forward<Values>(values))...) {}

    // Asks the question for one value after the other until the answer is known.
    template <class Question>
    constexpr bool ask(Question&& question) const
    {
        return ask(values_, question, std::index_sequence_for<Values...>{});
    }
    template <class Question>
    constexpr bool ask(Question&& question)  // some ranges can only be walked through if they are not constant
    {
        return ask(values_, question, std::index_sequence_for<Values...>{});
    }

private:
    template <class Operands, class Question, std::size_t... Index>
    static constexpr bool ask([[maybe_unused]] Operands& operands, [[maybe_unused]] Question& question,
                              std::index_sequence<Index...>)
    {
        if constexpr (Quantifier == quantifier::any)
            return (question(std::get<Index>(operands).get()) || ...);
        else if constexpr (Quantifier == quantifier::all)
            return (question(std::get<Index>(operands).get()) && ...);
        else
            return !(question(std::get<Index>(operands).get()) || ...);
    }

    std::tuple<operand<Values>...> values_;
};

template <class T>
struct is_value_set : std::false_type {};
template <quantifier Quantifier, class... Values>
struct is_value_set<value_set<Quantifier, Values...>> : std::true_type {};

// An object and no function template, so that argument-dependent lookup cannot find std::any_of instead.
template <quantifier Quantifier>
struct make_value_set {
    template <class... Values>
    constexpr value_set<Quantifier, Values...> operator()(Values&&... values) const
    {
        return value_set<Quantifier, Values...>(std::forward<Values>(values)...);
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// The definition of a comparison word: a relation, possibly negated

template <class Relation, class = void>
struct relation_or_equal {
    using type = void;
};
template <class Relation>
struct relation_or_equal<Relation, std::void_t<typename Relation::or_equal>> {
    using type = typename Relation::or_equal;
};

template <class Relation, class Shape>
constexpr auto relation_for_shape(Relation const& relation) noexcept
{
    if constexpr (std::is_same_v<Shape, angle>)
        return relation;
    else if constexpr (std::is_same_v<Shape, angle_equal>)
        return typename Relation::or_equal{};
}

template <class Relation, bool Negated>
struct predicate {
    Relation relation;

    template <class Shape>
    static constexpr bool has_shape =
        std::is_same_v<Shape, angle> ||
        (std::is_same_v<Shape, angle_equal> && !std::is_void_v<typename relation_or_equal<Relation>::type>);

    template <class Name>
    using positive_word =
        word<typename std::conditional_t<Negated, opposite<Name>, std::enable_if<true, Name>>::type,
             predicate<Relation, false>>;

    // Is the relation defined for two single values? `Word` is the positive word.
    template <class Shape, class Word, class Left, class Right>
    static constexpr bool defined_for_values() noexcept
    {
        if constexpr (has_infix<Shape, Word, Left&, Right&>::value) {
            return true;
        } else if constexpr (has_shape<Shape>) {
            using relation_type = std::conditional_t<std::is_same_v<Shape, angle>, Relation,
                                                     typename relation_or_equal<Relation>::type>;
            return relation_type::template defined<Left, Right>();
        } else {
            return false;
        }
    }

    template <class Shape, class Word, class Left, class Right>
    static constexpr bool nothrow_for_values() noexcept
    {
        if constexpr (!defined_for_values<Shape, Word, Left, Right>()) {
            return false;
        } else if constexpr (has_infix<Shape, Word, Left&, Right&>::value) {
            return noexcept(static_cast<bool>(
                infix(Shape{}, std::declval<Word const&>(), std::declval<Left&>(), std::declval<Right&>())));
        } else {
            using relation_type = std::conditional_t<std::is_same_v<Shape, angle>, Relation,
                                                     typename relation_or_equal<Relation>::type>;
            return relation_type::template has_noexcept<Left, Right>();
        }
    }

    // The answer for two operands. A set asks for each of its values; the negation belongs to the word, not to the set.
    template <class Shape, class Name, class Left, class Right>
    constexpr bool holds(Left& left, Right& right) const
    {
        using positive = positive_word<Name>;
        if constexpr (is_value_set<std::remove_cv_t<Left>>::value) {
            return left.ask([&](auto& one) { return holds<Shape, Name>(one, right); });
        } else if constexpr (is_value_set<std::remove_cv_t<Right>>::value) {
            return right.ask([&](auto& one) { return holds<Shape, Name>(left, one); });
        } else if constexpr (!check_operator<Name, Shape, Left, Right,
                                             defined_for_values<Shape, positive, Left, Right>()>::ok) {
            return false;
        } else if constexpr (has_infix<Shape, positive, Left&, Right&>::value) {
            return static_cast<bool>(
                       infix(Shape{}, positive(predicate<Relation, false>{relation}), left, right)) != Negated;
        } else {
            return relation_for_shape<Relation, Shape>(relation).holds(left, right) != Negated;
        }
    }

    template <class Shape, class Word, class Left, class Right>
    static constexpr bool defined =
        (std::is_same_v<Shape, angle> || std::is_same_v<Shape, angle_equal>) &&
        defined_for_values<Shape, positive_word<typename Word::name>, std::remove_reference_t<Left>,
                           std::remove_reference_t<Right>>();

    template <class Shape, class Word, class Left, class Right>
    static constexpr bool is_noexcept() noexcept
    {
        using left = std::remove_reference_t<Left>;
        using right = std::remove_reference_t<Right>;
        using positive = positive_word<typename Word::name>;
        constexpr bool keeps = std::is_nothrow_constructible_v<operand<Right>, Right&&> &&
                               std::is_nothrow_copy_constructible_v<Word>;
        if constexpr (is_comparison<std::remove_cv_t<left>>::value)
            return left::template next_is_noexcept<Shape, positive, right>() && keeps &&
                   std::is_rvalue_reference_v<Left&&>;
        else if constexpr (is_value_set<std::remove_cv_t<left>>::value || is_value_set<std::remove_cv_t<right>>::value)
            return false;
        else
            return nothrow_for_values<Shape, positive, left, right>() && keeps &&
                   std::is_nothrow_constructible_v<operand<Left>, Left&&>;
    }

    template <class Shape, class Name, class Word, class Left, class Right>
    static constexpr auto apply(Word const& used, Left&& left, Right&& right)
        noexcept(is_noexcept<Shape, Word, Left, Right>())
    {
        if constexpr (is_comparison<bare<Left>>::value) {
            return std::forward<Left>(left).template chain<Shape>(used, std::forward<Right>(right));
        } else {
            bool const answer = used.definition().template holds<Shape, Name>(left, right);
            return comparison<Shape, Word, Left, Right>(used, operand<Left>(std::forward<Left>(left)),
                                                        operand<Right>(std::forward<Right>(right)), true, answer);
        }
    }

    template <class... Values>
    constexpr auto with(Values&&... values) const
    {
        auto changed = relation.with(std::forward<Values>(values)...);
        return predicate<decltype(changed), Negated>{changed};
    }

    constexpr auto carried() const noexcept { return relation.carried(); }
};

// A relation of the language: ==, <, >, <= or >=.
template <class Plain, class OrEqual = void>
struct plain_relation;

template <class Plain>
struct plain_relation<Plain, void> {
    template <class Left, class Right>
    static constexpr bool defined() noexcept
    {
        return can_compare<Plain, Left, Right>();
    }
    template <class Left, class Right>
    static constexpr bool has_noexcept() noexcept
    {
        return Plain::template has_noexcept<Left, Right>();
    }
    template <class Left, class Right>
    static constexpr bool holds(Left& left, Right& right) noexcept(has_noexcept<Left, Right>())
    {
        return Plain::holds(left, right);
    }
    template <class... Values>
    static constexpr plain_relation with(Values&&...) noexcept
    {
        static_assert(never_true<Values...>, "opword: this word takes no values in parentheses");
        return {};
    }
};

template <class Plain, class OrEqual>
struct plain_relation : plain_relation<Plain> {
    using or_equal = plain_relation<OrEqual>;
};

// Keeps a function. A lambda cannot be assigned, but the result of a comparison contains its word and can be assigned.
template <class Function, bool = std::is_copy_assignable_v<Function> || std::is_empty_v<Function>>
class kept_function {
public:
    template <class Source>
    constexpr explicit kept_function(std::in_place_t, Source&& source) : function_(std::forward<Source>(source))
    {
    }
    kept_function(kept_function const&) = default;
    kept_function(kept_function&&) = default;
    ~kept_function() = default;

    constexpr kept_function& operator=([[maybe_unused]] kept_function const& other)
    {
        if constexpr (std::is_copy_assignable_v<Function>)
            function_ = other.function_;  // all objects of an empty type without assignment are the same
        return *this;
    }

    constexpr Function const& get() const noexcept { return function_; }

private:
    Function function_;
};

// A lambda with captures is replaced by a copy. If the copy cannot be made, the old one stays; if it cannot be moved to
// its place, there is no function any more and get() throws.
template <class Function>
class kept_function<Function, false> {
public:
    template <class Source>
    constexpr explicit kept_function(std::in_place_t, Source&& source)
        : function_(std::in_place, std::forward<Source>(source))
    {
    }
    kept_function(kept_function const&) = default;
    kept_function(kept_function&&) = default;
    ~kept_function() = default;

    kept_function& operator=(kept_function const& other)
    {
        Function copy(other.get());
        function_.emplace(std::move(copy));
        return *this;
    }

    constexpr Function const& get() const { return function_.value(); }

private:
    std::optional<Function> function_;
};

// A relation given by a function of the user.
template <class Function>
struct user_relation {
    kept_function<Function> function;

    template <class Left, class Right>
    static constexpr bool defined() noexcept
    {
        return std::is_invocable_r_v<bool, Function const&, Left&, Right&>;
    }
    template <class Left, class Right>
    static constexpr bool has_noexcept() noexcept
    {
        return std::is_nothrow_invocable_r_v<bool, Function const&, Left&, Right&>;
    }
    template <class Left, class Right>
    constexpr bool holds(Left& left, Right& right) const noexcept(has_noexcept<Left, Right>())
    {
        return static_cast<bool>(function.get()(left, right));
    }
    template <class... Values>
    constexpr user_relation with(Values&&...) const noexcept
    {
        static_assert(never_true<Values...>, "opword: this word takes no values in parentheses");
        return *this;
    }
};

template <class Name, class Relation>
constexpr word<Name, predicate<Relation, false>> comparison_word(Relation relation)
{
    return word<Name, predicate<Relation, false>>(predicate<Relation, false>{std::move(relation)});
}

}  // namespace detail

// `!word` is true exactly when `word` is not. Negating twice gives the first word again.
template <class Name, class Relation, bool Negated>
constexpr word<typename detail::opposite<Name>::type, detail::predicate<Relation, !Negated>> operator!(
    word<Name, detail::predicate<Relation, Negated>> const& used)
{
    using definition = detail::predicate<Relation, !Negated>;
    return word<typename detail::opposite<Name>::type, definition>(definition{used.definition().relation});
}

// define_comparison<struct name>(function) makes an own word `a <name> b` from a function that returns a truth value.
// It can be negated, chained and combined with several values like the words of the library.
template <class Name, class Function>
constexpr auto define_comparison(Function&& function)
{
    using kept = detail::kept_function<std::decay_t<Function>>;
    return detail::comparison_word<Name>(
        detail::user_relation<std::decay_t<Function>>{kept(std::in_place, std::forward<Function>(function))});
}

// ---------------------------------------------------------------------------------------------------------------------
// The result of a comparison. It is a truth value that remembers its operands, so that another link or another value can
// follow. Named operands are referred to, temporary ones are kept in the result.

template <class Shape, class Word, class Left, class Right>
class [[nodiscard]] comparison {
public:
    // Converts to bool and to nothing else: `(1 <lt> x) + 1` or `(1 <lt> x) < 5` does not compile.
    template <class T, std::enable_if_t<std::is_same_v<T, bool>, int> = 0>
    constexpr operator T() const noexcept
    {
        return earlier_ && last_;
    }

    // Used by the library only.
    constexpr comparison(Word const& used, detail::operand<Left> left, detail::operand<Right> right, bool earlier,
                         bool last) noexcept(std::is_nothrow_move_constructible_v<detail::operand<Left>> &&
                                             std::is_nothrow_move_constructible_v<detail::operand<Right>> &&
                                             std::is_nothrow_copy_constructible_v<Word>)
        : word_(used), left_(std::move(left)), right_(std::move(right)), earlier_(earlier), last_(last)
    {
    }

    template <class NextShape, class NextWord, class Next>
    constexpr auto chain(NextWord const& used, Next&& next) &&
    {
        check_chain();
        bool const answer = follow<NextShape>(used, right_.get(), next);
        return comparison<NextShape, NextWord, Right, Next>(
            used, std::move(right_), detail::operand<Next>(std::forward<Next>(next)), earlier_ && last_, answer);
    }
    template <class NextShape, class NextWord, class Next>
    constexpr auto chain(NextWord const& used, Next&& next) const&
    {
        check_chain();
        bool const answer = follow<NextShape>(used, right_.get(), next);
        return comparison<NextShape, NextWord, Right, Next>(
            used, right_, detail::operand<Next>(std::forward<Next>(next)), earlier_ && last_, answer);
    }

    template <class NextShape, class PositiveWord, class Next>
    static constexpr bool next_is_noexcept() noexcept
    {
        using previous = std::remove_reference_t<Right>;
        if constexpr (detail::is_value_set<std::remove_cv_t<previous>>::value ||
                      detail::is_value_set<std::remove_cv_t<Next>>::value || std::is_same_v<Right, detail::closed>)
            return false;
        else
            return PositiveWord::definition_type::template nothrow_for_values<NextShape, PositiveWord, previous,
                                                                              Next>() &&
                   std::is_nothrow_move_constructible_v<detail::operand<Right>>;
    }

    template <class Value>
    constexpr auto or_else(Value& value) &&
    {
        bool const answer = last_ || (earlier_ && ask(left_.get(), value));
        return extended(word_, std::move(left_), detail::operand<detail::closed>(detail::closed{}), earlier_, answer);
    }
    template <class Value>
    constexpr auto or_else(Value& value) const&
    {
        bool const answer = last_ || (earlier_ && ask(left_.get(), value));
        return extended(word_, left_, detail::operand<detail::closed>(detail::closed{}), earlier_, answer);
    }
    template <class Value>
    constexpr auto and_also(Value& value) &&
    {
        bool const answer = last_ && earlier_ && ask(left_.get(), value);
        return extended(word_, std::move(left_), detail::operand<detail::closed>(detail::closed{}), earlier_, answer);
    }
    template <class Value>
    constexpr auto and_also(Value& value) const&
    {
        bool const answer = last_ && earlier_ && ask(left_.get(), value);
        return extended(word_, left_, detail::operand<detail::closed>(detail::closed{}), earlier_, answer);
    }

private:
    using extended = comparison<Shape, Word, Left, detail::closed>;

    static constexpr void check_chain() noexcept
    {
        static_assert(!std::is_same_v<Right, detail::closed>,
                      "opword: a chain cannot go on after `or value` or `and value`; use one_of(...) or all_of(...)");
    }

    template <class NextShape, class NextWord, class Previous, class Next>
    constexpr bool follow(NextWord const& used, Previous& previous, Next& next) const
    {
        if constexpr (std::is_same_v<Right, detail::closed>)
            return false;
        else
            return earlier_ && last_ &&
                   used.definition().template holds<NextShape, typename NextWord::name>(previous, next);
    }

    template <class First, class Value>
    constexpr bool ask(First& first, Value& value) const
    {
        return word_.definition().template holds<Shape, typename Word::name>(first, value);
    }

    Word word_;
    detail::operand<Left> left_;
    detail::operand<Right> right_;
    bool earlier_;  // do all links before the last one hold?
    bool last_;     // does the last link hold, with the values added to it?
};

// ---------------------------------------------------------------------------------------------------------------------
// `and` and `or`. These overloads exist for further values only. With a truth value on the right side C++ uses its own
// operators, which look at the right side only if they need it.

template <class Shape, class Word, class Left, class Right, class Value,
          std::enable_if_t<!is_truth<detail::bare<Value>>::value, int> = 0>
constexpr auto operator||(comparison<Shape, Word, Left, Right>&& result, Value&& value)
{
    return std::move(result).or_else(value);
}
template <class Shape, class Word, class Left, class Right, class Value,
          std::enable_if_t<!is_truth<detail::bare<Value>>::value, int> = 0>
constexpr auto operator||(comparison<Shape, Word, Left, Right> const& result, Value&& value)
{
    return result.or_else(value);
}
template <class Shape, class Word, class Left, class Right, class Value,
          std::enable_if_t<!is_truth<detail::bare<Value>>::value, int> = 0>
constexpr auto operator&&(comparison<Shape, Word, Left, Right>&& result, Value&& value)
{
    return std::move(result).and_also(value);
}
template <class Shape, class Word, class Left, class Right, class Value,
          std::enable_if_t<!is_truth<detail::bare<Value>>::value, int> = 0>
constexpr auto operator&&(comparison<Shape, Word, Left, Right> const& result, Value&& value)
{
    return result.and_also(value);
}

// ---------------------------------------------------------------------------------------------------------------------
// `==` and `!=` between truth values

template <class Shape, class Word, class Left, class Right, class T,
          std::enable_if_t<is_truth<T>::value, int> = 0>
constexpr bool operator==(comparison<Shape, Word, Left, Right> const& a, T const& b)
{
    return static_cast<bool>(a) == static_cast<bool>(b);
}
template <class Shape, class Word, class Left, class Right, class T,
          std::enable_if_t<is_truth<T>::value && !detail::is_comparison<T>::value, int> = 0>
constexpr bool operator==(T const& a, comparison<Shape, Word, Left, Right> const& b)
{
    return static_cast<bool>(a) == static_cast<bool>(b);
}
template <class Shape, class Word, class Left, class Right, class T,
          std::enable_if_t<is_truth<T>::value, int> = 0>
constexpr bool operator!=(comparison<Shape, Word, Left, Right> const& a, T const& b)
{
    return static_cast<bool>(a) != static_cast<bool>(b);
}
template <class Shape, class Word, class Left, class Right, class T,
          std::enable_if_t<is_truth<T>::value && !detail::is_comparison<T>::value, int> = 0>
constexpr bool operator!=(T const& a, comparison<Shape, Word, Left, Right> const& b)
{
    return static_cast<bool>(a) != static_cast<bool>(b);
}

// Refusals with an explanation. Without them the message would be a list of all operators that do not fit.
namespace errors {
struct the_result_of_a_comparison_is_a_truth_value_and_cannot_be_compared_with_a_number;
}

#define OPWORD_DETAIL_REFUSE(op, condition)                                                                            \
    template <class Shape, class Word, class Left, class Right, class T, std::enable_if_t<condition, int> = 0>         \
    errors::the_result_of_a_comparison_is_a_truth_value_and_cannot_be_compared_with_a_number operator op(              \
        comparison<Shape, Word, Left, Right> const&, T const&) = delete;                                               \
    template <class Shape, class Word, class Left, class Right, class T,                                               \
              std::enable_if_t<condition && !detail::is_comparison<T>::value, int> = 0>                                \
    errors::the_result_of_a_comparison_is_a_truth_value_and_cannot_be_compared_with_a_number operator op(              \
        T const&, comparison<Shape, Word, Left, Right> const&) = delete;

OPWORD_DETAIL_REFUSE(<, !detail::is_word<T>::value && !detail::is_pending<T>::value)
OPWORD_DETAIL_REFUSE(<=, !detail::is_word<T>::value && !detail::is_pending<T>::value)
OPWORD_DETAIL_REFUSE(>, !detail::is_word<T>::value && !detail::is_pending<T>::value)
OPWORD_DETAIL_REFUSE(>=, !detail::is_word<T>::value && !detail::is_pending<T>::value)
OPWORD_DETAIL_REFUSE(==, !is_truth<T>::value)
OPWORD_DETAIL_REFUSE(!=, !is_truth<T>::value)

#undef OPWORD_DETAIL_REFUSE

// ---------------------------------------------------------------------------------------------------------------------
// The words

inline namespace words {

inline constexpr auto is = detail::comparison_word<names::is>(detail::plain_relation<detail::relation_equal>{});
inline constexpr auto is_not = !is;

inline constexpr auto less = detail::comparison_word<names::less>(
    detail::plain_relation<detail::relation_less, detail::relation_less_equal>{});
inline constexpr auto lt = less;
inline constexpr auto before = less;
inline constexpr auto not_less = !less;
inline constexpr auto not_lt = not_less;
inline constexpr auto not_before = not_less;

inline constexpr auto more = detail::comparison_word<names::more>(
    detail::plain_relation<detail::relation_more, detail::relation_more_equal>{});
inline constexpr auto gt = more;
inline constexpr auto after = more;
inline constexpr auto not_more = !more;
inline constexpr auto not_gt = not_more;
inline constexpr auto not_after = not_more;

inline constexpr auto le = detail::comparison_word<names::le>(detail::plain_relation<detail::relation_less_equal>{});
inline constexpr auto ge = detail::comparison_word<names::ge>(detail::plain_relation<detail::relation_more_equal>{});
inline constexpr auto not_le = !le;
inline constexpr auto not_ge = !ge;

// Sets of values. The comparison holds for at least one of them, for all, for none.
inline constexpr detail::make_value_set<detail::quantifier::any> one_of{};
inline constexpr detail::make_value_set<detail::quantifier::any> any_of{};
inline constexpr detail::make_value_set<detail::quantifier::all> all_of{};
inline constexpr detail::make_value_set<detail::quantifier::none> none_of{};

}  // namespace words

}  // namespace opword

#endif
