// opword/core.hpp: the machinery behind `left <word> right`, and the way to define own words.
//
//     inline constexpr auto gcd = opword::define<struct gcd, opword::star>(
//         [](auto a, auto b) { return std::gcd(a, b); });
//     int two = 6 *gcd* 4;
//
// C++ reads `6 *gcd* 4` as `(6 * gcd) * 4`. The first `*` makes a `detail::pending` object that refers to the left
// operand and the word, the second one hands both operands to the function.
#ifndef OPWORD_CORE_HPP
#define OPWORD_CORE_HPP

#if !defined(__cplusplus) || (__cplusplus < 201703L && (!defined(_MSVC_LANG) || _MSVC_LANG < 201703L))
#error "opword needs C++17 or newer (for example -std=c++17)"
#endif

#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

namespace opword {

// ---------------------------------------------------------------------------------------------------------------------
// Shapes: the two signs around a word. The x stands for the word, so error messages show the shape as it is written.

template <char... Signs>
struct shape {};

using star = shape<'*', 'x', '*'>;              // a *x* b
using slash = shape<'/', 'x', '/'>;             // a /x/ b
using percent = shape<'%', 'x', '%'>;           // a %x% b
using plus = shape<'+', 'x', '+'>;              // a +x+ b
using minus = shape<'-', 'x', '-'>;             // a -x- b
using shift = shape<'<', '<', 'x', '>', '>'>;   // a <<x>> b
using angle = shape<'<', 'x', '>'>;             // a <x> b
using angle_equal = shape<'<', 'x', '>', '='>;  // a <x>= b
using arrow = shape<'-', 'x', '>'>;             // a -x> b
using back_arrow = shape<'<', 'x', '-'>;        // a <x- b
using ampersand = shape<'&', 'x', '&'>;         // a &x& b
using caret = shape<'^', 'x', '^'>;             // a ^x^ b
using bar = shape<'|', 'x', '|'>;               // a |x| b

template <class Name, class Definition>
class word;

namespace detail {

template <class T>
using bare = std::remove_cv_t<std::remove_reference_t<T>>;

template <class...>
inline constexpr bool never_true = false;

template <class T>
struct is_word : std::false_type {};
template <class Name, class Definition>
struct is_word<word<Name, Definition>> : std::true_type {};

// The user's function for a word that exists already, found by argument-dependent lookup only.
template <class Shape, class Word, class Left, class Right, class = void>
struct has_infix : std::false_type {};
template <class Shape, class Word, class Left, class Right>
struct has_infix<Shape, Word, Left, Right,
                 std::void_t<decltype(infix(Shape{}, std::declval<Word const&>(), std::declval<Left>(),
                                            std::declval<Right>()))>> : std::true_type {};

// All refusals of an operator end here, so that the first lines of the message name the word, the shape and the types.
template <class Name, class Shape, class Left, class Right, bool Defined = false, bool DataIsTaken = true>
struct check_operator {
    static_assert(DataIsTaken,
                  "opword: this word carries data, but its function does not take the word as a third argument");
    static_assert(Defined || !DataIsTaken,
                  "opword: this word is not defined in this shape for operands of these types");
    static constexpr bool ok = Defined && DataIsTaken;
};

// Stands for the result after such a refusal. It fits everywhere, so that one mistake gives one message.
struct no_result {
    template <class T>
    operator T() const;
};

struct no_data {};

template <class Data>
inline constexpr bool carries_data = !std::is_same_v<Data, no_data>;

template <class... Shapes>
struct shapes {
    template <class Shape>
    static constexpr bool contains = (std::is_same_v<Shape, Shapes> || ...);
};

template <class Shapes, class Function>
struct rule {
    Function function;
};

template <class Function, class... Arguments>
inline constexpr bool callable = std::is_invocable_v<Function const&, Arguments...>;

template <class Data, class... Rules>
struct rule_set;

template <std::size_t Index, class Shape, class Word, class Left, class Right, bool HasData, class... Rules>
struct select_rule {  // no rule left
    static constexpr bool found = false;
    static constexpr bool refused_data = false;
};

template <std::size_t Index, class Shape, class Word, class Left, class Right, bool HasData, class Shapes,
          class Function, class... Rules>
struct select_rule<Index, Shape, Word, Left, Right, HasData, rule<Shapes, Function>, Rules...> {
    static constexpr bool fits_shape = Shapes::template contains<Shape>;
    static constexpr bool with_word = fits_shape && callable<Function, Left, Right, Word const&>;
    static constexpr bool without_word = fits_shape && !with_word && callable<Function, Left, Right>;
    static constexpr bool here = with_word || (without_word && !HasData);
    using next = select_rule<Index + 1, Shape, Word, Left, Right, HasData, Rules...>;

    static constexpr bool found = here || next::found;
    static constexpr bool refused_data = !found && (without_word || next::refused_data);
    static constexpr std::size_t index() noexcept
    {
        if constexpr (here)
            return Index;
        else
            return next::index();
    }
    static constexpr bool passes_word() noexcept
    {
        if constexpr (here)
            return with_word;
        else
            return next::passes_word();
    }
};

// The definition of a word made by define(): functions with the shapes they serve, and the data the word carries.
template <class Data, class... Rules>
struct rule_set {
    std::tuple<Rules...> rules;
    Data data;

    template <class Shape, class Word, class Left, class Right>
    using choice = select_rule<0, Shape, Word, Left, Right, carries_data<Data>, Rules...>;

    template <class Shape, class Word, class Left, class Right>
    static constexpr bool defined = has_infix<Shape, Word, Left, Right>::value ||
                                    choice<Shape, Word, Left, Right>::found;

    template <class Shape, class Word, class Left, class Right>
    static constexpr bool is_noexcept() noexcept
    {
        using chosen = choice<Shape, Word, Left, Right>;
        if constexpr (has_infix<Shape, Word, Left, Right>::value) {
            return noexcept(infix(Shape{}, std::declval<Word const&>(), std::declval<Left>(), std::declval<Right>()));
        } else if constexpr (!chosen::found) {
            return false;
        } else {
            using function = decltype(std::get<chosen::index()>(std::declval<rule_set const&>().rules).function);
            if constexpr (chosen::passes_word())
                return std::is_nothrow_invocable_v<function const&, Left, Right, Word const&>;
            else
                return std::is_nothrow_invocable_v<function const&, Left, Right>;
        }
    }

    template <class Shape, class Name, class Word, class Left, class Right>
    static constexpr decltype(auto) apply(Word const& used, Left&& left, Right&& right)
        noexcept(is_noexcept<Shape, Word, Left, Right>())
    {
        using chosen = choice<Shape, Word, Left, Right>;
        if constexpr (has_infix<Shape, Word, Left, Right>::value) {
            return infix(Shape{}, used, std::forward<Left>(left), std::forward<Right>(right));
        } else if constexpr (chosen::found) {
            auto const& function = std::get<chosen::index()>(used.definition().rules).function;
            if constexpr (chosen::passes_word())
                return function(std::forward<Left>(left), std::forward<Right>(right), used);
            else
                return function(std::forward<Left>(left), std::forward<Right>(right));
        } else {
            static_cast<void>(check_operator<Name, Shape, Left, Right, false, !chosen::refused_data>{});
            return no_result{};
        }
    }

    constexpr Data const& carried() const noexcept
    {
        static_assert(carries_data<Data>, "opword: this word was used without data");
        return data;
    }

    template <class... Values>
    constexpr auto with(Values&&... values) const
    {
        static_assert(sizeof...(Values) > 0, "opword: empty parentheses after a word carry no data");
        if constexpr (sizeof...(Values) == 1)
            return rule_set<std::decay_t<Values>..., Rules...>{rules, std::forward<Values>(values)...};
        else
            return rule_set<std::tuple<std::decay_t<Values>...>, Rules...>{
                rules, std::tuple<std::decay_t<Values>...>(std::forward<Values>(values)...)};
    }
};

// `left <word`, waiting for its right side. It refers to the operands, so it must be used up at once: the closing
// operators take it as a temporary object only, and a stored one is of no use.
template <class Sign, class Left, class Word>
class [[nodiscard]] pending {
public:
    constexpr pending(Left&& left, Word const& used) noexcept : left_(static_cast<Left&&>(left)), word_(used) {}
    pending(pending const&) = delete;
    pending& operator=(pending const&) = delete;

    Left&& left_;
    Word const& word_;
};

// `word - right` of the shape `left <word- right`.
template <class Word, class Right>
class [[nodiscard]] pending_right {
public:
    constexpr pending_right(Word const& used, Right&& right) noexcept
        : word_(used), right_(static_cast<Right&&>(right))
    {
    }
    pending_right(pending_right const&) = delete;
    pending_right& operator=(pending_right const&) = delete;

    Word const& word_;
    Right&& right_;
};

template <class T>
struct is_pending : std::false_type {};
template <class Sign, class Left, class Word>
struct is_pending<pending<Sign, Left, Word>> : std::true_type {};
template <class Word, class Right>
struct is_pending<pending_right<Word, Right>> : std::true_type {};

template <class T>
using enable_operand = std::enable_if_t<!is_pending<bare<T>>::value && !is_word<bare<T>>::value, int>;

template <class Shape, class Word, class Left, class Right>
constexpr bool applies_noexcept() noexcept
{
    return Word::definition_type::template is_noexcept<Shape, Word, Left, Right>();
}

}  // namespace detail

// ---------------------------------------------------------------------------------------------------------------------
// Words

// The type of every word. `Name` identifies the word and appears in error messages.
template <class Name, class Definition>
class word {
public:
    using name = Name;
    using definition_type = Definition;

    constexpr explicit word(Definition definition) noexcept(std::is_nothrow_move_constructible_v<Definition>)
        : definition_(std::move(definition))
    {
    }

    // `w(1, 2)` is the word w that carries the values 1 and 2.
    template <class... Values>
    constexpr auto operator()(Values&&... values) const
    {
        auto changed = definition_.with(std::forward<Values>(values)...);
        return word<Name, decltype(changed)>(std::move(changed));
    }

    // The value that the word carries; a std::tuple if there are several.
    constexpr decltype(auto) data() const noexcept { return definition_.carried(); }

    constexpr Definition const& definition() const noexcept { return definition_; }

private:
    Definition definition_;
};

// One function for one or several shapes, as an argument of define().
template <class... Shapes, class Function>
constexpr auto on(Function&& function)
{
    static_assert(sizeof...(Shapes) > 0, "opword: on<...> needs at least one shape");
    return detail::rule<detail::shapes<Shapes...>, std::decay_t<Function>>{std::forward<Function>(function)};
}

namespace detail {

template <class T>
struct is_rule : std::false_type {};
template <class Shapes, class Function>
struct is_rule<rule<Shapes, Function>> : std::true_type {};

}  // namespace detail

// define<struct name, shape...>(function) makes a word from one function. The function gets the left operand, the right
// operand and, if it takes three arguments, the word.
template <class Name, class FirstShape, class... Shapes, class Function>
constexpr auto define(Function&& function)
{
    auto only = on<FirstShape, Shapes...>(std::forward<Function>(function));
    using definition = detail::rule_set<detail::no_data, decltype(only)>;
    return word<Name, definition>(definition{std::make_tuple(std::move(only)), {}});
}

// define<struct name>(on<shape...>(function), ...) makes a word from several functions. The first one that fits the
// shape and the operands is used. Without any function the word gets its meaning from functions named `infix`.
template <class Name, class... Rules>
constexpr auto define(Rules... rules)
{
    static_assert((detail::is_rule<Rules>::value && ...),
                  "opword: define<name>(...) takes on<shape>(function); define<name, shape>(function) takes a function");
    using definition = detail::rule_set<detail::no_data, Rules...>;
    return word<Name, definition>(definition{std::tuple<Rules...>(std::move(rules)...), {}});
}

// Is `left <word> right` of this shape defined for operands of these types? Lvalues are written as references.
template <class Shape, class Word, class Left, class Right>
inline constexpr bool is_defined_v =
    detail::bare<Word>::definition_type::template defined<Shape, detail::bare<Word>, Left, Right>;

// ---------------------------------------------------------------------------------------------------------------------
// The operators. They live in the namespace of the words, so argument-dependent lookup finds them from everywhere.

#define OPWORD_DETAIL_OPEN(op, ...)                                                                                    \
    template <class Left, class Name, class Definition, detail::enable_operand<Left> = 0>                              \
    constexpr detail::pending<shape<__VA_ARGS__>, Left, word<Name, Definition>> operator op(                           \
        Left&& left, word<Name, Definition> const& used) noexcept                                                      \
    {                                                                                                                  \
        return {std::forward<Left>(left), used};                                                                       \
    }

#define OPWORD_DETAIL_CLOSE(op, closed, ...)                                                                           \
    template <class Left, class Name, class Definition, class Right, detail::enable_operand<Right> = 0>                \
    constexpr decltype(auto) operator op(                                                                              \
        detail::pending<shape<__VA_ARGS__>, Left, word<Name, Definition>>&& open, Right&& right)                       \
        noexcept(detail::applies_noexcept<closed, word<Name, Definition>, Left, Right>())                              \
    {                                                                                                                  \
        return Definition::template apply<closed, Name>(open.word_, std::forward<Left>(open.left_),                    \
                                                        std::forward<Right>(right));                                   \
    }

OPWORD_DETAIL_OPEN(*, '*')
OPWORD_DETAIL_OPEN(/, '/')
OPWORD_DETAIL_OPEN(%, '%')
OPWORD_DETAIL_OPEN(+, '+')
OPWORD_DETAIL_OPEN(-, '-')
OPWORD_DETAIL_OPEN(<<, '<', '<')
OPWORD_DETAIL_OPEN(<, '<')
OPWORD_DETAIL_OPEN(&, '&')
OPWORD_DETAIL_OPEN(^, '^')
OPWORD_DETAIL_OPEN(|, '|')

OPWORD_DETAIL_CLOSE(*, star, '*')
OPWORD_DETAIL_CLOSE(/, slash, '/')
OPWORD_DETAIL_CLOSE(%, percent, '%')
OPWORD_DETAIL_CLOSE(+, plus, '+')
OPWORD_DETAIL_CLOSE(-, minus, '-')
OPWORD_DETAIL_CLOSE(>, arrow, '-')
OPWORD_DETAIL_CLOSE(>>, shift, '<', '<')
OPWORD_DETAIL_CLOSE(>, angle, '<')
OPWORD_DETAIL_CLOSE(>=, angle_equal, '<')
OPWORD_DETAIL_CLOSE(&, ampersand, '&')
OPWORD_DETAIL_CLOSE(^, caret, '^')
OPWORD_DETAIL_CLOSE(|, bar, '|')

#undef OPWORD_DETAIL_OPEN
#undef OPWORD_DETAIL_CLOSE

// `left <x- right` is `left < (x - right)` for the compiler, so here the right side comes first.
template <class Name, class Definition, class Right, detail::enable_operand<Right> = 0>
constexpr detail::pending_right<word<Name, Definition>, Right> operator-(word<Name, Definition> const& used,
                                                                         Right&& right) noexcept
{
    return {used, std::forward<Right>(right)};
}

template <class Left, class Name, class Definition, class Right, detail::enable_operand<Left> = 0>
constexpr decltype(auto) operator<(Left&& left, detail::pending_right<word<Name, Definition>, Right>&& open)
    noexcept(detail::applies_noexcept<back_arrow, word<Name, Definition>, Left, Right>())
{
    return Definition::template apply<back_arrow, Name>(open.word_, std::forward<Left>(left),
                                                        std::forward<Right>(open.right_));
}

#define OPWORD_DETAIL_REFUSE(op)                                                                                       \
    template <class Word, class Right, class Rest>                                                                     \
    constexpr detail::pending_right<Word, Right>&& operator op(detail::pending_right<Word, Right>&& open, Rest&&)      \
    {                                                                                                                  \
        static_assert(detail::never_true<Rest>,                                                                        \
                      "opword: put the right side in parentheses: a <x- (b + c), because C++ reads a < ((x - b) + c)"); \
        return static_cast<detail::pending_right<Word, Right>&&>(open);                                                \
    }

OPWORD_DETAIL_REFUSE(+)
OPWORD_DETAIL_REFUSE(-)
OPWORD_DETAIL_REFUSE(<<)
OPWORD_DETAIL_REFUSE(>>)

#undef OPWORD_DETAIL_REFUSE

}  // namespace opword

#endif
