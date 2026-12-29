#include <kit/format.hpp>
#include <kit/hash.hpp>
#include <kit/stream.hpp>
#include <kit/strong.hpp>

#include <gtest/gtest.h>

#include <iomanip>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_set>

namespace app {

struct Meters : kit::strong<Meters, double, kit::printable, kit::hashable, kit::addable, kit::scalable> {
    using strong::strong;
};
struct Seconds : kit::strong<Seconds, double> {
    using strong::strong;
};

struct Later; // declared here, defined below
void takes(const Later&);
struct Later : kit::strong<Later, std::map<int, long>, kit::printable> { // a stored type with a comma
    using strong::strong;
};
void takes(const Later&) {}
struct Never; // never defined
using hidden = std::unique_ptr<Never*>;

// A rule of the user, attached by a tag.
struct is_secret {};
struct Password : kit::strong<Password, std::string, is_secret> {
    using strong::strong;
};
template <class T> std::string logged(const T&) { return "shown"; }
template <class T>
    requires kit::has_tag<T, is_secret>
std::string logged(const T&)
{
    return "***";
}

struct Level : kit::strong<Level, std::uint8_t, kit::printable, kit::addable> {
    using strong::strong;
};
struct Handle : kit::strong<Handle, std::unique_ptr<int>> {
    using strong::strong;
};
struct Text : kit::strong<Text, std::string, kit::printable> {
    using strong::strong;
};
struct no_operators {};
struct Plain : kit::strong<Plain, no_operators> {
    using strong::strong;
};

} // namespace app

using namespace app;

namespace {

static_assert(!std::is_convertible_v<double, Meters> && std::is_constructible_v<Meters, double>, "only explicitly");
static_assert(!std::is_convertible_v<Meters, double> && !std::is_constructible_v<double, Meters>, "the value is only reached through value()");
static_assert(!std::is_constructible_v<Meters, Seconds> && !std::is_assignable_v<Meters&, Seconds> && !std::is_assignable_v<Meters&, double>);
template <class A, class B>
concept comparable = requires(A a, B b) { a == b; } || requires(A a, B b) { a < b; };
static_assert(comparable<Meters, Meters> && !comparable<Meters, Seconds> && !comparable<Meters, double> && !comparable<Plain, Plain>);
template <class T>
concept can_be_added = requires(T a) { a + a; };
static_assert(can_be_added<Meters> && !can_be_added<Seconds>);
static_assert(sizeof(Meters) == sizeof(double) && std::is_trivially_copyable_v<Meters> && sizeof(Handle) == sizeof(void*));
static_assert(!std::is_default_constructible_v<std::hash<Seconds>> && std::is_default_constructible_v<std::hash<Meters>>);
static_assert(Meters().value() == 0 && Meters(2) + Meters(3) == Meters(5) && 2 * Meters(3) == Meters(6) && Meters(3) / 2 == Meters(1.5) && -Meters(1) == Meters(-1));
static_assert(Meters(1) < Meters(2) && Meters(2) >= Meters(2) && (Meters(1) <=> Meters(2)) == std::partial_ordering::less);

TEST(Strong, HoldsAValue)
{
    Meters length(2.5);
    length.value() += 1;
    length += Meters(1);
    length *= 2;
    length -= Meters(1);
    length /= 4;
    EXPECT_EQ(length.value(), 2.0);
    const Password secret("abc");
    EXPECT_EQ(secret.value(), "abc");
    EXPECT_EQ(Password(std::in_place, std::size_t{3}, 'x').value(), "xxx");
    Handle handle(std::make_unique<int>(4));
    const std::unique_ptr<int> taken = std::move(handle).value();
    EXPECT_EQ(*taken, 4);
    EXPECT_EQ(Later().value().size(), 0u);
    takes(Later());
    EXPECT_EQ((Level(200) + Level(100)).value(), 44) << "like the stored type, 8 bits";
}

TEST(Strong, HasNames)
{
    EXPECT_EQ(kit::type_name<Meters>(), "Meters");
    EXPECT_EQ(kit::full_type_name<Meters>(), "app::Meters");
}

TEST(Strong, AttachesRulesByTags)
{
    EXPECT_EQ(logged(Password("abc")), "***");
    EXPECT_EQ(logged(Meters(1)), "shown");
    static_assert(kit::has_tag<Password, is_secret> && !kit::has_tag<Meters, is_secret> && !kit::has_tag<int, is_secret>);
}

TEST(Strong, WorksInContainers)
{
    std::map<Meters, int> ordered{{Meters(2), 1}, {Meters(1), 2}};
    EXPECT_EQ(ordered.begin()->second, 2);
    std::unordered_set<Meters> unordered{Meters(1), Meters(1), Meters(2)};
    EXPECT_EQ(unordered.size(), 2u);
}

template <class Character = char, class T> std::basic_string<Character> shown(const T& value, int width = 0)
{
    std::basic_ostringstream<Character> out;
    out << std::setw(width) << value << '|';
    return out.str();
}
TEST(Strong, IsPrinted)
{
    EXPECT_EQ(shown(Meters(2.5)), "Meters{2.5}|");
    EXPECT_EQ(shown(Meters(2.5), 13), "  Meters{2.5}|");
    EXPECT_EQ(shown<wchar_t>(Meters(2.5)), L"Meters{2.5}|");
    EXPECT_EQ(shown(Level(65)), "Level{65}|");
    EXPECT_EQ(shown(Later()), "Later{not printable}|");
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << std::setw(12) << Meters(2.25) << ' ' << 1.0;
    EXPECT_EQ(out.str(), " Meters{2.2} 1.0");
}

#ifdef KIT_HAS_STD_FORMAT
TEST(Strong, IsFormatted)
{
    EXPECT_EQ(std::format("{} {:.2f}", Meters(2.5), Meters(1)), "Meters{2.5} Meters{1.00}");
    EXPECT_EQ(std::format("{:>4}|{}", Text("ab"), Later()), "Text{  ab}|Later{not printable}");
    EXPECT_EQ(std::format("{:>5}|{:.1}|{}", kit::text_view("abc"), kit::fixed_text("abc"), kit::concat("a", 1)), "  abc|a|a1");
}
#endif

} // namespace
