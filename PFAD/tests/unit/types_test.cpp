// Declarations and the places of arguments.
#include "support/fake.h"
#include "values/calling_convention.h"
#include "values/registers.h"

#include <gtest/gtest.h>

using namespace calltrace;
using namespace testing_support;

namespace {

class Declarations : public ::testing::Test {
protected:
    Types types;
    TypePtr integer = types.number("int", 4, true);
    TypePtr character = types.character("char");
};

TEST_F(Declarations, AreWrittenAsInTheSource) {
    const TypePtr toInteger = types.pointer(integer);
    EXPECT_EQ(declaration(integer, "n"), "int n");
    EXPECT_EQ(declaration(integer), "int");
    EXPECT_EQ(declaration(nullptr), "void");
    EXPECT_EQ(declaration(types.pointer(types.constant(nullptr)), "p"), "const void* p");
    EXPECT_EQ(declaration(types.pointer(types.function(integer, {integer})), "callback"), "int (*callback)(int)");
    EXPECT_EQ(declaration(types.pointer(types.function(integer, {integer}))), "int (*)(int)");
    EXPECT_EQ(declaration(types.pointer(types.array(character, 8)), "names"), "char (*names)[8]");
    EXPECT_EQ(declaration(types.to(TypeKind::Volatile, types.pointer(types.constant(toInteger))), "q"),
              "int* const* volatile q");
    EXPECT_EQ(declaration(types.constant(types.to(TypeKind::Volatile, integer)), "x"), "const volatile int x");
    EXPECT_EQ(declaration(types.to(TypeKind::Reference, types.constant(integer)), "r"), "const int& r");
    EXPECT_EQ(declaration(types.to(TypeKind::RvalueReference, toInteger), "r"), "int*&& r");
    EXPECT_EQ(declaration(types.to(TypeKind::Restrict, toInteger), "r"), "int* __restrict r");
    EXPECT_EQ(declaration(types.array(types.array(integer, 3), 2), "m"), "int m[2][3]");
    EXPECT_EQ(declaration(types.array(integer, std::nullopt), "m"), "int m[]");
    EXPECT_EQ(declaration(types.array(types.pointer(character), 2), "m"), "char* m[2]");
    EXPECT_EQ(declaration(types.to(TypeKind::Reference, types.array(integer, 4)), "m"), "int (&m)[4]");
    EXPECT_EQ(declaration(types.pointer(types.function(nullptr, {integer}, true)), "f"), "void (*f)(int, ...)");
    EXPECT_EQ(declaration(types.pointer(types.function(types.pointer(types.function(integer, {character})), {integer})), "f"),
              "int (*(*f)(int))(char)");
    EXPECT_EQ(declaration(types.alias("std::size_t", integer), "n"), "std::size_t n");
    Type& toMember = types.make(TypeKind::MemberPointer, "", 8);
    toMember.loaded.container = types.record("Item", 4, {});
    toMember.loaded.target = integer;
    EXPECT_EQ(declaration(&toMember, "m"), "int Item::* m");
    // A type that contains itself can only come from a damaged file.
    Type& self = types.make(TypeKind::Pointer, "", 8);
    self.loaded.target = &self;
    EXPECT_LT(declaration(&self, "p").size(), 1000u);
}

TEST_F(Declarations, OneSpellingForAllCompilers) {
    EXPECT_EQ(normalizedTypeName("long unsigned int"), "unsigned long");
    EXPECT_EQ(normalizedTypeName("long int"), "long");
    EXPECT_EQ(normalizedTypeName("short int"), "short");
    EXPECT_EQ(normalizedTypeName("long long unsigned int"), "unsigned long long");
    EXPECT_EQ(normalizedTypeName("vector<vector<int> >"), "vector<vector<int>>");
    EXPECT_EQ(normalizedTypeName("vector<long unsigned int, 3>"), "vector<unsigned long, 3>");
    EXPECT_EQ(normalizedTypeName("Box<const char *>"), "Box<const char*>");
    EXPECT_EQ(normalizedTypeName("Interval"), "Interval");
}

TEST_F(Declarations, ShortNamesOfStrings) {
    const std::string text = "std::__cxx11::basic_string<char, std::char_traits<char>, std::allocator<char>>";
    EXPECT_EQ(withShortNames(text + "::size"), "std::string::size");
    EXPECT_EQ(withShortNames("std::vector<" + text + ", std::allocator<" + text + ">>"),
              "std::vector<std::string, std::allocator<std::string>>");
    EXPECT_EQ(withShortNames("std::basic_string_view<char, std::char_traits<char>>"), "std::string_view");
    EXPECT_EQ(withShortNames("std::__cxx11::basic_string<wchar_t>"), "std::__cxx11::basic_string<wchar_t>");
    EXPECT_EQ(declaration(types.pointer(types.record(text, 32, {})), "p"), "std::string* p");
}

// The places in a short form: "rdi", "xmm0+rsi", "[16]" for the stack, "*rdi" for an address.
class Convention : public ::testing::Test {
protected:
    static std::string name(unsigned number) {
        static const char* const names[] = {"rax", "rdx", "rcx", "rbx", "rsi", "rdi", "rbp", "rsp", "r8", "r9"};
        if (number >= Registers::firstX87) return "st" + std::to_string(number - Registers::firstX87);
        if (number >= Registers::firstVector) return "xmm" + std::to_string(number - Registers::firstVector);
        return number < 10 ? names[number] : "?";
    }
    static std::string text(const PassedValue& value) {
        std::string out;
        switch (value.kind) {
            case PassedValue::Kind::Nothing: return "-";
            case PassedValue::Kind::OnStack: return "[" + std::to_string(value.stackOffset) + "]";
            case PassedValue::Kind::AddressOnStack: return "*[" + std::to_string(value.stackOffset) + "]";
            case PassedValue::Kind::AddressInRegister: out = "*"; break;
            case PassedValue::Kind::InRegisters: break;
        }
        for (const RegisterPart& part : value.parts) {
            if (out.size() > 1) out += "+";
            out += part.number == RegisterPart::onStack ? "[" + std::to_string(part.stackOffset) + "]" : name(part.number);
        }
        return out;
    }
    std::string layout(const std::vector<TypePtr>& arguments, TypePtr result = nullptr,
                       CompilerFamily compiler = CompilerFamily::Gcc) {
        const CallLayout places = layoutCall(result, arguments, compiler);
        std::string out;
        for (const PassedValue& place : places.arguments) out += text(place) + " ";
        return out + "-> " + text(places.result);
    }

    Types types;
    TypePtr i = types.number("int", 4, true);
    TypePtr l = types.number("long", 8, true);
    TypePtr q = types.number("__int128", 16, true);
    TypePtr f = types.floating("float", 4);
    TypePtr d = types.floating("double", 8);
    TypePtr x = types.floating("long double", 16);
};

TEST_F(Convention, Numbers) {
    EXPECT_EQ(layout({i, l, i, i, i, i, i, l}), "rdi rsi rdx rcx r8 r9 [0] [8] -> -");
    EXPECT_EQ(layout({d, d, f, d, d, d, d, d, d, f}, d), "xmm0 xmm1 xmm2 xmm3 xmm4 xmm5 xmm6 xmm7 [0] [8] -> xmm0");
    EXPECT_EQ(layout({i, d, i, f}, i), "rdi xmm0 rsi xmm1 -> rax");
    EXPECT_EQ(layout({x, i, x}, x), "[0] rdi [16] -> st0");
    EXPECT_EQ(layout({q, i}, q), "rdi+rsi rdx -> rax+rdx");
    // A long double is aligned to 16 bytes.
    EXPECT_EQ(layout({i, i, i, i, i, i, i, x}), "rdi rsi rdx rcx r8 r9 [0] [16] -> -");
}

TEST_F(Convention, LastRegisterAndAnInt128) {
    EXPECT_EQ(layout({i, i, i, i, i, q, i, i}), "rdi rsi rdx rcx r8 [0] r9 [16] -> -");
    EXPECT_EQ(layout({i, i, i, i, i, q, i, i}, nullptr, CompilerFamily::Clang), "rdi rsi rdx rcx r8 [0] [16] [24] -> -");
    const TypePtr mixed = types.record("Mixed", 16, {Types::member("i", i, 0), Types::member("d", d, 8)});
    EXPECT_EQ(layout({i, i, i, i, i, q, mixed, i}, nullptr, CompilerFamily::Clang),
              "rdi rsi rdx rcx r8 [0] [16]+xmm0 [24] -> -");
}

TEST_F(Convention, Structures) {
    const auto pair = [&](TypePtr a, std::uint64_t at, TypePtr b, std::uint64_t size) {
        return types.record("Pair", size, {Types::member("a", a, 0), Types::member("b", b, at)});
    };
    EXPECT_EQ(layout({pair(i, 4, i, 8)}, pair(i, 4, i, 8)), "rdi -> rax");
    EXPECT_EQ(layout({pair(l, 8, l, 16)}, pair(l, 8, l, 16)), "rdi+rsi -> rax+rdx");
    EXPECT_EQ(layout({pair(d, 8, d, 16)}, pair(d, 8, d, 16)), "xmm0+xmm1 -> xmm0+xmm1");
    EXPECT_EQ(layout({pair(f, 4, f, 8)}), "xmm0 -> -");
    EXPECT_EQ(layout({pair(d, 8, i, 16)}, pair(d, 8, i, 16)), "xmm0+rdi -> xmm0+rax");
    EXPECT_EQ(layout({pair(i, 8, d, 16)}, pair(i, 8, d, 16)), "rdi+xmm0 -> rax+xmm0");
    // One word with both kinds counts as whole number.
    EXPECT_EQ(layout({pair(f, 4, i, 8)}), "rdi -> -");
    // Too large for registers; the place of the result takes the first register.
    const TypePtr large = types.record("Large", 24, {Types::member("v", types.array(l, 3), 0)});
    EXPECT_EQ(layout({large, i}, large), "[0] rsi -> *rax");
    EXPECT_EQ(layout({types.record("Wide", 16, {Types::member("v", x, 0)})}), "[0] -> -");
    // All or nothing: a structure is not divided between registers and stack.
    EXPECT_EQ(layout({i, i, i, i, i, pair(l, 8, l, 16), i}), "rdi rsi rdx rcx r8 [0] r9 -> -");
    // No values, no place.
    EXPECT_EQ(layout({types.record("Empty", 1, {}), i}), "- rdi -> -");
}

TEST_F(Convention, ObjectsThatCannotBeCopiedByBytes) {
    Type& owner = const_cast<Type&>(*types.record("Owner", 4, {Types::member("id", i, 0)}));
    owner.passing = Passing::ByReference;
    EXPECT_EQ(layout({&owner, i}, &owner), "*rsi rdx -> *rax");
    EXPECT_EQ(layout({i, i, i, i, i, i, &owner}), "rdi rsi rdx rcx r8 r9 *[0] -> -");
}

}  // namespace
