"""Compiles codegen.cpp with -O2 and compares the machine code of `word_x` and `hand_x`.

usage: codegen.py INCLUDE_DIRECTORY COMPILER [OPTION...]
"""
import os
import re
import subprocess
import sys


def instructions(assembler):
    """Counts the instructions of each function."""
    counts, name = {}, None
    for line in assembler.splitlines():
        label = re.match(r"((?:word|hand)_\w+):", line)
        if label:
            name = label.group(1)
            counts[name] = 0
        elif re.match(r"\s+\.size\b", line):
            name = None
        elif name and re.match(r"\s+[a-z]", line):
            counts[name] += 1
    return counts


def main():
    include, compiler = sys.argv[1], sys.argv[2:]
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "codegen.cpp")
    command = compiler + ["-std=c++17", "-O2", "-S", "-fno-asynchronous-unwind-tables", "-I" + include, source, "-o", "-"]
    counts = instructions(subprocess.run(command, check=True, capture_output=True, text=True).stdout)
    names = sorted(name[5:] for name in counts if name.startswith("word_"))
    if len(names) < 8:
        sys.exit("the functions were not found in the output of the compiler")
    failed = False
    print("instructions   words   by hand")
    for name in names:
        word, hand = counts["word_" + name], counts["hand_" + name]
        print(f"{name:12} {word:7} {hand:9}")
        if word > hand + 2:
            print(f"error: {name} needs more code with words")
            failed = True
    sys.exit(failed)


if __name__ == "__main__":
    main()
