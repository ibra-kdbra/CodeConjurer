"""Compares the library with the json module of Python.

usage: referee.py PROGRAM

PROGRAM reads texts from standard input, each preceded by its length in bytes and a line feed, and
answers each with one line: "refused", or "accepted" and the value it has read, written with all
other characters escaped. Both sides must accept the same texts and find the same data in them.

Documented differences, which are taken into account here:
  - Python accepts the words NaN, Infinity and -Infinity.
  - Python reads 1e400 as infinity; the library refuses it.
  - Python gives integers of any size exactly; the library gives the nearest double beyond 64 bits.
  - Python reads -0 as the integer 0; the library keeps the sign as -0.0.
  - Python accepts a surrogate without its partner; the library refuses it.
  - Bytes that are not UTF-8 are no text for Python at all, so both sides refuse them.
  - Python nests about as deep as its stack allows; no text here comes near the limits.
"""

import json
import math
import random
import subprocess
import sys


class Refused(Exception):
    pass


def refuse_word(word):
    raise Refused(word)


def read_float(text):
    number = float(text)
    if math.isinf(number):
        raise Refused(text)
    return number


def read_int(text):
    if text == "-0":
        return -0.0
    number = int(text)
    if -(2**63) <= number < 2**64:
        return number
    return read_float(text)


def has_lone_surrogate(value):
    if isinstance(value, str):
        return any("\ud800" <= character <= "\udfff" for character in value)
    if isinstance(value, list):
        return any(has_lone_surrogate(item) for item in value)
    if isinstance(value, dict):
        return any(has_lone_surrogate(name) or has_lone_surrogate(item) for name, item in value.items())
    return False


def judge(data):
    """The value that Python finds, or Refused."""
    lone = []

    def members(pairs):
        # A repeated name hides the earlier value, which must be looked at as well.
        lone.extend(pair for pair in pairs if has_lone_surrogate(pair[0]) or has_lone_surrogate(pair[1]))
        return dict(pairs)

    try:
        text = data.decode("utf-8")
        value = json.loads(text, parse_constant=refuse_word, parse_float=read_float, parse_int=read_int,
                           object_pairs_hook=members)
    except (ValueError, Refused):
        return Refused
    return Refused if lone or has_lone_surrogate(value) else value


def same(left, right):
    if type(left) is not type(right):
        return False
    if isinstance(left, float):
        return left == right and math.copysign(1, left) == math.copysign(1, right)
    if isinstance(left, list):
        return len(left) == len(right) and all(map(same, left, right))
    if isinstance(left, dict):
        return list(left) == list(right) and all(same(left[name], right[name]) for name in left)
    return left == right


class Texts:
    def __init__(self, seed):
        self.random = random.Random(seed)

    def string(self):
        pieces = ["a", "Z", " ", "\u00fc", "\u20ac", "\U0001f600", '\\"', "\\\\", "\\/", "\\b", "\\f", "\\n", "\\r", "\\t",
                  "\\u00fc", "\\uD83D\\uDE00", "\\u0000", "[", "}", ",", ":", "\x7f", "\u2028"]
        rare = ["\\ud800", "\\udc00x", "\\u12", "\\x", "\n", "\x00", '"']
        parts = [self.random.choice(rare if self.random.random() < 0.01 else pieces) for _ in range(self.random.randrange(6))]
        return '"' + "".join(parts) + '"'

    def number(self):
        choice = self.random.random()
        if choice < 0.1:
            return self.random.choice(["-0", "0", "-0.0", "0e5", "1e400", "-1e400", "5e-324", "1e-400", "01", "1.", ".5",
                                       "+1", "-", "1e", "1e+", "18446744073709551615", "18446744073709551616",
                                       "-9223372036854775808", "-9223372036854775809", "1.7976931348623157e308",
                                       "1.7976931348623159e308", "0x1"])
        text = "-" if self.random.random() < 0.3 else ""
        text += str(self.random.randrange(10 ** self.random.randrange(1, 24)))
        if self.random.random() < 0.5:
            text += "." + "".join(self.random.choice("0123456789") for _ in range(self.random.randrange(1, 20)))
        if self.random.random() < 0.3:
            text += self.random.choice("eE") + self.random.choice(["", "+", "-"]) + str(self.random.randrange(320))
        return text

    def space(self):
        return self.random.choice(["", "", "", " ", "\n", "\t", "\r\n"]) if self.random.random() < 0.995 else "\x0b"

    def value(self, depth):
        choice = self.random.random()
        if depth == 0 or choice < 0.5:
            words = ["true", "false", "null"] if self.random.random() < 0.98 else ["NaN", "Infinity", "-Infinity", "tru", "None"]
            return self.random.choice([self.string, self.number, lambda: self.random.choice(words)])()
        count = self.random.randrange(5)
        if choice < 0.75:
            items = [self.space() + self.value(depth - 1) + self.space() for _ in range(count)]
            return "[" + ",".join(items) + (self.space() if not items else "") + "]"
        items = [self.space() + self.random.choice(['"a"', '"\\u0061"', '"b"', self.string()]) + self.space() + ":" +
                 self.space() + self.value(depth - 1) + self.space() for _ in range(count)]
        return "{" + ",".join(items) + "}"

    def text(self):
        text = (self.space() + self.value(4) + self.space()).encode("utf-8")
        # Damage about every third text.
        if self.random.random() < 0.33:
            place = self.random.randrange(len(text))
            action = self.random.randrange(4)
            if action == 0:
                text = text[:place]
            elif action == 1:
                text = text[:place] + text[place + 1:]
            elif action == 2:
                text = text[:place] + text[place:place + 1] + text[place:]
            else:
                text = text[:place] + bytes([self.random.randrange(256)]) + text[place + 1:]
        return text


def main():
    generator = Texts(20240607)
    texts = [generator.text() for _ in range(30000)]
    data = b"".join(b"%d\n%s" % (len(text), text) for text in texts)
    answers = subprocess.run([sys.argv[1]], input=data, stdout=subprocess.PIPE, check=True).stdout.decode("ascii").splitlines()
    if len(answers) != len(texts):
        sys.exit(f"{len(answers)} answers to {len(texts)} texts")
    accepted = 0
    disagreements = 0
    for text, answer in zip(texts, answers):
        expected = judge(text)
        if answer == "refused":
            found = Refused
        else:
            # The library's own notation is plain JSON, which Python reads without the hooks for numbers.
            found = json.loads(answer[len("accepted "):])
            accepted += 1
        if (expected is Refused) != (found is Refused) or (expected is not Refused and not same(expected, found)):
            disagreements += 1
            if disagreements <= 10:
                print(f"disagreement about {text!r}\n  Python:  {expected!r}\n  library: {answer}")
    print(f"{len(texts)} texts, {accepted} accepted, {disagreements} disagreements")
    if accepted < len(texts) // 4 or accepted > 3 * len(texts) // 4:
        sys.exit("the texts are one-sided, so the comparison says little")
    sys.exit(1 if disagreements else 0)


if __name__ == "__main__":
    main()
