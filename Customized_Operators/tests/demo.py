"""Checks the options, the exit status and some lines of the program opword-demo.

usage: demo.py PROGRAM INCLUDE_DIRECTORY
"""
import glob
import os
import re
import subprocess
import sys


def main():
    failures = 0

    def check(arguments, status, out=(), err=(), stdout=subprocess.PIPE):
        nonlocal failures
        result = subprocess.run([sys.argv[1], *arguments], stdout=stdout, stderr=subprocess.PIPE, text=True)
        output = result.stdout or ""
        good = (result.returncode == status and all(text in output for text in out)
                and all(text in result.stderr for text in err) and bool(result.stderr) == bool(err))
        if not good:
            failures += 1
            print(f"error: {arguments}: status {result.returncode}\n{output}{result.stderr}")
        return output

    table = check([], 0, ["3 /xx/ 4", "81", "std::overflow_error", "x <is> 1 or 3", "1.414213562"])
    listed = check(["--list"], 0, ["xx\n", "mod\n", "near, approx\n", "less, lt, before\n", "match\n"])
    words = listed.replace(",", " ").split()
    defined = set()
    for header in glob.glob(os.path.join(sys.argv[2], "opword", "*.hpp")):
        with open(header, encoding="utf-8") as file:
            for block in re.findall(r"^inline namespace words \{$(.*?)^\}", file.read(), re.MULTILINE | re.DOTALL):
                defined |= set(re.findall(r"^inline constexpr \S+ (\w+)", block, re.MULTILINE))
    missing = defined - set(words) - {"when", "then", "otherwise", "never"}  # these are shown as parts of match
    if len(defined) < 30:
        sys.exit(f"error: only {len(defined)} words were found in the headers")
    if missing:
        failures += 1
        print(f"error: the table lacks {missing}")
    squeezed = {" ".join(line.split()) for line in table.splitlines()}
    for word in words:  # the columns may be narrower than in the whole table, so spaces do not count
        lines = check([word], 0, [word]).splitlines()
        if len(lines) < 4 or not {" ".join(line.split()) for line in lines} <= squeezed:
            failures += 1
            print(f"error: {word}: {lines}")
    check(["--help"], 0, ["Usage:", "--list"])
    check(["--unknown"], 2, err=["unknown option '--unknown'", "Usage:"])
    check(["nothing"], 2, err=["unknown word 'nothing'"])
    check([""], 2, err=["unknown word ''"])
    check(["mod", "xx"], 2, err=["too many arguments"])
    if os.path.exists("/dev/full"):
        with open("/dev/full", "w", encoding="ascii") as full:
            for arguments in ([], ["--list"], ["--help"], ["mod"]):
                check(arguments, 1, err=["could not be written"], stdout=full)
    print(f"{len(words)} words, {failures} failures")
    sys.exit(failures != 0)


if __name__ == "__main__":
    main()
