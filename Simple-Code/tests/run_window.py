"""Tests the window program from outside, without a display.

Usage: run_window.py PROGRAM SOURCE_DIRECTORY
"""

import os
import pathlib
import re
import struct
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree

PROGRAM = os.path.abspath(sys.argv[1])
SOURCE = pathlib.Path(sys.argv[2]).resolve()
PAGES = ["linked-list", "stack", "ring-queue", "heap", "search-tree", "trie", "two-stacks", "binary-tree", "four-wheels"]

# The program has to find out by itself that there is no display.
ENVIRONMENT = {
    name: value for name, value in os.environ.items() if name not in ("DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM")
}


def run(*arguments):
    return subprocess.run([PROGRAM, *arguments], env=ENVIRONMENT, stdin=subprocess.DEVNULL, capture_output=True, timeout=60, check=False)


def png_size(path):
    data = pathlib.Path(path).read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    return struct.unpack(">II", data[16:24])


class Program(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = pathlib.Path(directory.name)

    def test_help_and_version(self):
        result = run("--help")
        self.assertEqual(result.returncode, 0)
        manual = (SOURCE / "docs" / "algoview.1").read_text(encoding="utf-8").replace("\\-", "-")
        options = set(re.findall(r"--[a-z]+", result.stdout.decode()))
        self.assertGreater(len(options), 6)
        for option in options:
            self.assertIn(option, manual)
        for page in PAGES:
            self.assertIn(page, manual)
        self.assertRegex(run("--version").stdout.decode(), r"^algoview \d+\.\d+\.\d+\n$")

    def test_wrong_arguments(self):
        for arguments in (["--unknown"], ["file.txt"], ["--page"], ["--page", "poem"], ["--theme", "pink"], ["--size", "3"], ["-platform", "x"]):
            result = run(*arguments)
            self.assertEqual(result.returncode, 2, arguments)
            self.assertEqual(result.stdout, b"")
            self.assertIn(b"algoview: ", result.stderr)

    def test_pictures_of_all_pages(self):
        for page in PAGES:
            png = self.directory / (page + ".png")
            svg = self.directory / (page + ".svg")
            result = run("--page", page, "--example", "--size", "900x650", "--screenshot", str(png))
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(png_size(png), (900, 650))
            self.assertGreater(png.stat().st_size, 5000)
            self.assertEqual(run("--page", page, "--example", "--theme", "dark", "--screenshot", str(svg)).returncode, 0)
            self.assertTrue(xml.etree.ElementTree.parse(svg).getroot().tag.endswith("svg"))

    def test_the_pictures_in_the_documentation_are_up_to_date(self):
        def texts(file):
            return [element.text for element in xml.etree.ElementTree.parse(file).getroot() if element.tag.endswith("text")]

        for page in PAGES:
            fresh = self.directory / "fresh.svg"
            run("--page", page, "--example", "--screenshot", str(fresh))
            self.assertEqual(texts(SOURCE / "docs" / "pictures" / (page + ".svg")), texts(fresh), page)

    def test_the_same_arguments_give_the_same_picture(self):
        for name in ("a.png", "b.png"):
            run("--page", "heap", "--example", "--screenshot", str(self.directory / name))
        self.assertEqual((self.directory / "a.png").read_bytes(), (self.directory / "b.png").read_bytes())

    def test_files_choose_their_page(self):
        svg = self.directory / "picture.svg"
        own = self.directory / "own.txt"
        own.write_text("# algoview 1 stack\nDATA:\n101,102\n", encoding="utf-8")
        markdown = self.directory / "trees.md"
        markdown.write_text("# Trees\n\nThe first one:\n\n201,202,203\n", encoding="utf-8")
        for file, texts in (
            (SOURCE / "examples" / "list.txt", ["4", "8", "15", "16", "23", "42", "START"]),
            (SOURCE / "examples" / "tree.txt", ["5", "2", "9", "7", "14", "6", "8", "11", "10"]),
            (own, ["101", "102", "TOP"]),
            (markdown, ["201", "202", "203"]),
        ):
            result = run("--open", str(file), "--screenshot", str(svg))
            self.assertEqual(result.returncode, 0, result.stderr)
            found = [element.text for element in xml.etree.ElementTree.parse(svg).getroot() if element.tag.endswith("text")]
            for text in texts:
                self.assertIn(text, found, file)

    def test_files_that_cannot_be_used(self):
        picture = self.directory / "picture.png"
        bad = self.directory / "bad.txt"
        bad.write_text("DATA:\n1,x\n", encoding="utf-8")
        for file in (self.directory / "missing.txt", self.directory, bad):
            result = run("--open", str(file), "--screenshot", str(picture))
            self.assertEqual(result.returncode, 3, file)
            self.assertFalse(picture.exists())
            self.assertIn(b"algoview: ", result.stderr)
        result = run("--example", "--screenshot", str(self.directory / "missing" / "picture.png"))
        self.assertEqual(result.returncode, 3)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0], *sys.argv[3:]])
