// Base classes: order and number of the members, constructors, virtual and private bases, positions in the object.
#include <introspective.h>

#include <memory>
#include <string>

#include <gtest/gtest.h>

using introspective::All;
using introspective::count;
using introspective::member_at;
using introspective::member_named;
using introspective::MemberAccess;
using introspective::TypeList;

namespace {

struct A : introspective::Introspective<A> {
    MemDecl(a, int) = 1;
};
struct B : introspective::Introspective<B, A> {
    MemDecl(b, int) = 2;
};
struct C : introspective::Introspective<C, B> {
    MemDecl(c, int) = 3;
};
struct D : introspective::Introspective<D> {
    MemDecl(d, int) = 4;
    FnDecl(address, () const -> void const*) { return this; }
};
static_assert(count<A> == 1 && count<B> == 2 && count<C> == 3);
static_assert(member_at<C, 0>().Name == "c" && member_at<C, 1>().Name == "b" && member_at<C, 2>().Name == "a");
static_assert(std::is_same_v<decltype(member_at<C, 2>())::DeclaringClass, A>);
static_assert(std::is_same_v<decltype(member_at<C, 2>())::Class, C>);
static_assert(std::is_same_v<decltype(member_at<C, 2>())::Path, TypeList<C, B, A>>);
static_assert(std::is_same_v<decltype(member_at<C, 2>())::Pointer, int A::*>);

struct Several : introspective::Introspective<Several, B, D> {
    MemDecl(own, int) = 5;
    MemDecl(own2, int) = 6;
};
static_assert(count<Several> == 6);
static_assert(member_at<Several, 0>().Name == "own" && member_at<Several, 1>().Name == "own2");
static_assert(member_at<Several, 2>().Name == "b" && member_at<Several, 3>().Name == "a");
static_assert(member_at<Several, 4>().Name == "d" && member_at<Several, 5>().Name == "address");

struct NothingOwn : introspective::Introspective<NothingOwn, B> {};
struct NothingAtAll : introspective::Introspective<NothingAtAll> {};
struct BaseWithoutMembers : introspective::Introspective<BaseWithoutMembers, NothingAtAll, A> {
    MemDecl(own, int) = 0;
};
static_assert(count<NothingOwn> == 2 && count<NothingAtAll> == 0 && count<BaseWithoutMembers> == 2);

struct NotReflective {
    int x = 0;
    virtual ~NotReflective() = default;
};
struct Mixed : introspective::Introspective<Mixed, NotReflective, A> {
    MemDecl(own, int) = 0;
};
static_assert(count<Mixed> == 2);

TEST(Inheritance, MembersOfBasesWorkWithObjectsOfTheDerivedClass)
{
    Several object;
    int sum = 0;
    introspective::for_each<Several>([&](auto member) {
        if constexpr (member.Kind == introspective::MemberKind::Data)
            sum = sum * 10 + member.get(object);
    });
    EXPECT_EQ(sum, 56214);
    EXPECT_NE(static_cast<void*>(&object), static_cast<void*>(static_cast<D*>(&object)));
    EXPECT_EQ((member_named<Several, "address">().call(object)), static_cast<D*>(&object));
    struct More : Several {
        double extra = 0;
    } more;
    EXPECT_EQ((member_named<Several, "address">().call(more)), static_cast<D*>(&more));
    member_named<Several, "d">().set(more, 9);
    EXPECT_EQ(more.d, 9);
}

// ----- constructors

struct NoDefault : introspective::Introspective<NoDefault> {
    explicit NoDefault(int start, std::string word = "word") : number(start), text(std::move(word)) {}
    NoDefault(NoDefault const&) = delete;
    MemDecl(number, int);
    MemDecl(text, std::string);
};
struct OneBase : introspective::Introspective<OneBase, NoDefault> {
    explicit OneBase(int start) : Introspective(start * 2, "other") {}
};
struct TwoBases : introspective::Introspective<TwoBases, NoDefault, A> {
    TwoBases() : Introspective(introspective::Construct(7), introspective::Construct()) {}
};
struct TemporaryObjects : introspective::Introspective<TemporaryObjects, B, D> {
    TemporaryObjects() : Introspective(B(), D()) {}
};
struct TemporaryObject : introspective::Introspective<TemporaryObject, B> {
    TemporaryObject() : Introspective(B()) {}
};
struct NotMentioned : introspective::Introspective<NotMentioned, B, D> {
    NotMentioned() : own(1) {}
    MemDecl(own, int);
};
template <class T>
struct TemplateWithBase : introspective::Introspective<TemplateWithBase<T>, NoDefault> {
    TemplateWithBase() : TemplateWithBase::Introspective(8) {}
    MemDecl(own, T) = {};
};
struct ProtectedConstructor : introspective::Introspective<ProtectedConstructor> {
    MemDecl(value, int);

protected:
    explicit ProtectedConstructor(int v) : value(v) {}
};
struct UsesProtected : introspective::Introspective<UsesProtected, ProtectedConstructor> {
    UsesProtected() : Introspective(3) {}
};
struct TakesReference : introspective::Introspective<TakesReference> {
    explicit TakesReference(int& t) : target(t) {}
    explicit TakesReference(std::unique_ptr<int> p) : target(*p), pointer(std::move(p)) {}
    MemDecl(target, int&);
    MemDecl(pointer, std::unique_ptr<int>);
};
struct PassesReference : introspective::Introspective<PassesReference, TakesReference> {
    explicit PassesReference(int& t) : Introspective(t) {}
    explicit PassesReference(std::unique_ptr<int> p) : Introspective(std::move(p)) {}
};

// The same with the ordinary notation of C++.
struct Ordinary : NoDefault, D {
    INTROSPECTIVE_CLASS(Ordinary, NoDefault, D);
    Ordinary() : NoDefault(5, "five"), own(1) {}
    MemDecl(own, int);
};
static_assert(count<Ordinary> == 5 && member_at<Ordinary, 1>().Name == "number");

TEST(Inheritance, BasesAreConstructedInTheirPlace)
{
    OneBase one(4);
    EXPECT_EQ(one.number, 8);
    EXPECT_EQ(one.text, "other");
    TwoBases two;
    EXPECT_EQ(two.number, 7);
    EXPECT_EQ(two.text, "word");
    EXPECT_EQ(TemporaryObjects().b + TemporaryObjects().d, 6);
    EXPECT_EQ(TemporaryObject().b, 2);
    EXPECT_EQ(NotMentioned().d, 4);
    EXPECT_EQ(TemplateWithBase<int>().number, 8);
    static_assert(count<TemplateWithBase<int>> == 3);
    EXPECT_EQ(UsesProtected().value, 3);
    int target = 5;
    PassesReference reference(target);
    reference.target = 6;
    EXPECT_EQ(target, 6);
    EXPECT_EQ(PassesReference(std::make_unique<int>(9)).target, 9);
    Ordinary ordinary;
    EXPECT_EQ((member_named<Ordinary, "text">().get(ordinary)), "five");
}

TEST(Inheritance, ClassesStayCopyable)
{
    C first;
    first.a = 10;
    C second = first;  // not const: the constructor for arguments must not take this over
    EXPECT_EQ(second.a, 10);
    C const third = second;
    C fourth(third);
    fourth.a = 11;
    first = fourth;
    EXPECT_EQ(first.a, 11);
    C fifth(std::move(first));
    EXPECT_EQ(fifth.a, 11);
}

// ----- several ways to the same base

struct Left : introspective::Introspective<Left, A> {
    MemDecl(left, int) = 0;
};
struct Right : introspective::Introspective<Right, A> {
    MemDecl(right, int) = 0;
};
struct Twice : introspective::Introspective<Twice, Left, Right> {
    MemDecl(own, int) = 0;
};
static_assert(count<Twice> == 5);
static_assert(std::is_same_v<decltype(member_at<Twice, 2>())::Path, TypeList<Twice, Left, A>>);
static_assert(std::is_same_v<decltype(member_at<Twice, 4>())::Path, TypeList<Twice, Right, A>>);

struct VirtualLeft : virtual A {
    INTROSPECTIVE_CLASS(VirtualLeft, A);
    MemDecl(left, int) = 0;
};
struct VirtualRight : virtual A {
    INTROSPECTIVE_CLASS(VirtualRight, A);
    MemDecl(right, int) = 0;
};
struct Once : introspective::Introspective<Once, VirtualLeft, VirtualRight> {
    MemDecl(own, int) = 0;
};
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winaccessible-base"
#endif
struct OnceAndOnce : VirtualLeft, VirtualRight, Left {
    INTROSPECTIVE_CLASS(OnceAndOnce, VirtualLeft, VirtualRight, Left);
};
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
static_assert(count<Once> == 4);
static_assert(count<OnceAndOnce> == 5);  // the A of Left is another object

TEST(Inheritance, TwoObjectsOfTheSameBaseAreToldApart)
{
    Twice twice;
    static_cast<Left&>(twice).a = 10;
    static_cast<Right&>(twice).a = 20;
    EXPECT_EQ((member_at<Twice, 2>().get(twice)), 10);
    EXPECT_EQ((member_at<Twice, 4>().get(twice)), 20);
    Once once;
    once.a = 30;
    EXPECT_EQ((member_named<Once, "a">().get(once)), 30);
    member_named<Once, "a">().set(once, 31);
    EXPECT_EQ(static_cast<VirtualRight&>(once).a, 31);
    OnceAndOnce both;
    static_cast<VirtualLeft&>(both).a = 1;
    static_cast<Left&>(both).a = 2;
    EXPECT_EQ((member_at<OnceAndOnce, 1>().get(both)), 1);
    EXPECT_EQ((member_at<OnceAndOnce, 4>().get(both)), 2);
}

// ----- private and protected bases

struct Hides : private A, protected D {
    INTROSPECTIVE_CLASS(Hides, A, D);
    MemDecl(own, int) = 0;
};
static_assert(count<Hides> == 1 && count<Hides, All> == 4);
static_assert(member_at<Hides, 1, All>().Access == MemberAccess::Private);
static_assert(member_at<Hides, 2, All>().Access == MemberAccess::Protected);

TEST(Inheritance, PrivateBasesAreReachedOnRequest)
{
    Hides object;
    EXPECT_EQ((member_named<Hides, "a", All>().get(object)), 1);
    Hides const constant;
    EXPECT_EQ((member_named<Hides, "d", All>().get(constant)), 4);
}

struct PrivateMembers : introspective::Introspective<PrivateMembers> {
private:
    MemDecl(hidden, int) = 1;

public:
    MemDecl(visible, int) = 2;
};
struct FromPrivateMembers : introspective::Introspective<FromPrivateMembers, PrivateMembers> {};
static_assert(count<FromPrivateMembers> == 1 && count<FromPrivateMembers, All> == 2);

// A deep chain.
template <int Depth>
struct Chain : introspective::Introspective<Chain<Depth>, Chain<Depth - 1>> {
    MemDecl(level, int) = Depth;
};
template <>
struct Chain<0> : introspective::Introspective<Chain<0>> {
    MemDecl(level, int) = 0;
};
static_assert(count<Chain<30>> == 31);

TEST(Inheritance, DeepChains)
{
    Chain<30> chain;
    int expected = 30;
    introspective::for_each<Chain<30>>([&](auto member) { EXPECT_EQ(member.get(chain), expected--); });
}

}  // namespace
