"""Repeats the calculations printed by the program `referee` in Python and compares the results.

usage: referee.py PROGRAM
"""
import math
import subprocess
import sys
from fractions import Fraction


def near(a, b, r, d):
    return math.isclose(float.fromhex(a), float.fromhex(b), rel_tol=float.fromhex(r), abs_tol=float.fromhex(d))


def near64(a, b, r, d):
    a, b, r, d = int(a), int(b), Fraction(float.fromhex(r)), Fraction(float.fromhex(d))
    return abs(a - b) <= max(r * max(abs(a), abs(b)), d)


def power(base, exponent):
    result = int(base) ** int(exponent)
    return result if -2**63 <= result < 2**63 else "overflow"


def modulus(a, b):
    return int(a) % int(b)


def main():
    functions = {"near": near, "near64": near64, "power": power, "modulus": modulus}
    output = subprocess.run([sys.argv[1]], check=True, capture_output=True, text=True).stdout
    counts, failures = dict.fromkeys(functions, 0), 0
    for line in output.splitlines():
        kind, *arguments, result = line.split()
        expected = functions[kind](*arguments)
        expected = int(expected) if isinstance(expected, bool) else expected
        counts[kind] += 1
        if str(expected) != result:
            failures += 1
            if failures < 10:
                print(f"error: {line}: Python says {expected}")
    print(", ".join(f"{count} x {kind}" for kind, count in counts.items()) + f": {failures} differences")
    sys.exit(failures != 0 or min(counts.values()) < 1000)


if __name__ == "__main__":
    main()
