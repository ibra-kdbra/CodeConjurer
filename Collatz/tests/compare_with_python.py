"""Compares the big integers and the program with Python's integers.

Usage: compare_with_python.py CALCULATOR PROGRAM
"""

import json
import random
import subprocess
import sys

if hasattr(sys, "set_int_max_str_digits"):
    sys.set_int_max_str_digits(0)

calculator, program = sys.argv[1:3]
rng = random.Random(20240607)
failures = 0


def check(what, actual, expected):
    global failures
    if actual != expected:
        failures += 1
        if failures <= 10:
            print(f"DIFFERENT {what}\n  got      {str(actual)[:200]}\n  expected {str(expected)[:200]}")


def run(*arguments, code=0, text=None):
    done = subprocess.run([program, *arguments], input=text, capture_output=True, text=True, timeout=100)
    check(f"exit code of {arguments}", done.returncode, code)
    return done.stdout


def number():
    """Sizes around 2^32, 2^64 and 2^128, and up to several thousand digits."""
    kind = rng.randrange(6)
    if kind == 0:
        return rng.randrange(20)
    if kind == 1:
        return max(0, 2 ** rng.choice([32, 63, 64, 65, 127, 128, 129, 192]) + rng.randrange(-3, 4))
    if kind == 2:
        return rng.getrandbits(rng.randrange(1, 260))
    if kind == 3:
        return (2 ** rng.randrange(1, 40) - 1) << rng.randrange(0, 300)
    if kind == 4:
        return 10 ** rng.randrange(1, 120) + rng.randrange(-1, 2)
    return rng.getrandbits(rng.randrange(1000, 14000))


def compare_arithmetic():
    lines, expected = [], []

    def add(operation, a, b, result):
        lines.append(f"{operation} {a} {b}")
        expected.append(str(result))

    for _ in range(1500):
        a, b = number(), number()
        word = rng.choice([1, 2, 3, 10, 2**32, 2**63, 2**64 - 1, rng.getrandbits(64) | 1])
        shift = rng.randrange(0, 400)
        add("add", a, b, a + b)
        add("sub", a, b, a - b if a >= b else "error 4")
        add("mul", a, b, a * b)
        add("mulword", a, word, a * word)
        add("divword", a, word, f"{a // word} {a % word}")
        add("divword", a, 0, "error 4")
        add("shl", a, shift, a << shift)
        add("shr", a, shift, a >> shift)
        add("cmp", a, b, (a > b) - (a < b))
        add("cmp", a, a, 0)
        add("facts", a, 0, f"{a:x} {a.bit_length()} {len(str(a))} {int(a % 2 == 0)}")
        add("hex", a, 0, a)
    for _ in range(100):
        base, exponent = number() % 10**30, rng.randrange(0, 200)
        add("pow", base, exponent, base**exponent)
    done = subprocess.run([calculator], input="\n".join(lines) + "\n", capture_output=True, text=True, timeout=100)
    results = done.stdout.splitlines()
    check("number of results", len(results), len(lines))
    for line, result, wanted in zip(lines, results, expected):
        check(line[:80], result, wanted)
    print(f"arithmetic: {len(lines)} operations")


def sequence(start, shortcut):
    values = [start]
    odd = 0
    while values[-1] != 1:
        n = values[-1]
        if n % 2:
            odd += 1
            n = 3 * n + 1
            values.append(n // 2 if shortcut else n)
        else:
            values.append(n // 2)
    peak = max(values)
    below = next((i for i, v in enumerate(values) if v < start), None)
    summary = {
        "n": str(start),
        "rule": "shortcut" if shortcut else "standard",
        "status": "complete",
        "steps": len(values) - 1,
        "odd_steps": odd,
        "even_steps": len(values) - 1 - odd,
        "peak": str(peak),
        "peak_index": values.index(peak),
        "stopping_time": below,
    }
    return values, summary


def compare_sequences():
    starts = [1, 2, 27, 2**32 - 1, 2**64 - 1, 2**64, 2**64 + 1, 2**128 - 1, 2**128 + 3, 10**50 + 1, 2**500]
    starts += [rng.randrange(10 ** (d - 1), 10**d) for d in (5, 19, 20, 38, 39, 40, 77, 150, 400, 1000)]
    for start in starts:
        for shortcut in (False, True):
            mode = ["--shortcut"] if shortcut else []
            values, summary = sequence(start, shortcut)
            wanted = [{"index": i, "value": str(v)} for i, v in enumerate(values)]
            document = json.loads(run("seq", str(start), "--format", "json", *mode))
            check(f"json of {start}", document, {"values": wanted, "omitted": 0, "summary": summary})
            lines = [json.loads(line) for line in run("seq", str(start), "--format", "jsonl", *mode).splitlines()]
            check(f"jsonl of {start}", lines, [*wanted, {"summary": summary}])
            table = run("seq", str(start), "--format", "csv", *mode).splitlines()
            check(f"csv of {start}", table, ["index,value", *(f"{i},{v}" for i, v in enumerate(values))])
    print(f"sequences: {len(starts)} starts, both rules")

    large = [rng.randrange(10 ** (d - 1), 10**d) for d in (2000, 3000)] + [2**9000 - 1]
    small = [rng.randrange(1, 10**12) for _ in range(300)]
    for shortcut in (False, True):
        mode = ["--shortcut"] if shortcut else []
        text = "".join(f"{n}\n" for n in small + large)
        results = json.loads(run("info", "--stdin", "--format", "json", *mode, text=text))["results"]
        for start, result in zip(small + large, results):
            check(f"info {str(start)[:40]}", result, sequence(start, shortcut)[1])
        check("number of results", len(results), len(small + large))
    print(f"summaries: {len(small + large)} starts, both rules")


def compare_scans():
    ranges = [(1, 3000), (2**64 - 300, 2**64 + 300), (2**32 - 500, 2**32 + 500), (10**30, 10**30 + 200)]
    ranges += [(a, a + 400) for a in (rng.randrange(1, 10**9) for _ in range(5))]
    for first, last in ranges:
        rows = [(n, *(sequence(n, False)[1][key] for key in ("steps", "peak"))) for n in range(first, last + 1)]
        records = {"steps_records": [], "peak_records": []}
        for n, steps, peak in rows:
            row = {"n": str(n), "steps": steps, "peak": peak}
            if all(steps > r["steps"] for r in records["steps_records"][-1:]):
                records["steps_records"].append(row)
            if all(int(peak) > int(r["peak"]) for r in records["peak_records"][-1:]):
                records["peak_records"].append(row)
        top = sorted(rows, key=lambda r: (-r[1], r[0]))[:20]
        records["top"] = [{"n": str(n), "steps": steps, "peak": peak} for n, steps, peak in top]
        document = json.loads(run("scan", str(first), str(last), "--top", "20", "--format", "json"))
        for key, wanted in records.items():
            check(f"{key} of {first} to {last}", document[key], wanted)
    print(f"scans: {len(ranges)} ranges")


def documented_random(digits, seed):
    """The generator, written from its description in the README."""
    mask = 2**64 - 1
    state = seed

    def draw():
        nonlocal state
        state = (state + 0x9E3779B97F4A7C15) & mask
        z = state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & mask
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & mask
        return z ^ (z >> 31)

    def below(bound):
        while True:
            value = draw()
            if value < 2**64 - 2**64 % bound:
                return value % bound

    leading = (digits - 1) % 18 + 1
    value = 10 ** (leading - 1) + below(9 * 10 ** (leading - 1))
    for _ in range((digits - leading) // 18):
        value = value * 10**18 + below(10**18)
    return value


def compare_random():
    cases = [(d, s) for d in (1, 2, 17, 18, 19, 20, 36, 37, 100) for s in (0, 1, 2**64 - 1, rng.getrandbits(64))]
    for digits, seed in cases:
        document = json.loads(run("random", str(digits), "--seed", str(seed), "--format", "json", "--summary"))
        check(f"random {digits} --seed {seed}", (document["seed"], document["n"]), (seed, str(documented_random(digits, seed))))
    print(f"random starts: {len(cases)} seeds")


compare_arithmetic()
compare_sequences()
compare_scans()
compare_random()
print("all equal" if failures == 0 else f"{failures} differences")
sys.exit(1 if failures else 0)
