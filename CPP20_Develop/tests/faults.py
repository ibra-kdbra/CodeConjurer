#!/usr/bin/env python3
"""Do the tests find faults? Puts one fault after the other into a copy of the headers, and shows which tests fail then.

Needs GoogleTest and some minutes. It ends with an error if a fault is not found.
"""
import argparse
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

TESTS = pathlib.Path(__file__).resolve().parent
INCLUDE = TESTS.parent / "include"

# What is wrong, header, right text, wrong text, test program
FAULTS = [
    ("the capacity of an array forgets the size of its elements", "array.hpp", "if (count > most_elements<T>)", "if (count > ~std::size_t{0} / 2)", "arrays"),
    ("elements of the array itself are not recognized", "array.hpp", "return std::less<>{}(data, static_cast<const T*>(data_ + size_)) &&", "return false && std::less<>{}(data, static_cast<const T*>(data_ + size_)) &&", "arrays"),
    ("elements behind a removed part are moved to a wrong place", "array.hpp", "std::move(gap + removed, data_ + size_, gap + count);", "std::move(gap + removed, data_ + size_, gap);", "arrays"),
    ("merging keeps equal values twice", "sorted.hpp", "                    ++other;\n", "", "sorted"),
    ("a search ends one value too early", "sorted.hpp", "first = middle + 1;", "first = middle + (middle + 1 < last ? 1 : 0), last -= first == middle;", "sorted"),
    ("an exception of a generator is lost", "generator.hpp", "            std::rethrow_exception(std::exchange(own.exception_, nullptr));", "            own.exception_ = nullptr;", "generators"),
    ("advancing a finished generator resumes it", "generator.hpp", "if (!coroutine_ || coroutine_.done())\n            return false;", "if (!coroutine_)\n            return false;", "generators"),
    ("a receiver that was removed is still called", "signal.hpp", "            if (each->subscribed_)\n", "", "signals"),
    ("new receivers are called in the same emission", "signal.hpp", "            if (each == last)\n                break;\n", "", "signals"),
    ("a count is not compared with the rest of the data", "serialize.hpp", "if (wanted > remaining() / least)", "if (false)", "serialization"),
    ("the memory for reading is not limited", "serialize.hpp", "if (size != 0 && count > memory_left_ / size)", "if (false)", "hostile_data"),
    ("a count is cut", "serialize.hpp", "if (value > (std::numeric_limits<number_type>::max)())", "if (false)", "serialization"),
    ("the order of the bytes is ignored when writing", "serialize.hpp", "            bytes[place] = ", "            bytes[i] = ", "serialization"),
]


def run_test(compiler, include, test, directory):
    """Returns what is found: an empty text, the names of the failed tests, or how the program ended. None if it does not compile."""
    program = directory / "program"
    command = [compiler, "-std=c++20", "-O0", "-w", f"-I{include}", str(TESTS / f"{test}.cpp"), "-o", str(program), "-lgtest_main", "-lgtest", "-pthread"]
    compiled = subprocess.run(command, capture_output=True, text=True, errors="replace")
    if compiled.returncode != 0:
        if "static assertion failed" in compiled.stderr:
            return "a static_assert"
        print(compiled.stderr[:2000], file=sys.stderr)
        return None
    try:
        result = subprocess.run([str(program), "--gtest_brief=1"], capture_output=True, text=True, errors="replace", timeout=120)
    except subprocess.TimeoutExpired:
        return "the time limit"
    names = sorted(set(re.findall(r"^\[  FAILED  \] ([\w/]+\.[\w/]+)", result.stdout, re.M)))
    if names:
        return ", ".join(names[:3]) + (f" and {len(names) - 3} more" if len(names) > 3 else "")
    return "" if result.returncode == 0 else f"the end of the program with {result.returncode}"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--compiler", default="c++", help="a compiler that takes the options of GCC (default: c++)")
    compiler = parser.parse_args().compiler
    if not shutil.which(compiler):
        parser.error(f"the compiler {compiler!r} was not found")

    good = True
    with tempfile.TemporaryDirectory() as temporary:
        directory = pathlib.Path(temporary)
        for test in dict.fromkeys(fault[4] for fault in FAULTS):
            if run_test(compiler, INCLUDE, test, directory) != "":
                print(f"The test {test} fails without any fault", file=sys.stderr)
                return 2
        print("| Fault | Test | Found by |\n|---|---|---|", flush=True)
        for text, header, right, wrong, test in FAULTS:
            copy = directory / "include"
            shutil.rmtree(copy, ignore_errors=True)
            shutil.copytree(INCLUDE, copy)
            path = copy / "kit" / header
            source = path.read_text(encoding="utf-8")
            if source.count(right) != 1:
                print(f"{header} does not contain this text exactly once: {right!r}", file=sys.stderr)
                return 2
            path.chmod(0o644)
            path.write_text(source.replace(right, wrong), encoding="utf-8")
            found = run_test(compiler, copy, test, directory)
            good = good and bool(found)
            print(f"| {text} | `{test}` | {found or ('**nothing**' if found == '' else '**it does not compile**')} |", flush=True)
    return 0 if good else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
