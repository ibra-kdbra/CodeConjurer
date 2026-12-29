// Reflective classes in a header that several files and a shared library include.
#ifndef TESTS_SEVERAL_SHAPE_H
#define TESTS_SEVERAL_SHAPE_H

#include <introspective.h>

#include <cstddef>
#include <string>

struct Shape : introspective::Introspective<Shape> {
    MemDeclReadwrite(name, std::string) = "shape";
    MemDeclReadwrite(static inline number_of_shapes, int) = 3;
    FnDecl(static twice, (int a) -> int) { return 2 * a; }
    FnDecl(size, () const -> std::size_t) { return name.size(); }
    FnDecl(size, (int factor) const -> std::size_t) { return name.size() * std::size_t(factor); }
};
template <class T>
struct Box : introspective::Introspective<Box<T>, Shape> {
    MemDeclReadwrite(content, T) = {};
};
struct Point {
    int x, y;
};
INTROSPECT(Point, x, y);

using ScriptFn = long (*)(void*);
template <>
struct introspective::ArgsMarshalling<ScriptFn> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(void*) { return true; }
    template <bool isStatic, typename Arg>
    static auto FromEmbedded(void* object, std::size_t) -> std::remove_cvref_t<Arg>&
    {
        return *static_cast<std::remove_cvref_t<Arg>*>(object);
    }
    template <typename R>
    static long ToEmbedded(void*, R value)
    {
        if constexpr (std::is_arithmetic_v<R>)
            return long(value);
        else
            return -2;
    }
    static long ToEmbedded(void*) { return 0; }
    static long FailExtracted(void*) { return -1; }
};

// What a file finds out about the classes.
struct Findings {
    std::string names;
    int (*twice)(int);
    std::size_t (Shape::*size)() const;
    int const* number_of_shapes;
    introspective::MarshalledFn<ScriptFn> const* functions;
    std::size_t function_count;
    ScriptFn call_size;
    introspective::RuntimeClass const* runtime_class;
};

inline constexpr auto box_functions = introspective::MarshalledFns<ScriptFn>(Box<int>::GetMembers());

template <class... Classes>
std::string names_of_members()
{
    std::string result;
    auto const add = [&](auto member) { result += std::string(member.Name) + ' '; };
    (introspective::for_each<Classes>(add), ...);
    return result;
}

inline Findings find_out()
{
    return {names_of_members<Shape, Box<int>, Box<double>, Point>(),
            introspective::member_named<Shape, "twice">().Stencilled(),
            introspective::member_named<Shape, "size", std::size_t() const>().Stencilled(),
            introspective::member_named<Shape, "number_of_shapes">().Stencilled(),
            box_functions.data(),
            box_functions.size(),
            box_functions[3].Fn,
            &introspective::RuntimeClassOf<Shape>};
}

Findings from_other_file();
Findings from_library();

#endif  // TESTS_SEVERAL_SHAPE_H
