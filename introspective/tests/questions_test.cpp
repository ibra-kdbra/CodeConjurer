// Questions about members, names of types, texts and lists.
#include <introspective.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

using namespace std::literals;
using introspective::All;
using introspective::count;
using introspective::has_member;
using introspective::Literal;
using introspective::member_at;
using introspective::member_named;
using introspective::members;
using introspective::members_named;
using introspective::Introspected;
using introspective::Text;
using introspective::TypeList;
using introspective::ValueList;

namespace shop {

enum class Colour { Red, Green };

struct Base : introspective::Introspective<Base> {
    MemDecl(name, int) = 1;
    FnDecl(price, () const -> int) { return 1; }
};
struct Item : introspective::Introspective<Item, Base> {
    MemDecl(name, double) = 2;
    FnDecl(sell, (int) -> bool) { return true; }
    FnDecl(sell, (int, int) const -> bool) { return true; }
    FnDecl(convert, template(typename T), () -> T) { return T(); }

private:
    MemDecl(secret, int) = 3;
};
struct Other {};

template <class T>
struct Box {};
template <class T, class U>
struct Both {};
template <int N>
struct Sized {};
struct Outer {
    template <class T>
    struct Inner {};
};

}  // namespace shop

using shop::Base;
using shop::Item;

static_assert(Introspected<Item> && Introspected<Item const> == false && !Introspected<shop::Other> && !Introspected<int>);

static_assert(has_member<Item, "name"> && has_member<Item, "price"> && !has_member<Item, "nothing">);
static_assert(!has_member<Item, "secret"> && has_member<Item, "secret", All>);
static_assert(has_member<Item, "sell", bool(int)> && has_member<Item, "sell", bool(int, int) const>);
static_assert(!has_member<Item, "sell", bool(int, int)> && !has_member<Item, "sell", int(int)>);
static_assert(has_member<Item, "name", int> && has_member<Item, "name", double> && !has_member<Item, "name", char>);
static_assert(!has_member<Item, "nam"> && !has_member<Item, "name "> && !has_member<Item, "">);

static_assert(std::is_same_v<decltype(member_named<Item, "name">())::Type, double>);  // the one that C++ finds too
static_assert(std::is_same_v<decltype(member_named<Item, "name", int>())::DeclaringClass, Base>);
static_assert(decltype(members_named<Item, "name">())::Len == 2 && decltype(members_named<Item, "sell">())::Len == 2);
static_assert(decltype(members_named<Item, "nothing">())::Len == 0);
static_assert(count<Item const> == 6 && has_member<Item const, "name"> && !has_member<Item const, "nothing">);
static_assert(std::is_same_v<decltype(member_named<Item const, "sell">()), decltype(member_named<Item, "sell">())>);
static_assert(std::is_same_v<decltype(member_at<Item const, 0>()), decltype(member_at<Item, 0>())>);
static_assert(decltype(members<Item>())::Len == 6 && decltype(members<Item, All>())::Len == 7);
static_assert(std::is_same_v<decltype(members<Item>())::At<5>, decltype(member_at<Item, 5>())>);
static_assert(std::is_same_v<decltype(Item::GetMembers()), decltype(members<Item>())>);

TEST(Questions, ForEachVisitsAllInTheirOrder)
{
    std::string names;
    introspective::for_each<Item>([&](auto member) { names += std::string(member.Name) + ' '; });
    EXPECT_EQ(names, "name sell sell convert name price ");
    names.clear();
    introspective::for_each<Item, All>([&](auto member) { names += std::string(member.Name) + ' '; });
    EXPECT_EQ(names, "name sell sell convert secret name price ");
    names.clear();
    introspective::for_each(members_named<Item, "sell">(), [&](auto member) { names += char('0' + member.Arity); });
    EXPECT_EQ(names, "12");
    introspective::for_each<shop::Item>([](auto) {});
}

consteval std::size_t all_letters()
{
    std::size_t sum = 0;
    introspective::for_each<Item>([&](auto member) { sum += member.Name.size(); });
    return sum;
}
static_assert(all_letters() == 4 + 4 + 4 + 7 + 4 + 5);

TEST(Questions, MemberListsAreForEveryObject)
{
    Item const item;
    double sum = 0;
    introspective::for_each<Item>([&](auto member) {
        if constexpr (member.Kind == introspective::MemberKind::Data)
            sum += member.get(item);
        else if constexpr (member.IsConst && member.Arity == 0)
            sum += member.call(item);
    });
    EXPECT_EQ(sum, 4);
}

// ----- names of types

using introspective::ShortTypeName;
using introspective::TypeName;

static_assert(TypeName<int>() == "int" && TypeName<unsigned>() == "unsigned int");
static_assert(TypeName<Item>() == "shop::Item" && ShortTypeName<Item>() == "Item");
static_assert(TypeName<shop::Colour>() == "shop::Colour");
static_assert(TypeName<shop::Box<Item>>() == "shop::Box<shop::Item>");
static_assert(ShortTypeName<shop::Box<Item>>() == "Box<shop::Item>");
static_assert(TypeName<shop::Box<shop::Box<int>>>() == "shop::Box<shop::Box<int>>");
static_assert(TypeName<shop::Sized<3>>() == "shop::Sized<3>");
static_assert(TypeName<std::string>() == "std::string" && TypeName<std::string_view>() == "std::string_view");
static_assert(TypeName<int const&>() == "const int&" && TypeName<char const*>() == "const char*");
static_assert(TypeName<void>() == "void" && TypeName<double*>() == "double*");

namespace {
struct Hidden {};
}  // namespace

TEST(Questions, NamesOfCommonTypesAreTheSameWithAllCompilers)
{
    EXPECT_EQ(TypeName<std::int64_t>(), TypeName<long>());
    EXPECT_EQ(TypeName<int(int)>(), "int(int)");
    EXPECT_EQ((TypeName<std::pair<int, char>>()), "std::pair<int, char>");
    EXPECT_EQ(TypeName<unsigned long>(), "unsigned long");
    EXPECT_EQ(TypeName<long long>(), "long long");
    EXPECT_EQ(TypeName<unsigned char>(), "unsigned char");
    EXPECT_EQ(TypeName<short>(), "short");
    EXPECT_EQ(TypeName<int&&>(), "int&&");
    EXPECT_EQ(TypeName<int[3]>(), "int[3]");
    EXPECT_EQ(TypeName<std::string const&>(), "const std::string&");
    EXPECT_EQ(TypeName<char const* const*>(), "const char* const*");
    EXPECT_EQ(TypeName<std::vector<std::string>>(), "std::vector<std::string>");
    EXPECT_EQ(TypeName<std::function<int(int)>>(), "std::function<int(int)>");
    // Some compilers write the arguments that nobody has given, others do not.
    EXPECT_EQ((TypeName<std::map<std::string, std::vector<int>>>()), "std::map<std::string, std::vector<int>>");
    EXPECT_EQ((TypeName<shop::Box<std::map<int, std::unique_ptr<Item>>>>()),
              "shop::Box<std::map<int, std::unique_ptr<shop::Item>>>");
    EXPECT_EQ((TypeName<std::pair<std::vector<Hidden>, std::less<int>>>()),
              "std::pair<std::vector<(anonymous namespace)::Hidden>, std::less<int>>");
    // These arguments are not the usual ones.
    EXPECT_EQ((TypeName<shop::Both<int, std::allocator<int>>>()), "shop::Both<int, std::allocator<int>>");
    EXPECT_EQ((TypeName<std::pair<int, std::less<int>>>()), "std::pair<int, std::less<int>>");
    EXPECT_EQ((TypeName<std::vector<std::map<int, char, std::less<void>>>>()),
              "std::vector<std::map<int, char, std::less<void>>>");
    EXPECT_EQ((TypeName<std::map<int, char, std::less<long>, std::allocator<std::pair<int const, char>>>>()),
              "std::map<int, char, std::less<long>>");
    EXPECT_EQ(TypeName<int (Item::*)(int) const>(), "int(shop::Item::*)(int) const");
    EXPECT_EQ(TypeName<Hidden const*>(), "const (anonymous namespace)::Hidden*");
    EXPECT_EQ(ShortTypeName<Hidden>(), "Hidden");
    struct Local {};
    EXPECT_EQ(TypeName<Local>(), "Local");
    EXPECT_EQ(ShortTypeName<std::string>(), "string");
    EXPECT_EQ((ShortTypeName<shop::Outer::Inner<std::string>>()), "Inner<std::string>");
}

// ----- texts

static_assert(member_at<Item, 0>().Name == "name"sv && "name" == member_at<Item, 0>().Name);
static_assert(member_at<Item, 0>().Name.size() == 4 && member_at<Item, 0>().Name.c_str()[4] == '\0');
static_assert(Text() == "" && *Text().c_str() == '\0');

TEST(Questions, NamesCanBeGivenToFunctionsForCTexts)
{
    constexpr Text name = member_named<Item, "price">().Name;
    char const* pointer = name;
    EXPECT_STREQ(pointer, "price");
    EXPECT_EQ(std::string(name) + "!", "price!");
    std::map<std::string_view, int> places{{name, 1}};
    EXPECT_EQ(places.at("price"), 1);
}

TEST(Questions, NamesCanBePutIntoStrings)
{
    constexpr Text name = member_named<Item, "price">().Name;
    std::string text(name);
    EXPECT_EQ(text, "price");
    text = name;
    text += name;
    EXPECT_EQ(text, "priceprice");
    EXPECT_EQ("the " + name + " of", "the price of");
    EXPECT_EQ(std::string("the ") + name, "the price");
    EXPECT_EQ(name + std::string(" of"), "price of");
    std::map<std::string, int> places;
    places.emplace(name, 3);
    ++places[std::string(name)];
    EXPECT_EQ(places.at("price"), 4);
}

// ----- lists

static_assert(TypeList<>::Len == 0 && TypeList<int, char>::Len == 2 && ValueList<1, 'a'>::Len == 2);

// Long lists need no option of the compiler, neither for the depth of templates nor for the steps of a calculation.
template <std::size_t... Numbers>
auto join(std::index_sequence<Numbers...>) ->
    typename introspective::detail::Joined<TypeList<std::integral_constant<std::size_t, Numbers>>...>::type;
using Long = decltype(join(std::make_index_sequence<2000>()));
static_assert(Long::Len == 2000 && introspective::detail::element_of<1999, Long>::value == 1999);
static_assert(introspective::detail::element_of<64, Long>::value == 64);
static_assert(std::is_same_v<introspective::detail::Joined<>::type, TypeList<>>);
static_assert(std::is_same_v<introspective::detail::Joined<TypeList<int>, TypeList<>, TypeList<char>>::type, TypeList<int, char>>);
