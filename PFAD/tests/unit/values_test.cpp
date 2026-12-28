// Values from a memory image, without a program.
#include "support/fake.h"
#include "values/text.h"
#include "values/value.h"

#include <cmath>
#include <gtest/gtest.h>
#include <limits>

using namespace calltrace;
using namespace testing_support;

namespace {

class Values : public ::testing::Test {
protected:
    template <typename T>
    std::string show(TypePtr type, const T& value) {
        memory.putValue(0x1000, value);
        return at(type, 0x1000);
    }
    std::string at(TypePtr type, std::uint64_t address) {
        return toText(ValueReader(limits, symbols).read(type, Place::inMemory(memory, address)));
    }
    std::string jsonAt(TypePtr type, std::uint64_t address) {
        return toJson(ValueReader(limits, symbols).read(type, Place::inMemory(memory, address)));
    }

    // Shows the text at 0x5000.
    std::string textAt(TypePtr characterType) {
        memory.putValue(0x1000, std::uint64_t{0x5000});
        return at(types.pointer(characterType), 0x1000);
    }
    std::string text(const std::string& bytes) {
        memory.put(0x5000, bytes);
        return textAt(character);
    }

    Types types;
    FakeMemory memory;
    ValueLimits limits;
    ValueReader::SymbolLookup symbols = [](std::uint64_t address) {
        return address == 0x401136 ? std::string("shop::digits") : std::string();
    };
    TypePtr integer = types.number("int", 4, true);
    TypePtr character = types.character("char");
};


TEST_F(Values, WholeNumbersOfAllSizesAndSigns) {
    const auto check = [&](auto example, const char* name) {
        using T = decltype(example);
        const TypePtr type = types.number(name, sizeof(T), std::is_signed_v<T>);
        for (const T value : {std::numeric_limits<T>::min(), std::numeric_limits<T>::max(), T(0), T(1), T(-1), T(-7)})
            EXPECT_EQ(show(type, value), std::to_string(value)) << name;
    };
    check(static_cast<short>(0), "short");
    check(static_cast<unsigned short>(0), "unsigned short");
    check(0, "int");
    check(0u, "unsigned int");
    check(0l, "long");
    check(0ul, "unsigned long");
    check(static_cast<signed char>(0), "number of one byte");
    check(static_cast<unsigned char>(0), "number of one byte");
    EXPECT_EQ(show(types.number("unsigned int", 4, false), 4000000000u), "4000000000");

    const unsigned __int128 top = static_cast<unsigned __int128>(1) << 127;
    EXPECT_EQ(show(types.number("__int128", 16, true), top), "-170141183460469231731687303715884105728");
    EXPECT_EQ(show(types.number("__int128", 16, true), top - 1), "170141183460469231731687303715884105727");
    EXPECT_EQ(show(types.number("unsigned __int128", 16, false), top + (top - 1)), "340282366920938463463374607431768211455");
}

TEST_F(Values, Characters) {
    const TypePtr plainUnsigned = types.character("unsigned char", 1, false);
    EXPECT_EQ(show(character, 'A'), "65 'A'");
    EXPECT_EQ(show(character, '\n'), "10 '\\n'");
    EXPECT_EQ(show(character, '\''), "39 '\\''");
    EXPECT_EQ(show(character, '\\'), "92 '\\\\'");
    EXPECT_EQ(show(character, '"'), "34 '\"'");
    EXPECT_EQ(show(character, '\0'), "0 '\\0'");
    EXPECT_EQ(show(character, '\x7f'), "127 '\\x7f'");
    EXPECT_EQ(show(character, char(-28)), "-28");
    EXPECT_EQ(show(character, char(-128)), "-128");
    EXPECT_EQ(show(plainUnsigned, 'A'), "65 'A'");
    EXPECT_EQ(show(plainUnsigned, ' '), "32 ' '");
    EXPECT_EQ(show(plainUnsigned, '~'), "126 '~'");
    EXPECT_EQ(show(plainUnsigned, '\n'), "10");
    EXPECT_EQ(show(plainUnsigned, '\x7f'), "127");
    EXPECT_EQ(show(plainUnsigned, char(228)), "228");
    EXPECT_EQ(show(types.character("char32_t", 4, false), U'\u20ac'), "8364 '\u20ac'");
    EXPECT_EQ(show(types.character("char16_t", 2, false), u'\u00e4'), "228 '\u00e4'");
    EXPECT_EQ(show(types.character("char16_t", 2, false), char16_t(0xd800)), "55296");
    EXPECT_EQ(show(types.character("char32_t", 4, false), 0xffffffffu), "4294967295");
    EXPECT_EQ(show(types.character("wchar_t", 4, true), -1), "-1");
}

TEST_F(Values, TruthValues) {
    const TypePtr type = &types.make(TypeKind::Boolean, "bool", 1);
    EXPECT_EQ(show(type, true), "true");
    EXPECT_EQ(show(type, false), "false");
    EXPECT_EQ(show(type, '\7'), "bool(7)");
    EXPECT_EQ(show(type, '\xff'), "bool(255)");
}

TEST_F(Values, FloatingPointNumbers) {
    const TypePtr single = types.floating("float", 4);
    const TypePtr twice = types.floating("double", 8);
    const TypePtr extended = types.floating("long double", 16);
    EXPECT_EQ(show(single, 0.1f), "0.1");
    EXPECT_EQ(show(single, 16777216.0f), "16777216");
    EXPECT_EQ(show(single, 3.4028235e38f), "3.4028235e+38");
    EXPECT_EQ(show(single, 1e-45f), "1e-45");
    EXPECT_EQ(show(twice, 0.1), "0.1");
    EXPECT_EQ(show(twice, 2.5), "2.5");
    EXPECT_EQ(show(twice, 1e100), "1e+100");
    EXPECT_EQ(show(twice, -0.0), "-0");
    EXPECT_EQ(show(twice, 0.0), "0");
    EXPECT_EQ(show(twice, 0.1 + 0.2), "0.30000000000000004");
    EXPECT_EQ(show(twice, std::numeric_limits<double>::max()), "1.7976931348623157e+308");
    EXPECT_EQ(show(twice, std::numeric_limits<double>::denorm_min()), "5e-324");
    EXPECT_EQ(show(twice, std::numeric_limits<double>::infinity()), "inf");
    EXPECT_EQ(show(twice, -std::numeric_limits<double>::infinity()), "-inf");
    EXPECT_EQ(show(twice, std::numeric_limits<double>::quiet_NaN()), "nan");
    EXPECT_EQ(show(twice, -std::numeric_limits<double>::quiet_NaN()), "nan");
    EXPECT_EQ(show(extended, 0.1l), "0.1");
    EXPECT_EQ(show(extended, 1.0l / 3), "0.33333333333333333334");
    EXPECT_EQ(show(extended, std::numeric_limits<long double>::max()), "1.189731495357231765e+4932");
    // A pattern no calculation gives: the highest bit of the fraction is missing.
    std::array<std::uint8_t, 16> invalid{};
    invalid[8] = 1;
    EXPECT_EQ(show(extended, invalid), "nan");

    EXPECT_EQ(show(types.floating("_Float16", 2), std::uint16_t(0x3c00)), "1");
    EXPECT_EQ(show(types.floating("_Float16", 2), std::uint16_t(0x7bff)), "65504");
    EXPECT_EQ(show(types.floating("_Float16", 2), std::uint16_t(0x8001)), "-5.9604645e-08");
    EXPECT_EQ(show(types.floating("_Float16", 2), std::uint16_t(0xfc00)), "-inf");
    EXPECT_EQ(show(types.floating("std::bfloat16_t", 2), std::uint16_t(0)), "0");
    const __float128 third = static_cast<__float128>(1) / 3;
    EXPECT_EQ(show(types.floating("__float128", 16), third), "0.3333333333333333333333333333333333");

    const TypePtr complex = &types.make(TypeKind::ComplexFloat, "double complex", 16);
    EXPECT_EQ(show(complex, std::array<double, 2>{1.5, -2}), "1.5-2i");
    EXPECT_EQ(show(complex, std::array<double, 2>{-0.5, 2}), "-0.5+2i");
}

// Whatever is written must give the same number again.
TEST_F(Values, ShortestNumbersAreExact) {
    std::uint64_t state = 1;
    for (int i = 0; i < 20000; ++i) {
        state = state * 6364136223846793005u + 1442695040888963407u;
        const std::uint64_t bits = state ^ state >> 29;
        double value;
        std::memcpy(&value, &bits, sizeof value);
        if (!std::isfinite(value)) continue;
        ASSERT_EQ(std::strtod(shortest(value).c_str(), nullptr), value);
        float narrow;
        std::memcpy(&narrow, &bits, sizeof narrow);
        if (!std::isfinite(narrow)) continue;
        ASSERT_EQ(std::strtof(shortest(narrow).c_str(), nullptr), narrow);
    }
}

TEST_F(Values, Enumerations) {
    Type& kind = types.make(TypeKind::Enumeration, "shop::Kind", 4);
    kind.isScoped = true;
    kind.isSigned = true;
    kind.loaded.enumerators = {{"food", 1}, {"tool", 2}, {"bad", static_cast<std::uint64_t>(-1)}};
    EXPECT_EQ(show(&kind, 1), "shop::Kind::food");
    EXPECT_EQ(show(&kind, 2), "shop::Kind::tool");
    EXPECT_EQ(show(&kind, -1), "shop::Kind::bad");
    EXPECT_EQ(show(&kind, 7), "shop::Kind(7)");
    EXPECT_EQ(show(&kind, -7), "shop::Kind(-7)");
    EXPECT_EQ(show(&kind, 0), "shop::Kind(0)");
    EXPECT_EQ(show(&kind, 3), "shop::Kind::food|shop::Kind::tool");

    Type& flags = types.make(TypeKind::Enumeration, "Mode", 1);
    flags.loaded.enumerators = {{"none", 0}, {"read", 1}, {"write", 2}, {"both", 3}, {"run", 128}};
    EXPECT_EQ(show(&flags, '\0'), "none");
    EXPECT_EQ(show(&flags, '\3'), "both");
    EXPECT_EQ(show(&flags, '\x83'), "read|write|run");
    EXPECT_EQ(show(&flags, '\x84'), "Mode(132)");
    Type& nameless = types.make(TypeKind::Enumeration, "", 4);
    EXPECT_EQ(show(&nameless, 5), "(anonymous enum)(5)");
}

TEST_F(Values, TextOfDifferentLength) {
    for (const std::size_t length : {0u, 1u, 7u, 8u, 9u, 79u, 80u}) {
        const std::string content(length, 'x');
        EXPECT_EQ(text(content + '\0' + "behind"), "\"" + content + "\"");
        // The terminating zero is the last byte that can be read.
        EXPECT_EQ(text(content + '\0'), "\"" + content + "\"");
    }
    const std::string shown = "\"" + std::string(80, 'x') + "\"...";
    EXPECT_EQ(text(std::string(81, 'x') + '\0'), shown);
    EXPECT_EQ(text(std::string(100000, 'x')), shown);
    // Without an end in the readable memory.
    EXPECT_EQ(text("abc"), "\"abc\"... (not readable)");
    limits.characters = 0;
    EXPECT_EQ(text("abc"), "\"\"...");
    EXPECT_EQ(text(std::string(1, '\0')), "\"\"");
    limits.characters = 200;
    EXPECT_EQ(text(std::string(150, 'x') + '\0'), "\"" + std::string(150, 'x') + "\"");
}

TEST_F(Values, TextWithSpecialCharacters) {
    using namespace std::string_literals;
    EXPECT_EQ(text("a\nb\tc\"d\\e\x01"s + '\0'), R"("a\nb\tc\"d\\e\x01")");
    EXPECT_EQ(text("it's"s + '\0'), "\"it's\"");
    EXPECT_EQ(text("\x1b[31m\x7f\r"s + '\0'), R"("\x1b[31m\x7f\r")");
    // The number of an escape always has two digits.
    EXPECT_EQ(text("\x01" "1"s + '\0'), R"("\x011")");
    EXPECT_EQ(text("Gr\u00f6\u00dfe \u20ac \U0001f600"s + '\0'), "\"Gr\u00f6\u00dfe \u20ac \U0001f600\"");
    // Damaged UTF-8: single bytes, too long forms, halves of a pair, too large, cut off.
    EXPECT_EQ(text("\xff"s + '\0'), R"("\xff")");
    EXPECT_EQ(text("\xc0\x80"s + '\0'), R"("\xc0\x80")");
    EXPECT_EQ(text("\xed\xa0\x80"s + '\0'), R"("\xed\xa0\x80")");
    EXPECT_EQ(text("\xf4\x90\x80\x80"s + '\0'), R"("\xf4\x90\x80\x80")");
    EXPECT_EQ(text("\xe2\x82"s + '\0'), R"("\xe2\x82")");
    // Characters that control a terminal or turn the direction of writing.
    EXPECT_EQ(text("\u0085\u202e"s + '\0'), R"("\xc2\x85\xe2\x80\xae")");
    // The limit counts characters, and does not cut one in half.
    limits.characters = 3;
    EXPECT_EQ(text("\u00e4\u00f6\u00fc"s + '\0'), "\"\u00e4\u00f6\u00fc\"");
    EXPECT_EQ(text("\u00e4\u00f6\u00fc\u00df"s + '\0'), "\"\u00e4\u00f6\u00fc\"...");
}

TEST_F(Values, WideText) {
    memory.putValue(0x5000, U"a\u20ac\n");
    EXPECT_EQ(textAt(types.character("wchar_t", 4)), "L\"a\u20ac\\n\"");
    EXPECT_EQ(textAt(types.character("char32_t", 4, false)), "U\"a\u20ac\\n\"");
    memory.putValue(0x5000, u"\U0001f600!");
    EXPECT_EQ(textAt(types.character("char16_t", 2, false)), "u\"\U0001f600!\"");
    memory.putValue(0x5000, std::array<std::uint32_t, 3>{0x110000, 0xd800, 0});
    EXPECT_EQ(textAt(types.character("char32_t", 4, false)), "U\"\ufffd\ufffd\"");
    memory.putValue(0x5000, std::array<std::uint16_t, 3>{0xd83d, 'x', 0});
    EXPECT_EQ(textAt(types.character("char16_t", 2, false)), "u\"\ufffdx\"");
}

TEST_F(Values, TextInArrays) {
    memory.put(0x5000, std::string("abc\0\0\0", 6));
    EXPECT_EQ(at(types.array(character, 6), 0x5000), "\"abc\"");
    EXPECT_EQ(at(types.array(character, 3), 0x5000), "\"abc\"");
    EXPECT_EQ(at(types.array(character, 2), 0x5000), "\"ab\"");
    EXPECT_EQ(at(types.array(character, 0), 0x5000), "\"\"");
    EXPECT_EQ(at(types.array(types.character("unsigned char", 1, false), 3), 0x5000), "[97 'a', 98 'b', 99 'c']");
    const TypePtr byte = types.alias("uint8_t", types.character("unsigned char", 1, false));
    EXPECT_EQ(at(types.array(byte, 1), 0x5000), "[97 'a']");
}

TEST_F(Values, Pointers) {
    const TypePtr toInteger = types.pointer(integer);
    memory.putValue(0x5000, -1);
    EXPECT_EQ(show(toInteger, std::uint64_t{0x5000}), "0x5000 -> -1");
    EXPECT_EQ(show(toInteger, std::uint64_t{0}), "nullptr");
    EXPECT_EQ(show(toInteger, std::uint64_t{0x10}), "0x10 (not readable)");
    EXPECT_EQ(show(toInteger, ~std::uint64_t{0}), "0xffffffffffffffff (not readable)");
    // Readable is only a part of the value.
    memory.put(0x7000, "\1\2\3");
    EXPECT_EQ(show(toInteger, std::uint64_t{0x7000}), "0x7000 (not readable)");
    EXPECT_EQ(show(types.pointer(nullptr), std::uint64_t{0x5000}), "0x5000");
    EXPECT_EQ(show(types.pointer(nullptr), std::uint64_t{0}), "nullptr");
    EXPECT_EQ(show(types.pointer(types.constant(nullptr)), std::uint64_t{0x10}), "0x10");
    EXPECT_EQ(show(types.pointer(character), std::uint64_t{0x10}), "0x10 (not readable)");
    EXPECT_EQ(show(types.pointer(character), std::uint64_t{0}), "nullptr");
    // The nesting limit.
    memory.putValue(0x6000, std::uint64_t{0x5000});
    memory.putValue(0x6100, std::uint64_t{0x6000});
    EXPECT_EQ(show(types.pointer(toInteger), std::uint64_t{0x6000}), "0x6000 -> 0x5000 -> -1");
    EXPECT_EQ(show(types.pointer(types.pointer(toInteger)), std::uint64_t{0x6100}), "0x6100 -> 0x6000 -> 0x5000 -> ...");
    // Functions.
    const TypePtr toFunction = types.pointer(types.function(integer, {integer}));
    EXPECT_EQ(show(toFunction, std::uint64_t{0x401136}), "0x401136 <shop::digits>");
    EXPECT_EQ(show(toFunction, std::uint64_t{0x500000}), "0x500000");
    EXPECT_EQ(show(toFunction, std::uint64_t{0}), "nullptr");
    // The class is only declared.
    Type& hidden = types.make(TypeKind::Structure, "Hidden");
    hidden.isIncomplete = true;
    EXPECT_EQ(show(types.pointer(&hidden), std::uint64_t{0x5000}), "0x5000");
}

TEST_F(Values, References) {
    const TypePtr reference = types.to(TypeKind::Reference, types.constant(integer));
    memory.putValue(0x5000, 42);
    EXPECT_EQ(show(reference, std::uint64_t{0x5000}), "42");
    EXPECT_EQ(show(types.to(TypeKind::RvalueReference, integer), std::uint64_t{0x5000}), "42");
    EXPECT_EQ(show(reference, std::uint64_t{0x10}), "0x10 (not readable)");
    EXPECT_EQ(show(reference, std::uint64_t{0}), "0x0 (not readable)");
}

TEST_F(Values, Structures) {
    const TypePtr item = types.record("Item", 24, {Types::member("name", types.pointer(types.constant(character)), 0),
                                                   Types::member("count", integer, 8),
                                                   Types::member("price", types.floating("double", 8), 16)});
    struct Item {
        std::uint64_t name;
        int count;
        double price;
    };
    memory.put(0x5000, std::string("nail\n5 cm\0", 10));
    EXPECT_EQ(show(item, Item{0x5000, 100, 0.05}), "{name = \"nail\\n5 cm\", count = 100, price = 0.05}");
    EXPECT_EQ(show(types.record("Empty", 1, {}), '\0'), "{}");
    // Only the first member lies in readable memory.
    memory.put(0x7ff8, std::string(8, '\0'));
    EXPECT_EQ(at(item, 0x7ff8), "{name = nullptr, count = (not readable), price = (not readable)}");
    EXPECT_EQ(at(item, 0x9000), "(not readable)");
    memory.putValue(0x1800, std::uint64_t{0x9000});
    EXPECT_EQ(at(types.pointer(item), 0x1800), "0x9000 (not readable)");
}

TEST_F(Values, BaseClassesAndBitFields) {
    const TypePtr base = types.record("Base", 4, {Types::member("a", integer, 0)});
    Member part = Types::member("Base", base, 0);
    part.isBase = true;
    const TypePtr small = types.number("unsigned int", 4, false);
    const TypePtr derived =
        types.record("Derived", 8, {part, Types::bits("low", integer, 32, 3), Types::bits("high", small, 35, 3),
                                    Types::bits("across", integer, 38, 5)});
    // low = -1 (111), high = 5 (101), across = -16 (10000)
    const std::uint32_t bits = 7u | 5u << 3 | 16u << 6;
    EXPECT_EQ(show(derived, std::array<std::uint32_t, 2>{9, bits}), "{Base = {a = 9}, low = -1, high = 5, across = -16}");
}

TEST_F(Values, Unions) {
    const TypePtr either = types.record("Either", 4, {Types::member("i", integer, 0),
                                                      Types::member("f", types.floating("float", 4), 0)},
                                        TypeKind::Union);
    EXPECT_EQ(show(either, 1.0f), "{i = 1065353216 | f = 1}");
}

TEST_F(Values, Arrays) {
    std::array<int, 9> numbers{1, 2, 3, 4, 5, 6, 7, 8, 9};
    memory.putValue(0x5000, numbers);
    EXPECT_EQ(at(types.array(integer, 3), 0x5000), "[1, 2, 3]");
    EXPECT_EQ(at(types.array(integer, 8), 0x5000), "[1, 2, 3, 4, 5, 6, 7, 8]");
    EXPECT_EQ(at(types.array(integer, 9), 0x5000), "[1, 2, 3, 4, 5, 6, 7, 8, ...]");
    EXPECT_EQ(at(types.array(integer, 0), 0x5000), "[]");
    EXPECT_EQ(at(types.array(integer, std::nullopt), 0x5000), "[...]");
    EXPECT_EQ(at(types.array(types.array(integer, 3), 2), 0x5000), "[[1, 2, 3], [4, 5, 6]]");
    // Behind the readable memory there is nothing.
    limits.elements = 20;
    EXPECT_EQ(at(types.array(integer, 12), 0x5000), "[1, 2, 3, 4, 5, 6, 7, 8, 9, (not readable), ...]");
    limits.elements = 0;
    EXPECT_EQ(at(types.array(integer, 3), 0x5000), "[...]");
}

TEST_F(Values, SeveralElementsBehindAPointer) {
    memory.putValue(0x5000, std::array<int, 4>{1, 2, 3, 4});
    memory.putValue(0x1000, std::uint64_t{0x5000});
    memory.putValue(0x1008, std::uint64_t{0});
    memory.putValue(0x1010, std::uint64_t{0x10});
    limits.elements = 2;
    const auto sequence = [&](std::uint64_t address, std::uint64_t count, bool exact) {
        ValueReader reader(limits);
        return toText(reader.readSequence(types.pointer(integer), Place::inMemory(memory, address), count, exact));
    };
    EXPECT_EQ(sequence(0x1000, 3, true), "0x5000 -> [1, 2, 3]");
    EXPECT_EQ(sequence(0x1000, 3, false), "0x5000 -> [1, 2, ...]");
    EXPECT_EQ(sequence(0x1000, 0, true), "0x5000 -> []");
    EXPECT_EQ(sequence(0x1000, 6, true), "0x5000 -> [1, 2, 3, 4, (not readable), ...]");
    EXPECT_EQ(sequence(0x1008, 3, true), "nullptr");
    EXPECT_EQ(sequence(0x1010, 3, true), "0x10 (not readable)");
}

TEST_F(Values, MemberPointers) {
    const TypePtr item = types.record("Item", 8, {Types::member("name", integer, 0), Types::member("count", integer, 4)});
    Type& toMember = types.make(TypeKind::MemberPointer, "", 8);
    toMember.loaded.container = item;
    toMember.loaded.target = integer;
    EXPECT_EQ(show(&toMember, std::uint64_t{4}), "&Item::count");
    EXPECT_EQ(show(&toMember, std::uint64_t{0}), "&Item::name");
    EXPECT_EQ(show(&toMember, ~std::uint64_t{0}), "nullptr");
    EXPECT_EQ(show(&toMember, std::uint64_t{6}), "&Item::(offset 6)");
    Type& toFunction = types.make(TypeKind::MemberPointer, "", 16);
    toFunction.loaded.container = item;
    toFunction.loaded.target = types.function(nullptr, {});
    EXPECT_EQ(show(&toFunction, std::array<std::uint64_t, 2>{0x401136, 0}), "&shop::digits");
    EXPECT_EQ(show(&toFunction, std::array<std::uint64_t, 2>{17, 0}), "&Item::(virtual function 2)");
    EXPECT_EQ(show(&toFunction, std::array<std::uint64_t, 2>{0, 0}), "nullptr");
}

TEST_F(Values, RingsEndAtTheNestingLimit) {
    Type& node = types.make(TypeKind::Structure, "Node", 16);
    node.loaded.members = {Types::member("value", integer, 0), Types::member("next", types.pointer(&node), 8)};
    struct Node {
        std::uint64_t value;
        std::uint64_t next;
    };
    memory.putValue(0x5000, Node{1, 0x6000});
    memory.putValue(0x6000, Node{2, 0x5000});
    memory.putValue(0x1000, std::uint64_t{0x5000});
    const TypePtr start = types.pointer(&node);
    EXPECT_EQ(at(start, 0x1000), "0x5000 -> {value = 1, next = 0x6000 -> ...}");
    limits.nesting = 4;
    EXPECT_EQ(at(start, 0x1000), "0x5000 -> {value = 1, next = 0x6000 -> {value = 2, next = 0x5000 -> ...}}");
    limits.nesting = 0;
    EXPECT_EQ(at(start, 0x1000), "0x5000 -> ...");
    EXPECT_EQ(at(&node, 0x5000), "{...}");
    limits.nesting = 1000000;
    EXPECT_LT(at(start, 0x1000).size(), 100000u);
}

TEST_F(Values, HugeTypesEnd) {
    // An array of structures with arrays of structures ...: as a tree this has millions of leaves.
    TypePtr type = integer;
    std::uint64_t size = 4;
    for (int level = 0; level < 12; ++level) {
        size *= 100;
        type = types.record("Level", size, {Types::member("all", types.array(type, 100), 0)});
    }
    memory.put(0x5000, std::string(4096, '\1'));
    limits.elements = 100;
    limits.nesting = 100;
    EXPECT_LT(at(type, 0x5000).size(), 1000000u);
    EXPECT_EQ(at(types.array(integer, ~std::uint64_t{0}), 0x9000), "[(not readable), ...]");
    // A structure that contains itself can only come from a damaged file.
    Type& self = types.make(TypeKind::Structure, "Self", 4);
    self.loaded.members = {Types::member("again", &self, 0)};
    EXPECT_LT(at(&self, 0x5000).size(), 10000u);
}

TEST_F(Values, WhatTheCompilerDidNotKeep) {
    const TypePtr pair = types.record("Pair", 8, {Types::member("a", integer, 0), Types::member("b", integer, 4)});
    std::vector<std::uint8_t> bytes{1, 0, 0, 0, 2, 0, 0, 0};
    std::vector<bool> known(8, true);
    ValueReader reader(limits);
    EXPECT_EQ(toText(reader.read(pair, Place::inBytes(memory, bytes, known))), "{a = 1, b = 2}");
    known[6] = false;
    EXPECT_EQ(toText(reader.read(pair, Place::inBytes(memory, bytes, known))), "{a = 1, b = (optimized out)}");
    EXPECT_EQ(toText(reader.read(pair, Place::inBytes(memory, {}))), "(optimized out)");
    EXPECT_EQ(toText(reader.read(integer, Place::inBytes(memory, {}))), "(optimized out)");
    EXPECT_EQ(toJson(reader.read(integer, Place::inBytes(memory, {}))), "{\"optimized_out\":true}");
}

TEST_F(Values, Json) {
    const TypePtr big = types.number("long", 8, true);
    memory.putValue(0x1000, std::int64_t{9007199254740991});
    EXPECT_EQ(jsonAt(big, 0x1000), "9007199254740991");
    memory.putValue(0x1000, std::int64_t{9007199254740992});
    EXPECT_EQ(jsonAt(big, 0x1000), "\"9007199254740992\"");
    memory.putValue(0x1000, std::int64_t{-9007199254740992});
    EXPECT_EQ(jsonAt(big, 0x1000), "\"-9007199254740992\"");
    memory.putValue(0x1000, 0.1);
    EXPECT_EQ(jsonAt(types.floating("double", 8), 0x1000), "0.1");
    memory.putValue(0x1000, std::numeric_limits<double>::infinity());
    EXPECT_EQ(jsonAt(types.floating("double", 8), 0x1000), "\"inf\"");
    memory.putValue(0x1000, 'A');
    EXPECT_EQ(jsonAt(character, 0x1000), "65");

    const auto json = [&](const std::string& bytes) {
        memory.put(0x5000, bytes);
        memory.putValue(0x1000, std::uint64_t{0x5000});
        return jsonAt(types.pointer(character), 0x1000);
    };
    using namespace std::string_literals;
    EXPECT_EQ(json("a\"b\\\n\x01"s + '\0'), R"("a\"b\\\n\u0001")");
    EXPECT_EQ(json("\u00e4"s + '\0'), "\"\u00e4\"");
    EXPECT_EQ(json("a\xff"s + '\0'), "{\"hex\":\"61ff\"}");
    EXPECT_EQ(json("ab"s), "{\"text\":\"ab\",\"readable\":false}");
    limits.characters = 1;
    EXPECT_EQ(json("ab"s + '\0'), "{\"text\":\"a\",\"truncated\":true}");
    memory.putValue(0x1000, std::uint64_t{0});
    EXPECT_EQ(jsonAt(types.pointer(character), 0x1000), "null");
    memory.putValue(0x1000, std::uint64_t{0x10});
    EXPECT_EQ(jsonAt(types.pointer(integer), 0x1000), "{\"address\":\"0x10\",\"readable\":false}");
    memory.putValue(0x1000, std::uint64_t{0x5000});
    memory.putValue(0x5000, 7);
    EXPECT_EQ(jsonAt(types.pointer(integer), 0x1000), "{\"address\":\"0x5000\",\"value\":7}");
    // Two members without a name.
    const TypePtr odd = types.record("Odd", 8, {Types::member("", integer, 0), Types::member("", integer, 4)});
    memory.putValue(0x5000, std::array<int, 2>{1, 2});
    EXPECT_EQ(jsonAt(odd, 0x5000), "{\"(anonymous)\":1,\"(anonymous)#2\":2}");
    EXPECT_EQ(jsonAt(types.array(integer, 2), 0x5000), "[1,2]");
    limits.elements = 1;
    EXPECT_EQ(jsonAt(types.array(integer, 2), 0x5000), "{\"elements\":[1],\"truncated\":true}");
}

TEST(Texts, Utf8) {
    std::uint32_t code = 0;
    EXPECT_EQ(utf8Length("a", &code), 1u);
    EXPECT_EQ(code, 0x61u);
    EXPECT_EQ(utf8Length("\u07ff", &code), 2u);
    EXPECT_EQ(code, 0x7ffu);
    EXPECT_EQ(utf8Length("\uffff", &code), 3u);
    EXPECT_EQ(code, 0xffffu);
    EXPECT_EQ(utf8Length("\U0010ffff", &code), 4u);
    EXPECT_EQ(code, 0x10ffffu);
    EXPECT_EQ(utf8Length(""), 0u);
    EXPECT_EQ(utf8Length("\x80"), 0u);
    EXPECT_EQ(utf8Length("\xe0\x80\x80"), 0u);
    EXPECT_EQ(utf8Length("\xf0\x80\x80\x80"), 0u);
    EXPECT_EQ(utf8Length("\xf5\x80\x80\x80"), 0u);
    // Every character comes back as it was.
    for (std::uint32_t c = 1; c < 0x110000; c += c < 0x3000 ? 1 : 251) {
        if (c >= 0xd800 && c < 0xe000) continue;
        std::string text;
        appendUtf8(text, c);
        ASSERT_EQ(utf8Length(text, &code), text.size());
        ASSERT_EQ(code, c);
    }
}

}  // namespace
