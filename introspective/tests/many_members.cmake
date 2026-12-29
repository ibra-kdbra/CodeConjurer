# Writes a test with classes that have many members, or members far from each other, or all in one line:
#     cmake -D OUTPUT=file.cpp [-D SIZES="1;2"] [-D GAPS="0;500"] -P many_members.cmake

cmake_policy(VERSION 3.16)

if(NOT DEFINED SIZES)
    set(SIZES 1 2 59 60 61 100 250)
endif()
if(NOT DEFINED GAPS)
    set(GAPS 0 1 34 35 36 500)
endif()

set(text [[
// Written by many_members.cmake.
#include <introspective.h>

#include <string>

#include <gtest/gtest.h>

using ScriptFn = int (*)(int*);
template <>
struct introspective::ArgsMarshalling<ScriptFn> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(int*) { return true; }
    template <bool isStatic, typename Arg>
    static auto FromEmbedded(int* values, std::size_t where)
    {
        if constexpr (std::is_class_v<std::remove_cvref_t<Arg>>)
            return std::remove_cvref_t<Arg>();
        else
            return Arg(values[where]);
    }
    template <typename R>
    static int ToEmbedded(int*, R value) { return int(value); }
    static int ToEmbedded(int*) { return 0; }
    static int FailExtracted(int*) { return -1; }
};

// Member number i is a variable with the value i, or a function that adds i to its argument, or a static function.
template <class T, std::size_t Size>
void check()
{
    static_assert(introspective::count<T> == Size);
    static_assert(introspective::member_at<T, Size - 1>().Name.starts_with("m"));
    T const object;
    int number = 0;
    introspective::for_each<T>([&](auto member) {
        EXPECT_EQ(member.Name, "m" + std::to_string(number));
        if constexpr (member.Kind == introspective::MemberKind::Data)
            EXPECT_EQ(member.get(object), number);
        else if constexpr (member.IsStatic)
            EXPECT_EQ(member.call(1000), number + 1000);
        else
            EXPECT_EQ(member.call(object, 2000), number + 2000);
        ++number;
    });
    EXPECT_EQ(number, int(Size));
    static constexpr auto functions = introspective::MarshalledFns<ScriptFn>(T::GetMembers());
    static_assert(functions.size() == Size);
    int values[2] = {3000, 3000};
    for (std::size_t i = 0; i < Size; ++i) {
        EXPECT_EQ(functions[i].Name, "m" + std::to_string(i));
        EXPECT_EQ(functions[i].Fn(values), int(i) + (i % 3 == 0 ? 0 : 3000));
    }
    static constexpr auto by_name = introspective::DispatchedFns<ScriptFn>(T::GetMembers());
    static_assert(by_name.size() == Size && by_name[Size - 1].Name == functions[Size - 1].Name);
}
]])

function(add_class name size separator)
    set(body "")
    set(number 0)
    while(number LESS size)
        math(EXPR kind "${number} % 3")
        if(kind EQUAL 0)
            string(APPEND body "    MemDeclReadonly(m${number}, int) = ${number};")
        elseif(kind EQUAL 1)
            string(APPEND body "    FnDecl(m${number}, (int a) const -> int) { return a + ${number}; }")
        else()
            string(APPEND body "    FnDecl(static m${number}, (int a) -> int) { return a + ${number}; }")
        endif()
        string(APPEND body "${separator}")
        math(EXPR number "${number} + 1")
    endwhile()
    string(APPEND text "\nstruct ${name} : introspective::Introspective<${name}> {\n${body}\n};\n")
    string(APPEND text "TEST(ManyMembers, ${name}) { check<${name}, ${size}>(); }\n")
    set(text "${text}" PARENT_SCOPE)
endfunction()

foreach(size IN LISTS SIZES)
    add_class("Size${size}" ${size} "\n")
endforeach()
foreach(gap IN LISTS GAPS)
    string(REPEAT "\n" ${gap} lines)
    add_class("Gap${gap}" 7 "\n${lines}")
endforeach()
add_class(OneLine 64 " ")

# The list of INTROSPECT and template(): eight entries are read in one step, 2048 are the limit.
string(APPEND text "\n#define INTROSPECTIVE_TEST_ENTRY(context, entry) context + entry\n")
string(APPEND text "template <std::size_t Size>\nconstexpr bool counts_up(int const (&list)[Size])\n{\n")
string(APPEND text "    for (std::size_t i = 0; i < Size; ++i)\n        if (list[i] != 5 + int(i))\n            return false;\n")
string(APPEND text "    return true;\n}\n")
foreach(size IN ITEMS 1 7 8 9 16 17 64 65 2047 2048)
    math(EXPR last "${size} - 1")
    set(entries "")
    foreach(entry RANGE ${last})
        string(APPEND entries ", ${entry}")
    endforeach()
    string(APPEND text "constexpr int list${size}[] = {INTROSPECTIVE_EACH(INTROSPECTIVE_TEST_ENTRY, 5${entries})};\n")
    string(APPEND text "static_assert(sizeof(list${size}) == ${size} * sizeof(int) && counts_up(list${size}));\n")
endforeach()

file(WRITE "${OUTPUT}" "${text}")
