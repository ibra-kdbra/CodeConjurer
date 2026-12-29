"""Tests of the console program from outside: options, input errors, limits, output errors.

Usage: run_console.py PROGRAM SOURCE_DIRECTORY [name of a test ...]
"""

import json
import os
import random
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

PROGRAM = ""
SOURCE = Path()
SMALLEST = -(2**63)
LARGEST = 2**63 - 1

# For each problem an input that is solved, as text for standard input.
GOOD = {
    "edit-distance": "abc\nabd\n",
    "lcs": "abc\nabd\n",
    "missing-subsequence": "abc\nabd\n",
    "squares": "7",
    "change-ways": "14 3 3 4 7",
    "change": "7",
    "factorial": "5",
    "multiply": "3 4",
    "reduce": "9",
    "brackets": "2",
    "bellman-ford": "3 2 1 2 5 2 3 -1 1",
    "dijkstra": "3 2 1 2 5 2 3 1 1",
    "floyd-warshall": "3 2 1 2 5 2 3 -1",
    "dfs": "3 2 1 2 2 3",
    "bfs": "3 2 1 2 2 3",
    "bipartite": "3 2 1 2 2 3",
    "components": "3 2 1 2 2 3",
    "centroid": "3 1 2 2 3",
    "rotting": "1 3 2 1 1",
    "min-jumps": "3 1 1 0",
    "max-subarray": "3 1 -1 2",
    "window-max": "3 2 1 3 2",
    "inversions": "3 3 1 2",
    "ropes": "3 3 1 2",
    "balance": "3 3 0 0",
    "refuel": "10 5 1 3 6",
    "knapsack": "2 5 3 4 7 8",
    "lca-bst": "3 2 1 3 1 3",
    "sort": "3 3 1 2",
    "linear-search": "3 3 1 2 1",
    "binary-search": "3 1 2 3 2",
    "jump-search": "3 1 2 3 2",
    "find-all": "3 3 1 3 3",
    "matrix-search": "2 2 1 2 3 4 3",
    "grid-path": "0,0\n1,0\n",
    "wheels": "0000 0001 0",
}
TEXTS = {"edit-distance", "lcs", "missing-subsequence"}
# Commands whose input ends with a list, with everything that stands in front of the list.
LISTS = {"min-jumps": "", "max-subarray": "", "inversions": "", "ropes": "", "balance": "", "sort": ""}


def algo(*arguments, given="", stack=None, out=subprocess.PIPE, timeout=60):
    def limit():
        import resource

        resource.setrlimit(resource.RLIMIT_STACK, (stack, stack))

    if isinstance(given, str):
        given = given.encode()
    done = subprocess.run([PROGRAM, *map(str, arguments)], input=given, stdout=out, stderr=subprocess.PIPE,
                          timeout=timeout, preexec_fn=limit if stack else None)
    done.text = done.stdout.decode() if done.stdout is not None else ""
    done.message = done.stderr.decode()
    return done


class Console(unittest.TestCase):
    maxDiff = 2000

    def solved(self, expected, *arguments, given=""):
        done = algo(*arguments, given=given)
        self.assertEqual((done.text, done.returncode), (expected, 0), (arguments, given[:200], done.message))
        return done

    def none(self, *arguments, given=""):
        done = algo(*arguments, given=given)
        self.assertEqual((done.text.split("\n")[0], done.returncode), ("none", 1), (arguments, given[:200], done.message))

    def fails(self, status, part, *arguments, given="", **more):
        done = algo(*arguments, given=given, **more)
        self.assertEqual((done.text, done.returncode), ("", status), (arguments, given[:200], done.message))
        self.assertIn(part, done.message)
        self.assertTrue(done.message.startswith("algo"), done.message)
        self.assertEqual(done.message.count("\n"), 1, done.message)

    # -- General commands ---------------------------------------------------------------

    def test_every_problem_is_tested(self):
        listed = [line.split()[0] for line in algo("list").text.splitlines() if line.startswith("  ")]
        self.assertEqual(sorted(listed), sorted(GOOD))

    def test_help_and_version(self):
        self.assertRegex(algo("--version").text, r"^algo \d+\.\d+\.\d+\n$")
        self.assertIn("algo PROBLEM", algo("--help").text)
        self.assertEqual(algo("--help").text, algo("help").text)
        self.assertEqual(algo("--help").text, algo("-h").text)
        for name in GOOD:
            page = algo("help", name).text
            for part in ("## Input", "## Output", "## Example", "## Method", "## Why it is right", "## Time and memory"):
                self.assertIn(part, page, name)
            self.assertEqual(algo(name, "--help").text, page)

    def test_wrong_use(self):
        self.fails(2, "no problem given")
        self.fails(2, "did you mean sort", "srot")
        self.fails(2, "did you mean dijkstra", "help", "dijkstre")
        self.fails(2, "there is no problem", "xyzzy-xyzzy")
        self.fails(2, "there is no problem", "\x1b[31m")
        self.fails(2, "unknown option", "--foo")
        self.fails(2, "needs the name", "example")
        self.fails(2, "unexpected argument", "list", "all")
        self.fails(2, "unexpected argument", "--version", "x")
        self.fails(2, "unknown option", "sort", "--foo", 1)
        self.fails(2, "unknown option", "sort", "-x", 1)
        self.fails(2, "unknown option", "squares", "--no-count", 1)
        self.fails(2, "needs a value", "sort", "--method")
        self.fails(2, "takes no value", "sort", "--steps=1", 1)
        self.fails(2, "given twice", "sort", "--steps", "--steps", 1)
        self.fails(2, "there is no method", "sort", "--method", "bogo", 1)
        self.fails(2, "either from a file", "sort", "-f", "x", 1)
        self.fails(2, "--max-memory", "sort", "--max-memory", "much", 1)
        self.fails(2, "--max-memory", "sort", "--max-memory", "0", 1)
        self.fails(2, "--max-memory", "sort", "--max-memory", "99999999999T", 1)
        self.fails(2, "exclude", "dfs", "--directed", "--undirected", given=GOOD["dfs"])
        self.fails(2, "exclude", "bfs", "--all", "--distances", given=GOOD["bfs"])
        self.fails(2, "outside", "dfs", "--start", 4, given=GOOD["dfs"])
        self.fails(2, "outside", "dijkstra", "--to", 0, given=GOOD["dijkstra"])
        self.fails(2, "whole number", "dfs", "--start", "x", given=GOOD["dfs"])
        self.fails(2, "ascii or unicode", "grid-path", "--symbols", "x", given=GOOD["grid-path"])
        self.fails(2, "ROW,COLUMN", "grid-path", "--from", "1", given=GOOD["grid-path"])
        self.fails(2, "outside", "grid-path", "--from", "0,9", given=GOOD["grid-path"])
        self.fails(2, "outside", "grid-path", "--to", "-1,0", given=GOOD["grid-path"])
        self.fails(2, "the start 1,0 is blocked", "grid-path", "--from", "1,0", given=GOOD["grid-path"])
        self.fails(2, "--many", "wheels", "--many", "0000", "0001")

    def test_values_on_the_command_line(self):
        self.solved("7 7 12 30\n", "sort", 30, 7, 7, 12)
        self.solved("-3 5\n", "sort", "--", -3, 5)
        self.solved("-3 5\n", "sort", 5, -3)
        self.solved("5 -3\n", "sort", 5, "--descending", -3)
        self.solved("1\n2\n", "sort", "--one-per-line", 2, 1)
        self.solved("4 7 7 7 3\n", "window-max", 2, 4, 1, 7, 7, 0, 3)
        self.solved("3\n", "change-ways", 10, 2, 5, 6)
        self.solved("3\n5 11 22\n", "refuel", 30, 12, 5, 7, 11, 9, 22, 4)
        self.solved("90\n1 3\n", "knapsack", 10, 5, 4, 6, 3, 10, 40, 30, 50)
        self.solved("25\n", "lca-bst", 40, 25, 60, 10, 33, 50, 10, 33)
        self.solved("0 4 1 3 -\n", "bellman-ford", 5, 5, 1, 2, 4, 1, 3, 9, 2, 3, -3, 3, 4, 2, 5, 4, 1, 1)
        self.solved("3\n", "edit-distance", "", "abc")
        self.solved("0\n\n", "lcs", "", "abc")
        self.solved("4\n", "wheels", "4711", "4713", "4712")
        self.solved("4\n", "wheels", 4, 7, 1, 1, 4, 7, 1, 3, 4, 7, 1, 2)
        self.solved("1\nS#\nG.\n", "grid-path", "--to", "1,0", "0,1", "0,0")
        self.fails(2, 'value 2: "x"', "sort", 3, "x")
        self.fails(2, "2 numbers", "knapsack", 10, 1, 2, 3)

    # -- Input --------------------------------------------------------------------------

    def test_every_problem_solves_and_prints_json(self):
        for name, given in GOOD.items():
            text = algo(name, given=given)
            self.assertEqual(text.returncode, 0, (name, text.message))
            self.assertTrue(text.text.endswith("\n"), name)
            self.assertEqual(text.message, "", name)
            for line in text.text.split("\n"):
                self.assertEqual(line, line.rstrip(" "), name)
            first = algo(name, "-q", given=given).text
            self.assertEqual(first, text.text.split("\n")[0] + "\n", name)
            result = json.loads(algo(name, "--json", given=given).text)
            self.assertEqual(result["problem"], name)
            self.assertIsNotNone(result["result"], name)
            self.assertEqual(json.loads(algo(name, "--json", "-q", given=given).text).keys(), {"problem", "result"})
            steps = algo(name, "--steps", given=given)
            self.assertEqual(steps.text, text.text, name)
            self.assertNotEqual(steps.message, "", name)

    def test_steps_do_not_change_results(self):
        numbers = random.Random(1)
        for method in ("bubble", "selection", "insertion", "merge", "quick", "heap", "counting"):
            values = [numbers.randint(-9, 9) for _ in range(12)]
            done = self.solved(" ".join(map(str, sorted(values))) + "\n", "sort", "--steps", "--method", method, "--", *values)
            # The last state is the sorted list.
            self.assertIn(" ".join(map(str, sorted(values))), done.message.splitlines()[-1], method)

    def test_line_ends_and_spaces(self):
        for name, given in GOOD.items():
            expected = algo(name, given=given).text
            self.solved(expected, name, given=given.replace("\n", "\r\n"))
            self.solved(expected, name, given="\ufeff" + given)
            if name in TEXTS:
                self.solved(expected, name, given=given.rstrip("\n"))
                continue
            self.solved(expected, name, given=given + "\r\n\r\n")
            if name != "grid-path":
                self.solved(expected, name, given="\n\t " + given.replace(" ", " \n\r\n\t\v\f "))

    def test_no_input(self):
        for name in GOOD:
            self.fails(2, "algo " + name, name)
            self.fails(2, "algo " + name, name, given="\n")

    def test_input_that_is_cut_off_or_too_long(self):
        for name, given in GOOD.items():
            if name in TEXTS or name == "grid-path":
                continue
            words = given.split()
            for size in range(1, len(words)):
                self.assertEqual(algo(name, given=" ".join(words[:size])).returncode, 2, (name, words[:size]))
            self.fails(2, "", name, given=given + " 1")
            self.fails(2, "", name, given=given + " x")
        self.fails(2, "two texts are expected, 3 lines found", "edit-distance", given="a\nb\nc\n")

    def test_words_that_are_no_numbers(self):
        for name, given in GOOD.items():
            if name in TEXTS:
                continue
            separator = "," if name == "grid-path" else " "
            words = given.replace("\n", " ").replace(",", " ").split()
            for wrong in ("12x", "1.5", "0x10", "-", "+", "--5", "1e3", "x", "\u0663", "1_000", "\x00"):
                for place in {0, len(words) - 1}:
                    changed = list(words)
                    changed[place] = wrong
                    done = algo(name, given=separator.join(changed))
                    self.assertEqual((done.returncode, done.text), (2, ""), (name, changed, done.message))

    def test_numbers_beyond_64_bits(self):
        for name in LISTS:
            self.fails(2, "more than 64 bits", name, given=f"2 1 {LARGEST + 1}")
            self.fails(2, "more than 64 bits", name, given=f"2 1 {SMALLEST - 1}")

    def test_announced_numbers(self):
        self.fails(2, "8 numbers announced, 5 found", "sort", given="8\n1 2 3 4 5\n")
        self.fails(2, "3 numbers announced, 5 found", "sort", given="3\n1 2 3 4 5\n")
        self.fails(2, "1 number announced, 2 found", "sort", given="1\n1 2\n")
        self.fails(2, "1 number announced, 0 found, with 1 more value expected behind", "linear-search", given="1\n2\n")
        self.fails(2, "1 edge announced, each with 2 numbers, but 1 number found", "dfs", given="2 1\n1\n")
        self.fails(2, "1 forbidden combination announced, 0 found", "wheels", given="0000 0001 1\n")
        self.fails(2, "this row has 1 column, the first one has 2", "grid-path", given="0,0\n0\n")
        self.fails(2, "the first text has 1 character, but 2 were announced", "lcs", given="2 1\na\nb\n")
        self.fails(2, "too small", "sort", given="-1\n")
        for huge in (10**12, LARGEST):
            for name in LISTS:
                self.fails(2, f"{huge} ", name, given=f"{huge} 1 2 3")
            self.fails(2, "", "knapsack", given=f"{huge} 5 1 1")
            self.fails(2, "", "refuel", given=f"9 5 {huge} 1 1")
            self.fails(2, "", "wheels", given=f"0000 0001 {huge} 0002")
        self.fails(2, "2 edges announced", "dfs", given="3 2\n1 2\n")
        self.fails(2, "2 edges announced", "dfs", given="3 2\n1 2 5\n2 3 5\n")
        self.fails(2, "", "rotting", given="2147483645 2147483645 1")
        self.fails(2, "", "matrix-search", given="2147483647 2147483647 1")

    def test_position_of_an_error(self):
        self.fails(2, 'line 3, column 4: "x7" is not a whole number', "sort", given="4\n1 2\n5  x7 8\n")
        self.fails(2, "line 2, column 3", "edit-distance", given="ab\n\u00e4\u00e4".encode() + b"\xff\n")
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "b\u00f6ard.txt"
            path.write_text("0,0\n0,a\n", encoding="utf-8")
            self.fails(2, 'b\u00f6ard.txt", line 2, column 3: "a"', "grid-path", "-f", path)

    def test_files(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "numbers with space"
            path.write_text("3\n3 1 2\n")
            self.solved("1 2 3\n", "sort", "-f", path)
            self.solved("1 2 3\n", "sort", f"--file={path}")
            self.solved("1 2 3 3\n", "sort", "--no-count", "--file", path)
            self.fails(3, "cannot read", "sort", "-f", folder)
            self.fails(3, "cannot open", "sort", "-f", Path(folder) / "missing")
            (Path(folder) / "empty").touch()
            self.fails(2, "missing", "sort", "-f", Path(folder) / "empty")

    def test_no_count(self):
        self.solved("\n", "sort", "--no-count")
        self.solved("1 2 3\n", "sort", "--no-count", given="3 1 2")
        self.solved("2\n", "linear-search", "--no-count", given="3 1 2 2")
        self.solved("25\n", "lca-bst", "--no-count", given="40 25 60 10 33 50 10 33")
        self.solved("19\n0 1\n", "knapsack", "--no-count", given="12 7 4 5 6 11 8 6 9")

    # -- Boundary values of the problems ------------------------------------------------

    def test_empty_lists(self):
        self.solved("\n", "sort", given="0")
        self.solved("0\n\n", "inversions", given="0")
        self.solved("0\n", "ropes", given="0")
        self.solved("0\n", "balance", given="0")
        self.solved("0\n\n", "knapsack", given="0 5")
        self.solved("0\n\n", "refuel", given="5 5 0")
        self.solved("0\n", "rotting", given="0 0")
        self.fails(2, "empty", "min-jumps", given="0")
        self.fails(2, "empty", "max-subarray", given="0")
        self.fails(2, "the window", "window-max", given="0 1")
        self.fails(2, "not in the tree", "lca-bst", given="0 1 1")
        for name in ("linear-search", "binary-search", "jump-search", "find-all"):
            self.none(name, given="0 5")
        self.none("matrix-search", given="0 0 5")
        self.solved("1\n", "change-ways", given="0 0")
        self.solved("0\n", "change-ways", given="3 0")

    def test_smallest_and_largest_numbers(self):
        low, high = SMALLEST, LARGEST
        for method in ("bubble", "selection", "insertion", "merge", "quick", "heap"):
            self.solved(f"{low} -1 {high}\n", "sort", "--method", method, "--", high, low, -1)
        self.fails(3, "counting", "sort", "--method", "counting", "--", low, high)
        self.solved(f"{low} {high}\n", "sort", "--method", "merge", "--", high, low)
        self.solved(f"{3 * high}\n0 2\n", "max-subarray", high, high, high)
        self.solved(f"{low}\n0 0\n", "max-subarray", "--", low, low)
        self.solved(f"{5 * high}\n", "ropes", high, high, high)
        self.solved(f"{2 * high}\n0 1\n", "knapsack", high, 0, high, high, high)
        self.solved(f"0 {high} {2 * high} -\n", "dijkstra", given=f"4 2 1 2 {high} 2 3 {high} 1")
        self.solved(f"0 {low} {2 * low}\n", "bellman-ford", given=f"3 2 1 2 {low} 2 3 {low} 1")
        self.solved("0\n", "binary-search", low, high, low)
        self.solved("1\n", "jump-search", low, high, high)
        self.solved(f"{high}\n", "window-max", 2, low, high)
        self.solved("1\n0 2\n", "min-jumps", high, 0, 0)
        self.solved(f"{high * low}\n", "multiply", "--", high, low)
        self.solved(f"{low}\n", "lca-bst", low, high, low, high)
        self.solved(f"1\n{high}\n", "change", "--coins", high, high)
        self.solved("4611686018427389\n", "change", "-q", 9223372036854775000)
        self.fails(3, "-q", "change", high)

    def test_limits_of_the_values(self):
        self.fails(2, "too large", "squares", 10**12 + 1)
        self.fails(2, "too small", "squares", -1)
        self.fails(2, "too small", "factorial", -1)
        self.fails(2, "at least 1", "reduce", 0)
        self.fails(2, "at least 1", "reduce", -5)
        self.fails(2, "too small", "brackets", -1)
        self.fails(2, "too small", "ropes", 1, -1)
        self.fails(2, "too small", "min-jumps", 1, -1)
        self.fails(2, "too small", "balance", 1, -1)
        self.fails(2, "too small", "change-ways", 5, 0)
        self.fails(2, "at least 1", "change", "--coins", "1,0", 5)
        self.fails(2, "--coins", "change", "--coins", "1,,2", 5)
        self.fails(2, "--coins", "change", "--coins", "", 5)
        self.fails(2, "too small", "window-max", 0, 1, 2)
        self.fails(2, "only 2", "window-max", 3, 1, 2)
        self.fails(2, "too small", "knapsack", 5, -1, 1)
        self.fails(2, "too large", "rotting", 1, 1, 3)
        self.fails(2, "too small", "dfs", 0, 0)
        self.fails(2, "too large", "dfs", 2, 1, 1, 3)
        self.fails(2, "bellman-ford", "dijkstra", 2, 1, 1, 2, -1, 1)
        self.fails(2, "row 1, column 0 (0)", "matrix-search", 2, 2, 1, 2, 0, 3, 5)
        self.fails(2, "closes a cycle", "centroid", 4, 1, 2, 2, 3, 3, 1)
        self.fails(2, "7 is not in the tree", "lca-bst", 1, 2, 1, 7)
        self.fails(2, "digits", "wheels", "123a", "0000")
        self.fails(2, "digits", "wheels", "12345", "0000")
        self.fails(2, "digits", "wheels", given="0000 1 2 3")
        self.fails(2, "characters", "lcs", given="4 3\nabc\nabc\n")

    def test_texts(self):
        self.solved("0\n", "edit-distance", given="\n\n")
        self.solved("2\n", "edit-distance", given="a b\nab c\n")
        self.solved("0\n\n", "lcs", given="\nabc\n")
        self.solved("3\nabc\n", "lcs", given="3 3\nabc\nabc\n")
        self.solved("2\n 3\n", "lcs", given="2 3\n 3\n")  # two lines: the first one is a text
        self.none("missing-subsequence", given="\nabc\n")
        self.solved("1\n\u4e16\n", "missing-subsequence", given="\u4e16\u754c\n\u754c\n")

    def test_grid_notation(self):
        self.solved("2\nS*\n#G\n", "grid-path", given=" 0 , 0 ,\n5,0,\n\n  \n")
        self.solved("0\nS\n", "grid-path", given="0")
        self.solved("0\nS\n", "grid-path", given="0,")
        self.fails(2, "line 2, column 4: this row has 2 columns", "grid-path", given="0,0,0\n0,0\n")
        self.fails(2, "line 1, column 3: a number is missing", "grid-path", given="0,,0\n")
        self.fails(2, "line 2, column 1", "grid-path", given="0,0\n\n0,0\n")
        self.fails(2, "is not a whole number", "grid-path", given="0 0\n")
        self.none("grid-path", given="0,99999999999999999999\n-1,0\n")
        done = algo("grid-path", "--visited", "--to", "0,2", given="0,1,0\n0,1,0\n0,0,0\n0,0,0\n")
        self.assertEqual(done.text.splitlines()[0], "6")
        self.assertIn("\u25cb", algo("grid-path", "--symbols", "unicode", given="0,0").text)

    def test_several_puzzles(self):
        puzzles = "3\n0000 0003 1 0001\n4711 4713 2 4712 4711\n7777 2222 0\n"
        done = algo("wheels", "--many", given=puzzles)
        self.assertEqual((done.text, done.returncode), ("5\nnone\n20\n", 1))
        self.assertEqual(json.loads(algo("wheels", "--many", "--json", given=puzzles).text)["result"], [5, None, 20])
        self.solved("0\n0000\n", "wheels", "--path", given="0 0 0 0 0 0 0 0 0")

    # -- Limits and output --------------------------------------------------------------

    def test_memory_limit(self):
        self.fails(3, "memory", "sort", "--max-memory", "1M", "--no-count", given="1 " * 400000)
        self.fails(3, "entries", "change-ways", 10**12, 1, 2)
        self.fails(3, "entries", "change", "--coins", "999999937,1000000007", 10**18)
        self.fails(3, "too many", "factorial", 10**15)
        self.fails(3, "too many", "brackets", 10**15)
        self.fails(3, "memory", "dfs", 2147483645, 0)
        self.fails(3, "memory", "floyd-warshall", 2147483645, 0)
        self.fails(3, "memory", "lcs", "--max-memory", "10M", given="a" * 5000 + "\n" + "b" * 5000)
        for size, message in ((65533, "allowed memory"), (65534, "more than 65533 characters")):
            done = algo("missing-subsequence", given="a" * 70000 + "\n" + "b" * size)
            self.assertEqual((done.returncode, done.text), (3, ""))
            self.assertIn(message, done.message)
        # Many small lists: each one takes much more from the system than its numbers need.
        self.fails(3, "memory", "components", "--max-memory", "100M", 1500000, 0)
        numbers = random.Random(2)
        items = [numbers.randint(1, 10**12) for _ in range(400)]
        self.fails(3, "", "knapsack", "--max-memory", "50M", 10**14, *items)

    @unittest.skipUnless(os.path.exists("/dev/zero"), "needs /dev/zero")
    def test_endless_input(self):
        self.fails(3, "memory", "sort", "--max-memory", "50M", "-f", "/dev/zero")

    @unittest.skipUnless(os.path.exists("/dev/full"), "needs /dev/full")
    def test_output_that_cannot_be_written(self):
        with open("/dev/full", "wb") as full:
            for name, given in GOOD.items():
                self.fails(3, "cannot write", name, given=given, out=full)
            self.fails(3, "cannot write", "list", out=full)
            self.fails(3, "cannot write", "brackets", 12, out=full)

    @unittest.skipUnless(os.name == "posix", "needs POSIX")
    def test_closed_pipe(self):
        child = subprocess.Popen([PROGRAM, "brackets", "18"], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        child.stdout.read(100)
        child.stdout.close()
        message = child.stderr.read().decode()
        child.stderr.close()
        self.assertEqual(child.wait(30), 3, message)
        self.assertIn("cannot write", message)

    @unittest.skipUnless(os.name == "posix", "needs POSIX")
    def test_small_stack(self):
        stack = 256 * 1024
        n = 200000
        path = f"{n} {n - 1}\n" + "\n".join(f"{i} {i + 1}" for i in range(1, n))
        weighted = f"{n} {n - 1}\n" + "\n".join(f"{i} {i + 1} 1" for i in range(1, n)) + "\n1"
        for name in ("dfs", "bfs", "bipartite", "components"):
            self.assertEqual(algo(name, given=path, stack=stack).returncode, 0, name)
        for name in ("dijkstra", "bellman-ford"):
            self.assertEqual(algo(name, given=weighted, stack=stack).returncode, 0, name)
        self.assertEqual(algo("centroid", given=path.split("\n", 1)[0].split()[0] + "\n" + path.split("\n", 1)[1],
                              stack=stack).text, f"{n // 2} {n // 2 + 1}\n")
        falling = f"{n} " + " ".join(str(-i) for i in range(n))
        self.assertEqual(algo("inversions", "-q", given=falling, stack=stack).text, "19999900000\n")
        for method in ("merge", "quick", "heap", "counting"):
            self.assertEqual(algo("sort", "--method", method, given=falling, stack=stack).returncode, 0, method)
        self.assertEqual(algo("factorial", 3000, stack=stack).returncode, 0)
        self.assertEqual(algo("reduce", "9" * 1000, stack=stack).returncode, 0)

    def test_warning_before_long_work(self):
        # The program is stopped as soon as it has said that it will take long.
        for arguments in (("brackets", "19"), ("sort", "--method", "bubble", "--no-count"), ("factorial", "2000000")):
            child = subprocess.Popen([PROGRAM, *arguments], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                                     stderr=subprocess.PIPE)
            if arguments[0] == "sort":
                child.stdin.write(b"3 1 2 " * 60000)
            child.stdin.close()
            self.assertIn(b"this will take about", child.stderr.readline())
            child.stderr.close()
            child.kill()
            child.wait()

    @unittest.skipUnless(os.name == "posix", "needs a pseudo terminal")
    def test_questions_at_a_terminal(self):
        import pty

        for name, typed, questions, expected in (
                ("sort", b"3\n3 1\n2\n", ["the number of numbers? ", "numbers? "], "1 2 3\n"),
                ("edit-distance", b"abc\nabd\n", ["the first text? ", "the second text? "], "1\n"),
                ("dijkstra", b"2 1\n1 2 7\n1\n", ["the number of nodes? ", "edges? ", "the start? "], "0 7\n")):
            main, terminal = pty.openpty()
            os.write(main, typed)
            done = subprocess.run([PROGRAM, name], stdin=terminal, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  timeout=30)
            os.close(main)
            os.close(terminal)
            self.assertEqual(done.stdout.decode(), expected)
            for question in questions:
                self.assertIn(question, done.stderr.decode(), name)

    # -- Against the library of Python --------------------------------------------------

    def test_large_numbers(self):
        numbers = random.Random(3)
        for _ in range(20):
            a = numbers.randrange(-(10**300), 10**300)
            b = numbers.randrange(-(10**200), 10**200)
            self.solved(f"{a * b}\n", "multiply", "--", a, b)
        product = 1
        for n in range(1, 301):
            product *= n
        self.solved(f"{product}\n", "factorial", 300)

    # -- Files that belong to the program -----------------------------------------------

    def test_manual_and_completion_name_everything(self):
        manual = (SOURCE / "docs" / "algo.1").read_text(encoding="utf-8").replace("\\-", "-")
        completion = re.split(r"[^\w-]+", (SOURCE / "docs" / "algo.bash").read_text(encoding="utf-8"))
        for name in GOOD:
            self.assertIn(name, manual)
            self.assertIn(name, completion)
            for line in algo("help", name).text.split("Options of this problem:")[-1].splitlines():
                if line.startswith("  --"):
                    self.assertIn(line.split()[0], manual, name)
                    self.assertIn(line.split()[0], completion, name)


if __name__ == "__main__":
    PROGRAM = os.path.abspath(sys.argv[1])
    SOURCE = Path(sys.argv[2])
    unittest.main(argv=[sys.argv[0], *sys.argv[3:]])
