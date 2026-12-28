"""Expressions that must not compile, each with a twin that differs in the tested place only and must compile.

usage: refused.py INCLUDE_DIRECTORY COMPILER [OPTION...]

All twins are compiled together in one file. Each wrong expression is compiled alone and has to be refused with a
message that contains the given texts.
"""
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile

PRELUDE = """
#include <opword/opword.hpp>
#include <memory>
#include <set>
#include <string>
#include <vector>
using namespace opword::words;
using namespace opword::literals;
using opword::star;
inline constexpr auto gcd = opword::define<struct gcd, star, opword::back_arrow>([](int a, int b) { return a + b; });
inline constexpr auto scaled =
    opword::define<struct scaled, star>([](int a, int b, auto const& word) { return a * b * word.data(); });
struct own {};
struct view {  // like std::span: refers to the elements of a vector
    view(std::vector<int> const& all) : first(all.data()), size(all.size()) {}
    int const* begin() const { return first; }
    int const* end() const { return first + size; }
    int const* first;
    std::size_t size;
};
inline int x = 3;
inline std::string text;
inline std::vector<int> list;
"""

NOT_DEFINED = "this word is not defined in this shape for operands of these types"
TRUTH_VALUE = "the_result_of_a_comparison_is_a_truth_value_and_cannot_be_compared_with_a_number"
STAR = r"shape<'\*', *'x', *'\*'>"

# name, wrong statement, right statement, texts (regular expressions) in the message
CASES = [
    ("own word, wrong type", "auto r = x *gcd* text;", "auto r = x *gcd* 2;",
     [NOT_DEFINED, "gcd", STAR, r"\bint\b", "basic_string"]),
    ("own word, wrong shape", "auto r = x /gcd/ 2;", "auto r = x *gcd* 2;",
     [NOT_DEFINED, "gcd", "shape<'/', *'x', *'/'>"]),
    ("ready-made word, wrong type", "auto r = own() /mod/ 2;", "auto r = 5 /mod/ 2;",
     [NOT_DEFINED, "names::mod", "shape<'/', *'x', *'/'>", "own", r"\bint\b"]),
    ("data that the function cannot take", "auto r = x *gcd(3)* 2;", "auto r = x *scaled(3)* 2;",
     ["this word carries data, but its function does not take the word"]),
    ("missing data", "auto r = x *scaled* 2;", "auto r = x *scaled(1)* 2;", ["this word was used without data"]),
    ("back arrow without parentheses", "auto r = x <gcd- 2 + 1;", "auto r = x <gcd- (2 + 1);",
     ["put the right side in parentheses"]),
    ("stored left half", "auto half = x <is; bool r = half > 3;", "bool r = x <is> 3;", [r"half > 3|operator>"]),
    ("different signs", "auto r = x *gcd+ 2;", "auto r = x *gcd* 2;", [r"operator\+|to binary expression"]),

    ("result < number", "bool r = (1 <lt> x) < 5;", "bool r = (1 <lt> x) <lt> 5;", [TRUTH_VALUE]),
    ("result in a chain with plain <", "bool r = 1 <lt> x < 5;", "bool r = 1 <lt> x <lt> 5;", [TRUTH_VALUE]),
    ("number > result", "bool r = 5 > (1 <lt> x);", "bool r = 5 <gt> x;", [TRUTH_VALUE]),
    ("result == number", "bool r = (x <is> 3) == 3;", "bool r = (x <is> 3) == true;", [TRUTH_VALUE]),
    ("number != result", "bool r = 3 != (x <is> 3);", "bool r = false != (x <is> 3);", [TRUTH_VALUE]),
    ("result + number", "auto r = (x <is> 3) + 1;", "auto r = bool(x <is> 3) + 1;",
     [r"operator\+|to binary expression"]),
    ("result as a number", "int r = x <is> 3;", "bool r = x <is> 3;", ["conver"]),
    ("result as an index", "auto r = list[x <is> 3];", "auto r = list[bool(x <is> 3)];", [r"operator\[\]"]),
    ("chain after a further value", "bool r = (x <is> 1 or 3) <lt> 4;", "bool r = x <is> one_of(1, 3) <lt> 4;",
     ["a chain cannot go on after"]),
    ("<is>=", "bool r = x <is>= 3;", "bool r = x <less>= 3;", [NOT_DEFINED, "names::is", "'>', *'='>"]),
    ("<le>=", "bool r = x <le>= 3;", "bool r = x <le> 3;", [NOT_DEFINED, "names::le"]),
    ("values that cannot be compared", "bool r = x <is> text;", "bool r = text <is> text;",
     [NOT_DEFINED, "names::is", r"\bint\b", "basic_string"]),
    ("type without the operator", "bool r = own() <less> own();", "bool r = x <less> 1;", [NOT_DEFINED, "names::less"]),
    ("arrays of numbers", "int a[2]{}, b[2]{}; bool r = a <is> b;", "int a[2]{}, b[2]{}; bool r = a[0] <is> b[0];",
     [NOT_DEFINED, "names::is"]),
    ("data for a word that takes none", "bool r = x <is(3)> 3;", "bool r = x <near(3)> 3;",
     ["this word takes no values in parentheses"]),

    ("near for texts", 'bool r = text <near> "a";', 'bool r = text <is> "a";', [NOT_DEFINED, "names::near"]),
    ("wrong margin in a constant expression", "constexpr bool r = 1.0 <near(-0.1)> 1.0;",
     "constexpr bool r = 1.0 <near(0.1)> 1.0;", ["constant expression", "invalid_argument|checked"]),
    ("in a number", "bool r = 3 <in> 5;", "bool r = 3 <in> list;", [NOT_DEFINED, "names::in"]),
    ("a number in a text", "bool r = 3 <in> text;", "bool r = '3' <in> text;", [NOT_DEFINED, "names::in"]),
    ("a text in numbers", "bool r = text <in> list;", "bool r = 1 <in> list;", [NOT_DEFINED, "names::in"]),
    ("a text in a set of numbers", "bool r = text <in> std::set<int>();", "bool r = 1 <in> std::set<int>();",
     [NOT_DEFINED, "names::in"]),

    ("power too large in a constant expression", "constexpr int r = 3 /xx/ 20;", "constexpr int r = 3 /xx/ 19;",
     ["constant expression", "overflow_error|checked_product"]),
    ("modulus 0 in a constant expression", "constexpr int r = 3 /mod/ 0;", "constexpr int r = 3 /mod/ 1;",
     ["constant expression", "domain_error|integers"]),
    ("literal power out of range", "auto r = 46341_pow2;", "auto r = 46340_pow2;", ["does not fit into the type"]),
    ("literal power out of range, u", "auto r = 2_pow32u;", "auto r = 2_pow31u;", ["does not fit into the type"]),
    ("literal out of range", "auto r = 18446744073709551616_pow1ull;", "auto r = 18446744073709551615_pow1ull;",
     ["too large for every integer type"]),
    ("literal too large for signed types", "auto r = 9223372036854775808_pow1;", "auto r = 9223372036854775807_pow1;",
     ["too large for every type of this suffix"]),
    ("literal with a fraction", "auto r = 1.5_pow2;", "auto r = 15_pow2;", ["begins with an integer"]),

    ("|then| without |when|", "auto r = match(x) |then| [] { return 1; };",
     "auto r = match(x) |when| 1 |then| [] { return 1; };", ["needs a [|]when[|]"]),
    ("|when| after |otherwise|",
     "auto r = match(x) |when| 1 |then| [] { return 1; } |otherwise| [] { return 2; } |when| 3;",
     "auto r = match(x) |when| 1 |then| [] { return 1; } |when| 3 |then| [] { return 2; };",
     ["nothing can follow the function after [|]otherwise[|]"]),
    ("a second |otherwise|",
     "auto r = match(x) |when| 1 |then| [] { return 1; } |otherwise| [] { return 2; } |otherwise| [] { return 3; };",
     "auto r = match(x) |when| 1 |then| [] { return 1; } |otherwise| [] { return 2; };",
     ["nothing can follow the function after [|]otherwise[|]"]),
    ("|otherwise| after a value", "auto r = match(x) |when| 1 |otherwise| [] { return 1; };",
     "auto r = match(x) |when| 1 |then| [] { return 1; };", ["is followed by [|]then[|]"]),
    ("unfinished after a value", "auto r = match(x) |when| 1;", "auto r = match(x) |when| 1 |then| [] { return 1; };",
     ["unfinished_match_expression"]),
    ("unfinished after |then|", "auto r = match(x) |when| 1 |then;",
     "auto r = match(x) |when| 1 |then| [] { return 1; };", ["unfinished_match_expression"]),
    ("unfinished after |when|", "auto r = match(x) |when;", "auto r = match(x);", ["unfinished_match_expression"]),
    ("continued later", "auto m = match(x); auto r = m |when| 1 |then| [] { return 1; };",
     "auto r = match(x) |when| 1 |then| [] { return 1; };", ["begins with match"]),
    ("a branch that is no function", "auto r = match(x) |when| 1 |then| 5;",
     "auto r = match(x) |when| 1 |then| [] { return 5; };", ["stands a function"]),
    ("no common type", "auto r = match(x) |when| 1 |then| [] { return 1; } |otherwise| [] { return text; };",
     "auto r = match(x) |when| 1 |then| [] { return 1; } |otherwise| [] { return 2.5; };",
     ["without a common type", r"\bint\b", "basic_string"]),
    ("a view of a container that is gone",
     "auto r = match(x) |when| 1 |then| [] { return view(list); } |otherwise| [] { return std::vector<int>{1}; };",
     "auto r = match(x) |when| 1 |then| [] { return view(list); } |otherwise| []() -> auto& { return list; };",
     ["returns a container by value and another one a view"]),
    ("a value and nothing", "auto r = match(x) |when| 1 |then| [] { return 1; } |when| 2 |then| [] {};",
     "auto r = match(x) |when| 1 |then| [] { return 1; } |when| 2 |then| [] { return 2; };",
     ["another one returns nothing", r"\bint\b", "void"]),
    ("a value of another kind after |when|", "auto r = match(x) |when| text |then| [] { return 1; };",
     "auto r = match(x) |when| 1 |then| [] { return 1; };", [NOT_DEFINED, "names::is"]),
]


def write(directory, name, text):
    path = os.path.join(directory, name)
    with open(path, "w", encoding="ascii") as file:
        file.write(text)
    return path


def check(command, path):
    return subprocess.run(command + ["-fsyntax-only", path], capture_output=True, text=True)


def main():
    command = sys.argv[2:] + ["-Wall", "-Wextra", "-Wno-unused-variable", "-Wno-unused-but-set-variable",
                              "-I" + sys.argv[1]]
    failed = 0
    with tempfile.TemporaryDirectory() as directory, concurrent.futures.ThreadPoolExecutor(2) as pool:
        # The common part is compiled once, which makes the test several times faster.
        prelude = write(directory, "prelude.hpp", PRELUDE)
        subprocess.run(command + ["-x", "c++-header", prelude, "-o", prelude + ".gch"], check=True)
        command += ["-include", prelude]
        twins = "".join(f"void case_{i}() {{ {case[2]} }}\n" for i, case in enumerate(CASES))
        good = pool.submit(check, command, write(directory, "twins.cpp", twins))
        bad = [pool.submit(check, command, write(directory, f"case_{i}.cpp", f"void f() {{ {case[1]} }}\n"))
               for i, case in enumerate(CASES)]
        if good.result().returncode != 0 or good.result().stderr:
            print("error: the right expressions must compile without a warning\n" + good.result().stderr)
            failed += 1
        for (name, wrong, _, texts), result in zip(CASES, bad):
            output = result.result().stderr
            missing = [text for text in texts if not re.search(text, output)]
            if result.result().returncode == 0:
                print(f"error: {name}: this must not compile: {wrong}")
            elif missing:
                print(f"error: {name}: the message for `{wrong}` lacks {missing}\n{output[:3000]}")
            else:
                continue
            failed += 1
    print(f"{len(CASES)} wrong expressions and their twins, {failed} failures")
    sys.exit(failed != 0)


if __name__ == "__main__":
    main()
