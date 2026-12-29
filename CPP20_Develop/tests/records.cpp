#include "support.hpp"

#include <kit/bits.hpp>
#include <kit/compare.hpp>
#include <kit/hash.hpp>
#include <kit/record.hpp>
#include <kit/stream.hpp>

#include <gtest/gtest.h>

#include <any>
#include <bitset>
#include <memory>
#include <random>
#include <sstream>
#include <string>

using kit::bit_set;
using kit::none;
using kit::sparse_record;

namespace {

// ---- the set of bits ----

template <std::size_t Count> void compare_bits()
{
    std::mt19937 random(static_cast<unsigned>(Count));
    bit_set<Count> own;
    std::bitset<Count> standard;
    for (int round = 0; round < 3000; ++round) {
        const std::size_t position = random() % Count;
        switch (random() % 4) {
        case 0: own.set(position), standard.set(position); break;
        case 1: own.clear(position), standard.reset(position); break;
        case 2: own.set(position, round % 2 == 0), standard.set(position, round % 2 == 0); break;
        default: {
            bit_set<Count> other;
            std::bitset<Count> standard_other;
            for (std::size_t i = 0; i < Count; ++i)
                if (random() % 2)
                    other.set(i), standard_other.set(i);
            switch (random() % 4) {
            case 0: own |= other, standard |= standard_other; break;
            case 1: own &= other, standard &= standard_other; break;
            case 2: own ^= other, standard ^= standard_other; break;
            default: own = own - other, standard &= ~standard_other;
            }
        }
        }
        ASSERT_EQ(own.count(), standard.count());
        ASSERT_EQ(own.any(), standard.any());
        ASSERT_EQ(own.none(), standard.none());
        ASSERT_EQ(own.all(), standard.all());
        std::size_t before = 0;
        std::size_t next = own.next(0);
        for (std::size_t i = 0; i < Count; ++i) {
            ASSERT_EQ(own.test(i), standard.test(i));
            ASSERT_EQ(own.count_before(i), before);
            if (standard.test(i)) {
                ASSERT_EQ(next, i);
                next = own.next(i + 1);
                ++before;
            }
        }
        ASSERT_EQ(own.count_before(Count), before);
        ASSERT_EQ(next, Count);
    }
}
TEST(BitSet, BehavesLikeBitset)
{
    compare_bits<1>();
    compare_bits<7>();
    compare_bits<8>();
    compare_bits<9>();
    compare_bits<32>();
    compare_bits<63>();
    compare_bits<64>();
    compare_bits<65>();
    compare_bits<200>();
}
TEST(BitSet, IsSmallAndConstant)
{
    static_assert(sizeof(bit_set<8>) == 1 && sizeof(bit_set<9>) == 2 && sizeof(bit_set<17>) == 4 && sizeof(bit_set<64>) == 8 && sizeof(bit_set<65>) == 16);
    static_assert([] {
        bit_set<70> bits;
        bits.set(69);
        bits.set(3);
        return bits.next(4) == 69 && bits.count() == 2 && !(bits == bit_set<70>()) && bits.next(100) == 70;
    }());
    const bit_set<0> nothing;
    EXPECT_TRUE(nothing.none() && nothing.all() && nothing.next(0) == 0 && nothing.count_before(0) == 0);
}

// ---- the record ----

using person = sparse_record<int, std::string, char>;

TEST(SparseRecord, StoresOnlyWhatIsThere)
{
    static_assert(sizeof(person) == 2 * sizeof(void*));
    const person empty;
    EXPECT_TRUE(empty.empty());
    EXPECT_EQ(empty.block_size(), 0u);
    const person record('c', std::string("hello")); // in any order
    EXPECT_EQ(record.block_size(), sizeof(std::string) + 1) << "33 bytes where a std::string has 32";
    EXPECT_EQ(record.size(), 2u);
    EXPECT_FALSE(record.has<int>());
    EXPECT_TRUE(record.has<std::string>() && record.has<2>());
    EXPECT_EQ(*record.get<std::string>(), "hello");
    EXPECT_EQ(*record.get<2>(), 'c');
    EXPECT_FALSE(record.get<int>().has_value());
    EXPECT_EQ(record.get<0>().value_or(7), 7);
    static_assert(std::is_same_v<decltype(record.get<int>()), kit::optional<const int&>>);
}

TEST(SparseRecord, Changes)
{
    person record;
    record.set(5);
    record.set(std::string("a"));
    *record.get<int>() += 1;
    record.emplace<std::string>(std::size_t{3}, 'x');
    const person with = record.with('z');
    const person without = with.without<int>();
    EXPECT_EQ(record.size(), 2u);
    EXPECT_EQ(with.size(), 3u);
    EXPECT_EQ(without.size(), 2u);
    EXPECT_EQ(*with.get<std::string>(), "xxx");
    EXPECT_EQ(*with.get<int>(), 6);
    EXPECT_FALSE(without.has<int>());
    record.set(*record.get<std::string>() + "y");
    EXPECT_EQ(*record.get<std::string>(), "xxxy");
    record.set(*record.get<std::string>()); // its own value
    EXPECT_EQ(*record.get<std::string>(), "xxxy");
    EXPECT_TRUE(record.remove<int>());
    EXPECT_FALSE(record.remove<int>());
    EXPECT_TRUE(record.remove<std::string>());
    EXPECT_TRUE(record.empty());
    EXPECT_EQ(person(1).with(2).without<char>().size(), 1u);
}

TEST(SparseRecord, CopiesAndMoves)
{
    person record(5, std::string(100, 'x'));
    person copy = record;
    *copy.get<int>() = 6;
    EXPECT_EQ(*record.get<int>(), 5);
    EXPECT_FALSE(copy == record);
    copy = record;
    EXPECT_TRUE(copy == record);
    const person& alias = copy;
    copy = alias;
    EXPECT_TRUE(copy == record);
    person moved = std::move(copy);
    EXPECT_TRUE(copy.empty() && moved == record);
    EXPECT_FALSE(copy.has<int>());
    copy.set('a');
    EXPECT_EQ(copy.size(), 1u);
    copy = std::move(moved);
    EXPECT_TRUE(copy == record && moved.empty());
    record.clear();
    record = copy;
    swap(record, moved);
    EXPECT_TRUE(record.empty() && moved == copy);
    EXPECT_EQ(std::hash<person>{}(moved), std::hash<person>{}(copy));
    EXPECT_FALSE(person(5) == person('a'));
}

struct owner;
using owning_record = sparse_record<int, std::shared_ptr<owner>>;
struct owner {
    owning_record inside;
};
TEST(SparseRecord, TakesWhatItOwns)
{
    owning_record record(1, std::make_shared<owner>(owning_record(2)));
    record = std::move((*record.get<std::shared_ptr<owner>>())->inside);
    EXPECT_EQ(record.size(), 1u);
    EXPECT_EQ(record.get<int>(), 2);
}

TEST(SparseRecord, IsBuiltByRules)
{
    const auto record = person::build([](auto position) { return position != 0; },
                                      [](auto position) {
                                          if constexpr (position == 1)
                                              return std::string("made");
                                          else
                                              return 'm';
                                      });
    EXPECT_EQ(record.size(), 2u);
    EXPECT_EQ(*record.get<std::string>(), "made");
    std::string seen;
    record.for_each_with_position([&](auto position, const auto& value) {
        std::ostringstream out;
        out << position << value;
        seen += out.str();
    });
    EXPECT_EQ(seen, "1made2m");
    person changeable(1, 'a');
    changeable.for_each([](auto& value) { value = {}; });
    EXPECT_EQ(*changeable.get<int>(), 0);
    std::ostringstream out;
    out << record << person();
    EXPECT_EQ(out.str(), "{made; m}{}");
}

struct alignas(32) aligned32 {
    char value = 'v';
};
TEST(SparseRecord, AlignsStrictTypes)
{
    using record_type = sparse_record<char, wide_aligned, short, aligned32, only_moves, double>;
    record_type record;
    record.set('a');
    record.set(wide_aligned(3));
    record.set(aligned32());
    record.set(only_moves(4));
    record.set(short{5});
    record.set(2.5);
    record.for_each([](const auto& value) {
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(&value) % alignof(decltype(value)), 0u);
    });
    EXPECT_EQ(record.block_size(), 64 + 32 + 8 + 8 + 2 + 1u);
    EXPECT_EQ(record.get<wide_aligned>()->value + *record.get<only_moves>()->value, 7);
    record_type moved = std::move(record);
    EXPECT_EQ(*moved.get<double>(), 2.5);
    static_assert(!std::is_copy_constructible_v<record_type>);
}

TEST(SparseRecord, SurvivesFailures)
{
    using record_type = sparse_record<int, fragile<true>, std::string, fragile<false>>;
    EXPECT_GT(fail_everywhere([] {
                  const auto everything = [](auto) { return true; };
                  auto record = record_type::build(everything, [](auto position) {
                      if constexpr (position == 0)
                          return 1;
                      else if constexpr (position == 2)
                          return std::string(50, 'x');
                      else
                          return kit::type_at<position, record_type::types>(5);
                  });
                  auto copy = record;
                  copy = record;
                  record.set(fragile<true>(7));
                  copy.remove<fragile<false>>();
                  copy.emplace<fragile<false>>(8);
                  const auto third = copy.with(9).without<fragile<true>>();
              }),
              12);
    record_type record(fragile<true>(1), std::string("old"));
    ledger::steps_left = 1;
    EXPECT_THROW(record.emplace<fragile<true>>(2), planned_failure);
    EXPECT_EQ(record.get<fragile<true>>()->value(), 1) << "a failure while making the value changes nothing";
    ledger::steps_left = -1;
}

template <std::size_t Position> struct property {
    std::size_t value = Position;
};
TEST(SparseRecord, LosesNothingIfAnotherValueCannotMove)
{
    // The text is before and behind the value whose copy fails, so no order of the list may matter.
    const auto check = [](auto record) {
        const std::string text = "a text that is too long to be stored inside of the object";
        record.set(text);
        record.set(fragile<true>(5));
        const auto unchanged = [&](bool has_number) {
            return *record.template get<std::string>() == text && record.template get<fragile<true>>()->value() == 5 && record.template has<int>() == has_number;
        };
        ledger::steps_left = 1;
        EXPECT_THROW(record.template emplace<int>(3), planned_failure);
        EXPECT_TRUE(unchanged(false));
        record.template emplace<int>(3);
        EXPECT_TRUE(unchanged(true));
        ledger::steps_left = 1;
        EXPECT_THROW(record.template remove<int>(), planned_failure);
        EXPECT_TRUE(unchanged(true));
        EXPECT_TRUE(record.template remove<int>());
        EXPECT_TRUE(unchanged(false));
    };
    check(sparse_record<std::string, fragile<true>, int>());
    check(sparse_record<int, fragile<true>, std::string>());
    EXPECT_EQ(ledger::living, 0);
}

template <std::size_t... Positions> sparse_record<property<Positions>...> many_properties(std::index_sequence<Positions...>);
TEST(SparseRecord, CanHaveManyTypes)
{
    using record_type = decltype(many_properties(std::make_index_sequence<130>{}));
    record_type record;
    record.set(property<129>());
    record.set(property<64>());
    record.set(property<0>());
    EXPECT_EQ(record.get<property<129>>()->value, 129u);
    EXPECT_EQ(record.get<64>()->value, 64u);
    EXPECT_EQ(record.block_size(), 3 * sizeof(std::size_t));
    EXPECT_FALSE(record.has<65>());

    sparse_record<> nothing;
    const sparse_record<> copy = nothing;
    nothing.for_each([](auto&) { FAIL(); });
    EXPECT_TRUE(nothing == copy && nothing.empty() && sparse_record<>::build([](auto) { return true; }, [](auto) { return 0; }).empty());
    sparse_record<std::any, int> any;
    any.set(std::any(5));
    auto again = any;
    EXPECT_EQ(std::any_cast<int>(*again.get<std::any>()), 5);
}

} // namespace
