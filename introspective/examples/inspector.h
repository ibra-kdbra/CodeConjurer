// A text console for an object of any reflective class:
//
//     return inspector::run(object, std::cin, std::cout, std::cout);
//
// It understands list, get, set, call, help and quit. This is also an example for a binding with own error messages.
#ifndef EXAMPLES_INSPECTOR_H
#define EXAMPLES_INSPECTOR_H

#include <introspective.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <istream>
#include <limits>
#include <optional>
#include <ostream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace inspector {

// ----- values as text

template <class Type>
inline constexpr bool is_optional = false;
template <class Inner>
inline constexpr bool is_optional<std::optional<Inner>> = true;

template <class Type>
inline constexpr bool is_text = std::is_same_v<Type, std::string> || std::is_same_v<Type, std::string_view>;

template <class Type>
constexpr introspective::Text type_name()
{
    if constexpr (std::is_same_v<Type, bool>)
        return "boolean";
    else if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>)
        return "number";
    else if constexpr (is_text<Type>)
        return "text";
    else if constexpr (is_optional<Type>)
        return type_name<typename Type::value_type>();
    else
        return introspective::ShortTypeName<Type>();
}

// The same for an error message, with more details: "whole number from 0 to 255".
template <class Type>
std::string expected_value()
{
    if constexpr (std::is_enum_v<Type>)
        return expected_value<std::underlying_type_t<Type>>();
    else if constexpr (is_optional<Type>)
        return expected_value<typename Type::value_type>() + " or nil";
    else if constexpr (std::is_integral_v<Type> && !std::is_same_v<Type, bool>)
        return "whole number from " + std::to_string(+std::numeric_limits<Type>::min()) + " to " +
               std::to_string(+std::numeric_limits<Type>::max());
    else
        return std::string(type_name<Type>());
}

template <class Type>
std::string to_text(Type const& value)
{
    if constexpr (std::is_same_v<Type, bool>) {
        return value ? "true" : "false";
    } else if constexpr (std::is_enum_v<Type>) {
        return to_text(static_cast<std::underlying_type_t<Type>>(value));
    } else if constexpr (std::is_arithmetic_v<Type>) {
        char digits[64];
        auto const end = std::to_chars(digits, digits + sizeof digits, +value).ptr;
        return std::string(digits, end);
    } else if constexpr (is_text<Type>) {
        return std::string(value);
    } else if constexpr (is_optional<Type>) {
        return value ? to_text(*value) : "nil";
    } else if constexpr (introspective::Introspected<Type>) {
        std::string result;
        introspective::for_each<Type>([&](auto member) {
            if constexpr (member.Kind == introspective::MemberKind::Data && member.IsReadable)
                result += (result.empty() ? "" : ", ") + std::string(member.Name) + " = " + to_text(member.get(value));
        });
        return "{" + result + "}";
    } else {
        return "(" + std::string(type_name<Type>()) + ")";
    }
}

template <class Type>
bool from_text(std::string const& text, Type& value)
{
    if constexpr (std::is_same_v<Type, bool>) {
        value = text == "true";
        return value || text == "false";
    } else if constexpr (std::is_enum_v<Type>) {
        std::underlying_type_t<Type> number;
        if (!from_text(text, number))
            return false;
        value = static_cast<Type>(number);
        return true;
    } else if constexpr (std::is_integral_v<Type>) {
        char const* const end = text.data() + text.size();
        long long number = 0;
        unsigned long long large = 0;
        bool const is_signed = std::is_signed_v<Type>;
        auto const read = is_signed ? std::from_chars(text.data(), end, number) : std::from_chars(text.data(), end, large);
        value = is_signed ? static_cast<Type>(number) : static_cast<Type>(large);
        return read.ec == std::errc() && read.ptr == end &&
               (is_signed ? static_cast<long long>(value) == number : static_cast<unsigned long long>(value) == large);
    } else if constexpr (std::is_floating_point_v<Type>) {
        // Only what looks like a number: strtod alone would also accept a space at the start.
        if (text.empty() || std::string_view("+-.0123456789in").find(text.front()) == std::string_view::npos)
            return false;
        char* end = nullptr;
        errno = 0;
        double const number = std::strtod(text.c_str(), &end);
        bool const is_too_large = (errno == ERANGE && std::fabs(number) > 1) ||
                                  (std::isfinite(number) &&
                                   std::fabs(number) > static_cast<long double>(std::numeric_limits<Type>::max()));
        if (end != text.c_str() + text.size() || is_too_large)
            return false;
        value = static_cast<Type>(number);
        return true;
    } else if constexpr (is_text<Type>) {
        value = text;
        return true;
    } else if constexpr (is_optional<Type>) {
        value.reset();
        if (text == "nil")
            return true;
        return from_text(text, value.emplace());
    } else {
        return false;
    }
}

// ----- the binding

struct Call {
    void* object;
    std::vector<std::string> arguments;
    std::string output = {};  // the result, or the reason why there was no call
    // What the last check found: a text, and the number of the argument if it is about one.
    std::string problem = {};
    std::size_t position = 0;
};
using Command = bool (*)(Call&);

}  // namespace inspector

template <>
struct introspective::ArgsMarshalling<inspector::Command> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(inspector::Call& call)
    {
        std::size_t const wanted = sizeof...(Args) - (isStatic ? 0 : 1);
        if (call.arguments.size() != wanted) {
            call.position = 0;
            call.problem = std::to_string(wanted) + (wanted == 1 ? " argument" : " arguments") + " expected, got " +
                           std::to_string(call.arguments.size());
            return false;
        }
        [[maybe_unused]] std::size_t where = 0;
        return (true && ... && check<isStatic, Args>(call, where++));
    }

    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(inspector::Call& call, std::size_t where)
    {
        using Type = std::remove_cvref_t<Arg>;
        if constexpr (introspective::Introspected<Type>) {
            // PrepareExtraction lets a class through only as the object itself.
            return static_cast<Type&>(*static_cast<Type*>(call.object));
        } else if constexpr (std::is_default_constructible_v<Type>) {
            Type value{};
            inspector::from_text(call.arguments[where - (isStatic ? 0 : 1)], value);
            return value;
        } else {
            return never<Type>();
        }
    }

    template <typename R>
    static bool ToEmbedded(inspector::Call& call, R value)
    {
        call.output = inspector::to_text<std::remove_cvref_t<R>>(value);
        return true;
    }
    static bool ToEmbedded(inspector::Call&) { return true; }

    static bool FailExtracted(inspector::Call& call, introspective::Refusal const& refusal)
    {
        bool const is_setter = refusal.Name.ends_with("=");
        call.output = std::string(refusal.Name.substr(0, refusal.Name.size() - (is_setter ? 1 : 0))) + ": ";
        if (refusal.FormCount > 1) {
            call.output += "no form fits these arguments, possible are:";
            for (std::size_t i = 0; i < refusal.FormCount; ++i)
                call.output += "\n  " + std::string(refusal.Forms[i]);
        } else {
            if (call.position > 0 && !is_setter)
                call.output += "argument " + std::to_string(call.position) + ": ";
            call.output += call.problem;
        }
        return false;
    }
    static bool HandleException(inspector::Call& call, std::exception_ptr exception)
    {
        try {
            std::rethrow_exception(exception);
        } catch (std::exception const& error) {
            call.output = error.what();
        } catch (...) {
            call.output = "the function failed";
        }
        return false;
    }
    template <typename Arg>
    static constexpr introspective::Text NameOfType()
    {
        return inspector::type_name<std::remove_cvref_t<Arg>>();
    }

private:
    template <bool isStatic, typename Arg>
    static bool check(inspector::Call& call, std::size_t where)
    {
        using Type = std::remove_cvref_t<Arg>;
        if (!isStatic && where == 0)
            return true;
        std::size_t const position = where - (isStatic ? 0 : 1);
        if constexpr (std::is_default_constructible_v<Type> && !introspective::Introspected<Type>) {
            Type value{};
            if (inspector::from_text(call.arguments[position], value))
                return true;
        }
        call.position = position + 1;
        call.problem = inspector::expected_value<Type>() + " expected, got '" + call.arguments[position] + "'";
        return false;
    }
    template <typename Type>
    [[noreturn]] static Type never()
    {
        throw std::logic_error("a value of this type cannot be written in the console");
    }
};

namespace inspector {

// Splits a line into words. "..." is one word, and in it \" and \\ stand for a quotation mark and a backslash.
inline bool split(std::string const& line, std::vector<std::string>& words)
{
    std::size_t i = 0;
    while (true) {
        i = line.find_first_not_of(" \t\r", i);
        if (i == std::string::npos)
            return true;
        std::string word;
        if (line[i] == '"') {
            for (++i; i < line.size() && line[i] != '"'; ++i) {
                if (line[i] == '\\' && i + 1 < line.size() && (line[i + 1] == '"' || line[i + 1] == '\\'))
                    ++i;
                word += line[i];
            }
            if (i == line.size())
                return false;
            ++i;
        } else {
            std::size_t const end = std::min(line.find_first_of(" \t\r", i), line.size());
            word = line.substr(i, end - i);
            i = end;
        }
        words.push_back(std::move(word));
    }
}

template <class Class>
class Console {
public:
    Console(Class& object, std::ostream& output, std::ostream& errors) : object_(object), output_(output), errors_(errors)
    {
    }

    // Carries out one line. The result is false if that was not possible.
    bool execute(std::string const& line)
    {
        std::vector<std::string> words;
        if (!split(line, words))
            return fail("the quotation mark \" at the end is missing");
        if (words.empty() || words[0].starts_with('#'))
            return true;
        std::string const command = words[0];
        std::string const name = words.size() > 1 ? words[1] : "";
        if (command == "list" && words.size() == 1)
            return list(), true;
        if (command == "help" && words.size() <= 2)
            return words.size() == 1 ? (help(), true) : help(name);
        if (command == "quit" && words.size() == 1)
            return quit_ = true;
        if (command == "get" && words.size() == 2)
            return property(name, name, {});
        if (command == "set" && words.size() == 3)
            return property(name, name + "=", {words[2]});
        if (command == "call" && words.size() >= 2)
            return call(name, {words.begin() + 2, words.end()});
        for (std::string_view const known : {"list", "get NAME", "set NAME VALUE", "call NAME ARGUMENT...", "help NAME", "quit"})
            if (known.substr(0, known.find(' ')) == command)
                return fail("write it like this: " + std::string(known));
        return fail("unknown command '" + command + "', try: help");
    }
    bool wants_to_quit() const { return quit_; }

private:
    static constexpr auto functions = introspective::DispatchedFns<Command>(introspective::members<Class, introspective::All>());

    static auto const* find(std::string_view name)
    {
        introspective::DispatchedFn<Command> const* result = nullptr;
        for (auto const& function : functions)
            if (function.Name == name)
                result = &function;
        return result;
    }

    bool fail(std::string const& message)
    {
        errors_ << message << '\n';
        return false;
    }

    bool run(introspective::DispatchedFn<Command> const& function, std::vector<std::string> arguments, bool show)
    {
        Call call{&object_, std::move(arguments)};
        if (!function.Fn(call))
            return fail(call.output);
        if (show && !call.output.empty())
            output_ << call.output << '\n';
        return true;
    }

    bool property(std::string const& name, std::string const& name_of_function, std::vector<std::string> arguments)
    {
        auto const* const function = find(name_of_function);
        if (function && function->IsProperty)
            return run(*function, std::move(arguments), name_of_function == name);
        if (function)
            return fail(name + " is a function, use: call " + name);
        if (auto const* const other = find(name))
            return fail(other->IsProperty ? name + " can only be read" : name + " is a function, use: call " + name);
        if (find(name + "="))
            return fail(name + " can only be written");
        return fail("there is no member '" + name + "', try: list");
    }

    bool call(std::string const& name, std::vector<std::string> arguments)
    {
        auto const* const function = find(name);
        if (function && !function->IsProperty)
            return run(*function, std::move(arguments), true);
        if (function || find(name + "="))
            return fail(name + " is a variable, use: get " + name);
        return fail("there is no member '" + name + "', try: list");
    }

    void column(std::string const& text, std::size_t width)
    {
        output_ << text << std::string(text.size() < width ? width - text.size() : 1, ' ');
    }

    void list()
    {
        std::set<std::string> properties;
        introspective::for_each<Class, introspective::All>([&](auto member) {
            std::string const name(member.ScriptName);
            auto const* const reader = find(name);
            bool const is_readable = reader && reader->IsProperty;
            bool const is_writable = find(name + "=") != nullptr;
            if (!member.IsOffered || (!reader && !is_writable))
                return;
            if (is_readable || is_writable) {
                if (properties.insert(name).second) {
                    column(name, 16);
                    column(name_of_value(member), 10);
                    output_ << (is_readable ? is_writable ? "read, write" : "read" : "write") << '\n';
                }
            } else if constexpr (member.Kind == introspective::MemberKind::Function) {
                column(name, 16);
                output_ << '(' << names_of(typename decltype(member)::Parameters()) << ')';
                if constexpr (!std::is_void_v<typename decltype(member)::Result>)
                    output_ << " -> " << type_name<std::remove_cvref_t<typename decltype(member)::Result>>();
                output_ << '\n';
            }
        });
    }
    template <class Member>
    static std::string name_of_value(Member member)
    {
        if constexpr (member.Kind == introspective::MemberKind::Data)
            return std::string(type_name<std::remove_cvref_t<typename Member::Type>>());
        else if constexpr (member.Kind == introspective::MemberKind::Function)
            return member.IsReadable ? names_of(introspective::TypeList<typename Member::Result>())
                                     : names_of(typename Member::Parameters());
        else
            return "";
    }
    template <class... Types>
    static std::string names_of(introspective::TypeList<Types...>)
    {
        std::string result;
        (void)std::initializer_list<int>{
            0, (result += (result.empty() ? "" : ", ") + name_or_nothing<std::remove_cvref_t<Types>>(), 0)...};
        return result;
    }
    template <class Type>
    static std::string name_or_nothing()
    {
        if constexpr (std::is_void_v<Type>)
            return "nothing";
        else
            return std::string(type_name<Type>());
    }

    void help()
    {
        output_ << "list                    all members\n"
                   "get NAME                shows a variable\n"
                   "set NAME VALUE          changes a variable\n"
                   "call NAME ARGUMENT...   calls a function\n"
                   "help NAME               what is known about a member\n"
                   "quit                    ends the program\n"
                   "A value with spaces stands in quotation marks: \"two words\".\n";
    }
    bool help(std::string const& name)
    {
        bool found = false;
        introspective::for_each<Class, introspective::All>([&](auto member) {
            if (member.IsOffered && member.ScriptName == name && !std::exchange(found, true))
                output_ << (member.Help.empty() ? "there is no description of this member" : std::string(member.Help)) << '\n';
        });
        return found || fail("there is no member '" + name + "', try: list");
    }

    Class& object_;
    std::ostream& output_;
    std::ostream& errors_;
    bool quit_ = false;
};

// Reads commands until the end of the input or until `quit`. With show_input each command is repeated in the output, so
// that the output of a file with commands looks like that of a conversation. The result is the number of commands that
// failed.
template <class Class>
int run(Class& object, std::istream& input, std::ostream& output, std::ostream& errors, bool show_input)
{
    Console<Class> console(object, output, errors);
    int failures = 0;
    std::string line;
    while (!console.wants_to_quit()) {
        if (!show_input)
            output << "> " << std::flush;
        if (!std::getline(input, line)) {
            if (!show_input)
                output << '\n';
            break;
        }
        if (show_input)
            output << "> " << line << '\n';
        failures += !console.execute(line);
    }
    return failures;
}

}  // namespace inspector

#endif  // EXAMPLES_INSPECTOR_H
