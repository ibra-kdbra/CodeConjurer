"""Runs the examples of examples.txt and those of the help pages and the README with the console program."""

import os
import re
import subprocess
import sys
from pathlib import Path


def blocks(text, pattern):
    return re.findall(r"^```(" + pattern + r")\n(.*?)^```$", text, re.S | re.M)


def check(title, command, given, expected, status):
    done = subprocess.run(command, input=given.encode(), stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
    output = done.stdout.decode()
    if output == expected and done.returncode == status:
        return 0
    print(f"FAILED {title}\n  expected {expected!r} with status {status}\n  got      {output!r} with status "
          f"{done.returncode}\n  messages {done.stderr.decode()!r}")
    return 1


def main():
    program, source = sys.argv[1], Path(sys.argv[2])
    failures = count = 0

    pending = None
    cases = []
    for kind, body in blocks((source / "tests" / "examples.txt").read_text(encoding="utf-8"), r"run [^\n]*|out|status"):
        if kind.startswith("run "):
            pending = [kind[4:].split(), body, "", 0]
            cases.append(pending)
        elif kind == "out":
            pending[2] = body
        else:
            pending[3] = int(body)
    for arguments, given, expected, status in cases:
        count += 1
        failures += check(" ".join(arguments), [program, *arguments], given, expected, status)

    # Every page has an example whose input is also what `algo example` prints.
    names = [line.split()[0] for line in subprocess.run([program, "list"], stdout=subprocess.PIPE, check=True)
             .stdout.decode().splitlines() if line.startswith("  ")]
    pages = {page.stem: page.read_text(encoding="utf-8") for page in (source / "docs" / "problems").glob("*.md")}
    if sorted(names) != sorted(pages):
        print("FAILED: pages and problems differ:", sorted(set(names) ^ set(pages)))
        failures += 1
    for name in names:
        page = pages.get(name, "")
        given = dict(blocks(page, "input")).get("input")
        expected = dict(blocks(page, "output")).get("output")
        if given is None or expected is None:
            print(f"FAILED {name}: the page has no example")
            failures += 1
            continue
        count += 1
        printed = subprocess.run([program, "example", name], stdout=subprocess.PIPE, check=True).stdout.decode()
        failures += printed != given
        failures += check(f"page of {name}", [program, name], given, expected, 0)
        # Lines of the page that begin with "$ algo" are commands, the lines below them their output.
        for command, output in re.findall(r"^    \$ algo ([^\n]*)\n((?:    (?!\$)[^\n]*\n)*)", page, re.M):
            count += 1
            words = [word.strip("'") for word in re.findall(r"'[^']*'|\S+", command)]
            expected = re.sub(r"^    ", "", output, flags=re.M)
            failures += check(f"page of {name}: {command}", [program, *words], "", expected,
                              1 if expected.startswith("none") else 0)
        if f"# {name}\n" not in page:
            print(f"FAILED {name}: wrong title")
            failures += 1

    # The README shows what a terminal shows: the result and the messages.
    if os.name == "posix":
        path = os.path.dirname(os.path.abspath(program)) + os.pathsep + os.environ.get("PATH", os.defpath)
        for _, block in blocks((source / "README.md").read_text(encoding="utf-8"), "console"):
            for command, expected in re.findall(r"^\$ ([^\n]*)\n((?:(?!\$ )[^\n]*\n)*)", block, re.M):
                count += 1
                done = subprocess.run(command, shell=True, env={**os.environ, "PATH": path}, stdin=subprocess.DEVNULL,
                                      stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
                if done.stdout.decode() != expected:
                    print(f"FAILED README: {command}\n  expected {expected!r}\n  got      {done.stdout.decode()!r}")
                    failures += 1

    print(f"{count} examples, {failures} failures")
    return 1 if failures or count < 60 else 0


if __name__ == "__main__":
    sys.exit(main())
