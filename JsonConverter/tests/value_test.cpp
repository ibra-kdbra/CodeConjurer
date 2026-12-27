// Values in C++: making, reading, members and items.

#include "support.hpp"

#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <unordered_map>
#include <vector>

using json::ErrorCode;
using json::Kind;
using json::Value;
using test::expect_code;

// ---- What must and what must not compile

namespace {

enum Plain { plain_enumerator };
enum class Scoped { enumerator };
struct Unknown {};

template <class... Types>
constexpr bool all_make_values = (std::is_convertible_v<Types, Value> && ...);
template <class... Types>
constexpr bool none_makes_a_value = ((!std::is_constructible_v<Value, Types> && !std::is_assignable_v<Value&, Types>)&&...);

static_assert(all_make_values<short, unsigned short, int, unsigned, long, unsigned long, long long, unsigned long long,
                              std::size_t, std::ptrdiff_t, std::int8_t, std::uint8_t, std::int16_t, std::uint16_t,
                              std::int32_t, std::uint32_t, std::int64_t, std::uint64_t, std::intmax_t, std::uintmax_t>);
static_assert(all_make_values<bool, float, double, const char*, char*, std::string, const std::string&, std::string_view,
                              std::nullptr_t, json::Array, json::Object, std::vector<int>, std::vector<Value>>);
static_assert(std::is_assignable_v<Value&, long> && std::is_assignable_v<Value&, std::size_t> &&
              std::is_assignable_v<Value&, unsigned>);

static_assert(none_makes_a_value<int*, const int*, void*, const void*, Unknown*, std::string*, Value*, const unsigned char*,
                                 const char**, void (*)(), std::unique_ptr<int>, std::shared_ptr<int>>);
static_assert(none_makes_a_value<char, wchar_t, char16_t, char32_t>);
static_assert(none_makes_a_value<Plain, Scoped, Unknown, long double, const wchar_t*, std::vector<int*>, std::vector<char>,
                                 std::map<int, int>, std::filesystem::path*>);

template <class T, class = void>
struct CanBeReadAs : std::false_type {};
template <class T>
struct CanBeReadAs<T, std::void_t<decltype(std::declval<const Value&>().as<T>())>> : std::true_type {};
static_assert(CanBeReadAs<int>::value && CanBeReadAs<std::uint8_t>::value && CanBeReadAs<float>::value);
static_assert(!CanBeReadAs<char>::value && !CanBeReadAs<const char*>::value && !CanBeReadAs<long double>::value &&
              !CanBeReadAs<int*>::value);

// A view of a temporary value would refer to text that is gone.
template <class V, class T, class = void>
struct GivesT : std::false_type {};
template <class V, class T>
struct GivesT<V, T,
              std::void_t<decltype(std::declval<V>().template as<T>()), decltype(std::declval<V>().template try_as<T>()),
                          decltype(std::declval<V>().template get<T>("")), decltype(std::declval<V>().template try_get<T>(""))>>
    : std::true_type {};
template <class V, class T, class = void>
struct GivesOr : std::false_type {};
template <class V, class T>
struct GivesOr<V, T, std::void_t<decltype(std::declval<V>().as_or(std::declval<T>())), decltype(std::declval<V>().get_or("", std::declval<T>()))>>
    : std::true_type {};
static_assert(GivesT<Value&, std::string_view>::value && GivesT<const Value&, std::string_view>::value);
static_assert(!GivesT<Value, std::string_view>::value && !GivesT<const Value, std::string_view>::value);
static_assert(GivesT<Value, std::string>::value && GivesT<const Value, int>::value);
static_assert(GivesOr<const Value&, std::string_view>::value && !GivesOr<Value, std::string_view>::value);
static_assert(GivesOr<Value, const char*>::value && GivesOr<Value, int>::value);

template <class Index, class = void>
struct CanBeIndex : std::false_type {};
template <class Index>
struct CanBeIndex<Index, std::void_t<decltype(std::declval<Value&>()[std::declval<Index>()])>> : std::true_type {};
static_assert(CanBeIndex<int>::value && CanBeIndex<std::size_t>::value && CanBeIndex<const char*>::value &&
              CanBeIndex<std::string>::value && CanBeIndex<std::string_view>::value);
static_assert(!CanBeIndex<char>::value && !CanBeIndex<bool>::value && !CanBeIndex<double>::value);

static_assert(std::is_nothrow_move_constructible_v<Value> && std::is_nothrow_move_assignable_v<Value>);
static_assert(std::is_nothrow_move_constructible_v<json::Object> && std::is_nothrow_move_assignable_v<json::Object>);
static_assert(sizeof(Value) == 16);

}  // namespace

// ---- Kinds

TEST(Kinds, OneQuestionForEach) {
    struct Case {
        Value value;
        Kind kind;
        const char* name;
    };
    const Case cases[] = {
        {nullptr, Kind::null, "null"},
        {true, Kind::boolean, "boolean"},
        {7, Kind::integer, "integer"},
        {18446744073709551615U, Kind::integer, "integer"},
        {7.0, Kind::floating, "floating point number"},
        {"7", Kind::string, "string"},
        {json::array(), Kind::array, "array"},
        {json::object(), Kind::object, "object"},
    };
    for (const Case& test : cases) {
        EXPECT_EQ(test.value.kind(), test.kind);
        EXPECT_EQ(json::to_string(test.kind), test.name);
        EXPECT_EQ(test.value.is_null(), test.kind == Kind::null);
        EXPECT_EQ(test.value.is_boolean(), test.kind == Kind::boolean);
        EXPECT_EQ(test.value.is_integer(), test.kind == Kind::integer);
        EXPECT_EQ(test.value.is_floating(), test.kind == Kind::floating);
        EXPECT_EQ(test.value.is_number(), test.kind == Kind::integer || test.kind == Kind::floating);
        EXPECT_EQ(test.value.is_string(), test.kind == Kind::string);
        EXPECT_EQ(test.value.is_array(), test.kind == Kind::array);
        EXPECT_EQ(test.value.is_object(), test.kind == Kind::object);
    }
    EXPECT_TRUE(Value().is_null());
}

// ---- Making values

namespace {

template <class T>
void expect_limits() {
    const Value low = std::numeric_limits<T>::min();
    const Value high = std::numeric_limits<T>::max();
    EXPECT_TRUE(low.is_integer());
    EXPECT_EQ(json::write(low), std::to_string(std::numeric_limits<T>::min()));
    EXPECT_EQ(json::write(high), std::to_string(std::numeric_limits<T>::max()));
    EXPECT_EQ(low.as<T>(), std::numeric_limits<T>::min());
    EXPECT_EQ(high.as<T>(), std::numeric_limits<T>::max());
    Value assigned = "something else";
    assigned = std::numeric_limits<T>::max();
    EXPECT_EQ(assigned, high);
}

}  // namespace

TEST(Making, FromEveryIntegerType) {
    expect_limits<signed char>();
    expect_limits<unsigned char>();
    expect_limits<short>();
    expect_limits<unsigned short>();
    expect_limits<int>();
    expect_limits<unsigned>();
    expect_limits<long>();
    expect_limits<unsigned long>();
    expect_limits<long long>();
    expect_limits<unsigned long long>();
}

TEST(Making, FromTexts) {
    char buffer[] = "changeable";
    const std::string text = test::bytes("a\0b");
    EXPECT_EQ(Value(buffer), "changeable");
    EXPECT_EQ(Value(text).as_string(), text);
    EXPECT_EQ(Value(std::string_view("view")).as_string(), "view");
    EXPECT_EQ(Value("").as_string(), "");
    const char* const nothing = nullptr;
    expect_code(ErrorCode::null_pointer, [&] { static_cast<void>(Value(nothing)); });
    expect_code(ErrorCode::null_pointer, [&] { json::object({{nothing, 1}}); });
    Value value = json::object({{"a", 1}});
    expect_code(ErrorCode::null_pointer, [&] { value = nothing; });
    expect_code(ErrorCode::null_pointer, [&] { value[nothing]; });
    EXPECT_EQ(value, json::object({{"a", 1}}));
}

TEST(Making, FromStandardContainers) {
    EXPECT_EQ(json::write(Value(std::vector<int>{1, 2})), "[1,2]");
    EXPECT_EQ(json::write(Value(std::vector<bool>{true, false})), "[true,false]");
    EXPECT_EQ(json::write(Value(std::list<std::string>{"a", "b"})), R"(["a","b"])");
    EXPECT_EQ(json::write(Value(std::set<double>{2.5, 1.5})), "[1.5,2.5]");
    EXPECT_EQ(json::write(Value(std::array<const char*, 2>{"x", "y"})), R"(["x","y"])");
    EXPECT_EQ(json::write(Value(std::deque<Value>{1, "two", nullptr})), R"([1,"two",null])");
    EXPECT_EQ(json::write(Value(std::vector<std::vector<int>>{{1}, {}, {2, 3}})), "[[1],[],[2,3]]");
    EXPECT_EQ(json::write(Value(std::map<std::string, int>{{"b", 2}, {"a", 1}})), R"({"a":1,"b":2})");
    std::map<std::string_view, std::vector<int>> lists;
    lists["a"].push_back(1);
    EXPECT_EQ(json::write(Value(lists)), R"({"a":[1]})");
    EXPECT_EQ(json::write(Value(std::unordered_map<std::string, std::string>{{"k", "v"}})), R"({"k":"v"})");
    EXPECT_EQ(json::write(Value(std::map<const char*, int>{{"k", 1}})), R"({"k":1})");
}

TEST(Making, NestedDataInOneExpression) {
    auto user = json::object({
        {"name", "Ada"},
        {"born", 1815},
        {"tags", json::array({"math", "engines"})},
    });
    user["address"]["city"] = "London";
    EXPECT_EQ(json::write(user), R"({"name":"Ada","born":1815,"tags":["math","engines"],"address":{"city":"London"}})");
}

TEST(Making, ArraysAndObjectsAreNeverConfused) {
    EXPECT_EQ(json::write(json::array({"a", "b"})), R"(["a","b"])");
    EXPECT_EQ(json::write(json::array({"a", 1})), R"(["a",1])");
    EXPECT_EQ(json::write(json::object({{"a", "b"}})), R"({"a":"b"})");
    EXPECT_EQ(json::write(json::array({json::array({"a", 1}), json::array({"b", 2})})), R"([["a",1],["b",2]])");
    EXPECT_EQ(json::write(json::array({json::array()})), "[[]]");
    EXPECT_EQ(json::write(json::array()), "[]");
    EXPECT_EQ(json::write(json::array({})), "[]");
    EXPECT_EQ(json::write(json::object()), "{}");
    EXPECT_EQ(json::write(json::object({})), "{}");
    expect_code(ErrorCode::repeated_name, [] { json::object({{"a", 1}, {"a", 2}}); });
}

TEST(Making, BracesCopy) {
    const Value value = json::array({1, 2});
    const Value copy{value};
    EXPECT_EQ(json::write(copy), "[1,2]");
    const Value moved{json::array({1, 2})};
    EXPECT_EQ(json::write(moved), "[1,2]");
    const json::Array items{value.as_array()};
    EXPECT_EQ(items.size(), 2U);
    const json::Object members{json::object({{"a", 1}}).as_object()};
    EXPECT_EQ(members.size(), 1U);
    const Value list = {json::array({1})};
    EXPECT_EQ(json::write(list), "[1]");
    Value nothing({});
    EXPECT_TRUE(nothing.is_null());
}

TEST(Making, ACopyIsIndependent) {
    Value value = json::object({{"a", json::array({1, json::object({{"b", 2}})})}});
    const Value copy = value;
    value["a"][1]["b"] = 3;
    value["a"].append(4);
    EXPECT_EQ(json::write(copy), R"({"a":[1,{"b":2}]})");
}

TEST(Making, MovingLeavesNull) {
    Value value = json::array({1, 2});
    const Value taken = std::move(value);
    EXPECT_EQ(taken.size(), 2U);
    EXPECT_TRUE(value.is_null());  // NOLINT(bugprone-use-after-move): this is the documented state
    Value assigned;
    Value source = "text";
    assigned = std::move(source);
    EXPECT_TRUE(source.is_null());  // NOLINT(bugprone-use-after-move)
    json::Array items = taken.as_array();
    const json::Array other = std::move(items);
    EXPECT_TRUE(items.empty());  // NOLINT(bugprone-use-after-move)
    json::Object members = json::object({{"a", 1}}).as_object();
    const json::Object rest = std::move(members);
    EXPECT_TRUE(members.empty());  // NOLINT(bugprone-use-after-move)
    members["b"] = 1;
    EXPECT_EQ(members.size(), 1U);

    Value left = 1;
    Value right = "r";
    swap(left, right);
    EXPECT_EQ(left, "r");
    EXPECT_EQ(right, 1);
}

// ---- Reading values

TEST(Reading, BooleanStringArrayObject) {
    EXPECT_TRUE(Value(true).as<bool>());
    EXPECT_EQ(Value("x").as<std::string>(), "x");
    const Value text = "x";
    EXPECT_EQ(text.as<std::string_view>(), "x");
    EXPECT_EQ(text.as<std::string_view>().data(), text.as_string().data()) << "a copy";
    EXPECT_EQ(json::array({1}).as<json::Array>().size(), 1U);
    EXPECT_EQ(json::object({{"a", 1}}).as<json::Object>().size(), 1U);
    EXPECT_EQ(Value(5).as<Value>(), 5);
}

TEST(Reading, NothingIsConvertedSilently) {
    const Value values[] = {nullptr, true, 1, 1.5, "1", json::array({1}), json::object({{"a", 1}})};
    for (const Value& value : values) {
        SCOPED_TRACE(json::write(value));
        const auto check = [&value](bool readable, auto example) {
            using T = decltype(example);
            EXPECT_EQ(value.try_as<T>().has_value(), readable);
            if (!readable) {
                expect_code(ErrorCode::wrong_kind, [&] { static_cast<void>(value.as<T>()); });
            }
        };
        check(value.is_boolean(), bool{});
        check(value.is_string(), std::string{});
        check(value.is_string(), std::string_view{});
        check(value.is_array(), json::Array{});
        check(value.is_object(), json::Object{});
        check(value.is_number(), double{});
        check(value.is_number(), float{});
        EXPECT_EQ(value.try_as<int>().has_value(), value.is_integer());
    }
}

TEST(Reading, IntegersMustFit) {
    EXPECT_EQ(Value(127).as<std::int8_t>(), 127);
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(128).as<std::int8_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(-129).as<std::int8_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(-1).as<unsigned>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(-1).as<std::uint64_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(4294967296).as<std::uint32_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(2147483648).as<std::int32_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(9223372036854775808U).as<std::int64_t>()); });
    EXPECT_EQ(Value(9223372036854775808U).as<std::uint64_t>(), 9223372036854775808U);
}

TEST(Reading, IntegersFromFloatingPointNumbersWithoutAFraction) {
    EXPECT_EQ(Value(3.0).as<int>(), 3);
    EXPECT_EQ(Value(-3.0).as<int>(), -3);
    EXPECT_EQ(Value(-0.0).as<unsigned>(), 0U);
    EXPECT_EQ(Value(9007199254740992.0).as<std::int64_t>(), 9007199254740992);
    EXPECT_EQ(Value(-0x1p63).as<std::int64_t>(), std::numeric_limits<std::int64_t>::min());
    EXPECT_EQ(Value(0x1p63).as<std::uint64_t>(), 9223372036854775808U);
    EXPECT_EQ(Value(18446744073709549568.0).as<std::uint64_t>(), 18446744073709549568U);
    expect_code(ErrorCode::not_an_integer, [] { static_cast<void>(Value(1.5).as<int>()); });
    expect_code(ErrorCode::not_an_integer, [] { static_cast<void>(Value(-0.5).as<unsigned>()); });
    expect_code(ErrorCode::not_an_integer, [] { static_cast<void>(Value(5e-324).as<int>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(256.0).as<std::uint8_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(0x1p63).as<std::int64_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(0x1p64).as<std::uint64_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(-0x1.0000000000001p63).as<std::int64_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(-1.0).as<std::uint64_t>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(1e300).as<int>()); });
    expect_code(ErrorCode::does_not_fit,
                [] { static_cast<void>(Value(std::numeric_limits<double>::infinity()).as<int>()); });
    expect_code(ErrorCode::does_not_fit,
                [] { static_cast<void>(Value(std::numeric_limits<double>::quiet_NaN()).as<std::uint64_t>()); });
}

TEST(Reading, EveryNumberAsFloatingPoint) {
    EXPECT_EQ(Value(2).as<double>(), 2.0);
    EXPECT_EQ(Value(18446744073709551615U).as<double>(), 18446744073709551616.0);
    EXPECT_EQ(Value(0.1).as<float>(), 0.1F);
    EXPECT_EQ(json::read("3.4028235e38").as<float>(), std::numeric_limits<float>::max());
    EXPECT_EQ(json::read("-3.4028235e38").as<float>(), std::numeric_limits<float>::lowest());
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(1e39).as<float>()); });
    expect_code(ErrorCode::does_not_fit, [] { static_cast<void>(Value(-1e300).as<float>()); });
    EXPECT_TRUE(std::isinf(Value(std::numeric_limits<double>::infinity()).as<float>()));
    EXPECT_TRUE(std::isnan(Value(std::numeric_limits<double>::quiet_NaN()).as<float>()));
}

TEST(Reading, WithADefault) {
    EXPECT_EQ(Value(5).as_or(1), 5);
    EXPECT_EQ(Value("5").as_or(1), 1);
    EXPECT_EQ(Value(nullptr).as_or(1), 1);
    EXPECT_EQ(Value(1.5).as_or(1), 1);
    EXPECT_EQ(Value(5000000000).as_or(1), 1);
    EXPECT_EQ(Value(5).as_or(0.5), 5.0);
    EXPECT_EQ(Value("text").as_or("other"), "text");
    EXPECT_EQ(Value(5).as_or("other"), "other");
    static_assert(std::is_same_v<decltype(Value().as_or("other")), std::string>);
    EXPECT_TRUE(Value(nullptr).as_or(true));
}

TEST(Reading, AsOptional) {
    EXPECT_EQ(Value(5).try_as<int>(), 5);
    EXPECT_EQ(Value(5).try_as<std::string>(), std::nullopt);
    EXPECT_EQ(Value(300).try_as<std::uint8_t>(), std::nullopt);
    EXPECT_EQ(Value().try_as<bool>(), std::nullopt);
}

TEST(Reading, ErrorsNameWantedAndActualKind) {
    const Value document = json::read(R"({"user":{"born":1815,"tags":["a"]}})");
    const auto message = [](auto action) { return std::string(test::error_of(action)->what()); };
    EXPECT_EQ(message([&] { static_cast<void>(document.get<std::string>("/user/born")); }),
              "/user/born: expected string, found integer");
    EXPECT_EQ(message([&] { static_cast<void>(document.at("user").at("born").as_array()); }),
              "expected array, found integer");
    EXPECT_EQ(message([&] { static_cast<void>(document.get<int>("/user/tags/0")); }),
              "/user/tags/0: expected integer, found string");
    EXPECT_EQ(message([&] { static_cast<void>(document.get<double>("/user/tags")); }),
              "/user/tags: expected number, found array");
    EXPECT_EQ(message([&] { static_cast<void>(document.get<bool>("")); }), "expected boolean, found object");
    EXPECT_EQ(message([&] { static_cast<void>(document.get<std::int8_t>("/user/born")); }),
              "/user/born: the number does not fit into the type asked for");
}

TEST(Reading, ReferencesToTheContent) {
    Value value = json::object({{"list", json::array({1})}, {"text", "a"}});
    value["text"].as_string() += "b";
    value["list"].as_array().append(2);
    value.as_object().set("new", true);
    EXPECT_EQ(json::write(value), R"({"list":[1,2],"text":"ab","new":true})");
    // On temporaries the content itself is returned, so nothing refers to a destroyed value.
    static_assert(std::is_same_v<decltype(json::read("[]").as_array()), json::Array>);
    static_assert(std::is_same_v<decltype(json::read("{}")["a"]), Value>);
    int sum = 0;
    for (const Value& item : json::read("[1,2,3]").as_array()) {
        sum += item.as<int>();
    }
    EXPECT_EQ(sum, 6);
    EXPECT_EQ(json::read(R"({"a":[5]})")["a"][0], 5);
    EXPECT_EQ(json::read(R"({"a":"text"})").at("a").as_string(), "text");
    EXPECT_EQ(json::read(R"({"a":[5]})").at_path("/a/0"), 5);
}

// ---- Members

TEST(Members, AccessToWhatIsMissing) {
    const Value value = json::object({{"a", 1}});
    EXPECT_EQ(value.at("a"), 1);
    EXPECT_EQ(value["a"], 1);
    ASSERT_NE(value.find("a"), nullptr);
    EXPECT_EQ(value.find("b"), nullptr);
    EXPECT_FALSE(value.contains("b"));
    EXPECT_TRUE(value.contains("a"));
    expect_code(ErrorCode::no_such_member, [&] { static_cast<void>(value.at("b")); });
    expect_code(ErrorCode::no_such_member, [&] { static_cast<void>(value["b"]); });
    EXPECT_EQ(value.size(), 1U);
    EXPECT_STREQ(test::error_of([&] { static_cast<void>(value.at("b")); })->what(), "no member \"b\"");

    Value changeable = value;
    expect_code(ErrorCode::no_such_member, [&] { static_cast<void>(changeable.at("b")); });
    EXPECT_EQ(changeable.find("b"), nullptr);
    EXPECT_EQ(changeable.size(), 1U);
}

TEST(Members, AccessOnTheWrongKind) {
    for (const Value& other : {Value(), Value(1), Value("a"), json::array({1})}) {
        EXPECT_EQ(other.find("a"), nullptr);
        EXPECT_FALSE(other.contains("a"));
        expect_code(ErrorCode::wrong_kind, [&] { static_cast<void>(other.at("a")); });
        expect_code(ErrorCode::wrong_kind, [&] { static_cast<void>(other["a"]); });
    }
    for (const Value& other : {Value(), Value(1), Value("a"), json::object({{"0", 1}})}) {
        EXPECT_EQ(other.find(0), nullptr);
        expect_code(ErrorCode::wrong_kind, [&] { static_cast<void>(other.at(0)); });
        expect_code(ErrorCode::wrong_kind, [&] { static_cast<void>(other[0]); });
    }
    for (const Value& other : {Value(), Value(true), Value(1.5), Value("a")}) {
        expect_code(ErrorCode::wrong_kind, [&] { static_cast<void>(other.size()); });
        Value changeable = other;
        expect_code(ErrorCode::wrong_kind, [&] { changeable.clear(); });
        expect_code(ErrorCode::wrong_kind, [&] { changeable.erase("a"); });
        expect_code(ErrorCode::wrong_kind, [&] { changeable.erase(0); });
        expect_code(ErrorCode::wrong_kind, [&] { changeable.insert(0, 1); });
        EXPECT_TRUE(test::identical(changeable, other));
    }
}

TEST(Members, WriteAccessAddsMembersAndMakesObjectsFromNull) {
    Value value;
    value["a"]["b"]["c"] = 1;
    EXPECT_EQ(json::write(value), R"({"a":{"b":{"c":1}}})");
    static_cast<void>(value["x"]);
    EXPECT_TRUE(value.at("x").is_null());
    for (Value other : {Value(1), Value("text"), json::array({1}), Value(false)}) {
        const Value before = other;
        expect_code(ErrorCode::wrong_kind, [&] { other["a"] = 1; });
        expect_code(ErrorCode::wrong_kind, [&] { other.set("a", 1); });
        EXPECT_EQ(other, before);
    }
}

TEST(Members, KeepTheirOrder) {
    Value value = json::object({{"z", 1}, {"a", 2}, {"m", 3}});
    value["a"] = "new";
    value.set("z", "also new");
    value["b"] = 4;
    EXPECT_EQ(json::write(value), R"({"z":"also new","a":"new","m":3,"b":4})");
    EXPECT_TRUE(value.erase("a"));
    EXPECT_FALSE(value.erase("a"));
    value["a"] = 5;
    EXPECT_EQ(json::write(value), R"({"z":"also new","m":3,"b":4,"a":5})");
    value.clear();
    EXPECT_EQ(json::write(value), "{}");
}

TEST(Members, LoopsWithStructuredBindings) {
    Value value = json::object({{"a", 1}, {"b", 2}});
    std::string names;
    for (const auto& [name, member] : std::as_const(value).as_object()) {
        static_assert(std::is_same_v<decltype(name), const std::string>);
        static_assert(std::is_same_v<decltype(member), const Value>);
        names += name + "=" + json::write(member) + ";";
    }
    EXPECT_EQ(names, "a=1;b=2;");
    for (auto& [name, member] : value.as_object()) {
        static_assert(std::is_same_v<decltype(name), const std::string>);
        member = member.as<int>() * 10;
    }
    EXPECT_EQ(json::write(value), R"({"a":10,"b":20})");
    for (auto [name, member] : value.as_object()) {
        member = name;  // a copy
    }
    EXPECT_EQ(json::write(value), R"({"a":10,"b":20})");
    for (const json::Member& member : value.as_object()) {
        EXPECT_EQ(value.at(member.name()), member.value());
    }
}

TEST(Members, IteratorsFollowTheUsualRules) {
    const Value value = json::object({{"a", 1}, {"b", 2}});
    const json::Object& object = value.as_object();
    auto place = object.begin();
    EXPECT_EQ(place->name(), "a");
    EXPECT_EQ((place++)->name(), "a");
    EXPECT_EQ(place->name(), "b");
    EXPECT_EQ((--place)->name(), "a");
    EXPECT_EQ((place--)->name(), "a");
    ++place;
    std::advance(place, 2);
    EXPECT_TRUE(place == object.end());
    json::Object changeable = object;
    json::Object::const_iterator converted = changeable.begin();
    EXPECT_FALSE(converted != changeable.begin());
}

TEST(Members, EraseByCondition) {
    json::Object object;
    for (int index = 0; index < 100; ++index) {
        object.set("n" + std::to_string(index), index);
    }
    EXPECT_EQ(object.erase_if([](const json::Member& member) { return member.value().as<int>() % 3 != 0; }), 66U);
    EXPECT_EQ(object.size(), 34U);
    EXPECT_EQ(object.at("n99"), 99);
    EXPECT_EQ(object.find("n98"), nullptr);
    EXPECT_EQ(object.erase_if([](const json::Member&) { return false; }), 0U);
    // A test that throws leaves an object that can still be used.
    int calls = 0;
    EXPECT_THROW(object.erase_if([&calls](const json::Member&) -> bool {
        if (++calls == 3) {
            throw std::runtime_error("stop");
        }
        return true;
    }),
                 std::runtime_error);
    EXPECT_EQ(object.size(), 32U);
    EXPECT_EQ(object.at("n99"), 99);
    EXPECT_EQ(object.find("n0"), nullptr);
}

// The index against a std::map, with names that are close to each other.
TEST(Members, IndexAgreesWithAReference) {
    test::Generator generator(99);
    for (int round = 0; round < 30; ++round) {
        json::Object object;
        std::map<std::string, int> reference;
        for (int step = 0; step < 1500; ++step) {
            std::string name;
            for (std::uint64_t length = generator.below(6); length > 0; --length) {
                name += "\x00\x01\x80\xFF"
                        "ab"[generator.below(6)];
            }
            switch (generator.below(4)) {
                case 0: EXPECT_EQ(object.erase(name), reference.erase(name) == 1); break;
                case 1: {
                    const Value* const found = object.find(name);
                    const auto expected = reference.find(name);
                    ASSERT_EQ(found != nullptr, expected != reference.end());
                    if (found != nullptr) {
                        ASSERT_EQ(*found, expected->second);
                    }
                    break;
                }
                default:
                    object.set(name, step);
                    reference[name] = step;
                    break;
            }
            ASSERT_EQ(object.size(), reference.size());
        }
        for (const auto& [name, value] : reference) {
            ASSERT_EQ(object.at(name), value);
        }
        const json::Object copy = object;
        ASSERT_EQ(copy, object);
        for (const auto& [name, value] : reference) {
            ASSERT_TRUE(object.erase(name));
            ASSERT_EQ(object.find(name), nullptr);
        }
        ASSERT_TRUE(object.empty());
    }
}

// ---- Items

TEST(Items, AccessByIndex) {
    Value value = json::array({"a", "b"});
    EXPECT_EQ(value[0], "a");
    EXPECT_EQ(value.at(std::size_t{1}), "b");
    EXPECT_EQ(value[1L], "b");
    EXPECT_EQ(value[std::uint8_t{1}], "b");
    EXPECT_EQ(value.find(2), nullptr);
    EXPECT_EQ(value.find(-1), nullptr);
    expect_code(ErrorCode::no_such_item, [&] { value[2]; });
    expect_code(ErrorCode::no_such_item, [&] { static_cast<void>(std::as_const(value)[2]); });
    expect_code(ErrorCode::no_such_item, [&] { value.at(-1); });
    expect_code(ErrorCode::no_such_item, [&] { value.at(std::numeric_limits<std::int64_t>::min()); });
    expect_code(ErrorCode::no_such_item, [&] { value.at(std::numeric_limits<std::uint64_t>::max()); });
    EXPECT_STREQ(test::error_of([&] { value.at(-1); })->what(), "no item -1 in an array of 2");
    EXPECT_STREQ(test::error_of([&] { value[2]; })->what(), "no item 2 in an array of 2");
    EXPECT_EQ(value.size(), 2U);
    expect_code(ErrorCode::no_such_item, [&] { value.as_array()[2]; });
    expect_code(ErrorCode::no_such_item, [&] { value.as_array().at(-1); });
    EXPECT_EQ(value.as_array().find(5), nullptr);
}

TEST(Items, AppendInsertEraseClear) {
    Value value;
    value.append(2);
    EXPECT_EQ(value.append(4), 4);
    value.insert(0, 1);
    value.insert(2, 3);
    value.insert(4, 5);
    EXPECT_EQ(json::write(value), "[1,2,3,4,5]");
    expect_code(ErrorCode::no_such_item, [&] { value.insert(6, 0); });
    expect_code(ErrorCode::no_such_item, [&] { value.insert(-1, 0); });
    value.erase(0);
    value.erase(3);
    EXPECT_EQ(json::write(value), "[2,3,4]");
    expect_code(ErrorCode::no_such_item, [&] { value.erase(3); });
    expect_code(ErrorCode::no_such_item, [&] { value.erase(-1); });
    for (Value& item : value.as_array()) {
        item = item.as<int>() + 1;
    }
    EXPECT_EQ(json::write(value), "[3,4,5]");
    value.clear();
    EXPECT_TRUE(value.empty());
    EXPECT_TRUE(value.is_array());
    Value text = "x";
    expect_code(ErrorCode::wrong_kind, [&] { text.append(1); });
}

// ---- Operands inside the target

TEST(Aliasing, APartReplacesTheWhole) {
    Value value = json::read(R"({"part":{"x":[1,2]},"rest":0})");
    value = value["part"];
    EXPECT_EQ(json::write(value), R"({"x":[1,2]})");
    value = std::move(value["x"]);
    EXPECT_EQ(json::write(value), "[1,2]");
    value = value[1];
    EXPECT_EQ(value, 2);
}

TEST(Aliasing, TheWholeBecomesAPart) {
    Value value = json::array({1});
    value.append(value);
    EXPECT_EQ(json::write(value), "[1,[1]]");
    value[0] = value;
    EXPECT_EQ(json::write(value), "[[1,[1]],[1]]");
    Value object = json::object({{"a", 1}});
    object["self"] = object;
    EXPECT_EQ(object.at("a"), 1);
    EXPECT_EQ(object.at("self").at("a"), 1);
    const Value& same = object;
    object = same;
    EXPECT_EQ(object.size(), 2U);
}

TEST(Aliasing, ItemsOfTheSameArray) {
    Value list = json::array({"a long text that is not stored in place"});
    for (int count = 0; count < 100; ++count) {
        list.append(list[0]);
        list.insert(0, list[count]);
    }
    EXPECT_EQ(list.size(), 201U);
    EXPECT_EQ(list[200], "a long text that is not stored in place");
}

TEST(Aliasing, MembersOfTheSameObject) {
    Value value = json::object({{"old", "a long text that is not stored in place"}});
    for (int count = 0; count < 100; ++count) {
        value["new" + std::to_string(count)] = value["old"];
    }
    EXPECT_EQ(value["new99"], value["old"]);
    json::Object& object = value.as_object();
    // A name inside the object, for a member that is about to go.
    EXPECT_TRUE(object.erase(object.begin()->name()));
    EXPECT_FALSE(object.contains("old"));
    object.set(object.begin()->name(), object.begin()->value());
    EXPECT_EQ(object.size(), 100U);
    object = Value(json::object({{"inner", object}})).as_object();
    EXPECT_EQ(object.size(), 1U);
    object = object.at("inner").as_object();
    EXPECT_EQ(object.size(), 100U);
    json::Array items = json::array({json::array({1, 2})}).as_array();
    items = items[0].as_array();
    EXPECT_EQ(items.size(), 2U);
}

TEST(Aliasing, ReferencesToMembersSurviveNewMembers) {
    Value value = json::object({{"first", 1}});
    const Value& first = value["first"];
    for (int count = 0; count < 1000; ++count) {
        value["n" + std::to_string(count)] = count;
    }
    EXPECT_EQ(&first, value.find("first"));
}

// ---- Comparing

TEST(Comparing, DataNotNotation) {
    EXPECT_EQ(json::read(R"({"a":1,"b":[1,2]})"), json::read(R"({"b":[1,2],"a":1})"));
    EXPECT_NE(json::read("[1,2]"), json::read("[2,1]"));
    EXPECT_NE(json::read("[1,2]"), json::read("[1]"));
    EXPECT_NE(json::read(R"({"a":1})"), json::read(R"({"a":1,"b":1})"));
    EXPECT_NE(json::read(R"({"a":1,"b":1})"), json::read(R"({"a":1,"c":1})"));
    EXPECT_NE(Value(), Value(0));
    EXPECT_NE(Value(false), Value(0));
    EXPECT_NE(Value(""), Value());
    EXPECT_NE(json::array(), json::object());
    EXPECT_NE(Value("1"), Value(1));
}

TEST(Comparing, NumbersExactly) {
    EXPECT_EQ(Value(1), Value(1.0));
    EXPECT_EQ(Value(0), Value(-0.0));
    EXPECT_EQ(Value(1U), Value(1L));
    EXPECT_NE(Value(9007199254740993), Value(9007199254740992.0));
    EXPECT_EQ(Value(9007199254740992), Value(9007199254740992.0));
    EXPECT_NE(Value(18446744073709551615U), Value(18446744073709551616.0));
    EXPECT_EQ(Value(9223372036854775808U), Value(9223372036854775808.0));
    EXPECT_NE(Value(std::numeric_limits<std::int64_t>::max()), Value(9223372036854775808.0));
    EXPECT_NE(Value(-1), Value(18446744073709551615U));
    EXPECT_NE(Value(18446744073709551615U), Value(18446744073709551614U));
    EXPECT_NE(Value(1), Value(1.5));
    EXPECT_NE(Value(0), Value(std::numeric_limits<double>::infinity()));
    const Value nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_NE(nan, nan);
}

TEST(Comparing, ArraysAndObjectsOnTheirOwn) {
    const Value value = json::read(R"([[1,{"a":2}],{"b":[],"c":1}])");
    EXPECT_EQ(value[0].as_array(), json::read(R"([1,{"a":2}])").as_array());
    EXPECT_NE(value[0].as_array(), json::read(R"([1,{"a":3}])").as_array());
    EXPECT_NE(value[0].as_array(), json::read("[1]").as_array());
    EXPECT_EQ(value[1].as_object(), json::read(R"({"c":1,"b":[]})").as_object());
    EXPECT_NE(value[1].as_object(), json::read(R"({"c":1,"d":[]})").as_object());
    EXPECT_NE(value[1].as_object(), json::read(R"({"c":1})").as_object());
}

TEST(Comparing, FirstDifference) {
    const auto difference = [](const char* left, const char* right) {
        return json::first_difference(json::read(left), json::read(right));
    };
    EXPECT_EQ(difference(R"({"a":[1,{"b":2}]})", R"({"a":[1.0,{"b":2}]})"), std::nullopt);
    EXPECT_EQ(difference("1", "2"), "");
    EXPECT_EQ(difference("[]", "{}"), "");
    EXPECT_EQ(difference("[1,2,3]", "[1,5,6]"), "/1");
    EXPECT_EQ(difference("[1,2]", "[1,2,3]"), "/2");
    EXPECT_EQ(difference("[1,2,3]", "[1,2]"), "/2");
    EXPECT_EQ(difference("[]", "[1]"), "/0");
    EXPECT_EQ(difference(R"({"a":1,"b":2})", R"({"b":3,"a":1})"), "/b");
    EXPECT_EQ(difference(R"({"a":1})", R"({"b":1})"), "/a");
    EXPECT_EQ(difference(R"({"a":1})", R"({"a":1,"x/y~":1})"), "/x~1y~0");
    EXPECT_EQ(difference("{}", R"({"a":1})"), "/a");
    EXPECT_EQ(difference(R"({"a":{"b":[0,{"c":null}]},"d":1})", R"({"d":2,"a":{"b":[0,{"c":false}]}})"), "/a/b/1/c");
    EXPECT_EQ(difference(R"([{"a":1},{"a":1}])", R"([{"a":1},{"a":2}])"), "/1/a");
}
