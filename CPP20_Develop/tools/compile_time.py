#!/usr/bin/env python3
"""Measures how long the compiler needs for parts of kit, and for the counterparts in the standard library.

It writes small source files into a temporary directory, compiles each of them several times, and prints a table in Markdown: the
smallest CPU time and the largest amount of memory of the compiler. Nothing else should be known from these numbers than what they
are: a comparison on one machine with one compiler.
"""
import argparse
import os
import pathlib
import shutil
import sys
import tempfile

INCLUDE = pathlib.Path(__file__).resolve().parent.parent / "include"

TYPES = """
template <std::size_t> struct part {{ int value = 1; }};
template <std::size_t... I> auto make(std::index_sequence<I...>) -> {template}<part<I>...>;
using subject = decltype(make(std::make_index_sequence<{size}>{{}}));
"""


def tuple_source(size, own):
    """A tuple of `size` different types; every element is read once."""
    return (
        f"#include <{'kit/tuple.hpp' if own else 'tuple'}>\n#include <cstddef>\n#include <utility>\n"
        + TYPES.format(template="kit::tuple" if own else "std::tuple", size=size)
        + f"""
template <std::size_t... I> int sum(const subject& values, std::index_sequence<I...>)
{{
    int result = 0;
    const int each[] = {{{'kit' if own else 'std'}::get<I>(values).value...}};
    for (int one : each)
        result += one;
    return result;
}}
int main() {{ return sum(subject(), std::make_index_sequence<{size}>{{}}) - {size}; }}
"""
    )


def variant_source(size, own):
    """A variant of `size` different types, made with the last one, copied and visited."""
    visit = "value.visit(function)" if own else "std::visit(function, value)"
    return (
        f"#include <{'kit/variant.hpp' if own else 'variant'}>\n#include <cstddef>\n#include <utility>\n"
        + TYPES.format(template="kit::variant" if own else "std::variant", size=size)
        + f"""
int main()
{{
    const subject first(std::in_place_index<{size - 1}>);
    const subject value(first);
    const auto function = [](const auto& each) {{ return each.value; }};
    return {visit} - 1;
}}
"""
    )


def position_source(size, own):
    """The type at each position of a list of `size` types."""
    at = "kit::type_at<I, subject>" if own else "std::tuple_element_t<I, subject>"
    return (
        f"#include <{'kit/types.hpp' if own else 'tuple'}>\n#include <cstddef>\n#include <utility>\n"
        + TYPES.format(template="kit::type_list" if own else "std::tuple", size=size)
        + f"""
template <std::size_t... I> std::size_t sum(std::index_sequence<I...>)
{{
    const std::size_t each[] = {{sizeof({at})...}};
    return each[0];
}}
int main() {{ return sum(std::make_index_sequence<{size}>{{}}) == sizeof(int) ? 0 : 1; }}
"""
    )


def enumeration_source(size, own):
    """An enumeration with `size` enumerators. Without kit: the plain enumeration and a switch for the names, written by hand."""
    names = [f"name_{i}" for i in range(size)]
    values = ", ".join(f"{name} = {i * 3}" for i, name in enumerate(names))
    if own:
        return (
            f"#include <kit/enums.hpp>\nKIT_ENUM(subject, int, {values});\n"
            f"int main() {{ return kit::name_of(subject::{names[-1]})->size() == {len(names[-1])} ? 0 : 1; }}\n"
        )
    cases = "\n".join(f'    case subject::{name}: return "{name}";' for name in names)
    return (
        f"#include <optional>\n#include <string_view>\nenum class subject : int {{ {values} }};\n"
        f"std::optional<std::string_view> name_of(subject value)\n{{\n    switch (value) {{\n{cases}\n    }}\n    return {{}};\n}}\n"
        f"int main() {{ return name_of(subject::{names[-1]})->size() == {len(names[-1])} ? 0 : 1; }}\n"
    )


SUBJECTS = [
    ("tuple", tuple_source, "kit::tuple", "std::tuple"),
    ("variant", variant_source, "kit::variant", "std::variant"),
    ("type at a position", position_source, "kit::type_at", "std::tuple_element_t"),
    ("enumeration", enumeration_source, "KIT_ENUM", "enum class and switch"),
]


def compile_once(command):
    """Runs the compiler. Returns its CPU time in seconds and its largest amount of memory in bytes, or None if it fails."""
    process = os.fork()
    if process == 0:
        try:
            os.execvp(command[0], command)
        except OSError as error:
            print(f"{command[0]}: {error.strerror}", file=sys.stderr)
        os._exit(127)
    _, status, usage = os.wait4(process, 0)
    if status != 0:
        return None
    unit = 1 if sys.platform == "darwin" else 1024
    return usage.ru_utime + usage.ru_stime, usage.ru_maxrss * unit


def measure(command, repeat):
    results = [compile_once(command) for _ in range(repeat)]
    if None in results:
        return "fails"
    return f"{min(r[0] for r in results):.2f} s, {max(r[1] for r in results) / 2**20:.0f} MiB"


def positive(text):
    number = int(text)
    if not 1 <= number <= 1000:
        raise argparse.ArgumentTypeError("must be 1 to 1000")
    return number


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--compiler", action="append", help="a compiler that takes the options of GCC; can be repeated (default: c++)")
    parser.add_argument("--sizes", type=positive, nargs="+", default=[10, 100, 500], help="numbers of types or enumerators (default: 10 100 500)")
    parser.add_argument("--repeat", type=positive, default=3, help="how often each file is compiled (default: 3)")
    parser.add_argument("--keep", metavar="DIRECTORY", help="write the source files into this directory and keep them")
    arguments = parser.parse_args()

    compilers = arguments.compiler or ["c++"]
    for compiler in compilers:
        if not shutil.which(compiler):
            parser.error(f"the compiler {compiler!r} was not found")

    failed = False
    with tempfile.TemporaryDirectory() as temporary:
        directory = pathlib.Path(arguments.keep or temporary)
        directory.mkdir(parents=True, exist_ok=True)
        print("| Compiler | Part | Size | kit | Standard C++ |\n|---|---|---|---|---|", flush=True)
        for compiler in compilers:
            for name, source, own_name, other_name in SUBJECTS:
                for size in arguments.sizes:
                    cells = []
                    for own in (True, False):
                        path = directory / f"{name.replace(' ', '_')}_{size}_{'kit' if own else 'std'}.cpp"
                        path.write_text(source(size, own), encoding="utf-8")
                        # Lists of this length are above the limits that some compilers have for the depth of templates and expressions.
                        command = [compiler, "-std=c++20", "-O0", "-w", "-ftemplate-depth=4096", f"-I{INCLUDE}", "-c", str(path), "-o", os.path.join(temporary, "out.o")]
                        if "clang" in os.path.basename(compiler):
                            command.insert(1, "-fbracket-depth=4096")
                        cells.append(f"`{own_name if own else other_name}` {measure(command, arguments.repeat)}")
                        failed = failed or cells[-1].endswith("fails")
                    print(f"| {os.path.basename(compiler)} | {name} | {size} | {cells[0]} | {cells[1]} |", flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
