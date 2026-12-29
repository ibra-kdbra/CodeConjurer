// introspective: classes that know their members at compile time. C++20, header only. See README.md.
//
// Contents:   1. texts                    5. how members are declared (used by the macros)
//             2. lists of types           6. members, lists of members, questions
//             3. names of types           7. functions for scripts
//             4. function types           8. macros
//
// Names that begin with `Introspective...` or `introspective_...` are used by the macros. They have this prefix because
// they appear in the text of the user's class, where the user's own names and macros are active.

#ifndef INTROSPECTIVE_H
#define INTROSPECTIVE_H

#if __cplusplus < 202002L
#error "introspective needs C++20 or newer: compile with -std=c++20"
#elif !(defined(__clang__) ? __clang_major__ >= 16 : defined(__GNUC__) && __GNUC__ >= 12)
#error "introspective needs GCC 12, Clang 16 or a newer version of these compilers"
#else

#define INTROSPECTIVE_VERSION "1.0.0"
#define INTROSPECTIVE_VERSION_MAJOR 1
#define INTROSPECTIVE_VERSION_MINOR 0
#define INTROSPECTIVE_VERSION_PATCH 0

#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <exception>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

namespace introspective {

// ---------------------------------------------------------------------------------------------------------------------
// 1. Texts

// A constant text that ends with a zero byte, so it is also good for functions written in C.
class Text : public std::string_view {
public:
    constexpr Text() noexcept : std::string_view("", 0) {}
    constexpr Text(char const* zero_terminated) noexcept : std::string_view(zero_terminated) {}
    constexpr Text(char const* zero_terminated, std::size_t length) noexcept : std::string_view(zero_terminated, length)
    {
    }
    constexpr char const* c_str() const noexcept { return data(); }
    constexpr operator char const*() const noexcept { return data(); }

    friend std::string operator+(std::string const& left, Text right) { return left + right.c_str(); }
    friend std::string operator+(Text left, std::string const& right) { return left.c_str() + right; }

    friend constexpr bool operator==(Text left, Text right) noexcept
    {
        return static_cast<std::string_view const&>(left) == static_cast<std::string_view const&>(right);
    }
    template <std::convertible_to<std::string_view> Other>
        requires(!std::same_as<Other, Text>)
    friend constexpr bool operator==(Text left, Other const& right) noexcept
    {
        return static_cast<std::string_view const&>(left) == static_cast<std::string_view>(right);
    }
};

// A text as an argument of a template: has_member<Thermostat, "step">.
template <std::size_t Size>
struct Literal {
    char characters[Size]{};

    consteval Literal(char const (&text)[Size]) noexcept
    {
        for (std::size_t i = 0; i < Size; ++i)
            characters[i] = text[i];
    }
    constexpr Text text() const noexcept { return Text(characters, Size - 1); }
};

namespace detail {

template <std::size_t Capacity>
struct Characters {  // a text that is put together at compile time
    char data[Capacity + 1]{};
    std::size_t length = 0;

    constexpr void add(char character) noexcept { data[length++] = character; }
    constexpr void add(std::string_view text) noexcept
    {
        for (char const character : text)
            add(character);
    }
    constexpr std::string_view view() const noexcept { return {data, length}; }
};

struct Counter {  // has the functions of Characters, to find out the capacity
    std::size_t length = 0;
    constexpr void add(char) noexcept { ++length; }
    constexpr void add(std::string_view text) noexcept { length += text.size(); }
};

// The text that Writer::write() gives, in static memory.
template <class Writer>
struct Written {
    static constexpr std::size_t length = [] {
        Counter counter;
        Writer::write(counter);
        return counter.length;
    }();
    static constexpr Characters<length> characters = [] {
        Characters<length> result;
        Writer::write(result);
        return result;
    }();
    static constexpr Text text{characters.data, length};
};

}  // namespace detail

// ---------------------------------------------------------------------------------------------------------------------
// 2. Lists of types

template <class... Types>
struct TypeList {
    static constexpr std::size_t Len = sizeof...(Types);
};
template <auto... Values>
struct ValueList {
    static constexpr std::size_t Len = sizeof...(Values);
};

namespace detail {

#if defined(__has_builtin)
#if __has_builtin(__type_pack_element)
#define INTROSPECTIVE_HAS_PACK_ELEMENT
#endif
#endif

#ifdef INTROSPECTIVE_HAS_PACK_ELEMENT
template <class Indexes, class... Types>
struct IndexedTypes {
    template <std::size_t Index>
    using at = __type_pack_element<Index, Types...>;
};
#undef INTROSPECTIVE_HAS_PACK_ELEMENT
#else
template <std::size_t Index, class Type>
struct IndexedType {
    using type = Type;
};
template <std::size_t Index, class Type>
IndexedType<Index, Type> find_type(IndexedType<Index, Type> const&);

template <class Indexes, class... Types>
struct IndexedTypes;
template <std::size_t... Indexes, class... Types>
struct IndexedTypes<std::index_sequence<Indexes...>, Types...> : IndexedType<Indexes, Types>... {
    template <std::size_t Index>
    using at = typename decltype(find_type<Index>(std::declval<IndexedTypes const&>()))::type;
};
#endif

template <std::size_t Index, class List>
struct ElementOf;
template <std::size_t Index, template <class...> class List, class... Types>
struct ElementOf<Index, List<Types...>> {
    using type = typename IndexedTypes<std::index_sequence_for<Types...>, Types...>::template at<Index>;
};
template <std::size_t Index, class List>
using element_of = typename ElementOf<Index, List>::type;

template <class List>
struct LastOf;
template <class... Types>
struct LastOf<TypeList<Types...>> : ElementOf<sizeof...(Types) - 1, TypeList<Types...>> {
};

template <class... Lists>
struct JoinedFew {
    using type = TypeList<>;
};
template <class... Types>
struct JoinedFew<TypeList<Types...>> {
    using type = TypeList<Types...>;
};
template <class... First, class... Second, class... Rest>
struct JoinedFew<TypeList<First...>, TypeList<Second...>, Rest...> : JoinedFew<TypeList<First..., Second...>, Rest...> {
};

// Compilers limit the depth of templates, therefore many lists are joined in groups, and then the results.
template <class... Lists>
struct Joined {
    static constexpr std::size_t count = sizeof...(Lists), group = 32;

    template <std::size_t Start, std::size_t... Offsets>
    static auto join_group(std::index_sequence<Offsets...>) ->
        typename JoinedFew<element_of<Start + Offsets, TypeList<Lists...>>...>::type;
    template <std::size_t... Groups>
    static auto join_groups(std::index_sequence<Groups...>) -> typename Joined<decltype(join_group<Groups * group>(
        std::make_index_sequence<(count - Groups * group < group ? count - Groups * group : group)>()))...>::type;

    using type = typename decltype([] {
        if constexpr (count <= group)
            return JoinedFew<Lists...>();
        else
            return std::type_identity<decltype(join_groups(std::make_index_sequence<(count + group - 1) / group>()))>();
    }())::type;
};

// The elements of List for which Keep::check<element> is true.
template <class List, class Keep>
struct Filtered;
template <class... Types, class Keep>
struct Filtered<TypeList<Types...>, Keep> {
    static constexpr std::size_t count = [] {
        std::size_t result = 0;
        for (bool const keep : std::initializer_list<bool>{Keep::template check<Types>...})
            result += keep;
        return result;
    }();
    static constexpr std::array<std::size_t, count> positions = [] {
        std::array<std::size_t, count> result{};
        std::size_t position = 0, used = 0;
        for (bool const keep : std::initializer_list<bool>{Keep::template check<Types>...}) {
            if (keep)
                result[used++] = position;
            ++position;
        }
        return result;
    }();
    template <std::size_t... Indexes>
    static auto pick(std::index_sequence<Indexes...>) -> TypeList<element_of<positions[Indexes], TypeList<Types...>>...>;

    using type = typename decltype([] {
        if constexpr (count == sizeof...(Types))
            return std::type_identity<TypeList<Types...>>();
        else
            return std::type_identity<decltype(pick(std::make_index_sequence<count>()))>();
    }())::type;
};

template <class Type>
concept Complete = requires { sizeof(Type); };

}  // namespace detail

// ---------------------------------------------------------------------------------------------------------------------
// 3. Names of types

namespace detail {

template <class Type>
consteval auto raw_type_name() noexcept
{
    return __PRETTY_FUNCTION__;
}

template <class Type>
consteval std::string_view compiler_type_name() noexcept
{
    constexpr std::string_view sample = raw_type_name<double>();
    constexpr std::size_t before = sample.find("double");
    constexpr std::size_t after = sample.size() - before - 6;
    std::string_view const text = raw_type_name<Type>();
    return text.substr(before, text.size() - before - after);
}

constexpr bool is_word(char character) noexcept
{
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
           (character >= '0' && character <= '9') || character == '_' || static_cast<unsigned char>(character) >= 128;
}

// Compilers write some types in different ways: `long unsigned int` or `unsigned long`, `{anonymous}` or `(anonymous
// namespace)`, `f()::Local` or `Local`, `> >` or `>>`, `int*` or `int *`, std::__cxx11 or std, std::vector<int,
// std::allocator<int>> or std::vector<int>. This writes them in one way.
template <class Type>
struct TypeNameWriter {
    static constexpr void write(auto& output) noexcept
    {
        std::string_view text = compiler_type_name<Type>();
        text = without_function(text);
        // For each open bracket after the name of a container the text of its arguments, otherwise an empty text.
        std::array<std::string_view, 16> arguments{};
        std::size_t depth = 0;
        bool is_container = false, is_inside_name = false;
        while (!text.empty()) {
            if (skip(text, "{anonymous}") || skip(text, "(anonymous namespace)") || skip(text, "<unnamed>")) {
                output.add(std::string_view("(anonymous namespace)"));
                is_container = false;
                is_inside_name = true;
                continue;
            }
            if (depth > 0 && depth <= arguments.size() && skip_standard_argument(text, arguments[depth - 1]))
                continue;
            if (text.front() == '<' && depth++ < arguments.size())
                arguments[depth - 1] = is_container ? text.substr(1) : std::string_view();
            else if (text.front() == '>' && depth > 0)
                --depth;
            if (!is_inside_name && is_word(text.front()))
                is_container = is_standard_container(text);
            is_inside_name = is_word(text.front()) || text.front() == ':';
            if (skip(text, "__cxx11::") || skip(text, "__1::")) {
            } else if (skip(text, "basic_string<char>")) {
                output.add(std::string_view("string"));
            } else if (skip(text, "basic_string_view<char>")) {
                output.add(std::string_view("string_view"));
            } else if (is_word(text.front())) {
                write_words(output, text);
            } else {
                char const mark = text.front();
                text.remove_prefix(1);
                bool const is_superfluous_space =
                    mark == ' ' && !text.empty() && !text.starts_with("(anonymous") &&
                    std::string_view("&*([>").find(text.front()) != std::string_view::npos;
                if (!is_superfluous_space)
                    output.add(mark);
                if ((mark == '*' || mark == '&') && !text.empty() && is_word(text.front()))
                    output.add(' ');
            }
        }
    }

private:
    static constexpr bool skip(std::string_view& text, std::string_view part) noexcept
    {
        if (!text.starts_with(part))
            return false;
        text.remove_prefix(part.size());
        return true;
    }

    static constexpr bool is_standard_container(std::string_view text) noexcept
    {
        if (!skip(text, "std::"))
            return false;
        if (!skip(text, "__cxx11::"))
            skip(text, "__1::");
        for (std::string_view const name :
             {"basic_string<", "basic_string_view<", "deque<", "forward_list<", "list<", "map<", "multimap<",
              "multiset<", "set<", "unique_ptr<", "unordered_map<", "unordered_multimap<", "unordered_multiset<",
              "unordered_set<", "vector<"})
            if (text.starts_with(name))
                return true;
        return false;
    }

    // The length of the first of some arguments of a template.
    static constexpr std::size_t first_length(std::string_view arguments) noexcept
    {
        int depth = 0;
        std::size_t length = 0;
        for (; length < arguments.size(); ++length) {
            char const mark = arguments[length];
            if (depth == 0 && (mark == ',' || mark == '>'))
                break;
            depth += mark == '<' || mark == '(' ? 1 : mark == '>' || mark == ')' ? -1 : 0;
        }
        return length;
    }

    // The last arguments of containers, which nobody writes: `, std::allocator<int>`. A comparison of another type than
    // the first argument, like std::less<void>, was chosen by somebody and stays.
    static constexpr bool skip_standard_argument(std::string_view& text, std::string_view arguments) noexcept
    {
        std::string_view rest = text;
        if (arguments.empty() || !skip(rest, ", std::"))
            return false;
        skip(rest, "__1::");
        bool const is_allocator = skip(rest, "allocator<");
        if (!is_allocator && !skip(rest, "char_traits<") && !skip(rest, "less<") && !skip(rest, "hash<") &&
            !skip(rest, "equal_to<") && !skip(rest, "default_delete<"))
            return false;
        std::size_t const length = first_length(rest);
        if (!is_allocator && trimmed(rest.substr(0, length)) != trimmed(arguments.substr(0, first_length(arguments))))
            return false;
        rest.remove_prefix(length);
        skip(rest, ">");
        while (rest.starts_with(' '))
            rest.remove_prefix(1);
        if (!rest.starts_with('>') && !rest.starts_with(','))
            return false;  // a pointer to it, for example
        text = rest;
        return true;
    }
    static constexpr std::string_view trimmed(std::string_view text) noexcept
    {
        while (text.ends_with(' '))
            text.remove_suffix(1);
        return text;
    }

    // Classes in functions: GCC writes the function in front of them.
    static constexpr std::string_view without_function(std::string_view text) noexcept
    {
        int depth = 0;
        for (std::size_t i = text.size(); i > 3; --i) {
            depth += text[i - 1] == '>' ? 1 : text[i - 1] == '<' ? -1 : 0;
            if (depth == 0 && text.substr(i - 3, 3) == ")::" && !text.substr(0, i - 2).ends_with("namespace)"))
                return text.substr(i);
        }
        return text;
    }

    static constexpr std::string_view take_word(std::string_view& text) noexcept
    {
        std::size_t length = 0;
        while (length < text.size() && is_word(text[length]))
            ++length;
        std::string_view const word = text.substr(0, length);
        text.remove_prefix(length);
        return word;
    }

    static constexpr void write_words(auto& output, std::string_view& text) noexcept
    {
        int is_unsigned = 0, is_signed = 0, is_short = 0, is_long = 0, is_int = 0, is_char = 0, count = 0;
        std::string_view after_words = text;
        while (!after_words.empty() && is_word(after_words.front())) {
            std::string_view rest = after_words;
            std::string_view const word = take_word(rest);
            int* const kind = word == "unsigned" ? &is_unsigned
                              : word == "signed" ? &is_signed
                              : word == "short"  ? &is_short
                              : word == "long"   ? &is_long
                              : word == "int"    ? &is_int
                              : word == "char"   ? &is_char
                                                 : nullptr;
            if (!kind)
                break;
            ++*kind;
            ++count;
            text = after_words = rest;
            if (after_words.size() > 1 && after_words.front() == ' ' && is_word(after_words[1]))
                after_words.remove_prefix(1);
        }
        if (count == 0) {
            std::string_view const word = take_word(text);
            bool const is_number = word.front() >= '0' && word.front() <= '9';
            std::size_t length = word.size();
            while (is_number && (word[length - 1] == 'u' || word[length - 1] == 'U' || word[length - 1] == 'l' ||
                                 word[length - 1] == 'L'))
                --length;  // some compilers write 3UL
            output.add(word.substr(0, length));
            return;
        }
        if (is_unsigned)
            output.add(std::string_view("unsigned "));
        if (is_signed && is_char)
            output.add(std::string_view("signed "));
        output.add(std::string_view(is_char        ? "char"
                                    : is_short     ? "short"
                                    : is_long == 1 ? "long"
                                    : is_long == 2 ? "long long"
                                                   : "int"));
    }
};

constexpr std::size_t after_last_colons(std::string_view text) noexcept
{
    int depth = 0;
    for (std::size_t i = text.size(); i > 1; --i) {
        depth += text[i - 1] == '>' ? 1 : text[i - 1] == '<' ? -1 : 0;
        if (depth == 0 && text[i - 1] == ':' && text[i - 2] == ':')
            return i;
    }
    return 0;
}

}  // namespace detail

// The name of a type with its namespaces, the same with all compilers. Only values as arguments of a template with `auto`
// can differ: one compiler writes `Tagged<'\n'>`, `Tagged<(short)5>` or `Tagged<&value>`, another one something else.
template <class Type>
constexpr Text TypeName() noexcept
{
    return detail::Written<detail::TypeNameWriter<Type>>::text;
}

// The name of a class or an enumeration without namespaces and enclosing classes.
template <class Type>
constexpr Text ShortTypeName() noexcept
{
    constexpr Text name = TypeName<Type>();
    constexpr bool has_short_name = (std::is_class_v<Type> || std::is_union_v<Type> || std::is_enum_v<Type>) &&
                                    std::is_same_v<Type, std::remove_cv_t<Type>>;
    constexpr std::size_t start = has_short_name ? detail::after_last_colons(name) : 0;
    return Text(name.data() + start, name.size() - start);
}

// ---------------------------------------------------------------------------------------------------------------------
// 4. Function types

namespace detail {

enum class Reference { None, Lvalue, Rvalue };

template <class Function>
struct Signature;

template <class ResultType, bool Const, bool Volatile, Reference Qualifier, bool Noexcept, bool Variadic,
          class... ParameterTypes>
struct SignatureFacts {
    using Result = ResultType;
    using Parameters = TypeList<ParameterTypes...>;
    using Plain = ResultType(ParameterTypes...);
    static constexpr bool IsConst = Const, IsVolatile = Volatile, IsNoexcept = Noexcept, IsVariadic = Variadic;
    static constexpr Reference RefQualifier = Qualifier;
    template <class Class>
    using Object = std::conditional_t<
        Const, std::conditional_t<Volatile, Class const volatile, Class const>, std::conditional_t<Volatile, Class volatile, Class>>;
};

#define INTROSPECTIVE_SIGNATURE_4(cv, is_const, is_volatile, ref, kind, noexcept_word, is_noexcept)                    \
    template <class ResultType, class... ParameterTypes>                                                               \
    struct Signature<ResultType(ParameterTypes...) cv ref noexcept_word>                                               \
        : SignatureFacts<ResultType, is_const, is_volatile, kind, is_noexcept, false, ParameterTypes...> {             \
    };                                                                                                                 \
    template <class ResultType, class... ParameterTypes>                                                               \
    struct Signature<ResultType(ParameterTypes..., ...) cv ref noexcept_word>                                          \
        : SignatureFacts<ResultType, is_const, is_volatile, kind, is_noexcept, true, ParameterTypes...> {              \
    };
#define INTROSPECTIVE_SIGNATURE_3(cv, is_const, is_volatile, ref, kind)                                                \
    INTROSPECTIVE_SIGNATURE_4(cv, is_const, is_volatile, ref, kind, , false)                                           \
    INTROSPECTIVE_SIGNATURE_4(cv, is_const, is_volatile, ref, kind, noexcept, true)
#define INTROSPECTIVE_SIGNATURE_2(cv, is_const, is_volatile)                                                           \
    INTROSPECTIVE_SIGNATURE_3(cv, is_const, is_volatile, , Reference::None)                                            \
    INTROSPECTIVE_SIGNATURE_3(cv, is_const, is_volatile, &, Reference::Lvalue)                                         \
    INTROSPECTIVE_SIGNATURE_3(cv, is_const, is_volatile, &&, Reference::Rvalue)
INTROSPECTIVE_SIGNATURE_2(, false, false)
INTROSPECTIVE_SIGNATURE_2(const, true, false)
INTROSPECTIVE_SIGNATURE_2(volatile, false, true)
INTROSPECTIVE_SIGNATURE_2(const volatile, true, true)
#undef INTROSPECTIVE_SIGNATURE_2
#undef INTROSPECTIVE_SIGNATURE_3
#undef INTROSPECTIVE_SIGNATURE_4

// What a pointer to a member, to a function or to a static variable points to.
template <class Pointer>
struct Pointee;
template <class Target>
struct Pointee<Target*> {
    using type = Target;
    using declaring_class = void;
    static constexpr bool is_static = true;
};
template <class Target, class Class>
struct Pointee<Target Class::*> {
    using type = Target;
    using declaring_class = Class;
    static constexpr bool is_static = false;
};

}  // namespace detail

// ---------------------------------------------------------------------------------------------------------------------
// 5. How members are declared
//
// Each macro writes two static functions into the class besides the member itself. `introspective_slot` counts: member
// number N takes an array of `limit - N` characters. For the argument {} the compiler prefers the shortest array, so a
// call of introspective_slot({}) in the text of the class finds the member that was declared last, and its result type
// contains the number. `introspective_info` takes an array of N characters and returns the description of member N. Its
// body is compiled when the class is complete. All of this follows from the text of the class alone, so the class is the
// same type in every source file.

enum class MemberKind { Function, Data, Template };
enum class MemberAccess { Public, Protected, Private };

template <class Type>
using IntrospectiveTypeOf = std::type_identity_t<Type>;

template <std::size_t Number>
struct IntrospectiveNumber {  // its size is the number, plus one because there is no size 0
    static constexpr std::size_t value = Number;
    char size[Number + 1];
};
struct IntrospectiveHere {  // its namespace lets the compiler find the function below
};
inline constexpr std::size_t IntrospectiveMaximumOf65535Members = 65536;

// Found by the first member of a class template, in which the names of the base classes are not visible.
IntrospectiveNumber<0> introspective_slot(char (&&)[IntrospectiveMaximumOf65535Members], IntrospectiveHere);

template <class Class>
struct IntrospectiveClassIs {
    using type = Class;
};
struct IntrospectiveNothing {
};

// Which class this is and which base classes it has. The second parameter list is filled by the user.
template <class Self, class... Bases>
struct IntrospectiveClass {
    using self = Self;
    using bases = TypeList<Bases...>;
};

// Remarks on a member: INTROSPECTIVE_NOTE(introspective::Doc<"opens the door">, introspective::As<"open">).
template <Literal Help>
struct Doc {
    static constexpr Text text = Help.text();
};
template <Literal Name>
struct As {
    static constexpr Text text = Name.text();
};
struct Offered {  // a private or protected member is given to scripts nevertheless
};
struct NotOffered {  // a public member is not given to scripts
};
struct Virtual {  // only needed in INTROSPECT with GCC, which cannot find it out there
};
struct Readonly {  // in INTROSPECT: scripts can read the variable, but not write it
};
struct Getter {  // in INTROSPECT: like FnDeclGetter
};
struct Setter {  // in INTROSPECT: like FnDeclSetter
};

template <class... Notes>
struct IntrospectiveNotes {
};

enum class IntrospectiveForm { Function, Getter, Setter, Template, Hidden, Readonly, Writeonly, Readwrite };

namespace detail {

constexpr bool has_word(std::string_view text, std::string_view word) noexcept
{
    for (std::size_t i = text.find(word); i != text.npos; i = text.find(word, i + 1)) {
        std::size_t const end = i + word.size();
        if ((i == 0 || !is_word(text[i - 1])) && (end == text.size() || !is_word(text[end])))
            return true;
    }
    return false;
}

template <class Class, class Function, bool Static>
struct Target;
template <class Class, class Function>
struct Target<Class, Function, true> {
    using type = Function*;
};
template <class Class, class Function>
struct Target<Class, Function, false> {
    using type = Function Class::*;
};

template <class Pointer>
struct ShadowFunction;
template <class Function, class Shadow>
struct ShadowFunction<Function Shadow::*> {
    using type = Function;
};

}  // namespace detail

// What a macro says about its member.
template <IntrospectiveForm FormOfMember, class Finder>
struct IntrospectiveRecord {
    static constexpr IntrospectiveForm Form = FormOfMember;
    using finder = Finder;
    char const* specifiers_and_name;
    char const* name;
};

template <IntrospectiveForm Form, class Finder>
constexpr IntrospectiveRecord<Form, Finder> introspective_record(char const* specifiers_and_name, char const* name,
                                                                 Finder) noexcept
{
    return {specifiers_and_name, name};
}

// Chooses one of several functions of the same name. Pointer is the type of a pointer to a function with the same
// signature in another class.
template <class Class, class Pointer, bool Static>
struct IntrospectiveChoice {
    using type = typename detail::Target<Class, typename detail::ShadowFunction<Pointer>::type, Static>::type;
    static constexpr type from(type pointer) noexcept { return pointer; }
};

constexpr bool introspective_has_word(char const* text, char const* word) noexcept
{
    return detail::has_word(text, word);
}

template <class Type>
constexpr bool IntrospectiveAssignable =
    !std::is_const_v<std::remove_reference_t<Type>> && !std::is_array_v<std::remove_reference_t<Type>>;

template <class Class>
struct IntrospectiveDescriptionOf;

// Has access to everything the macros declare, also in private sections.
struct IntrospectiveAccess {
    template <class Class>
        requires requires { typename Class::introspective_class; }
    static auto class_info() -> typename Class::introspective_class;

    template <class Class>
    static consteval std::size_t last_number() noexcept
    {
        return decltype(Class::introspective_slot({}, IntrospectiveHere()))::value;
    }

    template <class Class, std::size_t Number>
    static consteval bool has_number() noexcept
    {
        return requires { Class::introspective_info(std::declval<char(&&)[Number]>(), IntrospectiveHere()); };
    }

    template <class Class, std::size_t Number>
    static consteval auto record() noexcept
    {
        char array[Number]{};
        return Class::introspective_info(static_cast<char(&&)[Number]>(array), IntrospectiveHere());
    }

    template <class Class, std::size_t Number>
    static consteval auto notes() noexcept
    {
        if constexpr (requires { Class::introspective_note(std::declval<char(&&)[Number]>(), IntrospectiveHere()); })
            return decltype(Class::introspective_note(std::declval<char(&&)[Number]>(), IntrospectiveHere()))();
        else
            return IntrospectiveNotes<>();
    }
};

namespace detail {

// These two have no special access.
struct Stranger {
    template <class Class, std::size_t Number>
    static consteval bool sees() noexcept
    {
        return requires { Class::introspective_info(std::declval<char(&&)[Number]>(), IntrospectiveHere()); };
    }
};
template <class Class>
struct Heir : Class {
    template <std::size_t Number>
    static consteval bool sees() noexcept
    {
        return requires { Class::introspective_info(std::declval<char(&&)[Number]>(), IntrospectiveHere()); };
    }
};

template <class Class>
concept DeclaresItsMembers = requires {
    requires std::same_as<typename decltype(IntrospectiveAccess::class_info<Class>())::self, Class>;
};

}  // namespace detail

// The members of a class that are listed outside of it.
template <class Class, class... Items>
struct IntrospectiveDescription {
    using class_info = Class;
    using items = TypeList<Items...>;
};

#if !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnon-template-friend"  // it is intended that each class has a function of its own
#endif
template <class Class>
struct IntrospectiveDescriptionOf {
    friend constexpr auto introspective_description(IntrospectiveDescriptionOf);
};
#if !defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace detail {

template <class Class>
concept IsDescribed = requires { introspective_description(IntrospectiveDescriptionOf<Class>()); };

template <class Class, class Base>
constexpr bool is_real_base = std::is_base_of_v<Base, Class> && !std::is_same_v<Base, Class>;

template <class Class, class Base>
struct CheckBase {
    static_assert(is_real_base<Class, Base>, "introspective: a class that is named as a base class is none");
};

template <class ClassInfo>
struct CheckBases;
template <class Class, class... Bases>
struct CheckBases<IntrospectiveClass<Class, Bases...>> : CheckBase<Class, Bases>... {
};

}  // namespace detail

template <class ClassInfo, class... Items>
struct IntrospectiveDescribe {
    static_assert(!detail::DeclaresItsMembers<typename ClassInfo::self>,
                  "introspective: this class declares its members itself, a description from outside is not possible");
    friend constexpr auto introspective_description(IntrospectiveDescriptionOf<typename ClassInfo::self>)
    {
        return IntrospectiveDescription<ClassInfo, Items...>();
    }
    static constexpr bool value = sizeof(detail::CheckBases<ClassInfo>) > 0;
};

template <class Class, class...>
using IntrospectiveFirst = Class;

// One entry of INTROSPECT. Options is a list of a function type, if the function is overloaded, and of remarks.
template <Literal Name, auto Pointer, class... Options>
struct IntrospectiveItem {
};

namespace detail {
template <class... Options>
struct FunctionTypeIn {
    using type = IntrospectiveNothing;
};
template <class First, class... Rest>
struct FunctionTypeIn<First, Rest...>
    : std::conditional_t<std::is_function_v<First>, std::type_identity<First>, FunctionTypeIn<Rest...>> {
};
}  // namespace detail

// from(&Class::name) gives the pointer, for an overloaded function the one with the function type in the options.
template <class Class, class Function>
struct IntrospectivePointerOfType {  // a function type like `int() const` belongs to no static function
    static consteval auto from(Function Class::*pointer) noexcept { return pointer; }
};
template <class Class, class Function>
    requires requires { typename std::type_identity_t<Function*>; }
struct IntrospectivePointerOfType<Class, Function> {
    static consteval auto from(Function Class::*pointer) noexcept { return pointer; }
    static consteval auto from(Function* pointer) noexcept { return pointer; }
};
template <class Class>
struct IntrospectivePointerOfType<Class, IntrospectiveNothing> {  // not overloaded
    template <class Pointer>
    static consteval Pointer from(Pointer pointer) noexcept
    {
        return pointer;
    }
};
template <class Class, class... Options>
using IntrospectivePointerTo =
    IntrospectivePointerOfType<Class, typename detail::FunctionTypeIn<Options...>::type>;

// ---------------------------------------------------------------------------------------------------------------------
// 6. Members, lists of members, questions

struct PublicOnly {  // which members a question is about: this is the default
};
struct All {  // also private and protected members, and those of private base classes
};

template <class Class>
concept Introspected = detail::DeclaresItsMembers<Class> || detail::IsDescribed<Class>;

namespace detail {

// A member that was declared by one of the macros.
template <class Class, std::size_t Number>
struct InClass {
    using declaring_class = Class;
    static constexpr auto record = IntrospectiveAccess::record<Class, Number>();
    using finder = typename std::remove_cv_t<decltype(record)>::finder;
    using notes = decltype(IntrospectiveAccess::notes<Class, Number>());

    static constexpr Text name = record.name;
    static constexpr IntrospectiveForm form = record.Form;
    static constexpr bool says_virtual = has_word(record.specifiers_and_name, "virtual");

    static constexpr auto pointer() noexcept
    {
        constexpr auto result = finder()(IntrospectiveClassIs<Class>());
        static_assert(!std::is_same_v<decltype(result), IntrospectiveNothing const>,
                      "introspective: the function was not found in its class");
        return result;
    }

    static constexpr MemberAccess access = [] {
        if constexpr (Stranger::sees<Class, Number>()) {
            return MemberAccess::Public;
        } else if constexpr (!std::is_final_v<Class> && !std::is_union_v<Class>) {
            if constexpr (Heir<Class>::template sees<Number>())
                return MemberAccess::Protected;
            else
                return MemberAccess::Private;
        } else {
            return MemberAccess::Private;
        }
    }();
};

template <class Option, class... Options>
constexpr bool has_option = (std::is_same_v<Option, Options> || ...);

// A member that is listed in INTROSPECT.
template <class Class, class Item>
struct Outside;
template <class Class, Literal Name, auto Pointer, class... Options>
struct Outside<Class, IntrospectiveItem<Name, Pointer, Options...>> {
    using declaring_class = Class;
    using target = typename Pointee<decltype(Pointer)>::type;
    using notes = IntrospectiveNotes<Options...>;

    static constexpr Text name = Name.text();
    static constexpr IntrospectiveForm form =
        std::is_function_v<target>
            ? (has_option<Getter, Options...>   ? IntrospectiveForm::Getter
               : has_option<Setter, Options...> ? IntrospectiveForm::Setter
                                                : IntrospectiveForm::Function)
            : (has_option<Readonly, Options...> || !IntrospectiveAssignable<target> ? IntrospectiveForm::Readonly
                                                                                    : IntrospectiveForm::Readwrite);
    static constexpr bool says_virtual = has_option<Virtual, Options...>;
    static constexpr auto pointer() noexcept { return Pointer; }
    static constexpr MemberAccess access = MemberAccess::Public;
};

template <class Class, std::size_t First, std::size_t... Offsets>
auto in_class_members(std::index_sequence<Offsets...>) -> TypeList<InClass<Class, First + Offsets>...>;
template <class Class, class... Items>
auto outside_members(TypeList<Items...>) -> TypeList<Outside<Class, Items>...>;

// A class template inside of a reflective class goes on with the numbers of the enclosing class, so its own numbers do
// not begin with 1. They have no gaps, which allows a binary search.
template <class Class, std::size_t Last, std::size_t Low = 0, std::size_t High = Last>
consteval std::size_t first_number() noexcept
{
    if constexpr (High - Low == 1)
        return High;
    else if constexpr (IntrospectiveAccess::has_number<Class, (Low + High) / 2>())
        return first_number<Class, Last, Low, (Low + High) / 2>();
    else
        return first_number<Class, Last, (Low + High) / 2, High>();
}

template <class Class>
struct ClassFacts {
    using info = IntrospectiveClass<Class>;
    using own_members = TypeList<>;
};
template <class Class>
    requires DeclaresItsMembers<Class>
struct ClassFacts<Class> {
    using info = decltype(IntrospectiveAccess::class_info<Class>());
    static constexpr std::size_t last = IntrospectiveAccess::last_number<Class>();
    static constexpr std::size_t first = [] {
        if constexpr (last == 0)
            return 1;
        else if constexpr (IntrospectiveAccess::has_number<Class, 1>())
            return 1;
        else
            return first_number<Class, last>();
    }();
    using own_members = decltype(in_class_members<Class, first>(std::make_index_sequence<last + 1 - first>()));
};
template <class Class>
    requires(!DeclaresItsMembers<Class> && IsDescribed<Class>)
struct ClassFacts<Class> {
    using description = decltype(introspective_description(IntrospectiveDescriptionOf<Class>()));
    using info = typename description::class_info;
    using own_members = decltype(outside_members<Class>(typename description::items()));
};

// Paths from a class to its base classes, for example TypeList<Class, Base, BaseOfBase>.
template <class Type>
using PointerTo = Type*;
template <class Derived, class Base>
constexpr bool is_virtual_step = !requires(Base* base) { PointerTo<Derived>(base); };

template <class List, class Type>
constexpr bool contains = false;
template <class... Types, class Type>
constexpr bool contains<TypeList<Types...>, Type> = (std::is_same_v<Types, Type> || ...);

template <class PathList, class SeenVirtualBases>
struct WalkResult {
    using paths = PathList;
    using seen = SeenVirtualBases;
};

template <class Path, class Seen>
struct Walk;

template <class Path, class Bases, class Paths, class Seen>
struct WalkBases : WalkResult<Paths, Seen> {
};
template <class... Steps, class Base, class... Rest, class Paths, class... Seen>
struct WalkBases<TypeList<Steps...>, TypeList<Base, Rest...>, Paths, TypeList<Seen...>> {
    using derived = typename LastOf<TypeList<Steps...>>::type;
    using check = CheckBase<derived, Base>;
    static_assert(sizeof(check) > 0);
    static constexpr bool is_virtual = is_virtual_step<derived, Base>;
    using here = typename decltype([] {
        if constexpr (is_virtual && contains<TypeList<Seen...>, Base>)
            return std::type_identity<WalkResult<TypeList<>, TypeList<Seen...>>>();
        else if constexpr (is_virtual)
            return std::type_identity<Walk<TypeList<Steps..., Base>, TypeList<Seen..., Base>>>();
        else
            return std::type_identity<Walk<TypeList<Steps..., Base>, TypeList<Seen...>>>();
    }())::type;
    using rest = WalkBases<TypeList<Steps...>, TypeList<Rest...>, typename Joined<Paths, typename here::paths>::type,
                           typename here::seen>;
    using paths = typename rest::paths;
    using seen = typename rest::seen;
};
template <class Path, class Seen>
struct Walk : WalkBases<Path, typename ClassFacts<typename LastOf<Path>::type>::info::bases, TypeList<Path>, Seen> {
};

// The class itself and all base classes that are reached from it, each one once.
template <class Seen, class Paths>
struct LastOfEach {
    using type = Seen;
};
template <class... Seen, class Path, class... Rest>
struct LastOfEach<TypeList<Seen...>, TypeList<Path, Rest...>>
    : LastOfEach<std::conditional_t<contains<TypeList<Seen...>, typename LastOf<Path>::type>, TypeList<Seen...>,
                                    TypeList<Seen..., typename LastOf<Path>::type>>,
                 TypeList<Rest...>> {
};

template <class From, class To>
using CopyConst = std::conditional_t<
    std::is_const_v<From>, std::conditional_t<std::is_volatile_v<From>, To const volatile, To const>,
    std::conditional_t<std::is_volatile_v<From>, To volatile, To>>;

// Goes from an object to its base object. The conversion `Reference(object)` is allowed for private base classes, too.
template <class Path>
struct Steps;
template <class Last>
struct Steps<TypeList<Last>> {
    template <class Object>
    static constexpr Object& go(Object& object) noexcept
    {
        return object;
    }
};
template <class First, class Next, class... Rest>
struct Steps<TypeList<First, Next, Rest...>> {
    template <class Object>
    static constexpr auto& go(Object& object) noexcept
    {
        using Reference = CopyConst<Object, Next>&;
        return Steps<TypeList<Next, Rest...>>::go(Reference(object));
    }
};

template <class Derived>
struct HeirOfBase : Derived {
    template <class Base>
    static consteval bool converts_to() noexcept
    {
        return requires(HeirOfBase* object) { static_cast<Base*>(object); };
    }
};
template <class Derived, class Base>
consteval MemberAccess access_of_base() noexcept
{
    if constexpr (std::is_convertible_v<Derived*, Base*>)
        return MemberAccess::Public;
    else if constexpr (std::is_final_v<Derived>)
        return MemberAccess::Private;
    else
        return HeirOfBase<Derived>::template converts_to<Base>() ? MemberAccess::Protected : MemberAccess::Private;
}
constexpr MemberAccess stricter(MemberAccess left, MemberAccess right) noexcept { return left < right ? right : left; }

template <class Path>
constexpr MemberAccess access_of_path = MemberAccess::Public;
template <class Derived, class Base, class... Rest>
constexpr MemberAccess access_of_path<TypeList<Derived, Base, Rest...>> =
    stricter(access_of_base<Derived, Base>(), access_of_path<TypeList<Base, Rest...>>);

template <class Path, class Declared>
constexpr MemberAccess access_of_member = stricter(access_of_path<Path>, Declared::access);

// A member function pointer to a virtual function is no constant in a comparison for Clang. GCC compares the positions
// in the table of virtual functions, which shows that a function overrides one of a base class.
template <auto Pointer>
concept Comparable = requires { typename std::bool_constant<(Pointer == Pointer)>; };

template <class Common, auto First, auto Second>
constexpr bool same_position = static_cast<Common>(First) == static_cast<Common>(Second);

template <class First, class Second>
constexpr bool same_parameters =
    std::is_same_v<typename First::Parameters, typename Second::Parameters> && First::IsConst == Second::IsConst &&
    First::IsVolatile == Second::IsVolatile && First::RefQualifier == Second::RefQualifier;

template <class Declared, class Bases>
struct OverridesVirtual {
    static constexpr bool value = false;
};

template <class Declared>
consteval bool is_virtual() noexcept
{
    using pointer = decltype(Declared::pointer());
    if constexpr (!std::is_member_function_pointer_v<pointer>)
        return false;
    else if constexpr (!std::is_polymorphic_v<typename Declared::declaring_class>)
        return false;
    else if constexpr (Declared::says_virtual || !Comparable<Declared::pointer()>)
        return true;
    else
        return OverridesVirtual<Declared, typename ClassFacts<typename Declared::declaring_class>::info::bases>::value;
}

template <class Declared, class Base, class OwnMembersOfBase>
struct OverridesOneOf;
template <class Declared, class Base, class... OwnMembersOfBase>
struct OverridesOneOf<Declared, Base, TypeList<OwnMembersOfBase...>> {
    using class_type = typename Declared::declaring_class;
    using function = typename Pointee<decltype(Declared::pointer())>::type;

    template <class Other>
    static consteval bool overrides() noexcept
    {
        if constexpr (Other::name != Declared::name || Other::form == IntrospectiveForm::Template) {
            return false;
        } else if constexpr (std::is_member_function_pointer_v<decltype(Other::pointer())>) {
            using other_function = typename Pointee<decltype(Other::pointer())>::type;
            return same_parameters<Signature<function>, Signature<other_function>> && is_virtual<Other>();
        } else {
            return false;
        }
    }

    static consteval bool has_same_position() noexcept
    {
        if constexpr (requires { typename Declared::finder; }) {
            constexpr auto found = typename Declared::finder()(IntrospectiveClassIs<Base>());
            if constexpr (std::is_member_function_pointer_v<std::remove_const_t<decltype(found)>>) {
                using function_of_base = typename Pointee<std::remove_const_t<decltype(found)>>::type;
                using common = function_of_base class_type::*;  // the function in the derived class may add noexcept
                if constexpr (requires {
                                  static_cast<common>(found);
                                  static_cast<common>(Declared::pointer());
                              })
                    return same_position<common, found, Declared::pointer()>;
            }
        }
        return false;
    }

    static constexpr bool value = [] {
        for (bool const one : std::initializer_list<bool>{false, overrides<OwnMembersOfBase>()...})
            if (one)
                return true;
        return has_same_position();
    }();
};
template <class Declared, class... Bases>
struct OverridesVirtual<Declared, TypeList<Bases...>> {
    static constexpr bool value =
        ((OverridesOneOf<Declared, Bases, typename ClassFacts<Bases>::own_members>::value ||
          OverridesVirtual<Declared, typename ClassFacts<Bases>::info::bases>::value) ||
         ...);
};

template <class Notes, template <Literal> class Wanted>
struct NoteOf {
    static constexpr Text text{};
    static constexpr bool exists = false;
};
template <Literal Value, class... Rest, template <Literal> class Wanted>
struct NoteOf<IntrospectiveNotes<Wanted<Value>, Rest...>, Wanted> {
    static constexpr Text text = Wanted<Value>::text;
    static constexpr bool exists = true;
};
template <class First, class... Rest, template <Literal> class Wanted>
struct NoteOf<IntrospectiveNotes<First, Rest...>, Wanted> : NoteOf<IntrospectiveNotes<Rest...>, Wanted> {
};

template <class Notes, class Wanted>
constexpr bool has_note = false;
template <class... Notes, class Wanted>
constexpr bool has_note<IntrospectiveNotes<Notes...>, Wanted> = (std::is_same_v<Notes, Wanted> || ...);

struct NoFacts {
    using Pointer = void;
    using Type = void;
    using Result = void;
    using Parameters = TypeList<>;
    static constexpr bool IsStatic = false, IsConst = false, IsNoexcept = false, IsVariadic = false;
    static constexpr Reference RefQualifier = Reference::None;
};
template <class PointerType, class Function>
struct FunctionFacts : Signature<Function> {
    using Pointer = PointerType;
    using Type = Function;
    static constexpr bool IsStatic = !std::is_member_function_pointer_v<PointerType>;
};
template <class PointerType, class DataType, bool Static>
struct DataFacts : NoFacts {
    using Pointer = PointerType;
    using Type = DataType;
    using Result = DataType;
    static constexpr bool IsStatic = Static;
    static constexpr bool IsConst = std::is_const_v<std::remove_reference_t<DataType>>;
};

template <class Declared>
consteval auto facts_of() noexcept
{
    if constexpr (Declared::form == IntrospectiveForm::Template) {
        return std::type_identity<NoFacts>();
    } else {
        using pointer = decltype(Declared::pointer());
        if constexpr (std::is_pointer_v<pointer> || std::is_member_pointer_v<pointer>) {
            using type = typename Pointee<pointer>::type;
            if constexpr (std::is_function_v<type>)
                return std::type_identity<FunctionFacts<pointer, type>>();
            else
                return std::type_identity<DataFacts<pointer, type, std::is_pointer_v<pointer>>>();
        } else {  // a reference or a bit-field: no pointer to it exists, there is a function that reads and writes it
            using type = decltype(pointer()(std::declval<typename Declared::declaring_class&>()));
            return std::type_identity<DataFacts<void, type, false>>();
        }
    }
}

}  // namespace detail

// The description of one member. Everything in it is static: `member.Name` or `decltype(member)::Name`.
//
// ClassType is the class that was asked. PathType leads from it to the class that declares the member.
template <class ClassType, class PathType, class Declared>
struct Member : decltype(detail::facts_of<Declared>())::type {
private:
    using Facts = typename decltype(detail::facts_of<Declared>())::type;
    static constexpr IntrospectiveForm Form = Declared::form;
    using Notes = typename Declared::notes;

public:
    // Inherited: Pointer, Type (of the function or variable), Result (of the function; for data the type), Parameters (a
    // TypeList), IsStatic, IsConst, IsNoexcept, IsVariadic.
    using Class = ClassType;
    using DeclaringClass = typename Declared::declaring_class;
    using Path = PathType;

    static constexpr Text Name = Declared::name;
    static constexpr Text ScriptName =
        detail::NoteOf<Notes, As>::exists ? detail::NoteOf<Notes, As>::text : Declared::name;
    static constexpr Text Help = detail::NoteOf<Notes, Doc>::text;

    static constexpr MemberKind Kind = Form == IntrospectiveForm::Template ? MemberKind::Template
                                       : Form <= IntrospectiveForm::Setter ? MemberKind::Function
                                                                           : MemberKind::Data;
    static constexpr MemberAccess Access = detail::access_of_member<PathType, Declared>;
    static constexpr std::size_t Arity = Facts::Parameters::Len;
    static constexpr bool IsVirtual = [] {
        if constexpr (Form == IntrospectiveForm::Template)
            return false;
        else
            return detail::is_virtual<Declared>();
    }();

    // For scripts: is the variable or property readable and writable?
    static constexpr bool IsReadable = Form == IntrospectiveForm::Getter || Form == IntrospectiveForm::Readonly ||
                                       Form == IntrospectiveForm::Readwrite;
    static constexpr bool IsWritable = Form == IntrospectiveForm::Setter || Form == IntrospectiveForm::Writeonly ||
                                       Form == IntrospectiveForm::Readwrite;
    static constexpr bool IsOffered = (Access == MemberAccess::Public && !detail::has_note<Notes, NotOffered>) ||
                                      detail::has_note<Notes, Offered>;

    // The usual pointer of C++: to a function, to a member, or the address of a static variable. For a template the
    // arguments of the template are given: Stencilled<int, 3>().
    template <class...>
    static constexpr auto Stencilled() noexcept
        requires(Form != IntrospectiveForm::Template)
    {
        static_assert(!std::is_void_v<typename Facts::Pointer>,
                      "introspective: C++ has no pointers to references and bit-fields, use get() and set()");
        if constexpr (!std::is_void_v<typename Facts::Pointer>)
            return Declared::pointer();
    }

#define INTROSPECTIVE_STENCILLED(parameters, condition, ...)                                                           \
    template <parameters>                                                                                              \
    static constexpr auto Stencilled() noexcept                                                                        \
        requires(Form == IntrospectiveForm::Template && (condition))                                                   \
    {                                                                                                                  \
        return typename Declared::finder()(IntrospectiveClassIs<DeclaringClass>(), __VA_ARGS__);                       \
    }
#define INTROSPECTIVE_AND ,
    INTROSPECTIVE_STENCILLED(class... Types, true, TypeList<Types...>(), ValueList<>(), TypeList<>(), ValueList<>())
    INTROSPECTIVE_STENCILLED(auto... Values, sizeof...(Values) > 0, TypeList<>(), ValueList<Values...>(), TypeList<>(),
                             ValueList<>())
    INTROSPECTIVE_STENCILLED(class First INTROSPECTIVE_AND auto Second INTROSPECTIVE_AND auto... Values, true,
                             TypeList<First>(), ValueList<Second, Values...>(), TypeList<>(), ValueList<>())
    INTROSPECTIVE_STENCILLED(auto First INTROSPECTIVE_AND class Second INTROSPECTIVE_AND class... Types, true,
                             TypeList<>(), ValueList<First>(), TypeList<Second, Types...>(), ValueList<>())
    INTROSPECTIVE_STENCILLED(class First INTROSPECTIVE_AND class Second INTROSPECTIVE_AND auto Third INTROSPECTIVE_AND
                                 auto... Values,
                             true, TypeList<First, Second>(), ValueList<Third, Values...>(), TypeList<>(), ValueList<>())
    INTROSPECTIVE_STENCILLED(class First INTROSPECTIVE_AND auto Second INTROSPECTIVE_AND class Third INTROSPECTIVE_AND
                                 class... Types,
                             true, TypeList<First>(), ValueList<Second>(), TypeList<Third, Types...>(), ValueList<>())
    INTROSPECTIVE_STENCILLED(auto First INTROSPECTIVE_AND auto Second INTROSPECTIVE_AND class Third INTROSPECTIVE_AND
                                 class... Types,
                             true, TypeList<>(), ValueList<First, Second>(), TypeList<Third, Types...>(), ValueList<>())
    INTROSPECTIVE_STENCILLED(auto First INTROSPECTIVE_AND class Second INTROSPECTIVE_AND auto Third INTROSPECTIVE_AND
                                 auto... Values,
                             true, TypeList<>(), ValueList<First>(), TypeList<Second>(), ValueList<Third, Values...>())
#undef INTROSPECTIVE_AND
#undef INTROSPECTIVE_STENCILLED

    // The part of an object that declares the member. Works for objects of classes derived from Class, too.
    template <class Object>
    static constexpr auto& base_of(Object& object) noexcept
    {
        return detail::Steps<PathType>::go(static_cast<detail::CopyConst<Object, ClassType>&>(object));
    }

    // Reads a variable: a reference to it, for a bit-field its value. Static variables need no object.
    template <class Object>
    static constexpr decltype(auto) get(Object&& object) noexcept
        requires(Kind == MemberKind::Data && !Facts::IsStatic)
    {
        if constexpr (std::is_void_v<typename Facts::Pointer>)
            return Declared::pointer()(base_of(object));
        else if constexpr (std::is_lvalue_reference_v<Object>)
            return base_of(object).*Declared::pointer();
        else
            return std::move(base_of(object).*Declared::pointer());
    }
    template <class... Object>
    static constexpr decltype(auto) get(Object&&...) noexcept
        requires(Kind == MemberKind::Data && Facts::IsStatic && sizeof...(Object) <= 1)
    {
        return *Declared::pointer();
    }

    // Writes a variable.
    template <class Object, class Value>
    static constexpr void set(Object& object, Value&& value)
        requires(Kind == MemberKind::Data && !Facts::IsStatic)
    {
        if constexpr (std::is_void_v<typename Facts::Pointer>)
            Declared::pointer()(base_of(object), std::forward<Value>(value));
        else
            base_of(object).*Declared::pointer() = std::forward<Value>(value);
    }
    template <class Value>
    static constexpr void set(Value&& value)
        requires(Kind == MemberKind::Data && Facts::IsStatic)
    {
        *Declared::pointer() = std::forward<Value>(value);
    }

    // Calls a function that is no template: call(object, arguments...), for a static function call(arguments...).
    template <class Object, class... Arguments>
    static constexpr decltype(auto) call(Object&& object, Arguments&&... arguments)
        requires(Kind == MemberKind::Function && !Facts::IsStatic)
    {
        if constexpr (Facts::RefQualifier == detail::Reference::Rvalue)
            return (std::move(base_of(object)).*Declared::pointer())(std::forward<Arguments>(arguments)...);
        else
            return (base_of(object).*Declared::pointer())(std::forward<Arguments>(arguments)...);
    }
    template <class... Arguments>
    static constexpr decltype(auto) call(Arguments&&... arguments)
        requires(Kind == MemberKind::Function && Facts::IsStatic)
    {
        return (*Declared::pointer())(std::forward<Arguments>(arguments)...);
    }
};

// A list of descriptions. Len is their number, At<i> the type of one.
template <class... Members>
struct MemberList {
    static constexpr std::size_t Len = sizeof...(Members);
    template <std::size_t Index>
    using At = detail::element_of<Index, TypeList<Members...>>;
};

namespace detail {

template <class List>
struct AsMemberList;
template <class... Members>
struct AsMemberList<TypeList<Members...>> {
    using type = MemberList<Members...>;
};

struct KeepPublic {
    template <class Type>
    static constexpr bool check = false;
};
template <class Class, class Path, class Declared>
constexpr bool KeepPublic::check<Member<Class, Path, Declared>> = access_of_member<Path, Declared> == MemberAccess::Public;

template <class Class, class Path, class... Declared>
auto with_path(TypeList<Declared...>) -> TypeList<Member<Class, Path, Declared>...>;
template <class Class, class... Paths>
auto with_paths(TypeList<Paths...>) -> typename Joined<decltype(with_path<Class, Paths>(
    typename ClassFacts<typename LastOf<Paths>::type>::own_members()))...>::type;

template <class Class>
using every_member = decltype(with_paths<Class>(typename Walk<TypeList<Class>, TypeList<>>::paths()));

template <class Class, class Filter>
struct MembersOf {
    static_assert(std::is_same_v<Filter, PublicOnly> || std::is_same_v<Filter, All>,
                  "introspective: the choice of members is introspective::PublicOnly or introspective::All");
    static_assert(Complete<Class>, "introspective: the class is not complete here, so its members are not known yet");
    static constexpr auto find() noexcept
    {
        if constexpr (Complete<Class>) {
            constexpr bool is_reflective = Introspected<Class>;  // the messages for a concept would be longer
            static_assert(is_reflective,
                          "introspective: this class is not reflective: derive it from introspective::Introspective<...>, "
                          "write INTROSPECTIVE_CLASS(...) into it, or list its members with INTROSPECT(...)");
            if constexpr (std::is_same_v<Filter, All>)
                return typename AsMemberList<every_member<Class>>::type();
            else
                return typename AsMemberList<typename Filtered<every_member<Class>, KeepPublic>::type>::type();
        } else {
            return MemberList<>();
        }
    }
    using type = decltype(find());
};

template <class Class, std::size_t Index, std::size_t NumberOfMembers>
struct MemberWithIndex {
    static_assert(Index < NumberOfMembers, "introspective: the class has no member with this index");
    static constexpr bool exists = Index < NumberOfMembers;
};
template <class Class, Literal Name, bool Exists>
struct MemberWithName {
    static_assert(Exists, "introspective: the class has no member with this name (and type)");
    static constexpr bool exists = Exists;
};

template <class... Options>
struct FilterIn {
    using type = PublicOnly;
};
template <class... Rest>
struct FilterIn<All, Rest...> {
    using type = All;
};
template <class First, class... Rest>
struct FilterIn<First, Rest...> : FilterIn<Rest...> {
};

template <class Type>
constexpr bool is_filter = std::is_same_v<Type, All> || std::is_same_v<Type, PublicOnly>;

// Has the member the type that was asked for? A function type may leave out noexcept.
template <class Member, class Wanted>
constexpr bool has_type = is_filter<Wanted> || std::is_same_v<typename Member::Type, Wanted> ||
                          std::is_same_v<typename Member::Pointer, Wanted>;
template <class Member, class Wanted>
    requires std::is_function_v<Wanted> && std::is_function_v<typename Member::Type>
constexpr bool has_type<Member, Wanted> =
    std::is_same_v<typename Member::Type, Wanted> ||
    (!Signature<Wanted>::IsNoexcept && std::is_same_v<typename Signature<Wanted>::Result, typename Member::Result> &&
     Signature<Wanted>::IsVariadic == Member::IsVariadic && same_parameters<Signature<Wanted>, Signature<typename Member::Type>>);

template <class Class, class Path, class Declared>
constexpr Text name_of(std::type_identity<Member<Class, Path, Declared>>) noexcept
{
    return Declared::name;
}

template <class List, Literal Name>
struct SameName;
template <class... Members, Literal Name>
struct SameName<MemberList<Members...>, Name> {  // looks at the names alone, which is fast
    static constexpr std::array<Text, sizeof...(Members)> names{name_of(std::type_identity<Members>())...};
    static constexpr std::size_t count = [] {
        std::size_t result = 0;
        for (Text const name : names)
            result += name == Name.text();
        return result;
    }();
    static constexpr std::array<std::size_t, count> positions = [] {
        std::array<std::size_t, count> result{};
        std::size_t used = 0;
        for (std::size_t i = 0; i < names.size(); ++i)
            if (names[i] == Name.text())
                result[used++] = i;
        return result;
    }();
    template <std::size_t... Indexes>
    static auto pick(std::index_sequence<Indexes...>)
        -> TypeList<element_of<positions[Indexes], TypeList<Members...>>...>;
    using type = decltype(pick(std::make_index_sequence<count>()));
};

template <class... Options>
struct KeepOfType {
    template <class Type>
    static constexpr bool check = (has_type<Type, Options> && ...);
};

template <class Class, Literal Name, class... Options>
using members_with_name = typename Filtered<
    typename SameName<typename MembersOf<std::remove_cv_t<Class>, typename FilterIn<Options...>::type>::type, Name>::type,
    KeepOfType<Options...>>::type;

}  // namespace detail

// The questions. Filter is PublicOnly or All. Options are, in any order, a filter and the type of the member, for example
// `void(int) const` for a function or `double` for a variable.

// All members: those of the class in the order of their declaration, then those of the base classes.
template <class Class, class Filter = PublicOnly>
constexpr auto members() noexcept
{
    return typename detail::MembersOf<std::remove_cv_t<Class>, Filter>::type();
}

template <class Class, class Filter = PublicOnly>
inline constexpr std::size_t count = decltype(members<Class, Filter>())::Len;

template <class Class, std::size_t Index, class Filter = PublicOnly>
constexpr auto member_at() noexcept
{
    if constexpr (detail::MemberWithIndex<Class, Index, count<Class, Filter>>::exists)
        return typename decltype(members<Class, Filter>())::template At<Index>();
}

template <class Class, Literal Name, class... Options>
inline constexpr bool has_member = detail::members_with_name<Class, Name, Options...>::Len > 0;

// All members with this name.
template <class Class, Literal Name, class... Options>
constexpr auto members_named() noexcept
{
    return typename detail::AsMemberList<detail::members_with_name<Class, Name, Options...>>::type();
}

// The first member with this name.
template <class Class, Literal Name, class... Options>
constexpr auto member_named() noexcept
{
    if constexpr (detail::MemberWithName<Class, Name, has_member<Class, Name, Options...>>::exists)
        return detail::element_of<0, detail::members_with_name<Class, Name, Options...>>();
}

// The class itself and then its base classes as a TypeList. Each class is there once, also one that is not reflective.
template <class Class>
using ClassAndBases = typename detail::LastOfEach<
    TypeList<>, typename detail::Walk<TypeList<std::remove_cv_t<Class>>, TypeList<>>::paths>::type;

// What a script language has to know about a class while the program runs, if its variables have no C++ type. A script
// object holds a `void*` together with the address of RuntimeClassOf<Class>, which is different for each class.
struct RuntimeClass {
    Text Name;
    // The address of the part of the object that belongs to the wanted class: the class itself or a base class. Null if
    // the wanted class is none of these, or if the way to it is private or ambiguous.
    void* (*ToBase)(void* object, RuntimeClass const* wanted) noexcept;
    void (*Destroy)(void* object) noexcept;         // delete
    std::shared_ptr<void> (*Share)(void* object);   // from now on the object belongs to a std::shared_ptr
    bool HasVirtualDestructor;
};

namespace detail {
template <class Class>
struct RuntimeClassMaker {
    static RuntimeClass const value;

    template <class Base>
    static constexpr void look_at(void* object, RuntimeClass const* wanted, void*& result) noexcept
    {
        if constexpr (Introspected<Base> && std::is_convertible_v<Class*, Base*>)
            if (wanted == &RuntimeClassMaker<Base>::value)
                result = static_cast<Base*>(static_cast<Class*>(object));
    }
    template <class... Classes>
    static void* find(void* object, RuntimeClass const* wanted, TypeList<Classes...>) noexcept
    {
        void* result = nullptr;
        (void)std::initializer_list<int>{(look_at<Classes>(object, wanted, result), 0)...};
        return result;
    }
    static void* to_base(void* object, RuntimeClass const* wanted) noexcept
    {
        return find(object, wanted, ClassAndBases<Class>());
    }
    static constexpr bool can_destroy =
        std::is_destructible_v<Class> && (!std::is_abstract_v<Class> || std::has_virtual_destructor_v<Class>);

// The object belongs to exactly this class, or the destructor is virtual, so a warning would be wrong.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdelete-non-virtual-dtor"
    static void destroy(void* object) noexcept
    {
        if constexpr (can_destroy)
            delete static_cast<Class*>(object);
    }
#pragma GCC diagnostic pop
    static std::shared_ptr<void> share(void* object)
    {
        if constexpr (can_destroy)
            return std::shared_ptr<Class>(static_cast<Class*>(object), [](Class* pointer) noexcept { destroy(pointer); });
        else
            return {};
    }
};
template <class Class>
constinit inline RuntimeClass const RuntimeClassMaker<Class>::value{ShortTypeName<Class>(), &to_base, &destroy, &share,
                                                                    std::has_virtual_destructor_v<Class>};
}  // namespace detail

template <class Class>
inline constexpr RuntimeClass const& RuntimeClassOf = detail::RuntimeClassMaker<Class>::value;

// Calls function(member) for each member.
template <class... Members, class Function>
constexpr void for_each(MemberList<Members...>, Function&& function)
{
    (void)std::initializer_list<int>{0, (static_cast<void>(function(Members())), 0)...};
}
template <class Class, class Filter = PublicOnly, class Function>
constexpr void for_each(Function&& function)
{
    for_each(members<Class, Filter>(), function);
}

// Settings of a class. They are accepted, but nothing depends on them: number and distance of members are not limited.
template <class Class>
struct IntrospectiveSettings {
    static constexpr int MemberLimit = 60;
    static constexpr int MaximumSeekReach = 35;
};

// ---------------------------------------------------------------------------------------------------------------------
// The base class

// Arguments for the constructor of a base class: Introspective(introspective::Construct(1, 2), introspective::Construct()).
template <class... Arguments>
struct Construction {
    std::tuple<Arguments&&...> arguments;
};
template <class... Arguments>
constexpr Construction<Arguments...> Construct(Arguments&&... arguments) noexcept
{
    return {std::tuple<Arguments&&...>(std::forward<Arguments>(arguments)...)};
}

namespace detail {

template <class Type>
constexpr bool is_construction = false;
template <class... Arguments>
constexpr bool is_construction<Construction<Arguments...>> = true;

template <class Argument>
constexpr auto as_construction(Argument&& argument) noexcept
{
    if constexpr (is_construction<std::remove_cvref_t<Argument>>)
        return std::move(argument);
    else
        return Construct(std::forward<Argument>(argument));
}

// Constructs a base class in its place from the arguments, so that it need not be movable.
template <class Base>
struct Constructed : Base {
    Constructed() = default;
    template <class... Arguments>
    constexpr explicit Constructed(Construction<Arguments...> construction)
        : Constructed(std::move(construction.arguments), std::index_sequence_for<Arguments...>())
    {
    }

private:
    template <class... Arguments, std::size_t... Indexes>
    constexpr Constructed(std::tuple<Arguments...>&& arguments, std::index_sequence<Indexes...>)
        : Base(std::get<Indexes>(std::move(arguments))...)
    {
    }
};

}  // namespace detail

// The base class of a reflective class: struct Dog : introspective::Introspective<Dog, Animal> { ... };
template <class Self, class... Bases>
class Introspective : public detail::Constructed<Bases>... {
public:
    using introspective_class = IntrospectiveClass<Self, Bases...>;
    static IntrospectiveNumber<0> introspective_slot(char (&&)[IntrospectiveMaximumOf65535Members], IntrospectiveHere);
    static void introspective_note(IntrospectiveNothing);

    Introspective() = default;

    // One base class: the arguments go to its constructor.
    template <class... Arguments>
        requires(sizeof...(Bases) == 1 && sizeof...(Arguments) > 0 &&
                 !(sizeof...(Arguments) == 1 &&
                   ((detail::is_construction<std::remove_cvref_t<Arguments>> ||
                     std::is_base_of_v<Introspective, std::remove_cvref_t<Arguments>>) && ...)))
    constexpr explicit Introspective(Arguments&&... arguments)
        : detail::Constructed<Bases>(Construct(std::forward<Arguments>(arguments)...))...
    {
    }

    // Several base classes: one argument for each, an object of the class or Construct(arguments...).
    template <class... Arguments>
        requires(sizeof...(Bases) == sizeof...(Arguments) && sizeof...(Bases) > 0 &&
                 (sizeof...(Bases) > 1 || (detail::is_construction<std::remove_cvref_t<Arguments>> && ...)))
    constexpr explicit Introspective(Arguments&&... arguments)
        : detail::Constructed<Bases>(detail::as_construction(std::forward<Arguments>(arguments)))...
    {
    }

    // Only for `operator== = default` and `operator<=> = default` in the derived class. A class without an operator of its
    // own does not become comparable.
    template <std::same_as<Introspective> Same>
        requires(std::equality_comparable<Bases> && ...)
    friend constexpr bool operator==(Same const& left, Same const& right)
    {
        return ((static_cast<Bases const&>(left) == static_cast<Bases const&>(right)) && ...);
    }
    template <std::same_as<Introspective> Same>
        requires(std::three_way_comparable<Bases> && ...)
    friend constexpr auto operator<=>(Same const& left, Same const& right)
    {
        std::common_comparison_category_t<std::strong_ordering, std::compare_three_way_result_t<Bases>...> result =
            std::strong_ordering::equal;
        (void)((result = static_cast<Bases const&>(left) <=> static_cast<Bases const&>(right), result == 0) && ...);
        return result;
    }

    template <class Filter = PublicOnly>
    static constexpr std::size_t GetReflectiveMemberCount() noexcept
    {
        return count<Self, Filter>;
    }
    template <class Filter = PublicOnly>
    static constexpr auto GetMembers() noexcept
    {
        return members<Self, Filter>();
    }
    template <std::size_t Index, class Filter = PublicOnly>
    static constexpr auto GetMemberByIndex() noexcept
    {
        return member_at<Self, Index, Filter>();
    }
    template <Literal Name, class... Options>
    static constexpr auto GetMemberByName() noexcept
    {
        return member_named<Self, Name, Options...>();
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// 7. Functions for scripts
//
// `Sig` is the type of function that the script language calls, for example int (*)(lua_State *). A binding describes
// once, in a specialisation of ArgsMarshalling<Sig>, how values travel:
//
//     template <bool isStatic, typename... Args> static bool PrepareExtraction(ctx...);  // may the call take place?
//     template <bool isStatic, typename Arg> static auto FromEmbedded(ctx..., std::size_t where);
//     template <typename R> static Ret ToEmbedded(ctx..., R value);
//     static Ret ToEmbedded(ctx...);                                                    // the function returned nothing
//     static Ret FailExtracted(ctx...);                                                 // the call was refused
//
// and, if wanted:
//
//     static Ret FailExtracted(ctx..., introspective::Refusal const&);   // instead of the one above
//     static Ret HandleException(ctx..., std::exception_ptr);
//     static Ret Finish(ctx..., Ret result);                             // the last step, all C++ objects are gone
//     template <typename Arg> static constexpr introspective::Text NameOfType();  // for the texts in Refusal
//     template <typename Class> static constexpr introspective::Text NameOfConstructor();

template <class Sig>
struct ArgsMarshalling;

// Why no function was called: the name, and the forms that exist, for example "step(number)" and "step()".
struct Refusal {
    Text Name;
    bool IsStatic;
    std::size_t FormCount;
    Text const* Forms;
};

// One function that a script can call.
template <class Sig>
struct MarshalledFn {
    Text Name;         // step      target      target=
    Text ArityString;  // (_)                   (_)
    Text ErasedSig;    // step(_)   target      target=(_)
    bool IsStatic;     // no object is needed
    Sig Fn;
};

// All functions with one name in one.
template <class Sig>
struct DispatchedFn {
    Text Name;
    bool IsProperty;  // reads or writes a property: Name is `target` or `target=`
    bool IsStatic;    // none of the forms needs an object
    Sig Fn;
    std::size_t FormCount;
    Text const* Forms;
};

namespace detail {

enum class Role { Call, Read, Write };

template <class Type>
constexpr bool is_small =
    std::is_arithmetic_v<Type> || std::is_enum_v<Type> || std::is_pointer_v<Type> || std::is_member_pointer_v<Type>;

// How the value of a variable is given to a script: numbers and pointers as a copy, everything else as a reference.
template <class Type>
using ReadResult = std::conditional_t<is_small<std::remove_cvref_t<Type>>, std::remove_cvref_t<Type>,
                                      std::remove_reference_t<Type> const&>;

template <class Pointer, class Class, class Function>
struct FunctionArguments;
template <class Pointer, class Class, class Result, class... Parameters>
struct FunctionArguments<Pointer, Class, Result(Parameters...)> {
    using type = TypeList<Parameters...>;
};
template <class Target, class OfClass, class Class, class Result, class... Parameters>
struct FunctionArguments<Target OfClass::*, Class, Result(Parameters...)> {
    using type = TypeList<typename Signature<Target>::template Object<Class>&, Parameters...>;
};

// A call of a function through its pointer.
template <class Class, class Base, auto Pointer>
struct PointerCall {
    using target = typename Pointee<decltype(Pointer)>::type;
    using Result = typename Signature<target>::Result;
    using Arguments = typename FunctionArguments<decltype(Pointer), Class, typename Signature<target>::Plain>::type;
    static constexpr bool is_static = std::is_pointer_v<decltype(Pointer)>;

    template <class Object, class... Rest>
        requires(!is_static)
    static constexpr Result run(Object&& object, Rest&&... rest)
    {
        return (Base::base_of(object).*Pointer)(std::forward<Rest>(rest)...);
    }
    template <class... All>
        requires is_static
    static constexpr Result run(All&&... all)
    {
        return Pointer(std::forward<All>(all)...);
    }
};

// Changing: a variable is read as a reference through which it can be changed.
template <class Member, Role Use, bool Changing = false>
struct Operation;
template <class Class, class Path, class Declared, Role Use>
    requires(Member<Class, Path, Declared>::Kind == MemberKind::Function)
struct Operation<Member<Class, Path, Declared>, Use>
    : PointerCall<Class, Member<Class, Path, Declared>, Declared::pointer()> {
    static constexpr Text name = Member<Class, Path, Declared>::ScriptName;
    static constexpr Role role = Use;
    static_assert(Use != Role::Read || (Member<Class, Path, Declared>::Arity == 0 &&
                                        !std::is_void_v<typename Member<Class, Path, Declared>::Result>),
                  "introspective: FnDeclGetter needs a function without parameters that returns a value");
    static_assert(Use != Role::Write || Member<Class, Path, Declared>::Arity == 1,
                  "introspective: FnDeclSetter needs a function with one parameter");
};

template <class Class, bool Static, bool Const>
using ObjectAndMore = std::conditional_t<Static, TypeList<>, TypeList<std::conditional_t<Const, Class const, Class>&>>;

template <class Class, class Path, class Declared, bool Changing>
    requires(Member<Class, Path, Declared>::Kind == MemberKind::Data)
struct Operation<Member<Class, Path, Declared>, Role::Read, Changing> {
    using member = Member<Class, Path, Declared>;
    static constexpr Text name = member::ScriptName;
    static constexpr Role role = Role::Read;
    static constexpr bool is_static = member::IsStatic;
    using Result = std::conditional_t<Changing, std::remove_reference_t<typename member::Type>&,
                                      ReadResult<typename member::Type>>;
    using Arguments = ObjectAndMore<Class, is_static, !Changing>;

    template <class... Object>
    static constexpr Result run(Object&&... object)
    {
        return static_cast<Result>(member::get(object...));
    }
};
template <class Class, class Path, class Declared>
    requires(Member<Class, Path, Declared>::Kind == MemberKind::Data)
struct Operation<Member<Class, Path, Declared>, Role::Write> {
    using member = Member<Class, Path, Declared>;
    using value = std::remove_cvref_t<typename member::Type>;
    static constexpr Text name = member::ScriptName;
    static constexpr Role role = Role::Write;
    static constexpr bool is_static = member::IsStatic;
    using Result = ReadResult<typename member::Type>;
    using Arguments = typename Joined<ObjectAndMore<Class, is_static, false>, TypeList<value>>::type;

    template <class NewValue>
    static constexpr Result run(auto&& object, NewValue&& new_value)
        requires(!is_static)
    {
        member::set(object, std::forward<NewValue>(new_value));
        return static_cast<Result>(member::get(object));
    }
    template <class NewValue>
    static constexpr Result run(NewValue&& new_value)
        requires is_static
    {
        member::set(std::forward<NewValue>(new_value));
        return static_cast<Result>(member::get());
    }
};

// `step`, `(_)` and `step(_)`, or for a setter `target=`, `(_)` and `target=(_)`.
template <class Op>
constexpr std::size_t written_parameters = Op::Arguments::Len - (Op::is_static ? 0 : 1);

template <class Op>
struct NameWriter {
    static constexpr void write(auto& output)
    {
        output.add(std::string_view(Op::name));
        if (Op::role == Role::Write)
            output.add('=');
    }
};
template <Role Use, std::size_t Count>
struct ArityWriter {
    static constexpr void write(auto& output)
    {
        if (Use == Role::Read)
            return;
        output.add('(');
        for (std::size_t i = 0; i < Count; ++i)
            output.add(i == 0 ? std::string_view("_") : std::string_view(",_"));
        output.add(')');
    }
};
template <class Op>
struct ErasedWriter {
    static constexpr void write(auto& output)
    {
        NameWriter<Op>::write(output);
        ArityWriter<Op::role, written_parameters<Op>>::write(output);
    }
};

template <class Op>
constexpr Text name_in_script() noexcept
{
    if constexpr (Op::role == Role::Write)
        return Written<NameWriter<Op>>::text;
    else
        return Op::name;
}

template <class Marshalling, class Type>
constexpr Text name_for_script() noexcept
{
    if constexpr (requires { Marshalling::template NameOfType<Type>(); })
        return Marshalling::template NameOfType<Type>();
    else
        return TypeName<std::remove_cvref_t<Type>>();
}

// `step(number)`: the written parameters with the names that the binding gives to the types.
template <class Marshalling, class Op>
struct FormWriter {
    template <class... Types>
    static constexpr void write_types(auto& output, TypeList<Types...>)
    {
        std::size_t position = 0;
        for (std::string_view const type :
             std::initializer_list<std::string_view>{"", name_for_script<Marshalling, Types>()...}) {
            std::size_t const skipped = Op::is_static ? 1 : 2;
            if (position >= skipped) {
                if (position > skipped)
                    output.add(std::string_view(", "));
                output.add(type);
            }
            ++position;
        }
    }
    static constexpr void write(auto& output)
    {
        output.add(std::string_view(Op::name));
        if (Op::role == Role::Read)
            return;
        output.add(Op::role == Role::Write ? std::string_view(" = ") : std::string_view("("));
        write_types(output, typename Op::Arguments());
        if (Op::role == Role::Call)
            output.add(')');
    }
};

template <std::size_t Index, class Type>
struct Held {
    Type value;
};
template <class... Types>
struct Holder : Types... {
};

template <class Sig>
struct Wrapper {
    static_assert(!std::is_same_v<Sig, Sig>,
                  "introspective: Sig has to be a pointer to a function, for example int (*)(lua_State *)");
};
template <class Ret, class... Context, bool Noexcept>
struct Wrapper<Ret (*)(Context...) noexcept(Noexcept)> {
    using Sig = Ret (*)(Context...) noexcept(Noexcept);
    using Marshalling = ArgsMarshalling<Sig>;

    template <class Op, class Argument>
    using Taken = decltype(Marshalling::template FromEmbedded<Op::is_static, Argument>(std::declval<Context&>()...,
                                                                                       std::size_t()));

    // How a value from the binding is handed to a parameter: as it is if the types agree, otherwise converted.
    template <class Argument, class Type>
    using Source = std::conditional_t<std::is_lvalue_reference_v<Argument>, Type&, Type&&>;
    template <class Argument, class Type>
    using Passed = std::conditional_t<std::is_same_v<Argument, std::remove_cvref_t<Type>>, Type&&, Argument>;

    template <std::size_t Index, class Type>
    static constexpr Type& at(Held<Index, Type>& held) noexcept
    {
        return held.value;
    }

    template <class Op, class List, class Indexes>
    struct Caller;
    template <class Op, class... Arguments, std::size_t... Indexes>
    struct Caller<Op, TypeList<Arguments...>, std::index_sequence<Indexes...>> {
        static constexpr bool prepare(Context&... context)
        {
            return static_cast<bool>(
                Marshalling::template PrepareExtraction<Op::is_static, Arguments...>(context...));
        }

        static constexpr Ret run(Context&... context)
        {
            // The braces guarantee the order: the arguments are read from the first to the last.
            [[maybe_unused]] Holder<Held<Indexes, Taken<Op, Arguments>>...> held{
                {Marshalling::template FromEmbedded<Op::is_static, Arguments>(context..., Indexes)}...};
            using Result = typename Op::Result;
            if constexpr (std::is_void_v<Result>) {
                Op::run(static_cast<Passed<Arguments, Taken<Op, Arguments>>>(
                    static_cast<Source<Arguments, Taken<Op, Arguments>>>(at<Indexes>(held)))...);
                return Marshalling::ToEmbedded(context...);
            } else {
                return Marshalling::template ToEmbedded<Result>(
                    context..., Op::run(static_cast<Passed<Arguments, Taken<Op, Arguments>>>(
                                    static_cast<Source<Arguments, Taken<Op, Arguments>>>(at<Indexes>(held)))...));
            }
        }
    };
    template <class Op>
    using CallerOf =
        Caller<Op, typename Op::Arguments, std::make_index_sequence<std::size_t(Op::Arguments::Len)>>;

    // The texts of all forms, each one once: a function and the one that it overrides look the same.
    template <class... Ops>
    struct Forms {
        static constexpr std::array<Text, sizeof...(Ops)> all{Written<FormWriter<Marshalling, Ops>>::text...};
        static constexpr bool is_new(std::size_t index) noexcept
        {
            for (std::size_t i = 0; i < index; ++i)
                if (all[i] == all[index])
                    return false;
            return true;
        }
        static constexpr std::size_t count = [] {
            std::size_t result = 0;
            for (std::size_t i = 0; i < all.size(); ++i)
                result += is_new(i);
            return result;
        }();
        static constexpr std::array<Text, count> texts = [] {
            std::array<Text, count> result;
            std::size_t used = 0;
            for (std::size_t i = 0; i < all.size(); ++i)
                if (is_new(i))
                    result[used++] = all[i];
            return result;
        }();
    };

    template <class... Ops>
    static constexpr Ret refuse(Context&... context)
    {
        using First = element_of<0, TypeList<Ops...>>;
        constexpr bool wants_reason =
            requires(Refusal const& refusal) { Marshalling::FailExtracted(context..., refusal); };
        if constexpr (wants_reason) {
            Refusal const refusal{name_in_script<First>(), (Ops::is_static && ...), Forms<Ops...>::count,
                                  Forms<Ops...>::texts.data()};
            return Marshalling::FailExtracted(context..., refusal);
        } else {
            return Marshalling::FailExtracted(context...);
        }
    }

    template <class... Ops>
    static constexpr Ret first_that_fits(TypeList<>, Context&... context)
    {
        return refuse<Ops...>(context...);
    }
    template <class... Ops, class Next, class... Rest>
    static constexpr Ret first_that_fits(TypeList<Next, Rest...>, Context&... context)
    {
        if (CallerOf<Next>::prepare(context...))
            return CallerOf<Next>::run(context...);
        return first_that_fits<Ops...>(TypeList<Rest...>(), context...);
    }

    template <class... Ops>
    static constexpr Ret guarded(Context&... context)
    {
        constexpr bool handles_exceptions =
            requires(std::exception_ptr exception) { Marshalling::HandleException(context..., exception); };
        if constexpr (handles_exceptions) {
#if defined(__cpp_exceptions)
            try {
                return first_that_fits<Ops...>(TypeList<Ops...>(), context...);
            } catch (...) {
                return Marshalling::HandleException(context..., std::current_exception());
            }
#else
            return first_that_fits<Ops...>(TypeList<Ops...>(), context...);
#endif
        } else {
            return first_that_fits<Ops...>(TypeList<Ops...>(), context...);
        }
    }

    // The function for the script. When Finish runs, all objects that were created for the call are destroyed, so
    // Finish may leave with longjmp.
    template <class... Ops>
    static constexpr Ret call(Context... context) noexcept(Noexcept)
    {
        if constexpr (std::is_void_v<Ret>) {
            guarded<Ops...>(context...);
            if constexpr (requires { Marshalling::Finish(context...); })
                Marshalling::Finish(context...);
        } else if constexpr (requires { Marshalling::Finish(context..., guarded<Ops...>(context...)); }) {
            return Marshalling::Finish(context..., guarded<Ops...>(context...));
        } else {
            return guarded<Ops...>(context...);
        }
    }

    template <class Op>
    static constexpr MarshalledFn<Sig> describe() noexcept
    {
        return {name_in_script<Op>(), Written<ArityWriter<Op::role, written_parameters<Op>>>::text,
                Written<ErasedWriter<Op>>::text, Op::is_static, &call<Op>};
    }
    template <class... Ops>
    static constexpr DispatchedFn<Sig> describe_all(TypeList<Ops...>) noexcept
    {
        using First = element_of<0, TypeList<Ops...>>;
        return {name_in_script<First>(), First::role != Role::Call, (Ops::is_static && ...), &call<Ops...>,
                Forms<Ops...>::count,    Forms<Ops...>::texts.data()};
    }
};

// Which operations does a member offer?
template <class Member>
constexpr bool is_callable =
    Member::Kind == MemberKind::Function && !Member::IsVariadic && Member::RefQualifier != Reference::Rvalue;

// WithChanging: a variable whose class is reflective can be read in two ways. A script that writes
// `lamp.position.x = 5` needs a reference that is not constant; if the object itself is constant, the second way fits.
template <class Member, bool WithChanging>
constexpr auto operations_of() noexcept
{
    if constexpr (!Member::IsOffered) {
        return TypeList<>();
    } else if constexpr (Member::Kind == MemberKind::Function) {
        if constexpr (!is_callable<Member> || (Member::IsWritable && !Member::IsReadable))
            return TypeList<>();
        else
            return TypeList<Operation<Member, Member::IsReadable ? Role::Read : Role::Call>>();
    } else if constexpr (Member::IsReadable && Member::IsWritable && WithChanging &&
                         Introspected<std::remove_cvref_t<typename Member::Type>>) {
        return TypeList<Operation<Member, Role::Read, true>, Operation<Member, Role::Read>>();
    } else if constexpr (Member::IsReadable) {
        return TypeList<Operation<Member, Role::Read>>();
    } else {
        return TypeList<>();
    }
}
template <class Member>
constexpr auto setters_of() noexcept
{
    if constexpr (Member::IsOffered && Member::IsWritable && Member::Kind == MemberKind::Data) {
        using Value = std::remove_cvref_t<typename Member::Type>;
        constexpr bool can_be_written =
            IntrospectiveAssignable<typename Member::Type> && std::is_assignable_v<Value&, Value&&>;
        static_assert(can_be_written, "introspective: a script cannot write this variable, because C++ cannot assign to "
                                      "its type; use MemDeclReadonly");
        if constexpr (can_be_written)
            return TypeList<Operation<Member, Role::Write>>();
        else
            return TypeList<>();
    } else if constexpr (Member::IsOffered && Member::IsWritable && is_callable<Member>) {
        return TypeList<Operation<Member, Role::Write>>();
    } else {
        return TypeList<>();
    }
}

// All operations: first the functions and properties for reading, then the setters.
template <class List, bool WithChanging>
struct OperationsOf;
template <class... Members, bool WithChanging>
struct OperationsOf<MemberList<Members...>, WithChanging> {
    using type = typename Joined<typename Joined<decltype(operations_of<Members, WithChanging>())...>::type,
                                 typename Joined<decltype(setters_of<Members>())...>::type>::type;
};

template <class Sig, class... Ops>
constexpr std::array<MarshalledFn<Sig>, sizeof...(Ops)> marshalled(TypeList<Ops...>) noexcept
{
    return {{Wrapper<Sig>::template describe<Ops>()...}};
}

// For each name the position of the first one that is the same. The names are looked up in a hash table: compilers limit
// the number of steps of a calculation, and comparing all pairs would need too many for a large class.
template <std::size_t Size>
constexpr std::array<std::size_t, Size> first_with_same_name(std::array<Text, Size> const& names) noexcept
{
    constexpr std::size_t slots = [] {
        std::size_t result = 1;
        while (result < 2 * Size)
            result *= 2;
        return result;
    }();
    std::array<std::size_t, slots> table{};  // position + 1, or 0 for a free slot
    std::array<std::size_t, Size> result{};
    for (std::size_t i = 0; i < Size; ++i) {
        std::size_t hash = 0;
        for (char const character : names[i])
            hash = hash * 31 + static_cast<unsigned char>(character);
        std::size_t slot = (hash ^ hash >> 15) % slots;
        while (table[slot] != 0 && names[table[slot] - 1] != names[i])
            slot = (slot + 1) % slots;
        if (table[slot] == 0)
            table[slot] = i + 1;
        result[i] = table[slot] - 1;
    }
    return result;
}

// As in C++ a variable or function hides those of a base class with the same name. For scripts there are three kinds:
// functions that are called, properties made of functions, and variables. Members of different kinds with one name do
// not go together, the first one (that of the class that is derived furthest) hides the others. Functions of one kind
// are overloads.
enum class NameUse { Nothing, Call, Property, Variable };

template <class Member>
constexpr NameUse name_use = !Member::IsOffered                       ? NameUse::Nothing
                             : Member::Kind == MemberKind::Data
                                 ? (Member::IsReadable || Member::IsWritable ? NameUse::Variable : NameUse::Nothing)
                             : !is_callable<Member>                       ? NameUse::Nothing
                             : Member::IsReadable || Member::IsWritable ? NameUse::Property
                                                                        : NameUse::Call;
template <class List>
struct NotHidden;
template <class... Members>
struct NotHidden<MemberList<Members...>> {
    static constexpr std::array<bool, sizeof...(Members)> keep = [] {
        std::array<NameUse, sizeof...(Members)> const uses{name_use<Members>...};
        std::array<Text, sizeof...(Members)> names{Members::ScriptName...};
        for (std::size_t i = 0; i < names.size(); ++i)
            if (uses[i] == NameUse::Nothing)
                names[i] = Text();  // hides nothing
        std::array<std::size_t, sizeof...(Members)> const first = first_with_same_name(names);
        std::array<bool, sizeof...(Members)> result{};
        for (std::size_t i = 0; i < names.size(); ++i)
            result[i] = uses[i] != NameUse::Nothing &&
                        (first[i] == i || (uses[first[i]] == uses[i] && uses[i] != NameUse::Variable));
        return result;
    }();
    static constexpr std::size_t count = [] {
        std::size_t result = 0;
        for (bool const one : keep)
            result += one;
        return result;
    }();
    static constexpr std::array<std::size_t, count> positions = [] {
        std::array<std::size_t, count> result{};
        std::size_t used = 0;
        for (std::size_t i = 0; i < keep.size(); ++i)
            if (keep[i])
                result[used++] = i;
        return result;
    }();
    template <std::size_t... Indexes>
    static auto pick(std::index_sequence<Indexes...>)
        -> MemberList<element_of<positions[Indexes], TypeList<Members...>>...>;
    using type = decltype(pick(std::make_index_sequence<count>()));
};

// Operations with the same name are put together, in the order in which the names appear.
template <class... Ops>
struct Groups {
    struct Table {
        std::size_t count = 0;
        std::array<std::size_t, sizeof...(Ops)> start{}, size{};  // of each group in `positions`
        std::array<std::size_t, sizeof...(Ops)> positions{};      // of the operations, group after group
    };
    static constexpr Table table = [] {
        std::array<std::size_t, sizeof...(Ops)> const first =
            first_with_same_name(std::array<Text, sizeof...(Ops)>{name_in_script<Ops>()...});
        std::array<std::size_t, sizeof...(Ops)> group{}, used{};
        Table result;
        for (std::size_t i = 0; i < first.size(); ++i) {
            group[i] = first[i] == i ? result.count++ : group[first[i]];
            ++result.size[group[i]];
        }
        for (std::size_t i = 1; i < result.count; ++i)
            result.start[i] = result.start[i - 1] + result.size[i - 1];
        for (std::size_t i = 0; i < first.size(); ++i)
            result.positions[result.start[group[i]] + used[group[i]]++] = i;
        return result;
    }();
    template <std::size_t Group, std::size_t... Indexes>
    static auto pick(std::index_sequence<Indexes...>)
        -> TypeList<element_of<table.positions[table.start[Group] + Indexes], TypeList<Ops...>>...>;

    template <class Sig, std::size_t... Indexes>
    static constexpr std::array<DispatchedFn<Sig>, table.count> dispatched(std::index_sequence<Indexes...>) noexcept
    {
        return {{Wrapper<Sig>::describe_all(
            decltype(pick<Indexes>(std::make_index_sequence<table.size[Indexes]>()))())...}};
    }
};
template <class Sig, class... Ops>
constexpr auto dispatched(TypeList<Ops...>) noexcept
{
    return Groups<Ops...>::template dispatched<Sig>(std::make_index_sequence<Groups<Ops...>::table.count>());
}

struct KeepUncallable {
    template <class Type>
    static constexpr bool check = false;
};
template <class Class, class Path, class Declared>
constexpr bool KeepUncallable::check<Member<Class, Path, Declared>> =
    Member<Class, Path, Declared>::Kind != MemberKind::Data &&
    !is_callable<Member<Class, Path, Declared>>;

template <class... Members>
constexpr std::array<Text, sizeof...(Members)> names_of(TypeList<Members...>) noexcept
{
    return {Members::Name...};
}

// The name of a function from the text of a pointer to it, for MarshallFn.
template <auto Pointer>
consteval std::string_view pointer_text() noexcept
{
    std::string_view text = __PRETTY_FUNCTION__;
    text = text.substr(0, text.find_first_of(";]", text.find("Pointer = ")));
    while (!text.empty() && !is_word(text.back()))
        text.remove_suffix(1);
    std::size_t start = text.size();
    while (start > 0 && is_word(text[start - 1]))
        --start;
    return text.substr(start);
}
template <auto Pointer>
struct PointerNameWriter {
    static constexpr void write(auto& output) { output.add(pointer_text<Pointer>()); }
};

struct SameObject {
    template <class Object>
    static constexpr Object& base_of(Object& object) noexcept
    {
        return object;
    }
};
template <class Sig, class Class, class Constructor>
struct ConstructorCall {
    static_assert(!std::is_same_v<Constructor, Constructor>,
                  "introspective: a constructor is written as a function type, for example Thermostat(double)");
};
template <class Sig, class Class, class... Parameters>
struct ConstructorCall<Sig, Class, Class(Parameters...)> {
    using Result = std::unique_ptr<Class>;
    using Arguments = TypeList<Parameters...>;
    static constexpr bool is_static = true;
    static constexpr Text name = [] {
        if constexpr (requires { ArgsMarshalling<Sig>::template NameOfConstructor<Class>(); })
            return ArgsMarshalling<Sig>::template NameOfConstructor<Class>();
        else
            return ShortTypeName<Class>();
    }();
    static constexpr Role role = Role::Call;
    static_assert(requires(Parameters&&... all) { ::new Class(static_cast<Parameters&&>(all)...); },
                  "introspective: the class has no constructor with these parameters");
    static Result run(Parameters... all) { return Result(new Class(std::forward<Parameters>(all)...)); }
};

// The class is a parameter so that this type is as local as the class. GCC warns otherwise (-Wsubobject-linkage).
template <auto Pointer, class Class = typename Pointee<decltype(Pointer)>::declaring_class>
struct SingleCall : PointerCall<Class, SameObject, Pointer> {
    static constexpr Text name = Written<PointerNameWriter<Pointer>>::text;
    static constexpr Role role = Role::Call;
};

}  // namespace detail

// One element for each function that a script can call, in the order of the members; the setters stand at the end.
template <class Sig, class... Members>
constexpr auto MarshalledFns(MemberList<Members...>) noexcept
{
    return detail::marshalled<Sig>(typename detail::OperationsOf<MemberList<Members...>, false>::type());
}

// One element for each name. The function asks PrepareExtraction for each form in the order of declaration and calls the
// first one that fits.
template <class Sig, class... Members>
constexpr auto DispatchedFns(MemberList<Members...>) noexcept
{
    using Visible = typename detail::NotHidden<MemberList<Members...>>::type;
    return detail::dispatched<Sig>(typename detail::OperationsOf<Visible, true>::type());
}

// The names of the functions that no script can call: templates, functions with `...`, functions with && at the end.
template <class... Members>
constexpr auto UncallableNames(MemberList<Members...>) noexcept
{
    return detail::names_of(typename detail::Filtered<TypeList<Members...>, detail::KeepUncallable>::type());
}

// A wrapper for a single function, which need not belong to a reflective class. Of several functions the first one is
// called that fits the arguments; the refusal has the name of the first one.
template <class Sig, auto Function, auto... More>
constexpr Sig MarshallFn() noexcept
{
    static_assert(!detail::Signature<typename detail::Pointee<decltype(Function)>::type>::IsVariadic,
                  "introspective: a function with ... cannot be called by a script");
    return &detail::Wrapper<Sig>::template call<detail::SingleCall<Function>, detail::SingleCall<More>...>;
}

// A wrapper that creates an object and gives it to the script as std::unique_ptr<Class>. The constructors are written as
// function types: MarshallConstructors<Sig, Thermostat, Thermostat(), Thermostat(double)>(). For the texts in Refusal
// it has the name of the class, or the one that ArgsMarshalling<Sig>::NameOfConstructor<Class>() gives.
template <class Sig, class Class, class... Constructors>
constexpr Sig MarshallConstructors() noexcept
{
    static_assert(sizeof...(Constructors) > 0, "introspective: no constructor is listed");
    static_assert(!std::is_abstract_v<Class>, "introspective: a class with pure virtual functions has no objects");
    return &detail::Wrapper<Sig>::template call<detail::ConstructorCall<Sig, Class, Constructors>...>;
}

}  // namespace introspective

// ---------------------------------------------------------------------------------------------------------------------
// 8. Macros

// Tools. SECOND(a, b, ...) is the way to decide: a macro that expands to a comma moves the wanted text to position two.
#define INTROSPECTIVE_SECOND(...) INTROSPECTIVE_SECOND_1(__VA_ARGS__)
#define INTROSPECTIVE_SECOND_1(...) INTROSPECTIVE_SECOND_(__VA_ARGS__)
#define INTROSPECTIVE_SECOND_(first, second, ...) second
#define INTROSPECTIVE_FIRST(...) INTROSPECTIVE_FIRST_(__VA_ARGS__, ~)
#define INTROSPECTIVE_FIRST_(first, ...) first
#define INTROSPECTIVE_TEXT(...) INTROSPECTIVE_TEXT_(__VA_ARGS__)
#define INTROSPECTIVE_TEXT_(...) #__VA_ARGS__

// `static constexpr name` becomes `name`: up to six words in front are removed.
#define INTROSPECTIVE_SPECIFIER_static ,
#define INTROSPECTIVE_SPECIFIER_virtual ,
#define INTROSPECTIVE_SPECIFIER_constexpr ,
#define INTROSPECTIVE_SPECIFIER_inline ,
#define INTROSPECTIVE_SPECIFIER_mutable ,
#define INTROSPECTIVE_SPECIFIER_const ,
#define INTROSPECTIVE_SPECIFIER_volatile ,
#define INTROSPECTIVE_SPECIFIER_constinit ,
#define INTROSPECTIVE_SPECIFIER_thread_local ,
#define INTROSPECTIVE_WITHOUT_WORD(text) INTROSPECTIVE_WITHOUT_WORD_(text)
#define INTROSPECTIVE_WITHOUT_WORD_(text) INTROSPECTIVE_SECOND(INTROSPECTIVE_SPECIFIER_##text, text, ~)
#define INTROSPECTIVE_NAME(text)                                                                                       \
    INTROSPECTIVE_WITHOUT_WORD(INTROSPECTIVE_WITHOUT_WORD(INTROSPECTIVE_WITHOUT_WORD(                                  \
        INTROSPECTIVE_WITHOUT_WORD(INTROSPECTIVE_WITHOUT_WORD(INTROSPECTIVE_WITHOUT_WORD(text))))))

// EACH(macro, context, a, b, ...) becomes macro(context, a), macro(context, b), ...: eight entries in one step. For a
// longer list the text has to be read again; each UP_TO doubles the number of readings and so the length of the list.
// Error messages of a compiler show each of these steps, therefore a short list does without.
#define INTROSPECTIVE_EACH(macro, context, ...)                                                                        \
    __VA_OPT__(INTROSPECTIVE_SECOND(~ INTROSPECTIVE_REST_1(__VA_ARGS__), INTROSPECTIVE_EACH_1, ~)(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_EACH_OF_MANY(macro, context, ...)                                                                \
    INTROSPECTIVE_UP_TO_2048(INTROSPECTIVE_EACH_1(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_REST_1(entry, ...) __VA_OPT__(INTROSPECTIVE_REST_2(__VA_ARGS__))
#define INTROSPECTIVE_REST_2(entry, ...) __VA_OPT__(INTROSPECTIVE_REST_3(__VA_ARGS__))
#define INTROSPECTIVE_REST_3(entry, ...) __VA_OPT__(INTROSPECTIVE_REST_4(__VA_ARGS__))
#define INTROSPECTIVE_REST_4(entry, ...) __VA_OPT__(INTROSPECTIVE_REST_5(__VA_ARGS__))
#define INTROSPECTIVE_REST_5(entry, ...) __VA_OPT__(INTROSPECTIVE_REST_6(__VA_ARGS__))
#define INTROSPECTIVE_REST_6(entry, ...) __VA_OPT__(INTROSPECTIVE_REST_7(__VA_ARGS__))
#define INTROSPECTIVE_REST_7(entry, ...) __VA_OPT__(INTROSPECTIVE_REST_8(__VA_ARGS__))
#define INTROSPECTIVE_REST_8(entry, ...) __VA_OPT__(, INTROSPECTIVE_EACH_OF_MANY)
#define INTROSPECTIVE_UP_TO_2048(...) INTROSPECTIVE_UP_TO_1024(INTROSPECTIVE_UP_TO_1024(__VA_ARGS__))
#define INTROSPECTIVE_UP_TO_1024(...) INTROSPECTIVE_UP_TO_512(INTROSPECTIVE_UP_TO_512(__VA_ARGS__))
#define INTROSPECTIVE_UP_TO_512(...) INTROSPECTIVE_UP_TO_256(INTROSPECTIVE_UP_TO_256(__VA_ARGS__))
#define INTROSPECTIVE_UP_TO_256(...) INTROSPECTIVE_UP_TO_128(INTROSPECTIVE_UP_TO_128(__VA_ARGS__))
#define INTROSPECTIVE_UP_TO_128(...) INTROSPECTIVE_UP_TO_64(INTROSPECTIVE_UP_TO_64(__VA_ARGS__))
#define INTROSPECTIVE_UP_TO_64(...) INTROSPECTIVE_UP_TO_32(INTROSPECTIVE_UP_TO_32(__VA_ARGS__))
#define INTROSPECTIVE_UP_TO_32(...) INTROSPECTIVE_UP_TO_16(INTROSPECTIVE_UP_TO_16(__VA_ARGS__))
#define INTROSPECTIVE_UP_TO_16(...) __VA_ARGS__
#define INTROSPECTIVE_EACH_1(macro, context, entry, ...)                                                               \
    macro(context, entry) __VA_OPT__(, INTROSPECTIVE_EACH_2(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_EACH_2(macro, context, entry, ...)                                                               \
    macro(context, entry) __VA_OPT__(, INTROSPECTIVE_EACH_3(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_EACH_3(macro, context, entry, ...)                                                               \
    macro(context, entry) __VA_OPT__(, INTROSPECTIVE_EACH_4(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_EACH_4(macro, context, entry, ...)                                                               \
    macro(context, entry) __VA_OPT__(, INTROSPECTIVE_EACH_5(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_EACH_5(macro, context, entry, ...)                                                               \
    macro(context, entry) __VA_OPT__(, INTROSPECTIVE_EACH_6(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_EACH_6(macro, context, entry, ...)                                                               \
    macro(context, entry) __VA_OPT__(, INTROSPECTIVE_EACH_7(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_EACH_7(macro, context, entry, ...)                                                               \
    macro(context, entry) __VA_OPT__(, INTROSPECTIVE_EACH_8(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_EACH_8(macro, context, entry, ...)                                                               \
    macro(context, entry) __VA_OPT__(                                                                                  \
        , INTROSPECTIVE_A_LIST_HAS_AT_MOST_2048_ENTRIES INTROSPECTIVE_PARENTHESES(macro, context, __VA_ARGS__))
#define INTROSPECTIVE_PARENTHESES ()
#define INTROSPECTIVE_A_LIST_HAS_AT_MOST_2048_ENTRIES() INTROSPECTIVE_EACH_1

// The number of the member that was declared last, at this place in the text of the class. The size of the text that
// belongs to the member is added zero times: Clang takes two declarations in a class template for the same one if their
// texts are the same.
#define INTROSPECTIVE_LAST_NUMBER(...)                                                                                 \
    (sizeof(introspective_slot({}, ::introspective::IntrospectiveHere())) - 1 + 0 * sizeof(#__VA_ARGS__))

// Declares the number and the description of a member. `finder` is a function in parentheses that finds the member in its
// class, the rest is what the user wrote about the type.
#define INTROSPECTIVE_RECORD(form, name, finder, ...)                                                                  \
    friend struct ::introspective::IntrospectiveAccess;                                                                \
    static auto introspective_slot(                                                                                    \
        char(&&introspective_array)[::introspective::IntrospectiveMaximumOf65535Members - 1 -                          \
                                    INTROSPECTIVE_LAST_NUMBER(name, __VA_ARGS__)],                                     \
        ::introspective::IntrospectiveHere)                                                                            \
        ->::introspective::IntrospectiveNumber<::introspective::IntrospectiveMaximumOf65535Members -                   \
                                               sizeof(introspective_array)>;                                           \
    static constexpr auto introspective_info(char(&&)[INTROSPECTIVE_LAST_NUMBER(name, __VA_ARGS__)],                   \
                                             ::introspective::IntrospectiveHere)                                       \
    {                                                                                                                  \
        return ::introspective::introspective_record<::introspective::IntrospectiveForm::form>(                        \
            INTROSPECTIVE_TEXT(name), INTROSPECTIVE_TEXT(INTROSPECTIVE_NAME(name)), INTROSPECTIVE_KEEP finder);        \
    }

// Functions
#define INTROSPECTIVE_FUNCTION(form, name, ...)                                                                        \
    INTROSPECTIVE_SECOND(INTROSPECTIVE_IS_PARENTHESIS INTROSPECTIVE_FIRST(__VA_ARGS__),                                \
                         INTROSPECTIVE_TEMPLATE_FUNCTION, ~)                                                           \
    (form, name, __VA_ARGS__)
#define INTROSPECTIVE_IS_PARENTHESIS(...) , INTROSPECTIVE_PLAIN_FUNCTION,

#define INTROSPECTIVE_PLAIN_FUNCTION(form, name, ...)                                                                  \
    INTROSPECTIVE_RECORD(                                                                                              \
        form, name,                                                                                                    \
        ([]<class IntrospectiveSearched>(::introspective::IntrospectiveClassIs<IntrospectiveSearched>) {               \
            if constexpr (requires {                                                                                   \
                              typename ::introspective::IntrospectiveClassIs<decltype(                                 \
                                  &IntrospectiveSearched::INTROSPECTIVE_NAME(name))>;                                  \
                          }) {                                                                                         \
                return &IntrospectiveSearched::INTROSPECTIVE_NAME(name);                                               \
            } else {                                                                                                   \
                struct introspective_shadow {                                                                          \
                    auto introspective_function __VA_ARGS__;                                                           \
                };                                                                                                     \
                using introspective_choice = ::introspective::IntrospectiveChoice<                                     \
                    IntrospectiveSearched, decltype(&introspective_shadow::introspective_function),                    \
                    ::introspective::introspective_has_word(INTROSPECTIVE_TEXT(name), "static")>;                      \
                if constexpr (requires {                                                                               \
                                  introspective_choice::from(&IntrospectiveSearched::INTROSPECTIVE_NAME(name));        \
                              })                                                                                       \
                    return introspective_choice::from(&IntrospectiveSearched::INTROSPECTIVE_NAME(name));               \
                else                                                                                                   \
                    return ::introspective::IntrospectiveNothing();                                                    \
            }                                                                                                          \
        }),                                                                                                            \
        __VA_ARGS__)                                                                                                   \
    auto name __VA_ARGS__

// Templates: template(auto n, typename T), requires(condition), (T t) -> T
#define INTROSPECTIVE_TEMPLATE_FUNCTION(form, name, head, ...)                                                         \
    INTROSPECTIVE_RECORD(                                                                                              \
        Template, name,                                                                                                \
        ([]<class IntrospectiveSearched, class... IntrospectiveA, auto... introspective_b, class... IntrospectiveC,    \
           auto... introspective_d>(                                                                                   \
            ::introspective::IntrospectiveClassIs<IntrospectiveSearched>, ::introspective::TypeList<IntrospectiveA...>,\
            ::introspective::ValueList<introspective_b...>, ::introspective::TypeList<IntrospectiveC...>,              \
            ::introspective::ValueList<introspective_d...>) {                                                          \
            return &IntrospectiveSearched::template INTROSPECTIVE_NAME(                                                \
                name)<IntrospectiveA..., introspective_b..., IntrospectiveC..., introspective_d...>;                   \
        }),                                                                                                            \
        head, __VA_ARGS__)                                                                                             \
    INTROSPECTIVE_HEAD_##head                                                                                          \
        INTROSPECTIVE_SECOND(INTROSPECTIVE_IS_SIGNATURE INTROSPECTIVE_FIRST(__VA_ARGS__),                              \
                             INTROSPECTIVE_WITH_CONDITION, ~)(name, __VA_ARGS__)
#define INTROSPECTIVE_IS_SIGNATURE(...) , INTROSPECTIVE_WITHOUT_CONDITION,
#define INTROSPECTIVE_WITHOUT_CONDITION(name, ...) auto name __VA_ARGS__
#define INTROSPECTIVE_WITH_CONDITION(name, condition, ...) INTROSPECTIVE_CONDITION_##condition auto name __VA_ARGS__
#define INTROSPECTIVE_CONDITION_requires(...) requires(__VA_ARGS__)
#define INTROSPECTIVE_HEAD_template(...)                                                                               \
    template <INTROSPECTIVE_EACH(INTROSPECTIVE_TEMPLATE_PARAMETER, ~, __VA_ARGS__)>
#define INTROSPECTIVE_TEMPLATE_PARAMETER(context, parameter)                                                           \
    INTROSPECTIVE_SECOND(INTROSPECTIVE_PARAMETER_##parameter, parameter, ~)
#define INTROSPECTIVE_PARAMETER_typenames , typename...
#define INTROSPECTIVE_PARAMETER_autos , auto...

// Variables. A reference or a bit-field has no pointer, so there a function does the reading and writing.
#define INTROSPECTIVE_VARIABLE(form, name, ...)                                                                        \
    INTROSPECTIVE_RECORD(                                                                                              \
        form, name,                                                                                                    \
        ([]<class IntrospectiveSearched>(::introspective::IntrospectiveClassIs<IntrospectiveSearched>) {               \
            if constexpr (requires { &IntrospectiveSearched::INTROSPECTIVE_NAME(name); })                              \
                return &IntrospectiveSearched::INTROSPECTIVE_NAME(name);                                               \
            else                                                                                                       \
                return [](auto& introspective_object, auto&&... introspective_value) -> decltype(auto) {               \
                    if constexpr (sizeof...(introspective_value) == 0)                                                 \
                        return introspective_object.INTROSPECTIVE_NAME(name);                                          \
                    else                                                                                               \
                        ((introspective_object.INTROSPECTIVE_NAME(name) =                                              \
                              static_cast<decltype(introspective_value)&&>(introspective_value)),                      \
                         ...);                                                                                         \
                };                                                                                                     \
        }),                                                                                                            \
        __VA_ARGS__)                                                                                                   \
    ::introspective::IntrospectiveTypeOf<__VA_ARGS__> name

#define INTROSPECTIVE_WRITABLE_VARIABLE(form, name, ...)                                                               \
    static_assert(::introspective::IntrospectiveAssignable<__VA_ARGS__> &&                                             \
                      !::introspective::introspective_has_word(INTROSPECTIVE_TEXT(name), "const") &&                   \
                      !::introspective::introspective_has_word(INTROSPECTIVE_TEXT(name), "constexpr"),                 \
                  "introspective: a script cannot write '" INTROSPECTIVE_TEXT(name) "', because it is constant or an " \
                  "array; use MemDeclReadonly");                                                                       \
    INTROSPECTIVE_VARIABLE(form, name, __VA_ARGS__)

// The forms for users. The short ones can be left out with INTROSPECTIVE_NO_SHORT_NAMES.
#define INTROSPECTIVE_FN(name, ...) INTROSPECTIVE_FUNCTION(Function, name, __VA_ARGS__)
#define INTROSPECTIVE_FN_GETTER(name, ...) INTROSPECTIVE_FUNCTION(Getter, name, __VA_ARGS__)
#define INTROSPECTIVE_FN_SETTER(name, ...) INTROSPECTIVE_FUNCTION(Setter, name, __VA_ARGS__)
#define INTROSPECTIVE_MEM(name, ...) INTROSPECTIVE_VARIABLE(Hidden, name, __VA_ARGS__)
#define INTROSPECTIVE_MEM_READONLY(name, ...) INTROSPECTIVE_VARIABLE(Readonly, name, __VA_ARGS__)
#define INTROSPECTIVE_MEM_WRITEONLY(name, ...) INTROSPECTIVE_WRITABLE_VARIABLE(Writeonly, name, __VA_ARGS__)
#define INTROSPECTIVE_MEM_READWRITE(name, ...) INTROSPECTIVE_WRITABLE_VARIABLE(Readwrite, name, __VA_ARGS__)

// Remarks on the member that is declared next.
#define INTROSPECTIVE_NOTE(...)                                                                                        \
    friend struct ::introspective::IntrospectiveAccess;                                                                \
    static ::introspective::IntrospectiveNotes<__VA_ARGS__> introspective_note(                                        \
        char(&&)[INTROSPECTIVE_LAST_NUMBER(__VA_ARGS__) + 1 + 0 * __LINE__], ::introspective::IntrospectiveHere)

// For a class that is not derived from Introspective: INTROSPECTIVE_CLASS(Class, Base, OtherBase); as the first line.
#define INTROSPECTIVE_CLASS(...)                                                                                       \
    friend struct ::introspective::IntrospectiveAccess;                                                                \
    using introspective_class = ::introspective::IntrospectiveClass<__VA_ARGS__>;                                      \
    static void introspective_note(::introspective::IntrospectiveNothing);                                             \
    static ::introspective::IntrospectiveNumber<0> introspective_slot(                                                 \
        char(&&)[::introspective::IntrospectiveMaximumOf65535Members], ::introspective::IntrospectiveHere)

// The members of a class that cannot be changed: INTROSPECT(Class, member, (function, void(int)), ...); outside of it.
// Instead of the class it can be a list in parentheses: (Class, Base).
#define INTROSPECTIVE_DESCRIBE(...) INTROSPECTIVE_DESCRIBE_(__VA_ARGS__)
#define INTROSPECTIVE_DESCRIBE_(classes, ...)                                                                          \
    static_assert(::introspective::IntrospectiveDescribe<::introspective::IntrospectiveClass<                          \
                      INTROSPECTIVE_UNWRAP(classes)> __VA_OPT__(, )                                                    \
                      INTROSPECTIVE_EACH(INTROSPECTIVE_ENTRY, classes, __VA_ARGS__)>::value)
#define INTROSPECTIVE_UNWRAP(text)                                                                                     \
    INTROSPECTIVE_SECOND(INTROSPECTIVE_IS_WRAPPED text, INTROSPECTIVE_KEEP, ~)(text)
#define INTROSPECTIVE_IS_WRAPPED(...) , INTROSPECTIVE_REMOVE_PARENTHESES,
#define INTROSPECTIVE_KEEP(...) __VA_ARGS__
#define INTROSPECTIVE_REMOVE_PARENTHESES(text) INTROSPECTIVE_KEEP text
#define INTROSPECTIVE_ENTRY(classes, entry)                                                                            \
    INTROSPECTIVE_SECOND(INTROSPECTIVE_IS_LONG_ENTRY entry, INTROSPECTIVE_SHORT_ENTRY, ~)(classes, entry)
#define INTROSPECTIVE_IS_LONG_ENTRY(...) , INTROSPECTIVE_LONG_ENTRY,
#define INTROSPECTIVE_SHORT_ENTRY(classes, name)                                                                       \
    ::introspective::IntrospectiveItem<#name, ::introspective::IntrospectivePointerTo<::introspective::IntrospectiveFirst<\
        INTROSPECTIVE_UNWRAP(classes)>>::from(&::introspective::IntrospectiveFirst<INTROSPECTIVE_UNWRAP(classes)>::name)>
#define INTROSPECTIVE_LONG_ENTRY(classes, entry) INTROSPECTIVE_LONG_ENTRY_(classes, INTROSPECTIVE_KEEP entry)
#define INTROSPECTIVE_LONG_ENTRY_(...) INTROSPECTIVE_LONG_ENTRY_3(__VA_ARGS__)
#define INTROSPECTIVE_LONG_ENTRY_3(classes, name, ...)                                                                 \
    ::introspective::IntrospectiveItem<                                                                                \
        #name,                                                                                                         \
        ::introspective::IntrospectivePointerTo<::introspective::IntrospectiveFirst<INTROSPECTIVE_UNWRAP(classes)>     \
                                                __VA_OPT__(, ) __VA_ARGS__>::                                          \
            from(&::introspective::IntrospectiveFirst<INTROSPECTIVE_UNWRAP(classes)>::name) __VA_OPT__(, ) __VA_ARGS__>

#ifndef INTROSPECTIVE_NO_SHORT_NAMES
#define FnDecl(...) INTROSPECTIVE_FN(__VA_ARGS__)
#define FnDeclGetter(...) INTROSPECTIVE_FN_GETTER(__VA_ARGS__)
#define FnDeclSetter(...) INTROSPECTIVE_FN_SETTER(__VA_ARGS__)
#define MemDecl(...) INTROSPECTIVE_MEM(__VA_ARGS__)
#define MemDeclReadonly(...) INTROSPECTIVE_MEM_READONLY(__VA_ARGS__)
#define MemDeclWriteonly(...) INTROSPECTIVE_MEM_WRITEONLY(__VA_ARGS__)
#define MemDeclReadwrite(...) INTROSPECTIVE_MEM_READWRITE(__VA_ARGS__)
#define INTROSPECT(...) INTROSPECTIVE_DESCRIBE(__VA_ARGS__)
#endif

#endif  // compilers
#endif  // INTROSPECTIVE_H
