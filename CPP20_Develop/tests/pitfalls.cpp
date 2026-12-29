// Each line here is a mistake that is easily made in a library of this kind.
#include "support.hpp"

#include <kit/array.hpp>
#include <kit/compare.hpp>
#include <kit/enums.hpp>
#include <kit/format.hpp>
#include <kit/generator.hpp>
#include <kit/generator.hpp> // headers can be included twice
#include <kit/nothing.hpp>
#include <kit/record.hpp>
#include <kit/serialize_std.hpp>
#include <kit/signal.hpp>
#include <kit/sorted.hpp>
#include <kit/stream.hpp>
#include <kit/text.hpp>
#include <kit/tuple.hpp>
#include <kit/variant.hpp>

#include <gtest/gtest.h>

#include <any>
#include <climits>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

struct Later;
KIT_ENUM(Follows, int, First = 5, Second, Third);
KIT_ENUM(Extreme, int, Largest = INT_MAX, Smallest = INT_MIN);
KIT_ENUM(Below, int, A = -7, B = -3);
KIT_ENUM(Written, long long, Separated = 1'000, Character = 'c', Übung, Pair = std::pair<int, int>(1, 2).second, Wide = 0x7fffffffffff);
struct Later : kit::strong<Later, int, kit::printable> { // declared and defined in the same file
    using strong::strong;
};

namespace {

template <class T> std::string shown(const T& value)
{
    std::ostringstream out;
    out << value;
    return out.str();
}

// ---- arrays ----

TEST(ArrayPitfalls, CopyingOverAnotherLength)
{
    kit::heap_array<std::string> a(std::string(50, 'a'), std::string(50, 'b'));
    const kit::heap_array<std::string> b(std::string(60, 'c'));
    a = b;
    EXPECT_TRUE(a == b && a.data() != b.data());
}
TEST(ArrayPitfalls, DefaultElementsWithoutAValue)
{
    { kit::heap_array<int> used = kit::heap_array<int>::open(100); std::fill_n(used.data(), 100, 77); }
    for (int each : kit::heap_array<int>::with_defaults(100))
        EXPECT_EQ(each, 0);
}
TEST(ArrayPitfalls, DeductionFromVariablesAndSlices)
{
    int one = 1;
    const int two = 2;
    static_assert(std::is_same_v<decltype(kit::growing_array(one, two)), kit::growing_array<int>>);
    static_assert(std::is_same_v<decltype(kit::growing_array(kit::slice<int>())), kit::growing_array<int>>);
    EXPECT_EQ(kit::growing_array(one, two).size(), 2u);
}
TEST(ArrayPitfalls, CountsOfArraysThatWereMovedFrom)
{
    kit::heap_array<int> a(1, 2);
    const kit::heap_array<int> b = std::move(a);
    EXPECT_EQ(a.size(), 0u);
    kit::growing_array<std::byte> bytes(std::byte{1});
    const kit::growing_array<std::byte> others = std::move(bytes);
    EXPECT_EQ(bytes.size(), 0u);
    EXPECT_EQ(bytes.capacity(), 0u);
}
TEST(ArrayPitfalls, CountsThatOverflow)
{
    EXPECT_THROW(static_cast<void>(kit::heap_array<double>::with_defaults(SIZE_MAX / 4)), std::length_error);
    kit::growing_array<double> array;
    EXPECT_THROW(array.reserve(SIZE_MAX / 8 + 2), std::length_error);
}
TEST(ArrayPitfalls, CopiesThatFailHalfWay)
{
    {
        const kit::heap_array<fragile<false>> source(1, 2, 3);
        ledger::steps_left = 3;
        EXPECT_THROW(kit::heap_array<fragile<false>>{source}, planned_failure);
        EXPECT_EQ(ledger::living, 3);
    }
    EXPECT_EQ(ledger::living, 0);
}
TEST(ArrayPitfalls, OwnElementsAsArguments)
{
    kit::growing_array<std::string> texts(std::string(40, 'a'));
    for (int i = 0; i < 5; ++i)
        texts.append(texts.all());
    EXPECT_EQ(texts.size(), 32u);
    for (const std::string& each : texts)
        EXPECT_EQ(each, std::string(40, 'a'));
}
TEST(ArrayPitfalls, ReplacingWithTheSameLength)
{
    kit::growing_array<int> numbers(1, 2, 3, 4);
    const int others[] = {8, 9};
    numbers.splice(1, 2, others);
    EXPECT_TRUE(numbers == kit::growing_array<int>(1, 8, 9, 4));
}
TEST(ArrayPitfalls, BracesForElements)
{
    kit::growing_array<std::vector<int>> vectors;
    vectors.emplace_back(3, 1); // three times 1, not 3 and 1
    EXPECT_EQ(vectors[0].size(), 3u);
}
struct assigned {
    int value;
    int* count;
    assigned(int number, int* counter) : value(number), count(counter) {}
    assigned(assigned&&) = default;
    assigned& operator=(assigned&& other) noexcept
    {
        value = other.value;
        ++*count;
        return *this;
    }
};
TEST(ArrayPitfalls, RemovingUsesTheAssignment)
{
    int assignments = 0;
    kit::growing_array<assigned> values;
    for (int i = 0; i < 4; ++i)
        values.emplace_back(i, &assignments);
    values.remove(0, 1);
    EXPECT_EQ(assignments, 3);
}
TEST(ArrayPitfalls, CopiesOfChangeableArraysOfAny)
{
    kit::growing_array<std::any> values(std::any(1), std::any(2));
    kit::growing_array<std::any> copy(values);
    EXPECT_EQ(copy.size(), 2u);
    kit::fixed_array<std::any, 1> one(std::any(1));
    kit::fixed_array<std::any, 1> other(one);
    EXPECT_EQ(std::any_cast<int>(other[0]), 1);
}
TEST(ArrayPitfalls, TheLargestOfNegativeValues)
{
    const int numbers[] = {-5, -2, -9};
    EXPECT_EQ(kit::largest(kit::slice<const int>(numbers)), -2);
}
TEST(ArrayPitfalls, PositionsInMovingSlices)
{
    std::unique_ptr<int> pointers[] = {std::make_unique<int>(1), std::make_unique<int>(2)};
    const std::unique_ptr<int> taken = kit::moving(pointers)[1];
    EXPECT_EQ(*taken, 2);
}

// ---- lists and tuples ----

static_assert(std::is_same_v<kit::type_at<0, kit::type_list<const int[3]>>, const int[3]>);
static_assert(kit::number_values<kit::number_list<int>>().size() == 0);

TEST(TuplePitfalls, MixedArgumentsReferencesAndDefaults)
{
    std::string named = "a";
    kit::tuple<std::string, std::string, std::string&> values(named, std::string("b"), named);
    kit::get<2>(values) += "!";
    EXPECT_EQ(named, "a!");
    EXPECT_EQ(kit::get<0>(values), "a");
    EXPECT_EQ(kit::get<0>(kit::tuple<int>()), 0);
}

// ---- optional and variant ----

TEST(OptionalPitfalls, FailedReplacement)
{
    {
        kit::optional<fragile<false>> value(1);
        ledger::steps_left = 1;
        EXPECT_THROW(value.emplace(5), planned_failure);
        EXPECT_EQ(ledger::living, 0);
    }
    EXPECT_EQ(ledger::living, 0);
}
TEST(OptionalPitfalls, MovesThatThrow)
{
    kit::optional<fragile<true>> a(1);
    kit::tuple<fragile<true>> b(1);
    kit::variant<fragile<true>> c(1);
    ledger::steps_left = 1;
    EXPECT_THROW(auto x = std::move(a), planned_failure);
    ledger::steps_left = 1;
    EXPECT_THROW(auto x = std::move(b), planned_failure);
    ledger::steps_left = 1;
    EXPECT_THROW(auto x = std::move(c), planned_failure);
    ledger::steps_left = -1;
}
TEST(OptionalPitfalls, FunctionsWithReferencesAndConst)
{
    const kit::optional<std::string> empty;
    const auto result = empty.apply([](const std::string& text) -> const char& { return text[0]; });
    EXPECT_FALSE(result.has_value()) << "no reference to something that does not exist";
    kit::optional<std::string> text = "abc";
    static_assert(std::is_same_v<decltype(text.apply([](auto& each) { return &each; })), kit::optional<std::string*>>);
    static_assert(std::is_same_v<decltype(empty.apply([](auto& each) { return &each; })), kit::optional<const std::string*>>);
}
TEST(VariantPitfalls, NoObjectOfTheFirstAlternative)
{
    {
        const kit::variant<fragile<false>, int> value(5);
        EXPECT_EQ(ledger::living, 0);
    }
    EXPECT_EQ(ledger::living, 0);
}
TEST(NothingPitfalls, WideStreams)
{
    std::wostringstream out;
    out << kit::nothing();
    EXPECT_EQ(out.str(), std::wstring(1, static_cast<wchar_t>(0x2205)));
}

// ---- record, generator ----

struct alignas(64) strict {
    std::unique_ptr<int> number;
};
TEST(RecordPitfalls, FailuresAndAlignment)
{
    using record = kit::sparse_record<std::string, strict>;
    EXPECT_THROW(static_cast<void>(record::build([](auto) { return true; },
                                                 [](auto position) -> kit::type_at<decltype(position)::value, record::types> {
                                                     if constexpr (position == 0)
                                                         return std::string(50, 'x');
                                                     else
                                                         throw planned_failure();
                                                 })),
                 planned_failure);
    record good;
    good.set(strict{std::make_unique<int>(3)});
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(good.get<strict>().address()) % 64, 0u);
}
kit::generator<int> fails()
{
    co_yield 1;
    throw planned_failure();
}
TEST(GeneratorPitfalls, AdvancingAfterTheEndAndExceptions)
{
    auto numbers = fails();
    EXPECT_TRUE(numbers.advance());
    EXPECT_THROW(numbers.advance(), planned_failure);
    EXPECT_FALSE(numbers.advance());
}

// ---- text and names ----

TEST(TextPitfalls, Numbers)
{
    EXPECT_EQ(kit::concat(INT_MAX, ' ', INT_MIN).str(), "2147483647 -2147483648");
    EXPECT_EQ(kit::concat("a", 65).str(), "a65") << "a number is no character";
    const std::string separator = ", ";
    EXPECT_EQ(kit::join(separator, "a", "b").str(), "a, b");
}
TEST(TextPitfalls, FieldWidth)
{
    std::ostringstream out;
    out << std::setw(4) << kit::text_view("ab") << 7;
    EXPECT_EQ(out.str(), "  ab7");
}
TEST(EnumPitfalls, ValuesAndNames)
{
    EXPECT_TRUE(kit::enum_from_number<Follows>(7) == Follows::Third);
    EXPECT_TRUE(kit::enum_largest<Extreme>() == Extreme::Largest && kit::enum_smallest<Extreme>() == Extreme::Smallest);
    EXPECT_TRUE(kit::enum_largest<Below>() == Below::B);
    std::string names;
    for (const auto& each : kit::enum_members<Written>())
        names += kit::describe(each.value) + "; ";
    EXPECT_EQ(names, "Separated (1000); Character (99); Übung (100); Pair (2); Wide (140737488355327); ");
    EXPECT_EQ(shown(Later(1)), "Later{1}");
}

// ---- serialization ----

struct Pair {
    std::uint8_t number = 0;
    double value = 0;
    static constexpr auto kit_members() { return kit::members(&Pair::number, &Pair::value); }
};
TEST(SerializationPitfalls, DataThatCannotBeTrusted)
{
    const auto text = kit::to_bytes(std::string("abc"));
    EXPECT_FALSE(kit::try_from_bytes<std::string>(text.all().without_last(1)));
    EXPECT_FALSE(kit::try_from_bytes<std::vector<double>>(kit::to_bytes(std::uint32_t{0xffffffff})));
    EXPECT_FALSE((kit::try_from_bytes<kit::variant<int, char>>(kit::to_bytes(std::uint8_t{2}))));
}
TEST(SerializationPitfalls, ValuesThatWereThereBefore)
{
    kit::growing_array<int> numbers(1, 2, 3);
    numbers = kit::from_bytes<kit::growing_array<int>>(kit::to_bytes(kit::growing_array<int>(9)));
    EXPECT_EQ(numbers.size(), 1u);
    std::vector<bool> flags(9, true);
    flags = kit::from_bytes<std::vector<bool>>(kit::to_bytes(std::vector<bool>(9)));
    EXPECT_EQ(flags, std::vector<bool>(9));
}
TEST(SerializationPitfalls, NumbersAtAnyAddress)
{
    Pair pair;
    pair.value = 2.5;
    EXPECT_EQ(kit::from_bytes<Pair>(kit::to_bytes(pair)).value, 2.5); // begins at an odd address
}
TEST(SerializationPitfalls, ContentThatOnlyMovesAndRepeatedTypes)
{
    using only_moves_inside = std::variant<std::unique_ptr<int>, int>;
    EXPECT_EQ(*std::get<0>(kit::from_bytes<only_moves_inside>(kit::to_bytes(only_moves_inside(std::make_unique<int>(4))))), 4);
    EXPECT_EQ((kit::from_bytes<std::tuple<int, int>>(kit::to_bytes(std::tuple(1, 2)))), std::tuple(1, 2));
    EXPECT_TRUE((kit::from_bytes<kit::fixed_array<int, 2>>(kit::to_bytes(kit::fixed_array(1, 2)))) == kit::fixed_array(1, 2));
}

// ---- signals ----

int called = 0;
void function(int number) { called += number; }
TEST(SignalPitfalls, ChangesWhileEmitting)
{
    kit::signal<int> event;
    kit::subscriptions all;
    all += event.subscribe([&](int) { all.clear(); });
    all += event.subscribe([&](int) { FAIL() << "this receiver was removed"; });
    event.emit(1);
    EXPECT_TRUE(event.empty());
}
TEST(SignalPitfalls, MovedSignalsAndPlainFunctions)
{
    kit::signal<int> event;
    kit::subscription one = event.subscribe(function);
    kit::signal<int> other = std::move(event);
    other.emit(2);
    EXPECT_EQ(called, 2);
    one.reset();
    EXPECT_TRUE(other.empty());
}
TEST(SignalPitfalls, IndependentThreads)
{
    const auto work = [] {
        for (int i = 0; i < 500; ++i) {
            kit::signal<> event;
            const kit::subscription a = event.subscribe([] {});
            event.emit();
        }
    };
    std::thread other(work);
    work();
    other.join();
}

// ---- sorted values ----

TEST(SortedPitfalls, GrowingAndMerging)
{
    kit::sorted_set<int> own;
    std::set<int> standard;
    for (int i = 0; i < 500; ++i) {
        own.insert(i * 7919 % 1000);
        standard.insert(i * 7919 % 1000);
    }
    EXPECT_TRUE(std::equal(own.begin(), own.end(), standard.begin(), standard.end()));
    EXPECT_EQ(merged(kit::sorted_set(1, 5, 7), kit::sorted_set(3, 7, 9)).size(), 5u);
    kit::sorted_set<int> copy = own;
    copy.clear();
    EXPECT_EQ(own.size(), 500u);
}
TEST(SortedPitfalls, TheOrderDecidesWhatIsEqual)
{
    const auto last_digit = [](int a, int b) { return a % 10 < b % 10; };
    kit::sorted_set<int, decltype(last_digit)> digits;
    EXPECT_TRUE(digits.insert(13).is_new);
    EXPECT_FALSE(digits.insert(23).is_new);
    const auto view = std::as_const(digits).view();
    EXPECT_TRUE(view.contains(3));
}
TEST(SortedPitfalls, MoreThan31Bits)
{
    kit::sorted_set<bool> set;
    try {
        set.reserve(std::size_t{1} << 31);
        EXPECT_GE(set.capacity(), std::size_t{1} << 31);
    } catch (const std::bad_alloc&) {
        GTEST_SKIP() << "there are no 2 GiB of addresses for this test";
    }
}

} // namespace
