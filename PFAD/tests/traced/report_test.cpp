// Complete reports of programs that are written and compiled here.
#include "support/traced.h"

using namespace testing_support;

namespace {

class Report : public ::testing::TestWithParam<std::size_t> {
protected:
    void SetUp() override { REQUIRE_TRACING(); }

    const Compiler& compiler() const { return compilers().at(GetParam()); }

    // Compiles, traces and compares with an untraced run. Returns the report.
    std::string report(const std::string& source, std::vector<std::string> options = {},
                       const std::vector<std::string>& flags = {"-g", "-O0"}, const std::string& name = "test.cpp") {
        workspace.write(name, source);
        EXPECT_TRUE(compile(workspace, name, "program", flags, compiler()));
        const RunResult alone = run({"./program"}, inWorkspace());
        options.push_back("./program");
        const RunResult result = calltrace(workspace, options);
        expectClean(result);
        EXPECT_EQ(result.status, alone.status);
        EXPECT_EQ(result.out, alone.out);
        return withoutAddresses(result.err);
    }
    void expectReport(const std::string& source, const std::string& expected, std::vector<std::string> options = {},
                      const std::vector<std::string>& flags = {"-g", "-O0"}) {
        const std::string actual = report(source, std::move(options), flags);
        EXPECT_EQ(actual, expected);
    }
    RunSettings inWorkspace() const {
        RunSettings settings;
        settings.directory = workspace.path();
        return settings;
    }

    Workspace workspace;
};

std::string compilerName(const ::testing::TestParamInfo<std::size_t>& info) { return compilers().at(info.param).name; }

INSTANTIATE_TEST_SUITE_P(Compilers, Report, ::testing::Range(std::size_t{0}, compilers().size()), compilerName);

TEST_P(Report, ExampleOfTheReadme) {
    workspace.write("shop.cpp", R"(#include <cstdio>
#include <string>

struct Item { const char* name; int count; double price; };
enum class Kind { food = 1, tool = 2 };

namespace shop {
double total(const Item& item, float discount) { return item.count * item.price * (1 - discount); }
int digits(long n, int base = 10) { return n < 0 ? digits(-n, base) : n < base ? 1 : 1 + digits(n / base, base); }
void print(Kind kind, const char* text, double* sum) { std::printf("%d %s %.2f\n", int(kind), text, *sum); }
}

int main() {
  Item nail{"nail\n5 cm", 100, 0.05};
  double sum = shop::total(nail, 0.5f);
  shop::print(Kind::tool, nail.name, &sum);
  return shop::digits(-42);
}
)");
    ASSERT_TRUE(compile(workspace, "shop.cpp", "shop", {"-g", "-O0"}, compiler()));
    const RunResult result = calltrace(workspace, {"-r", "./shop"});
    expectClean(result);
    EXPECT_EQ(result.status, 2);
    EXPECT_EQ(result.out, "2 nail\n5 cm 2.50\n");
    EXPECT_EQ(withoutAddresses(result.err), R"(main()   shop.cpp:13
  shop::total(const Item& item = {name = "nail\n5 cm", count = 100, price = 0.05}, float discount = 0.5)   shop.cpp:8
  = 2.5
  shop::print(Kind kind = Kind::tool, const char* text = "nail\n5 cm", double* sum = ADDR -> 2.5)   shop.cpp:10
  shop::digits(long n = -42, int base = 10)   shop.cpp:9
    shop::digits(long n = 42, int base = 10)   shop.cpp:9
      shop::digits(long n = 4, int base = 10)   shop.cpp:9
      = 1
    = 2
  = 2
= 2
)");
}

TEST_P(Report, NumbersAndCharacters) {
    expectReport(R"(
void integers(signed char a, short b, int c, long d, long long e) {}
void naturals(unsigned char a, unsigned short b, unsigned c, unsigned long d) {}
void characters(char a, char b, char c, unsigned char d, char16_t e, char32_t f, wchar_t g) {}
void logic(bool a, bool b) {}
void wide(__int128 a, unsigned __int128 b) {}
void floats(float a, double b, double c, double d, float e, double f) {}
void extended(long double a, int b, long double c) {}
int main() {
    integers(-128, -7, -5, -9223372036854775807L - 1, 9223372036854775807LL);
    naturals(200, 65535, 4000000000u, 18446744073709551615ul);
    characters('A', '\n', -28, 'z', u'x', U'\U0001f600', L'\u00e4');
    logic(true, false);
    wide(-1, (unsigned __int128)-1);
    floats(0.1f, 0.1, 1e100, -0.0, 1.0f / 0.0f, -__builtin_inf());
    extended(0.1L, 77, -1e4000L);
}
)",
                 R"(main()   test.cpp:9
  integers(signed char a = -128, short b = -7, int c = -5, long d = -9223372036854775808, long long e = 9223372036854775807)   test.cpp:2
  naturals(unsigned char a = 200, unsigned short b = 65535, unsigned int c = 4000000000, unsigned long d = 18446744073709551615)   test.cpp:3
  characters(char a = 65 'A', char b = 10 '\n', char c = -28, unsigned char d = 122 'z', char16_t e = 120 'x', char32_t f = 128512 '😀', wchar_t g = 228 'ä')   test.cpp:4
  logic(bool a = true, bool b = false)   test.cpp:5
  wide(__int128 a = -1, unsigned __int128 b = 340282366920938463463374607431768211455)   test.cpp:6
  floats(float a = 0.1, double b = 0.1, double c = 1e+100, double d = -0, float e = inf, double f = -inf)   test.cpp:7
  extended(long double a = 0.1, int b = 77, long double c = -1e+4000)   test.cpp:8
)");
}

TEST_P(Report, WhereArgumentsAre) {
    expectReport(R"(
struct Pair { long a, b; };
struct Mixed { double x; int n; };
struct Floats { float x, y, z; };
struct Large { int v[5]; };
struct Tiny { char c; };
struct Copied { int v; Copied(int n) : v(n) {} Copied(const Copied& o) : v(o.v) {} };
struct Empty {};
void order(double d, int i, int j) {}
void afterPair(Pair p, int i) {}
Large make(int a, int b) { return {{a, b, 3, 4, 5}}; }
void many(int a, int b, int c, int d, int e, int f, int g, int h) {}
void manyFloats(double a, double b, double c, double d, double e, double f, double g, double h, double i, float j) {}
void split(int a, int b, int c, int d, int e, Pair p, int f) {}
void mixed(Mixed m, Floats f, Large l, Tiny t, Copied c, long double x, Empty e, int last) {}
void variadic(int n, ...) {}
int main() {
    order(1.5, 42, 43);
    afterPair({1, -2}, 77);
    make(-1, -2);
    many(1, 2, 3, 4, 5, 6, 7, 8);
    manyFloats(1, 2, 3, 4, 5, 6, 7, 8, 9.5, 10.25f);
    split(1, 2, 3, 4, 5, {6, 7}, 8);
    mixed({1.5, 2}, {1, 2, 3}, {{1, 2, 3, 4, 5}}, {'c'}, 9, 2.5L, {}, 11);
    variadic(3, 1.5, 2);
}
)",
                 R"(main()   test.cpp:17
  order(double d = 1.5, int i = 42, int j = 43)   test.cpp:9
  afterPair(Pair p = {a = 1, b = -2}, int i = 77)   test.cpp:10
  make(int a = -1, int b = -2)   test.cpp:11
  = {v = [-1, -2, 3, 4, 5]}
  many(int a = 1, int b = 2, int c = 3, int d = 4, int e = 5, int f = 6, int g = 7, int h = 8)   test.cpp:12
  manyFloats(double a = 1, double b = 2, double c = 3, double d = 4, double e = 5, double f = 6, double g = 7, double h = 8, double i = 9.5, float j = 10.25)   test.cpp:13
  split(int a = 1, int b = 2, int c = 3, int d = 4, int e = 5, Pair p = {a = 6, b = 7}, int f = 8)   test.cpp:14
  Copied::Copied(Copied* this = ADDR, int n = 9)   test.cpp:7
  mixed(Mixed m = {x = 1.5, n = 2}, Floats f = {x = 1, y = 2, z = 3}, Large l = {v = [1, 2, 3, 4, 5]}, Tiny t = {c = 99 'c'}, Copied c = {v = 9}, long double x = 2.5, Empty e = {}, int last = 11)   test.cpp:15
  variadic(int n = 3, ...)   test.cpp:16
= 0
)", {"-r"});
}

TEST_P(Report, TypesAsInTheSource) {
    expectReport(R"(
typedef unsigned long Size;
using Text = const char*;
template <typename T, int N> struct Buffer { T items[N]; };
struct Item { int count; void add(int) {} };
int twice(int n) { return 2 * n; }
void f1(const void* p, int (*callback)(int), char (*names)[8], int* const* volatile q) {}
void f2(int, ...) {}
void f3(Size n, Text t, Buffer<long, 2> b) {}
void f4(int&& r, const volatile int& c, int (&a)[3]) {}
void f5(int Item::* m, void (Item::* f)(int)) {}
void f6(int values[], int table[][2]) {}
int main() {
    int v = 7;
    int* p = &v;
    char names[8] = "abc";
    int row[3] = {1, 2, 3};
    int table[2][2] = {{1, 2}, {3, 4}};
    f1(nullptr, twice, &names, &p);
    f2(3, 4);
    f3(5, "x", {{1, 2}});
    f4(7, v, row);
    f5(&Item::count, &Item::add);
    f6(row, table);
}
)",
                 R"(main()   test.cpp:13
  f1(const void* p = nullptr, int (*callback)(int) = ADDR <twice>, char (*names)[8] = ADDR -> "abc", int* const* volatile q = ADDR -> ADDR -> 7)   test.cpp:7
  f2(int = 3, ...)   test.cpp:8
  f3(Size n = 5, Text t = "x", Buffer<long, 2> b = {items = [1, 2]})   test.cpp:9
  f4(int&& r = 7, const volatile int& c = 7, int (&a)[3] = [1, 2, 3])   test.cpp:10
  f5(int Item::* m = &Item::count, void (Item::*f)(int) = &Item::add)   test.cpp:11
  f6(int* values = ADDR -> 1, int (*table)[2] = ADDR -> [1, 2])   test.cpp:12
)");
}

TEST_P(Report, ValuesOfClasses) {
    expectReport(R"(
enum Mode { closed = 0, read = 1, write = 2, append = 8 };
enum class Kind { food = 1, tool = 2 };
enum Side : signed char { left = -1, right = 1 };
struct Base { int id; };
struct Other { short code; };
struct Derived : Base, Other { unsigned a : 3; int b : 5; static int counter; const char* name; };
int Derived::counter = 1;
union Number { int i; float f; };
struct Node { int value; Node* next; };
struct Outer { struct { int x; } inner; union { int whole; char part; }; };
struct Virtual { virtual ~Virtual() {} int v = 4; };
void enums(Mode a, Mode b, Mode c, Kind d, Kind e, Side f) {}
void records(Derived d, Number n, Outer o) {}
void list(Node* n) {}
void ring(Node& n) {}
void dynamic(const Virtual& v) {}
int main() {
    enums(write, Mode(read | write), Mode(16), Kind::tool, Kind(7), left);
    Derived d;
    d.id = 1; d.code = -2; d.a = 5; d.b = -3; d.name = nullptr;
    Number n;
    n.f = 1;
    Outer o;
    o.inner.x = 1; o.whole = 65;
    records(d, n, o);
    Node c{3, nullptr}, b{2, &c}, a{1, &b};
    list(&a);
    c.next = &c;
    ring(c);
    dynamic(Virtual());
}
)",
                 R"(main()   test.cpp:18
  enums(Mode a = write, Mode b = read|write, Mode c = Mode(16), Kind d = Kind::tool, Kind e = Kind(7), Side f = left)   test.cpp:13
  records(Derived d = {Base = {id = 1}, Other = {code = -2}, a = 5, b = -3, name = nullptr}, Number n = {i = 1065353216 | f = 1}, Outer o = {inner = {x = 1}, {whole = 65 | part = 65 'A'}})   test.cpp:14
  list(Node* n = ADDR -> {value = 1, next = ADDR -> ...})   test.cpp:15
  ring(Node& n = {value = 3, next = ADDR -> {...}})   test.cpp:16
  dynamic(const Virtual& v = {v = 4})   test.cpp:17
)", {"-x", "Virtual::*"});
}

TEST_P(Report, NamesOfFunctions) {
    workspace.write("stack.h", R"(#pragma once
template <typename T> class Stack {
public:
    void push(T value) { items_[size_++] = value; }
    T operator[](int i) const { return items_[i]; }
    static int created(int n) { return n; }
private:
    T items_[4] = {};
    int size_ = 0;
};
inline int fromHeader(int n) { return n; }
)");
    expectReport(R"(#include "stack.h"
namespace outer { namespace inner { void deep(int n) {} } inline namespace v2 { void versioned() {} } }
namespace { void hidden(int n) {} }
static void local(int n) {}
struct Shape { int id; Shape(int i) : id(i) {} virtual ~Shape() {} virtual int area() const { return 0; } };
struct Square : Shape { int side; Square(int s) : Shape(s + 1), side(s) {} int area() const override { return side * side; } };
struct Counter { static int next(int n) { return n + 1; } void change(int n) && {} operator int() { return 5; } };
template <typename T> T largest(T a, T b) { return a < b ? b : a; }
bool operator==(const Square& a, const Square& b) { return a.side == b.side; }
extern "C" void plainC(int n) {}
int apply(int (*f)(int), int n) { return f(n); }
int main() {
    outer::inner::deep(1);
    outer::versioned();
    hidden(2);
    local(3);
    {
        Square s(4);
        const Shape& shape = s;
        shape.area();
        s == s;
    }
    Counter::next(5);
    Counter().change(6);
    int number = Counter();
    largest(7, 8);
    largest(1.5, 2.5);
    Stack<int> stack;
    stack.push(9);
    stack[0];
    Stack<double>::created(10);
    fromHeader(11);
    plainC(12);
    int captured = 13;
    auto lambda = [&](int n) { return captured + n; };
    lambda(14);
    apply(Counter::next, 15);
    [](auto x) { return x; }(16);
}
)",
                 R"(main()   test.cpp:12
  outer::inner::deep(int n = 1)   test.cpp:2
  outer::v2::versioned()   test.cpp:2
  (anonymous namespace)::hidden(int n = 2)   test.cpp:3
  local(int n = 3)   test.cpp:4
  Square::Square(Square* this = ADDR, int s = 4)   test.cpp:6
    Shape::Shape(Shape* this = ADDR, int i = 5)   test.cpp:5
  Square::area(const Square* this = ADDR -> {Shape = {...}, side = 4})   test.cpp:6
  operator==(const Square& a = {Shape = {id = 5}, side = 4}, const Square& b = {Shape = {id = 5}, side = 4})   test.cpp:9
  Shape::~Shape(Shape* this = ADDR -> {id = 5})   test.cpp:5
  Counter::next(int n = 5)   test.cpp:7
  Counter::change(Counter* this = ADDR -> {}, int n = 6)   test.cpp:7
  Counter::operator int(Counter* this = ADDR -> {})   test.cpp:7
  largest<int>(int a = 7, int b = 8)   test.cpp:8
  largest<double>(double a = 1.5, double b = 2.5)   test.cpp:8
  Stack<int>::push(Stack<int>* this = ADDR -> {items_ = [0, 0, 0, 0], size_ = 0}, int value = 9)   stack.h:4
  Stack<int>::operator[](const Stack<int>* this = ADDR -> {items_ = [9, 0, 0, 0], size_ = 1}, int i = 0)   stack.h:5
  Stack<double>::created(int n = 10)   stack.h:6
  fromHeader(int n = 11)   stack.h:11
  plainC(int n = 12)   test.cpp:10
  main::{lambda}(const main::{lambda}* this = ADDR -> {captured = 13}, int n = 14)   test.cpp:35
  apply(int (*f)(int) = ADDR <Counter::next>, int n = 15)   test.cpp:11
    Counter::next(int n = 15)   test.cpp:7
  main::{lambda}<int>(const main::{lambda}* this = ADDR -> {}, int x = 16)   test.cpp:38
)");
}

TEST_P(Report, VariantsOfConstructorsAreOneCall) {
    expectReport(R"(
struct Base { int b; Base(int n) : b(n) {} virtual ~Base() {} };
struct Left : virtual Base { int l; Left(int n) : Base(n), l(n) {} ~Left() {} };
struct Right : virtual Base { Right(int n) : Base(n) {} ~Right() {} };
struct Both : Left, Right { Both(int n) : Base(n), Left(n + 1), Right(n + 2) {} ~Both() {} };
struct Tree { int depth; Tree* inner; Tree(int d) : depth(d), inner(d ? new Tree(d - 1) : nullptr) {} ~Tree() { delete inner; } };
int main() {
    { Both both(1); }
    { Left left(5); }
    Base* base = new Left(6);
    delete base;
    Tree tree(2);
}
)",
                 R"(main()   test.cpp:7
  Both::Both(Both* this = ADDR, int n = 1)   test.cpp:5
    Base::Base(Base* this = ADDR, int n = 1)   test.cpp:2
    Left::Left(Left* this = ADDR, int n = 2)   test.cpp:3
    Right::Right(Right* this = ADDR, int n = 3)   test.cpp:4
  Both::~Both(Both* this = ADDR -> ...)   test.cpp:5
    Right::~Right(Right* this = ADDR -> ...)   test.cpp:4
    Left::~Left(Left* this = ADDR -> ...)   test.cpp:3
    Base::~Base(Base* this = ADDR -> ...)   test.cpp:2
  Left::Left(Left* this = ADDR, int n = 5)   test.cpp:3
    Base::Base(Base* this = ADDR, int n = 5)   test.cpp:2
  Left::~Left(Left* this = ADDR -> ...)   test.cpp:3
    Base::~Base(Base* this = ADDR -> ...)   test.cpp:2
  Left::Left(Left* this = ADDR, int n = 6)   test.cpp:3
    Base::Base(Base* this = ADDR, int n = 6)   test.cpp:2
  Left::~Left(Left* this = ADDR -> ...)   test.cpp:3
    Base::~Base(Base* this = ADDR -> ...)   test.cpp:2
  Tree::Tree(Tree* this = ADDR, int d = 2)   test.cpp:6
    Tree::Tree(Tree* this = ADDR, int d = 1)   test.cpp:6
      Tree::Tree(Tree* this = ADDR, int d = 0)   test.cpp:6
  Tree::~Tree(Tree* this = ADDR -> ...)   test.cpp:6
    Tree::~Tree(Tree* this = ADDR -> ...)   test.cpp:6
      Tree::~Tree(Tree* this = ADDR -> ...)   test.cpp:6
= 0
)", {"-r", "--nesting", "0"});
}

TEST_P(Report, ExceptionsAndLongjmpEndSeveralCalls) {
    const std::string source = R"(
#include <csetjmp>
#include <stdexcept>
std::jmp_buf place;
void thrower(int n) { throw std::runtime_error("x"); }
void middle(int n) { thrower(n + 1); }
void jumper(int n) { std::longjmp(place, n); }
void outer(int n) { if (n < 10) middle(n); else jumper(n); }
int after(int n) { return n; }
int main() {
    try { outer(1); } catch (const std::exception&) { after(2); }
    if (setjmp(place) == 0) { outer(10); after(4); }
    return after(3);
}
)";
    expectReport(source, R"(main()   test.cpp:10
  outer(int n = 1)   test.cpp:8
    middle(int n = 1)   test.cpp:6
      thrower(int n = 2)   test.cpp:5
  after(int n = 2)   test.cpp:9
  outer(int n = 10)   test.cpp:8
    jumper(int n = 10)   test.cpp:7
  after(int n = 3)   test.cpp:9
)");
    expectReport(source, R"(main()   test.cpp:10
  outer(int n = 1)   test.cpp:8
    middle(int n = 1)   test.cpp:6
      thrower(int n = 2)   test.cpp:5
      = (left by an exception or longjmp)
    = (left by an exception or longjmp)
  = (left by an exception or longjmp)
  after(int n = 2)   test.cpp:9
  = 2
  outer(int n = 10)   test.cpp:8
    jumper(int n = 10)   test.cpp:7
    = (left by an exception or longjmp)
  = (left by an exception or longjmp)
  after(int n = 3)   test.cpp:9
  = 3
= 3
)", {"-r"});
}

TEST_P(Report, CoroutinesAreCalledOnce) {
    if (!accepts(compiler(), {"-std=c++20", "-include", "coroutine"})) GTEST_SKIP() << "this compiler has no coroutines";
    expectReport(R"(
#include <coroutine>
struct Task {
    struct promise_type {
        Task get_return_object() { return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> handle;
};
int leaf(int x) { return x; }
Task numbers(int n) { leaf(n); co_await std::suspend_always{}; leaf(n + 1); }
int main() {
    Task task = numbers(7);
    task.handle.resume();
    task.handle.resume();
    task.handle.destroy();
}
)", "numbers(int n = 7)   test.cpp:14\nleaf(int x = 7)   test.cpp:13\nleaf(int x = 8)   test.cpp:13\n",
                 {"-f", "numbers", "-f", "leaf"}, {"-g", "-O0", "-std=c++20"});
}

TEST_P(Report, CallsFromLibrariesAndOutsideOfMain) {
    expectReport(R"(
#include <cstdlib>
int compare(const void* a, const void* b) { return *static_cast<const int*>(a) - *static_cast<const int*>(b); }
void atEnd() {}
struct Global { int v; Global(int n) : v(n) {} ~Global() {} };
Global global(7);
__attribute__((constructor)) void early() {}
int main() {
    std::atexit(atEnd);
    int data[] = {2, 1};
    std::qsort(data, 2, sizeof(int), compare);
}
)",
                 R"(early()   test.cpp:7
Global::Global(Global* this = ADDR, int n = 7)   test.cpp:5
main()   test.cpp:8
  compare(const void* a = ADDR, const void* b = ADDR)   test.cpp:3
atEnd()   test.cpp:4
Global::~Global(Global* this = ADDR -> {v = 7})   test.cpp:5
)");
}

}  // namespace
