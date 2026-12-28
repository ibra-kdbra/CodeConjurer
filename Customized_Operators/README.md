# Customized Operators

A header-only C++17 library that lets a program use words as infix operators: `17 /mod/ 5`, `x <is> 1 or 4`,
`1 <lt>= x <lt> 5`, `2.0 / 3.0 <near> 0.6667`. It is called `opword` in code.

```cpp
#include <iostream>
#include <numeric>
#include <opword/opword.hpp>

// An own operator: the name, the signs around it (star means *word*) and the function.
inline constexpr auto gcd = opword::define<struct gcd, opword::star>([](int a, int b) { return std::gcd(a, b); });

int main()
{
    using namespace opword::words;

    int const x = 4;
    std::cout << 6 *gcd* 4 << '\n';
    std::cout << -17 /mod/ 5 << '\n';
    std::cout << std::boolalpha << (x <is> 1 or 4) << ' ' << (1 <lt> x <lt> 3) << '\n';
}
```

```text
2
3
true false
```

C++ has no operator called `gcd`. It has two multiplication signs with an object between them: `(6 * gcd) * 4`. The first
multiplication gives a small object that remembers the left number and the word, the second one calls the function. Everything
happens in the type system, so a compiler that optimises produces the code of the function call and nothing else.

There is nothing to link, the library needs only the standard library, and words with their results can be used in constant
expressions.

* [The words](#the-words)
* [Own operators](#own-operators)
* [Arithmetic](#arithmetic)
* [Comparisons](#comparisons) and [their pitfalls](#pitfalls)
* [Comparison with a tolerance](#comparison-with-a-tolerance)
* [Membership](#membership)
* [Choice by value](#choice-by-value)
* [When not to use it](#when-not-to-use-it)
* [Building, installing, testing](#building-installing-testing)
* [Compilers, warnings, formatters](#compilers-warnings-formatters)
* [Limits](#limits)

## The words

The program `opword-demo` prints them. The expressions in the table are its source code, the results are calculated.

```console
$ opword-demo
x is 3, list contains 2, 3 and 5, others contains 7 and 9.

word              expression                 result               meaning
xx                3 /xx/ 4                   81                   power
xx                2 /xx/ 0.5                 1.414213562          power with floating point numbers
xx                3 /xx/ 20                  std::overflow_error  a result that does not fit
_pow              1000_pow2                  1000000              power as a literal
mod               -17 /mod/ 5                3                    remainder, never negative
mod               -7 /mod/ 10u               3                    signed and unsigned
over              1 /over/ 4                 0.25                 real division
over_float        1 /over_float/ 4           0.25                 the same in float
over_long_double  1 /over_long_double/ 4     0.25                 the same in long double
is                x <is> 3                   true                 equal
is                x <is> 1 or 3              true                 one of several values
is_not            x <is_not> 3               false                not equal
less              x <less> 5                 true                 less (also lt, before)
less              x <less>= 3                true                 less or equal
less              -1 <less> 1u               true                 integers are compared by value
less              1 <lt> x <lt> 5            true                 a chain
more              x <more> 5                 false                greater (also gt, after)
more              x <more>= 3                true                 greater or equal
le                x <le> 3                   true                 less or equal
ge                x <ge> 4                   false                greater or equal
not_less          x <not_less> 3             true                 the opposite of less (also not_lt, not_before)
not_more          x <!more> 3                true                 the opposite of more (also not_gt, not_after)
not_le            x <not_le> 3               false                the opposite of le
not_ge            x <not_ge> 4               true                 the opposite of ge
near              2.0 / 3.0 <near> 0.666666  true                 equal within 0.1 % (also approx)
near              10.0 <near(0.1)> 10.9      true                 with an own margin
near              1000 <~is> 1001            true                 written with ~
far               1000.0 <far> 1.0           true                 the opposite of near (also not_approx)
in                x <in> list                true                 contained in a container
in                9 <in> list or others      true                 contained in one of two
in                "bcd" <in> "abcde"         true                 contained in a text
not_in            4 <not_in> list            true                 not contained
one_of            x <is> one_of(1, 3, 5)     true                 holds for at least one (also any_of)
all_of            x <less> all_of(4, 5)      true                 holds for all
none_of           x <is> none_of(1, 5)       true                 holds for none
match             match(x) |when| 0 |then| [] { return "none"; } |when| 1 |when| 2 |then| [] { return "few"; } |otherwise| [] { return "many"; }
                                             many                 a choice by value
```

`opword-demo near` shows the lines of one word, `opword-demo --list` the names and synonyms.

| Header | Contents |
|---|---|
| `opword/core.hpp` | `define`, the shapes, everything for own operators |
| `opword/arithmetic.hpp` | `xx`, `mod`, `over` |
| `opword/literals.hpp` | `_pow0` to `_pow63` |
| `opword/comparison.hpp` | `is`, `less`, `more` and relatives, `one_of`, `any_of`, `all_of`, `none_of` |
| `opword/tolerance.hpp` | `near`, `far`, `approx`, `~is` |
| `opword/membership.hpp` | `in`, `not_in` |
| `opword/choice.hpp` | `match`, `when`, `then`, `otherwise`, `never` |
| `opword/opword.hpp` | all of them |

The words live in the namespace `opword::words`, which is also a part of `opword`. `using namespace opword::words;` makes them
visible without the rest of the library, `using opword::mod;` a single one. No word has the name of a function, type or macro
that a standard header puts into the global namespace. A program that also says `using namespace std;` gets an ambiguity for
`less`, `any_of`, `all_of` and `none_of`, which `std` has as well; `lt` and `one_of` are free of it.

`x <opword::is> 1` works without any `using`.

## Own operators

### Shapes

A shape is the pair of signs around the word. The library cannot change how C++ groups an expression: the signs keep the rank of
the C++ operators they are. The question mark stands for the word with its signs.

| Shape | Name | Left side binds like | Right side binds like | `a + b ? c + d` means | `a * b ? c * d` means |
|---|---|---|---|---|---|
| `a *x* b` | `star` | multiplication | multiplication | `a + (b ? c) + d` | `((a*b) ? c) * d` |
| `a /x/ b` | `slash` | multiplication | multiplication | `a + (b ? c) + d` | `((a*b) ? c) * d` |
| `a %x% b` | `percent` | multiplication | multiplication | `a + (b ? c) + d` | `((a*b) ? c) * d` |
| `a +x+ b` | `plus` | addition | addition | `((a+b) ? c) + d` | `(a*b) ? (c*d)` |
| `a -x- b` | `minus` | addition | addition | `((a+b) ? c) + d` | `(a*b) ? (c*d)` |
| `a <<x>> b` | `shift` | shift | shift | `(a+b) ? (c+d)` | `(a*b) ? (c*d)` |
| `a <x> b` | `angle` | comparison | comparison | `(a+b) ? (c+d)` | `(a*b) ? (c*d)` |
| `a <x>= b` | `angle_equal` | comparison | comparison | `(a+b) ? (c+d)` | `(a*b) ? (c*d)` |
| `a -x> b` | `arrow` | addition | comparison | `(a+b) ? (c+d)` | `(a*b) ? (c*d)` |
| `a <x- b` | `back_arrow` | comparison | addition | error, see below | `(a*b) ? (c*d)` |
| `a &x& b` | `ampersand` | bit operation | bit operation | `(a+b) ? (c+d)` | `(a*b) ? (c*d)` |
| `a ^x^ b` | `caret` | bit operation | bit operation | `(a+b) ? (c+d)` | `(a*b) ? (c*d)` |
| `a \|x\| b` | `bar` | bit operation | bit operation | `(a+b) ? (c+d)` | `(a*b) ? (c*d)` |

* All shapes group from the left: `a *x* b *x* c` is `(a *x* b) *x* c`. The arrow is the exception that C++ enforces: the second
  one in `a -x> b -x> c` needs parentheses, `(a -x> b) -x> c`.
* `a <x- b + c` is a compile error that says "put the right side in parentheses", because C++ reads `a < ((x - b) + c)`.
* `!`, `-` and `~` in front of the left operand belong to this operand alone: `!a <x> b` is `(!a) <x> b`.

### Defining

`define<struct name, shape...>(function)` makes a word for one or several shapes. `struct name` needs no definition; it
identifies the word and appears in error messages. The function always gets the left operand first.

```cpp
#include <iostream>
#include <string>
#include <opword/core.hpp>

using opword::define;
using opword::on;

// One function per shape, or several for different operands: the first one that fits is taken.
inline constexpr auto text = define<struct text>(
    on<opword::plus>([](std::string const& a, std::string const& b) { return a + " " + b; }),
    on<opword::plus>([](std::string const& a, int b) { return a + " #" + std::to_string(b); }),
    on<opword::star>([](std::string const& a, int n) {
        std::string all;
        for (int i = 0; i < n; ++i)
            all += a;
        return all;
    }));

// Operands are neither copied nor changed in kind, and a function that returns a reference gives a reference.
inline constexpr auto larger = define<struct larger, opword::angle>([](int& a, int& b) -> int& { return a < b ? b : a; });

// A word can carry data. The function then gets the word as its third argument.
inline constexpr auto scaled =
    define<struct scaled, opword::star>([](int a, int b, auto const& word) { return a * b * word.data(); });

int main()
{
    std::cout << std::string("disk") +text+ "drive" +text+ 7 << '\n';
    std::cout << std::string("ab") *text* 3 << '\n';

    int a = 1, b = 2;
    (a <larger> b) = 0;
    std::cout << a << ' ' << b << '\n';

    std::cout << 2 *scaled(10)* 3 << '\n';
}
```

```text
disk drive #7
ababab
1 0
60
```

* With several values in the parentheses `word.data()` is a `std::tuple`.
* A word with data and a function that does not take the word do not fit together: compile error.
* The operator is `noexcept` and `constexpr` if the function is. Exceptions pass through.
* `auto half = a <x;` compiles, but the object is of no use: only a complete expression is accepted.
* `opword::is_defined_v<opword::star, decltype(scaled), int, int>` asks whether an operator exists.
* A function written as `[](auto a, auto b) { return ...; }` claims to fit everything. If its body does not compile for some
  types, the message comes from the body. With `-> decltype(...)` or real parameter types the library can say what is missing.

If there is no fitting function, the first lines of the message name the word, the shape and both types:

```
core.hpp: In instantiation of 'struct opword::detail::check_operator<gcd, opword::shape<'*', 'x', '*'>, int&, std::__cxx11::basic_string<char>&, false, true>':
[...]
core.hpp:72:27: error: static assertion failed: opword: this word is not defined in this shape for operands of these types
```

### Words that exist already, for own types

A function named `infix` in the namespace of the type gives a word a meaning for this type. Its arguments are the shape, the word
and the operands. For comparison words it returns a truth value; negated words, chains and further values follow from it.

```cpp
#include <iostream>
#include <opword/opword.hpp>

namespace clock_face {

struct hour {
    int value;
};

hour infix(opword::slash, decltype(opword::mod), hour a, int b)
{
    using opword::mod;
    return {a.value /mod/ b};
}

bool infix(opword::angle, decltype(opword::is), hour a, hour b) { return a.value % 12 == b.value % 12; }

}  // namespace clock_face

int main()
{
    using namespace opword::words;
    clock_face::hour const a{25}, b{1};
    std::cout << (a /mod/ 24).value << ' ' << (a <is> b) << ' ' << (a <is_not> b) << '\n';
}
```

```text
1 1 0
```

`define<struct name>()` makes a word without any function; all of its meaning then comes from such functions.

`define_comparison<struct name>(function)` makes an own comparison word that can do the same as `is` and `less`:

```cpp
constexpr auto divides = opword::define_comparison<struct divides>([](int a, int b) { return b % a == 0; });

std::cout << (3 <divides> 9 <divides> 27) << (3 <!divides> 10) << (3 <divides> one_of(8, 9)) << '\n';
```

```text
111
```

## Arithmetic

```cpp
std::cout << 3 /xx/ 4 << ' ' << 2 /xx/ 0.5 << ' ' << 2.0 /xx/ -1 << '\n';
std::cout << -17 /mod/ 5 << ' ' << -7 /mod/ 10u << ' ' << -5.5 /mod/ 2 << '\n';
std::cout << 1 /over/ 4 << '\n';
std::cout << 1000_pow2 << ' ' << 2_pow40ull << '\n';

try {
    std::cout << 3 /xx/ 20 << '\n';
} catch (std::overflow_error const& e) {
    std::cout << e.what() << '\n';
}
```

```text
81 1.41421 0.5
3 3 0.5
0.25
1000000 1099511627776
opword: the power does not fit into the type of the base
```

* **`a /xx/ b`**, a to the power of b. Two integers give the exact result in the type of `a * a`. If it does not fit, it is a
  `std::overflow_error`, in a constant expression a compile error. 1 and -1 can have negative exponents; for other integers that is
  a `std::domain_error`. With a floating point number on either side it is `std::pow`. Anything to the power of 0 is 1.
* **`a /mod/ b`**, the r with 0 <= r < b for which a - r is a multiple of b. It is right for every pair of integer types and
  values, also mixed signed and unsigned, and has the type of b. Floating point numbers give `std::fmod` for a >= 0; for a < 0 the
  modulus is added once, and 0 is the result if rounding would give b. b <= 0 is a `std::domain_error`.
* **`a /over/ b`** converts both numbers to `double` and divides; `over_float` and `over_long_double` use the other types. Division
  by zero gives an infinity or not-a-number, also in a constant expression.
* **Literals**: `_pow0` to `_pow63`, followed by `u`, `l`, `ul`, `ll` or `ull` if wanted. The result has the type that the number
  would have without `_pow`. A result that does not fit is a compile error. The minus sign in `-3_pow2` comes last, so this is -9.
  Needs `using namespace opword::literals;`.

In constant expressions the library calculates floating point powers itself, because `std::pow` is not `constexpr` in C++17. It
uses twice the digits of the type and rounds at the end. The result can differ from the one of `std::pow` in the last digit.

## Comparisons

| Word | Synonyms | Meaning | With `>=` as closing sign |
|---|---|---|---|
| `a <is> b` | | a == b | |
| `a <is_not> b` | `!is` | not (a == b) | |
| `a <less> b` | `lt`, `before` | a < b | a <= b |
| `a <more> b` | `gt`, `after` | a > b | a >= b |
| `a <not_less> b` | `not_lt`, `not_before`, `!less` | not (a < b) | not (a <= b) |
| `a <not_more> b` | `not_gt`, `not_after`, `!more` | not (a > b) | not (a >= b) |
| `a <le> b`, `a <ge> b` | | a <= b, a >= b | |
| `a <not_le> b`, `a <not_ge> b` | `!le`, `!ge` | not (a <= b), not (a >= b) | |

`!word` negates every word of this and the next two sections. Negating twice gives the word again.

```cpp
int const x = 3;
std::string const name = "seven";
std::cout << std::boolalpha;

std::cout << (1 <lt>= x <lt> 5) << '\n';           // a chain: every link has to hold
std::cout << (x <is> 1 or 3) << '\n';              // several values
std::cout << (x <is_not> 1 and 4) << '\n';         // neither 1 nor 4
std::cout << (0 <lt> x <lt> 2 or 7) << '\n';       // 0 < x and (x < 2 or x < 7)
std::cout << (x <is> one_of(1, 4, 9)) << '\n';     // a set
std::cout << (x <less> all_of(4, 5)) << '\n';
std::cout << (-1 <lt> 1u) << ' ' << (-1 < 1) << '\n';
std::cout << (name <is> "six" or "seven") << '\n';
```

```text
true
true
true
true
false
true
true true
true
```

**What is compared.** Integers of different types are compared by value, so `-1 <lt> 1u` is true although `-1 < 1u` is false in C++.
Literals, arrays of characters and pointers to characters are compared as texts, with each other and with strings. Everything else
uses the operator of the types, and a word needs only the operator that it names. With not-a-number `<is>` and all orderings are
false, `<is_not>` and the negated words are true.

**Sets.** `one_of(...)` (or `any_of`) means that the comparison holds for at least one value, `all_of(...)` for all, `none_of(...)`
for none. The negation belongs to the word: `x <is_not> one_of(1, 2)` is true if x differs from at least one of them, which is always
the case. "Neither 1 nor 2" is `x <is_not> all_of(1, 2)` or `x <is> none_of(1, 2)`.

**The result** converts to `bool` in conditions, `return`, initialisation and output. `==` and `!=` compare it with a `bool` or with
another result. Everything else does not compile, for example `1 <lt> x < 5`, which would compare a truth value with 5. A result can
be stored: named operands are referred to, so they have to live as long as the result is used in a further comparison; temporary
operands are kept inside.

**`and` and `or`** followed by a `bool` or by another comparison are the operators of C++ and evaluate the right side only if they
need it. A right side of another type is a further value. Objects that stand for a single `bool` count as one: the elements of
`std::vector<bool>` and `std::bitset`, `std::atomic<bool>`, `std::true_type`. For own types of this kind specialise
`opword::is_truth`.

```cpp
std::string const* p = nullptr;
std::cout << (p <is_not> nullptr and p->size() > 3) << '\n';  // p-> is not evaluated
```

```text
0
```

### Pitfalls

C++ decides what `or` belongs to, and the library cannot see it.

```cpp
int const x = 7, y = 7;
std::cout << (x <is> 0 or y <is> 1 or 2) << '\n';           // always true!
std::cout << (x <is> 0 or (y <is> 1 or 2)) << '\n';         // as intended
std::cout << (x <is> 0 or y <is> one_of(1, 2)) << '\n';     // better

bool const flag = false, a = true, b = true;
std::cout << (flag <is> a or b) << '\n';                    // (flag == a) or b
std::cout << (flag <is> one_of(a, b)) << '\n';
```

```text
1
0
0
1
0
```

* In the first line `x <is> 0 or y <is> 1` is an ordinary `bool`, and `bool or 2` is true. The library leaves `or` between two
  results to C++ on purpose, so that `p <is_not> nullptr and *p <is> 3` looks at `*p` only if it may. **`one_of` has no such trap
  and is the recommended form** for more than one value.
* A further value of type `bool` is a condition. Use `one_of` to compare truth values.
* Anything else on the right side is a value, also if C++ could use it as a condition: `p <is_not> nullptr and q` with two pointers
  means that p is neither null nor equal to q. Write `q <is_not> nullptr`.
* `(x <is> 3) <is> true` is a chain and compares 3 with `true`. Write `(x <is> 3) == true`.
* After `or value` a chain cannot go on: `(x <is> 1 or 3) <lt> 4` does not compile.
* Output needs parentheses, because `<<` binds more tightly than `<`: `std::cout << (x <is> 1)`.

## Comparison with a tolerance

```cpp
std::cout << std::boolalpha;
std::cout << (2.0 / 3.0 <near> 0.666666) << '\n';
std::cout << (10.0 <near(0.1)> 10.9) << ' ' << (10.0 <near(0.05)> 10.9) << '\n';
std::cout << (0.0 <near> 0.0005) << ' ' << (1000.0 <far> 1.0) << '\n';
std::cout << (100 <near(0, 1)> 101) << ' ' << (3.0001 <near> one_of(1, 2, 3)) << '\n';
std::cout << (std::vector<double>{1, 2} <near> std::vector<double>{1.0001, 2}) << '\n';
```

```text
true
true false
true true
true true
true
```

| Expression | True if |
|---|---|
| `a <near> b` | a and b differ by at most 0.1 % of the larger magnitude, or one of them is 0 and the other at most 0.001 away |
| `a <near(r)> b` | the same with r instead of 0.001 |
| `a <near(r, d)> b` | \|a - b\| <= max(r * max(\|a\|, \|b\|), d), the rule of `math.isclose` in Python |
| `a <far> b`, also with margins | `near` is false |

`~is` is another way to write `near`, `!~is` and `~is_not` are `far`. Some system headers define `near` and `far` as macros. The
library compiles nevertheless, and `approx` and `not_approx` are the words to use then.

The order of the operands does not matter. Equal infinities are near, an infinity is near nothing else, not-a-number is near
nothing. The calculation neither overflows for the largest numbers nor loses digits for the smallest. It is done in `double`, or in
`long double` if one of the numbers has this type; if a 64-bit integer does not fit into that type, all of its digits are used. A
margin that is negative or not finite is a `std::invalid_argument`, in a constant expression a compile error.

`near` works for `std::complex` and, element by element, for two ranges. Ranges of different length are not near.

## Membership

```cpp
std::vector<int> const list = {2, 3, 5};
std::map<std::string, int> const ages = {{"Ada", 36}, {"Alan", 41}};
std::cout << std::boolalpha;
std::cout << (3 <in> list) << ' ' << (4 <not_in> list) << ' ' << (7 <in> list or std::set<int>{7, 8}) << '\n';
std::cout << ("Ada" <in> ages) << '\n';
std::cout << ('b' <in> "abc") << ' ' << ("bcd" <in> "abcde") << ' ' << ('\0' <in> "abc") << '\n';
std::cout << (-1 <in> std::vector<unsigned>{4294967295u}) << '\n';
```

```text
true true true
true
true true false
false
```

| `v <in> c`, c is | Meaning |
|---|---|
| `std::string`, `std::string_view` | v is a character or a text that occurs in it |
| literal, array of characters, pointer to characters | the same; the text ends before the first NUL, a null pointer contains nothing |
| set, map or own type with `find(key)` that returns an iterator | search with this function |
| array, `std::vector`, list, any range with `begin` and `end` | search from the front with `<is>` |

The container is not copied; it may be a temporary object, move-only, or a range that can only be walked through as a non-constant
object. Numbers are compared by value also in sets: `2.5` is not in a `std::set<int>` that contains 2. For keys of the type
`const char*` the texts count, not the addresses. `x <in> a or b` and `x <in> any_of(a, b)` look into several containers.

## Choice by value

```cpp
auto const size = [](int n) {
    return match(n)
        |when| 0                             |then| [] { return "none"; }
        |when| 1 |when| 2                    |then| [] { return "few"; }
        |when| [](int v) { return v < 0; }   |then| [] { return "a debt"; }
        |when| one_of(12, 24)                |then| [] { return "dozens"; }
        |otherwise|                                 [] { return "many"; };
};
std::cout << size(0) << ", " << size(2) << ", " << size(-5) << ", " << size(12) << ", " << size(100) << '\n';

auto const half = match(5) |when| [](int v) { return v % 2 == 0; } |then| [](int v) { return v / 2; };
std::cout << half.has_value() << ' ' << half.value_or(-1) << '\n';
```

```text
none, few, a debt, dozens, many
0 -1
```

The branches are examined from left to right. The first one with a fitting value runs its function; no other function runs, and no
further value is compared. The expressions written after `|when|` are evaluated by C++ in any case.

* After `|when|` stands a value, which is compared with `<is>`, a condition (a function from the value to `bool`) or a set.
* After `|then|` and `|otherwise|` stands anything that can be called without arguments, or with one argument, which gets the matched
  value. If both are possible, it is called without. The matched value is not copied.
* With `|otherwise|` the expression is the result itself.
* Without `|otherwise|` it is an object that may hold a result, with `has_value()`, `*`, `->`, `value()` (throws
  `std::bad_optional_access`), `value_or(x)`, `==` and `!=`, and a conversion to `std::optional`. It is independent of the matched
  value.

All branches count for the type of the result:

| Branches return | Result |
|---|---|
| the same type | this type |
| types with a common type | `std::common_type` of them |
| `std::string` by value and `std::string_view` | `std::string`, because the view would refer to a string that is gone |
| results of comparisons | `bool` |
| references to objects of one type | a reference, `const` if one of them is |
| nothing | nothing; without `\|otherwise\|` the answer whether a branch ran |
| something, and one branch only throws | mark it with `never(function)`, it does not count then |
| a value and nothing, or types without a common type | compile error that names both types |
| a container by value and a view of it, such as `std::span` | compile error |

```cpp
int left = 1, right = 2;
(match('r') |when| 'l' |then| [&]() -> int& { return left; } |otherwise| [&]() -> int& { return right; }) = 20;
std::cout << left << ' ' << right << '\n';

try {
    int const days = match(13) |when| one_of(4, 6, 9, 11) |then| [] { return 30; }
                               |when| 2                   |then| [] { return 28; }
                               |when| [](int m) { return 1 <lt>= m <lt>= 12; } |then| [] { return 31; }
                               |otherwise| never([](int m) { throw std::out_of_range("month " + std::to_string(m)); });
    std::cout << days << '\n';
} catch (std::out_of_range const& e) {
    std::cout << e.what() << '\n';
}
```

```text
1 20
month 13
```

A function that returns a reference to its argument makes the same promise as everywhere in C++: if the matched value is a temporary
object, the reference is of no use after the expression.

## When not to use it

* A named function is clearer if the word does not read like an operator. `max(a, b)` needs no `a <max> b`.
* In a code base with an automatic formatter that nobody wants to configure (see below).
* In headers that others include, unless they know the library: the words surprise readers.
* Where compile time matters more than notation. Every expression is a handful of template instantiations.
* If the rank of the signs does not fit the meaning. A power that binds like a multiplication (`-2 /xx/ 2` is 4, `2 * 3 /xx/ 2` is 36) is
  a compromise; parentheses help.

## Building, installing, testing

Copying the directory `include/opword` into a project is enough. Otherwise:

```sh
sudo apt install g++ cmake libgtest-dev        # python3 for all tests, meson and pkg-config are optional
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /some/where
```

or with Meson:

```sh
meson setup build
meson test -C build
meson install -C build
```

A CMake project uses the installed files with

```cmake
find_package(opword 1.0 REQUIRED)
target_link_libraries(my_program PRIVATE opword::opword)
```

or the source directory with `add_subdirectory`, the same target name and the same include lines. Meson subprojects find the
dependency `opword`; as a subproject it builds neither the demo program nor the tests. For other tools there is a pkg-config
file named `opword`.

| CMake option | Default | Meaning |
|---|---|---|
| `OPWORD_BUILD_DEMO` | on, off as a subdirectory | the program `opword-demo` |
| `OPWORD_BUILD_TESTS` | on, off as a subdirectory | the tests |
| `OPWORD_INSTALL` | on, off as a subdirectory | the install rules |

The tests compare the arithmetic with 128-bit integers and with Python, the comparisons with the same condition written in plain C++,
check that 49 wrong expressions are refused with the right message, install the library with CMake and Meson into an empty directory,
and compile and run every example of this file.

## Compilers, warnings, formatters

GCC 13 and Clang 18 are tested with C++17, C++20 and C++23, also with libc++ 18 (C++20). The headers and the unit tests compile without
warnings with GCC 14 and Clang 19, too. The library itself gives no warnings with `-Wall -Wextra -pedantic-errors`.
Some expressions do, with good reason:

| Expression | Warning | Way out |
|---|---|---|
| `x <is> 1 or 3 and y` | `-Wparentheses`, `-Wlogical-op-parentheses` | parentheses around the `and` part |
| `!x <is> 1` | `-Wlogical-not-parentheses` | `x <is_not> 1` or `(!x) <is> 1` |
| `a + b &x& c`, also with `^`, `\|` and `<<x>>` | `-Wparentheses`, `-Wshift-op-parentheses` | `(a + b) &x& c` |
| `x <is> 3 == true` | `-Wparentheses` | `(x <is> 3) == true` |
| `match(n) \|when\| 1;` | `-Wunused-result`: the expression is not finished | finish it |
| `int const& r = match(...) ...;` | `-Wdangling-reference` of GCC 13, a false alarm | `int const* p = &(...);` |

**Cost.** With `-O2` the test `machine_code` compares `x <is> 1 or 3`, a chain, a set, `<in>` with an array, a constant power, a real
division, a null pointer test and a `match` with the same functions written by hand. GCC 13.3 and Clang 18.1 on x86-64 produce the
same number of instructions, except for one more in the constant power with Clang.

**clang-format** does not know the notation and writes `17 / mod / 5` and `x < is > 1`. The program stays the same, the text does not.
There is no option for it, so switch it off for these lines:

```cpp
// clang-format off
bool const inside = 1 <lt>= 3 <lt> 5;
// clang-format on
std::cout << inside << '\n';
```

```text
1
```

## Limits

* An operand in front of `<` must not be the name of a function or a template: in C++20 `f <is> 1` then begins a template argument list.
  Inside the angle brackets of a template, such an expression needs parentheses.
* Operands are taken by reference. A bit field cannot be one; write `+s.bits <is> 1`. A `static const` member that has a value in
  its class but no definition outside of it gives a linker error; write `+numbers::limit` or declare it `static constexpr`.
* `one_of` and its relatives are meant for short lists. The time for compiling grows faster than their length, a list of 200 values
  takes several seconds, and Clang accepts at most 256 values unless `-fbracket-depth` is set. A container and `<in>` have no such
  limits.
* A temporary operand of a comparison or a set has to be movable.
* Two arrays of numbers cannot be compared, because C++ would compare their addresses. `near` compares them element by element.
* `near` for `std::complex` cannot be used in constant expressions.
* An unfinished `match` cannot be stored. As a statement of its own it gives only a warning.
