#!/usr/bin/env python3
"""Compiles the C++ programs of the README, runs them, and compares what they print with the text below them.

readme.py README COMPILER STANDARD INCLUDE
"""
import pathlib
import re
import subprocess
import sys
import tempfile


def main():
    if len(sys.argv) != 5:
        print(__doc__, file=sys.stderr)
        return 2
    readme, compiler, standard, include = sys.argv[1:]
    text = pathlib.Path(readme).read_text(encoding="utf-8")
    blocks = [(match[1], match[2], text.count("\n", 0, match.start()) + 1) for match in re.finditer(r"^```(\w*)\n(.*?)^```$", text, re.M | re.S)]
    programs = 0
    faults = 0
    with tempfile.TemporaryDirectory() as directory:
        for (language, source, line), following in zip(blocks, blocks[1:] + [("", "", 0)]):
            if language != "cpp":
                continue
            programs += 1
            path = pathlib.Path(directory) / f"line_{line}.cpp"
            path.write_text(source, encoding="utf-8")
            program = path.with_suffix("")
            command = [compiler, f"-std=c++{standard}", "-Wall", "-Wextra", f"-I{include}", str(path), "-o", str(program)]
            compiled = subprocess.run(command, capture_output=True, text=True)
            if compiled.returncode != 0 or compiled.stderr:
                print(f"The program in line {line} does not compile without messages:\n{compiled.stderr}")
                faults += 1
                continue
            result = subprocess.run([str(program)], capture_output=True, text=True, encoding="utf-8")
            if following[0] != "text" or result.returncode != 0 or result.stdout != following[1]:
                print(f"The program in line {line} ended with {result.returncode} and printed:\n{result.stdout}{result.stderr}")
                faults += 1
            else:
                print(f"line {line}: good", flush=True)
    if programs < 10:
        print(f"Only {programs} programs were found")
        faults += 1
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
