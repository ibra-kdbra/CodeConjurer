"""Compares the highlighter with modules of Python that do the same work.

usage: python_oracle.py TOOL PATTERN_TOOL [FILE.py ...]

- Names, numbers, strings, operators and comments of Python source must be
  those that the module tokenize finds. The source is made of random pieces;
  further files can be named on the command line.
- Patterns must match as far as the module re says. PATTERN_TOOL reads lines
  "pattern TAB text" and answers with the length of the match, or -1.
"""

import io
import json
import keyword
import random
import re
import subprocess
import sys
import tokenize

NAMES = {"type", "keyword", "function", "variable"}
SEPARATORS = set("()[]{},:;")

PIECES = (
    "x name _a1 größe match case int if else and not print None "
    "0 00 12 1_000 0xFf 0o17 0b1_0 1.5 .5 5. 1e5 1.5E-3 3j 1_0.5e+1_0J 0x_1 "
    "'a' \"a\" '' \"\" 'it\\'s' \"a\\\\\" r'\\'x' rb\"\\\"\" Rb'x' bR'x' BR'' u'x' U\"\" f'x' fr'\\d' "
    "'''a\nb''' \"\"\"a\"b\"\"\" r'''\\'''' f'''{x}\n''' b'''''' f'{x!r:>{y}}' 'a\\\nb' "
    "+ - * ** / // % @ & | ^ ~ << >> < > <= >= == != = += -= *= /= //= %= @= &= |= ^= "
    ">>= <<= **= -> := ... . , : ; "
)


class NestedQuotes(Exception):
    """A formatted string with its own quotes or a line end inside of { }."""


def pieces():
    # Pieces with spaces or line ends inside are given one by one.
    found = [p for line in PIECES.split("\n") for p in line.split(" ") if p]
    broken = ["'''a", "b'''", "f'''{x}", "'''", "'a\\", "b'", "\"\"\"a\"b\"\"\"", "r'''\\''''"]
    found = [p for p in found if p not in broken]
    return found + ["'''a\nb'''", "f'''{x}\n'''", "'a\\\nb'", "\"\"\"a\"b\"\"\"", "b'''a''' ''",
                    "# comment 'x'\n", "\\\n", "(x)", "[1:2]", "{'a': 1}"]


def expected_tokens(source):
    """(line, column in bytes, class, text) of every token that is no white space."""
    lines = source.splitlines(keepends=True)
    result = []
    depth = 0
    start = None

    def add(kind, begin, text):
        row, column = begin
        result.append((row, len(lines[row - 1][:column].encode()) + 1, kind, text))

    for token in tokenize.generate_tokens(io.StringIO(source, newline="").readline):
        name = tokenize.tok_name[token.type]
        if name in ("FSTRING_START", "TSTRING_START"):
            if depth == 0:
                start, quotes_inside = token.start, False
                quote = token.string.lstrip("rRfFtT")
            elif quote in token.string:
                quotes_inside = True
            depth += 1
        elif name in ("FSTRING_END", "TSTRING_END"):
            depth -= 1
            if depth == 0:
                (row, column), (last, end) = start, token.end
                if quotes_inside or (row != last and len(quote) == 1):
                    raise NestedQuotes
                if row == last:
                    text = lines[row - 1][column:end]
                else:
                    text = lines[row - 1][column:] + "".join(lines[row:last - 1]) + lines[last - 1][:end]
                add("string", start, text)
        elif depth > 0:
            if name in ("STRING", "COMMENT") and quote in token.string:
                quotes_inside = True
        elif name == "NAME":
            add("name", token.start, token.string)
        elif name in ("NUMBER", "STRING", "COMMENT"):
            add(name.lower(), token.start, token.string)
        elif name == "OP":
            add("separator" if token.string in SEPARATORS else "operator", token.start, token.string)
    return result


def tool_tokens(tool, source):
    done = subprocess.run([tool, "--lang", "python", "--format", "json", "-"],
                          input=source.encode(), stdout=subprocess.PIPE, check=True)
    result = []
    for token in json.loads(done.stdout)["tokens"]:
        kind, text = token["type"], token["text"]
        if kind == "separator" and (text.isspace() or text.startswith("\\")):
            continue
        if text == "\ufeff":
            continue
        # Words such as "and" are keywords for both.
        if (kind == "keyword") != keyword.iskeyword(text):
            sys.exit(f"{text!r} is reported as {kind}")
        if token["malformed"]:
            kind = "malformed " + kind
        result.append((token["line"], token["column"], "name" if kind in NAMES else kind, text))
    return result


def compare_source(tool, name, source):
    expected, found = expected_tokens(source), tool_tokens(tool, source)
    for theirs, ours in zip(expected, found):
        if theirs != ours:
            sys.exit(f"{name}: tokenize says {theirs}, the tool says {ours}")
    if len(expected) != len(found):
        sys.exit(f"{name}: tokenize finds {len(expected)} tokens, the tool {len(found)}")
    return len(expected)


def check_keywords(tool):
    # tool_tokens() stops if one of them is not reported as a keyword.
    found = tool_tokens(tool, " ".join(keyword.kwlist))
    if [token[3] for token in found] != keyword.kwlist:
        sys.exit("the list of keywords is split differently")


def random_source(rng, stock):
    lines = []
    for _ in range(300):
        parts = [rng.choice(stock) for _ in range(rng.randrange(1, 12))]
        # A line may not end with a backslash for a joined line or begin a block.
        lines.append(" ".join(parts).replace("\\\n ", "\\\n"))
    return "(\n" + "\n".join(lines) + "\n x)\n"


def random_pattern(rng, depth=0):
    kind = rng.randrange(9 if depth < 3 else 5)
    if kind <= 2:
        return rng.choice(["a", "b", "c", ".", "\\d", "\\w"])
    if kind == 3:
        return rng.choice(["[ab]", "[^a]", "[a-c]", "[^b-c1]", "[\\d_]"])
    if kind == 4:
        return rng.choice(["a", "b"]) + rng.choice(["?", "*", "+", "{2}", "{1,2}", "{2,}", "??", "*?", "+?",
                                                    "{1,2}?", "{0,}?"])
    if kind == 5:
        return "(" + random_pattern(rng, depth + 1) + "|" + random_pattern(rng, depth + 1) + ")"
    if kind == 6:
        # What is repeated must not match the empty text: there the usual rules
        # differ from one engine to the next.
        inner = "(" + random_pattern(rng, depth + 1) + ")"
        while re.match(inner + r"\Z", ""):
            inner = "(" + random_pattern(rng, depth + 1) + ")"
        return inner + rng.choice(["?", "*", "+", "{2}", "{1,3}", "??", "*?", "+?"])
    return random_pattern(rng, depth + 1) + random_pattern(rng, depth + 1)


def compare_patterns(tool, count):
    rng = random.Random(11)
    questions, answers = [], []
    while len(questions) < count:
        pattern = random_pattern(rng) + rng.choice(["", "", "", "$"])
        text = "".join(rng.choice("aabbc1_") for _ in range(rng.randrange(0, 9)))
        # "$" of re.MULTILINE stops at a line feed only, and so does this text.
        compiled = re.compile(pattern, re.MULTILINE | re.ASCII)
        if compiled.match(""):
            continue
        match = compiled.match(text)
        questions.append(pattern + "\t" + text + "\n")
        answers.append(match.end() if match and match.end() > 0 else -1)
    done = subprocess.run([tool], input="".join(questions).encode(), stdout=subprocess.PIPE, check=True)
    found = [int(line) for line in done.stdout.split()]
    if len(found) != len(answers):
        sys.exit(f"{len(answers)} patterns, but {len(found)} answers")
    for question, expected, actual in zip(questions, answers, found):
        if expected != actual:
            sys.exit(f"{question!r}: re matches {expected}, the tool {actual}")
    return sum(answer >= 0 for answer in answers)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    tool, pattern_tool, files = sys.argv[1], sys.argv[2], sys.argv[3:]
    rng = random.Random(5)
    stock = pieces()
    tokens = 0
    check_keywords(tool)
    for number in range(20):
        tokens += compare_source(tool, f"random source {number}", random_source(rng, stock))
    for path in files:
        with open(path, "rb") as file:
            encoding = tokenize.detect_encoding(file.readline)[0]
        if not encoding.startswith("utf-8"):
            continue
        with open(path, encoding="utf-8", newline="") as file:
            source = file.read()
        try:
            tokens += compare_source(tool, path, source)
        except (tokenize.TokenError, SyntaxError, NestedQuotes) as problem:
            print(f"{path} is left out: {type(problem).__name__}")
    if tokens < 20000:
        sys.exit("too few tokens compared")
    matched = compare_patterns(pattern_tool, 5000)
    print(f"{tokens} tokens and 5000 patterns ({matched} of them match) agree")


main()
