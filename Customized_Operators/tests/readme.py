"""Compiles and runs the examples of README.md and compares the output with the one that is shown.

usage: readme.py README INCLUDE_DIRECTORY DEMO COMPILER [OPTION...]

* A block ```cpp with `int main` is a program. Any other block ```cpp becomes the body of a program with the usual
  headers and all words visible. A block ```text after it is the expected output.
* A block ```console that begins with `$ opword-demo` is run with the demo program.
* Blocks ```sh contain commands for building. They are covered by the test of the installation.
"""
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile

PRELUDE = """
#include <cmath>
#include <complex>
#include <iostream>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <opword/opword.hpp>
using namespace opword::words;
using namespace opword::literals;
"""


def run_example(compiler, directory, number, text, expected):
    """Returns a message if something is wrong."""
    if "int main" not in text:
        text = f"{PRELUDE}\nint main() {{\n{text}\n}}\n"
    source, program = os.path.join(directory, f"example{number}.cpp"), os.path.join(directory, f"example{number}")
    with open(source, "w", encoding="utf-8") as file:
        file.write(text)
    built = subprocess.run(compiler + ["-std=c++17", "-Wall", "-Wextra", source, "-o", program],
                           capture_output=True, text=True)
    if built.returncode != 0 or built.stderr:
        return f"error: this example does not compile without a warning:\n{text}\n{built.stderr[:3000]}"
    output = subprocess.run([program], capture_output=True, text=True)
    if output.returncode != 0 or output.stdout != expected:
        return f"error: the output differs:\n{text}\n--- shown\n{expected}\n--- real\n{output.stdout}"
    return ""


def main():
    readme, include, demo, compiler = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    with open(readme, encoding="utf-8") as file:
        blocks = re.findall(r"^```(\w*)\n(.*?)^```$", file.read(), re.MULTILINE | re.DOTALL)
    commands, messages = 0, []
    with tempfile.TemporaryDirectory() as directory, concurrent.futures.ThreadPoolExecutor(2) as pool:
        examples = [pool.submit(run_example, compiler + ["-I" + include], directory, number, text,
                                next_text if next_kind == "text" else "")
                    for number, ((kind, text), (next_kind, next_text)) in enumerate(zip(blocks, blocks[1:] + [("", "")]))
                    if kind == "cpp"]
        messages += [example.result() for example in examples if example.result()]
    for kind, text in blocks:
        if kind == "console" and text.startswith("$ opword-demo"):
            commands += 1
            line, _, expected = text.partition("\n")
            output = subprocess.run([demo] + line.split()[2:], capture_output=True, text=True).stdout
            if output != expected:
                messages.append(f"error: {line} prints\n{output}")
    print("\n".join(messages))
    print(f"{len(examples)} examples, {commands} calls of the demo program, {len(messages)} failures")
    sys.exit(bool(messages) or not examples or not commands)


if __name__ == "__main__":
    main()
