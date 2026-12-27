"""Compares the tool with the documented grammar written as regular expressions.

usage: grammar_oracle.py TOOL
"""
import json
import random
import re
import subprocess
import sys

QUOTED = r'"(?:\\.|[^"\\])*"'
KEY = r'(?! )(?!\t*[ \t]*#)(?:\\.|[^="\\])+(?<! )'
SCALAR = re.compile(QUOTED + r' *', re.S)
ARRAY = re.compile(r'\[ *(?:%s *(?:, *%s *)*)?\] *' % (QUOTED, QUOTED), re.S)


def parse(line):
    """Returns (key, value), "skip" or "bad"."""
    if re.fullmatch(r'[ \t]*(#.*)?', line, re.S):
        return "skip"
    entry = re.fullmatch(r' *(%s) *=( *)(.*)' % KEY, line, re.S)
    if not entry:
        return "bad"
    key, value = entry[1], entry[3]
    if SCALAR.fullmatch(value):
        return key, value.rstrip(" ")[1:-1]
    if ARRAY.fullmatch(value):
        items = [text[1:-1] for text in re.findall(QUOTED, value, re.S)]
        if items == [""]:
            items = []
        return (key, items) if "" not in items else "bad"
    return "bad"


def make_line(rng):
    kind = rng.randrange(4)
    if kind == 0:
        return "".join(rng.choice('ab="\\[], #\t') for _ in range(rng.randrange(14)))
    pieces = ['"', '"a"', '"b"', ",", " ", "[", "]", "\\", '""', "x", "#", "="]
    head = rng.choice(["a", " b ", "a b", "\\=", "[c]", "\t", "#", "k\\ ", "k\\\\ "]) + "="
    if kind == 1:
        return head + "".join(rng.choice(pieces) for _ in range(rng.randrange(6)))
    if kind == 2:
        items = [rng.choice(['"a"', ' "b"', '"c" ', '"\\""', '"],["', '""'])
                 for _ in range(rng.randrange(4))]
        return head + "[" + ",".join(items) + "]" + rng.choice(["", " ", "x"])
    return head + rng.choice(["", " "]) + '"' + rng.choice(["a", "\\\\", '\\"', "#"]) + '"'


def main():
    tool = sys.argv[1]
    rng = random.Random(12345)
    entries = 0
    for _ in range(40):
        lines = [make_line(rng) for _ in range(500)]
        # Numbered keys keep most entries from being repetitions.
        for number in range(len(lines)):
            if rng.random() < 0.7:
                lines[number] = str(number) + lines[number]
        text = "\n".join(lines)
        expected, bad = {}, []
        for number, line in enumerate(lines, 1):
            parsed = parse(line)
            if parsed == "bad":
                bad.append(number)
            elif parsed != "skip" and parsed[0] not in expected:
                expected[parsed[0]] = (number, parsed[1])
        listed = subprocess.run([tool, "list", "--json", "-"], input=text.encode(),
                                stdout=subprocess.PIPE, check=True).stdout
        found = {e["key"]: (e["line"], e["value"]) for e in json.loads(listed)}
        checked = subprocess.run([tool, "check", "-"], input=text.encode(),
                                 stderr=subprocess.PIPE, check=False).stderr.decode()
        reported = [int(m.split(":")[1]) for m in checked.splitlines() if ": error: " in m]
        if found != expected or reported != bad:
            for number, line in enumerate(lines, 1):
                parsed = parse(line)
                mine = [(k, v[1]) for k, v in found.items() if v[0] == number]
                if (parsed == "bad") != (number in reported) or (mine and mine[0] != parsed):
                    print("line %r: grammar %r, tool %r" % (line, parsed, mine))
            sys.exit("the tool and the grammar disagree")
        entries += len(expected)
    print("%d lines, %d entries" % (40 * 500, entries))


main()
