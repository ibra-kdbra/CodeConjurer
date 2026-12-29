#include "stored_types.hpp"
#include "support.hpp"

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>

using kit::format_options;
using kit::from_bytes;
using kit::growing_array;
using kit::read_error;
using kit::read_error_kind;
using kit::slice;
using kit::to_bytes;
using kit::try_from_bytes;
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;

namespace {

constexpr format_options big{.order = std::endian::big};

std::string hexadecimal(slice<const std::byte> bytes)
{
    std::string text;
    for (std::byte each : bytes) {
        char two[4];
        std::snprintf(two, sizeof two, "%02x", static_cast<unsigned>(each));
        text += (text.empty() ? "" : " ") + std::string(two);
    }
    return text;
}
template <format_options Options = format_options{}, class T> void expect_bytes(const T& value, const std::string& expected)
{
    const auto bytes = to_bytes<Options>(value);
    EXPECT_EQ(hexadecimal(bytes), expected);
    EXPECT_EQ(kit::byte_size<Options>(value), bytes.size());
    EXPECT_TRUE(same(from_bytes<T, Options>(bytes), value)) << expected;
}

// ---- the format ----

TEST(Format, OfNumbers)
{
    expect_bytes(u32{0x01020304}, "04 03 02 01");
    expect_bytes<big>(u32{0x01020304}, "01 02 03 04");
    expect_bytes(1.0, "00 00 00 00 00 00 f0 3f");
    expect_bytes<big>(1.0, "3f f0 00 00 00 00 00 00");
    expect_bytes(1.0f, "00 00 80 3f");
    expect_bytes(std::int64_t{-2}, "fe ff ff ff ff ff ff ff");
    expect_bytes<big>(std::int16_t{-2}, "ff fe");
    expect_bytes('a', "61");
    expect_bytes(u'a', "61 00");
    expect_bytes(true, "01");
    expect_bytes(false, "00");
    expect_bytes(Fruit::Pear, "03 00");
    expect_bytes<big>(Fruit::Pear, "00 03");
    expect_bytes(Meters(1.0), "00 00 00 00 00 00 f0 3f");
    expect_bytes(kit::nothing(), "");
    expect_bytes(std::chrono::seconds(5), "05 00 00 00 00 00 00 00");
}
TEST(Format, OfTextAndArrays)
{
    expect_bytes(std::string("ab"), "02 00 00 00 61 62");
    expect_bytes<big>(std::string("ab"), "00 00 00 02 61 62");
    EXPECT_EQ(hexadecimal(to_bytes(std::string_view("ab"))), "02 00 00 00 61 62");
    EXPECT_EQ(hexadecimal(to_bytes(kit::text_view("ab"))), "02 00 00 00 61 62");
    expect_bytes(kit::fixed_text<5>("ab"), "02 00 00 00 61 62");
    const std::string two_numbers = "02 00 00 00 01 00 02 00";
    expect_bytes(std::vector<u16>{1, 2}, two_numbers);
    expect_bytes(growing_array<u16>(1, 2), two_numbers);
    expect_bytes(kit::heap_array<u16>(1, 2), two_numbers);
    expect_bytes(kit::sorted_set<u16>(2, 1), two_numbers);
    expect_bytes(std::set<u16>{2, 1}, two_numbers);
    EXPECT_EQ(hexadecimal(to_bytes(slice<const u16>(growing_array<u16>(1, 2)))), two_numbers);
    expect_bytes<big>(std::vector<u16>{1, 2}, "00 00 00 02 00 01 00 02");
    expect_bytes(kit::fixed_array<u16, 2>(1, 2), "01 00 02 00");
    expect_bytes(std::array<u16, 2>{1, 2}, "01 00 02 00");
    expect_bytes(std::map<u16, u8>{{u16{1}, u8{7}}}, "01 00 00 00 01 00 07");
    expect_bytes(std::unordered_map<u16, u8>{{u16{1}, u8{7}}}, "01 00 00 00 01 00 07");
}
TEST(Format, OfBits)
{
    expect_bytes(std::vector<bool>{true, false, true, true, false, false, false, false, true}, "09 00 00 00 0d 01");
    kit::bit_set<10> bits;
    bits.set(0);
    bits.set(9);
    expect_bytes(bits, "80 40");
    expect_bytes<big>(bits, "80 40");
    std::bitset<10> standard;
    standard.set(0);
    standard.set(9);
    expect_bytes(standard, "80 40");
}
TEST(Format, OfAlternatives)
{
    expect_bytes(std::optional<u16>(), "00");
    expect_bytes(std::optional<u16>(u16{5}), "01 05 00");
    expect_bytes(kit::optional<u16>(), "00");
    expect_bytes(kit::optional<u16>(u16{5}), "01 05 00");
    expect_bytes(kit::compact_optional<float>(1.0f), "01 00 00 80 3f");
    expect_bytes(std::make_unique<std::string>("a"), "01 01 00 00 00 61");
    expect_bytes(std::variant<u8, u16>(u16{5}), "01 00 00 00 05 00");
    expect_bytes<big>(std::variant<u8, u16>(u16{5}), "00 00 00 01 00 05");
    expect_bytes(kit::variant<u8, u16>(u16{5}), "01 05 00");
    expect_bytes(std::tuple<u8, u16>(u8{1}, u16{2}), "01 02 00");
    expect_bytes(kit::tuple<u8, u16>(u8{1}, u16{2}), "01 02 00");
    expect_bytes(std::pair<u8, u16>(u8{1}, u16{2}), "01 02 00");
    expect_bytes(kit::sparse_record<u8, u16, u32>(u8{'a'}, u32{7}), "a0 61 07 00 00 00");
}
TEST(Format, OfOwnTypes)
{
    Person person{};
    person.name = "a";
    person.addresses.resize(1);
    person.addresses[0].numbers[1][0] = 1;
    person.notes["n"] = {5, std::nullopt};
    expect_bytes(person, "01 00 00 00 61 "
                         "01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00 "
                         "01 00 00 00 01 00 00 00 6e 02 00 00 00 01 05 00 00 00 00 "
                         "01 00");
    expect_bytes(Tree{}, "00 00 00 00 00 00");
}
TEST(Format, HasCountsOfOtherSizes)
{
    constexpr format_options one{.count_bytes = 1};
    constexpr format_options eight{.order = std::endian::big, .count_bytes = 8};
    expect_bytes<one>(std::string("ab"), "02 61 62");
    expect_bytes<eight>(std::string("a"), "00 00 00 00 00 00 00 01 61");
    expect_bytes<one>(std::string(255, 'x'), "ff" + [] { std::string text; for (int i = 0; i < 255; ++i) text += " 78"; return text; }());
    EXPECT_THROW(static_cast<void>(to_bytes<one>(std::string(256, 'x'))), kit::write_error) << "a count is never cut";
    EXPECT_THROW(static_cast<void>(kit::byte_size<one>(std::vector<bool>(256))), kit::write_error);
    // A view of more elements than 32 bits can count. The elements are never read.
    const char one_character = 'x';
    EXPECT_THROW(static_cast<void>(kit::byte_size(std::string_view(&one_character, 4294967296u))), kit::write_error);
    EXPECT_EQ(kit::byte_size<eight>(std::string_view(&one_character, 4294967296u)), 4294967304u);
}
TEST(Format, OfPlatformTypes)
{
    constexpr format_options platform{.platform_types = true};
    constexpr format_options big_platform{.order = std::endian::big, .platform_types = true};
    const auto bytes = to_bytes<platform>(1.5L);
    EXPECT_LE(bytes.size(), 16u);
    if (std::numeric_limits<long double>::digits == 64) {
        EXPECT_EQ(hexadecimal(bytes), "00 00 00 00 00 00 00 c0 ff 3f") << "without the unused bytes";
    }
    EXPECT_EQ((from_bytes<long double, platform>(bytes)), 1.5L);
    const auto swapped = to_bytes<big_platform>(-1.5L);
    EXPECT_EQ((from_bytes<long double, big_platform>(swapped)), -1.5L);
    EXPECT_EQ((from_bytes<wchar_t, platform>(to_bytes<platform>(L'x'))), L'x');
    EXPECT_EQ((from_bytes<long, platform>(to_bytes<platform>(-5L))), -5L);
}

// ---- there and back ----

template <format_options Options, class T> void there_and_back(random_source& random)
{
    const T value = any<T>(random);
    const auto bytes = to_bytes<Options>(value);
    // A place that is aligned for nothing.
    growing_array<std::byte> shifted;
    shifted.push_back(std::byte{0xff});
    shifted.append(bytes.all());
    const T back = from_bytes<T, Options>(shifted.all().without_first(1));
    ASSERT_TRUE(same(back, value));
    ASSERT_TRUE(to_bytes<Options>(back) == bytes) << "the same value gives the same bytes";
    if constexpr (std::is_move_assignable_v<T>) {
        T target = any<T>(random); // filled with something else
        target = from_bytes<T, Options>(bytes);
        ASSERT_TRUE(same(target, value));
    }
    kit::byte_reader<Options> reader(bytes);
    static_cast<void>(reader.template read<T>());
    ASSERT_EQ(reader.remaining(), 0u);
}
template <class... Ts> void all_there_and_back(kit::type_list<Ts...>)
{
    random_source random(2);
    for (int round = 0; round < 60; ++round)
        (..., (there_and_back<format_options{}, Ts>(random), there_and_back<big, Ts>(random)));
}
TEST(Serialization, WorksThereAndBack) { all_there_and_back(all_stored_types{}); }

TEST(Serialization, WorksForDeepNesting)
{
    using nested = std::map<std::string, kit::variant<std::vector<std::optional<std::tuple<u8, std::string>>>, std::unique_ptr<std::map<int, std::string>>>>;
    random_source random(3);
    for (int round = 0; round < 50; ++round)
        there_and_back<format_options{}, nested>(random);
    EXPECT_EQ(from_bytes<Fraction>(to_bytes(Fraction(1, 2))), Fraction(1, 2));
    EXPECT_EQ((from_bytes<std::vector<Fraction>>(to_bytes(std::vector<Fraction>{{1, 2}, {3, 4}}))[1]), Fraction(3, 4));
    EXPECT_EQ((from_bytes<std::array<Fraction, 2>>(to_bytes(std::array<Fraction, 2>{Fraction(1, 2), Fraction(3, 4)}))[1]), Fraction(3, 4));
    EXPECT_EQ((from_bytes<kit::fixed_array<Fraction, 2>>(to_bytes(kit::fixed_array<Fraction, 2>(Fraction(1, 2), Fraction(3, 4))))[1]), Fraction(3, 4));
}

TEST(Serialization, WritesEqualValuesEqually)
{
    std::unordered_set<int> forward;
    std::unordered_set<int> backward(1000);
    for (int i = 0; i < 300; ++i)
        forward.insert(i), backward.insert(299 - i);
    EXPECT_TRUE(to_bytes(forward) == to_bytes(backward));
}

TEST(Serialization, ReplacesOldContent)
{
    std::vector<bool> flags(100, true);
    flags = from_bytes<std::vector<bool>>(to_bytes(std::vector<bool>{false}));
    EXPECT_EQ(flags, std::vector<bool>{false});
    std::map<int, int> map{{1, 1}};
    const auto other = to_bytes(std::map<int, int>{{2, 2}});
    map = from_bytes<std::map<int, int>>(other);
    EXPECT_EQ(map, (std::map<int, int>{{2, 2}}));
    EXPECT_THROW((map = from_bytes<std::map<int, int>>(other.all().first(5))), read_error);
    EXPECT_EQ(map.size(), 1u) << "after an error the target is unchanged";
}

// ---- buffers ----

TEST(WriteBytes, RespectsTheSizeOfTheBuffer)
{
    const std::string text = "abc";
    for (std::size_t size = 0; size < 10; ++size) {
        std::vector<std::byte> buffer(10, std::byte{0xee});
        const auto written = kit::write_bytes(slice(buffer).first(size), text);
        EXPECT_EQ(written.has_value(), size >= 7);
        if (written) {
            EXPECT_EQ(*written, 7u);
        }
        for (std::size_t i = size >= 7 ? 7 : 0; i < buffer.size(); ++i)
            EXPECT_EQ(buffer[i], std::byte{0xee});
    }
}
TEST(AppendBytes, AddsAtTheEnd)
{
    growing_array<std::byte> bytes;
    kit::append_bytes(bytes, u16{5});
    kit::append_bytes(bytes, std::string("ab"));
    kit::append_bytes(bytes, bytes); // its own content
    kit::byte_reader reader(bytes.all());
    EXPECT_EQ(reader.read<u16>(), 5);
    EXPECT_EQ(reader.position(), 2u);
    EXPECT_EQ(reader.read<std::string>(), "ab");
    EXPECT_THROW((static_cast<void>(reader.read<std::array<double, 2>>())), read_error);
    EXPECT_EQ(reader.position(), 8u) << "after an error the reader stands where it was";
    EXPECT_THROW(reader.expect_end(), read_error);
    EXPECT_EQ(reader.read<growing_array<std::byte>>().size(), 8u);
    EXPECT_EQ(reader.remaining(), 0u);
    reader.expect_end();
}

// ---- errors ----

template <class T, format_options Options = format_options{}> kit::read_failure failure_of(std::initializer_list<int> numbers, kit::read_limits limits = {})
{
    growing_array<std::byte> bytes;
    for (int each : numbers)
        bytes.push_back(static_cast<std::byte>(each));
    auto result = try_from_bytes<T, Options>(bytes, limits);
    EXPECT_FALSE(result);
    EXPECT_THROW((static_cast<void>(from_bytes<T, Options>(bytes, limits))), read_error);
    return result.failure;
}
void expect_failure(const kit::read_failure& failure, read_error_kind kind, std::size_t position, const std::string& member = "")
{
    EXPECT_EQ(failure.kind, kind) << kit::describe(failure.kind);
    EXPECT_EQ(failure.position, position);
    EXPECT_EQ(failure.member, member);
}
TEST(ReadError, HasAKindAndAPosition)
{
    expect_failure(failure_of<u32>({1, 2, 3}), read_error_kind::too_short, 0);
    expect_failure(failure_of<u16>({1, 2, 3}), read_error_kind::bytes_left, 2);
    expect_failure(failure_of<bool>({2}), read_error_kind::bad_value, 0);
    expect_failure(failure_of<std::optional<u8>>({2, 0}), read_error_kind::bad_value, 0);
    expect_failure(failure_of<std::string>({3, 0, 0, 0, 1, 2}), read_error_kind::bad_count, 0);
    expect_failure(failure_of<kit::fixed_text<1>>({2, 0, 0, 0, 1, 2}), read_error_kind::bad_count, 0);
    expect_failure(failure_of<kit::tuple<u8, kit::variant<u8, u8>>>({0, 2, 0}), read_error_kind::bad_alternative, 1);
    expect_failure(failure_of<std::variant<u8, u8>>({0, 0, 0, 1, 0}), read_error_kind::bad_alternative, 0);
    expect_failure(failure_of<Fruit>({2, 0}), read_error_kind::bad_value, 0);
    expect_failure(failure_of<std::map<u8, u8>>({2, 0, 0, 0, 1, 1, 1, 2}), read_error_kind::repeated_key, 6);
    expect_failure(failure_of<std::unordered_map<u8, u8>>({2, 0, 0, 0, 1, 1, 1, 2}), read_error_kind::repeated_key, 6);
    expect_failure(failure_of<std::set<u8>>({2, 0, 0, 0, 1, 1}), read_error_kind::repeated_key, 5);
    expect_failure(failure_of<std::unordered_set<u8>>({2, 0, 0, 0, 1, 1}), read_error_kind::repeated_key, 5);
    expect_failure(failure_of<kit::sorted_set<u8>>({2, 0, 0, 0, 2, 1}), read_error_kind::bad_value, 0);
    expect_failure(failure_of<kit::bit_set<10>>({0, 32}), read_error_kind::bad_value, 1);
    expect_failure(failure_of<std::vector<bool>>({1, 0, 0, 0, 2}), read_error_kind::bad_value, 4);
    expect_failure(failure_of<kit::compact_optional<float>>({1, 0, 0, 0xc0, 0x7f}), read_error_kind::bad_value, 0);
    expect_failure(failure_of<Fraction>({1, 0, 0, 0, 0, 0, 0, 0}), read_error_kind::bad_value, 4);
    constexpr format_options open{.unknown_enumerators = true};
    const std::byte unknown[] = {std::byte{2}, std::byte{0}};
    EXPECT_EQ((from_bytes<Fruit, open>(unknown)), static_cast<Fruit>(2));
}
TEST(ReadError, NamesTheMember)
{
    Person person;
    person.addresses.resize(2);
    auto bytes = to_bytes(person);
    bytes[36] = std::byte{200}; // the length of the second town
    expect_failure(try_from_bytes<Person>(bytes).failure, read_error_kind::bad_count, 36, "addresses.town");
    bytes[36] = std::byte{0};
    bytes[bytes.size() - 6] = std::byte{77};
    expect_failure(try_from_bytes<Person>(bytes).failure, read_error_kind::bad_count, bytes.size() - 6, "2");
    bytes[bytes.size() - 6] = std::byte{0};
    bytes[bytes.size() - 2] = std::byte{77};
    try {
        static_cast<void>(from_bytes<Person>(bytes));
        FAIL();
    } catch (const read_error& error) {
        EXPECT_EQ(error.member(), "fruit");
        EXPECT_EQ(error.what(), "kit: cannot read byte " + std::to_string(bytes.size() - 2) + " (member fruit): these bytes are no value of the type");
    }
}
TEST(ReadError, LimitsDepth)
{
    const auto nested = [](int depth) {
        Tree tree;
        for (int i = 0; i < depth; ++i) {
            Tree outer;
            outer.next = std::make_unique<Tree>(std::move(tree));
            tree = std::move(outer);
        }
        return to_bytes(tree);
    };
    EXPECT_TRUE(try_from_bytes<Tree>(nested(200)));
    EXPECT_EQ(try_from_bytes<Tree>(nested(300)).failure.kind, read_error_kind::too_deep);
    EXPECT_TRUE(try_from_bytes<Tree>(nested(300), kit::read_limits{.depth = 700}));
    EXPECT_EQ(try_from_bytes<Tree>(nested(3), kit::read_limits{.depth = 3}).failure.kind, read_error_kind::too_deep);
}
TEST(ReadError, LimitsMemory)
{
    const auto many_empty = [](u32 count) { return to_bytes(count); };
    EXPECT_EQ(from_bytes<std::vector<kit::nothing>>(many_empty(65536)).size(), 65536u);
    EXPECT_EQ(try_from_bytes<std::vector<kit::nothing>>(many_empty(65537)).failure.kind, read_error_kind::too_much_memory);
    EXPECT_EQ(from_bytes<std::vector<kit::nothing>>(many_empty(65537), {.empty_elements = 65537}).size(), 65537u);
    const auto bytes = to_bytes(std::vector<std::string>(1000));
    EXPECT_TRUE(try_from_bytes<std::vector<std::string>>(bytes, {.memory_factor = 10, .memory_extra = 0}));
    EXPECT_EQ(try_from_bytes<std::vector<std::string>>(bytes, {.memory_factor = 2, .memory_extra = 0}).failure.kind, read_error_kind::too_much_memory);
    EXPECT_TRUE(try_from_bytes<std::vector<std::string>>(bytes, {.memory_factor = static_cast<std::size_t>(-1), .memory_extra = static_cast<std::size_t>(-1)}));
}
TEST(WriteError, OfAVariantWithoutValue)
{
    kit::variant<fragile<true>, int> own(1);
    ledger::steps_left = 1;
    EXPECT_THROW(own.emplace<0>(1), planned_failure);
    static_assert(!kit::can_serialize<fragile<true>>);
    static_assert(!kit::can_serialize<const char*> && kit::can_serialize<Person> && kit::can_serialize<std::string_view>);

    struct fails {
        fails() = default;
        fails(const fails&) {}
        fails(int) { throw planned_failure(); }
        static constexpr auto kit_members() { return kit::members(); }
    };
    kit::variant<fails, int> valueless(5);
    EXPECT_THROW(valueless.emplace<0>(1), planned_failure);
    EXPECT_THROW(static_cast<void>(to_bytes(valueless)), kit::write_error);
    std::variant<fails, int> standard(5);
    EXPECT_THROW(standard.emplace<0>(1), planned_failure);
    EXPECT_THROW(static_cast<void>(to_bytes(standard)), kit::write_error);
}

} // namespace
