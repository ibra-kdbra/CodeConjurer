"""Tests of ai2048_browser.py. The part with a real browser needs selenium and Chrome, else it is skipped."""

import contextlib
import importlib.util
import io
import os
import pathlib
import shutil
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "python"))

import ai2048_browser  # noqa: E402
import make_test_page  # noqa: E402
import players  # noqa: E402

DRIVER = os.environ.get("CHROMEDRIVER") or shutil.which("chromedriver")


class Classes(unittest.TestCase):
    def test_board(self):
        tiles = ["tile tile-2 tile-position-1-1 tile-new", "tile tile-4 tile-position-2-1", "tile tile-8 tile-position-3-4"]
        self.assertEqual(ai2048_browser.board_from_classes(tiles), 0x1200000000000030)
        self.assertEqual(ai2048_browser.board_from_classes(["tile tile-32768 tile-position-4-4"]), 0xF)
        merging = ["tile tile-2 tile-position-1-1", "tile tile-2 tile-position-1-1", "tile tile-4 tile-position-1-1 tile-merged"]
        self.assertEqual(ai2048_browser.board_from_classes(merging), 0x2000000000000000)

    def test_other_pages(self):
        for names in ("tile", "tile tile-2", "tile tile-position-1-1", "tile tile-2 tile-position-5-1",
                      "tile tile-3 tile-position-1-1", "tile tile-65536 tile-position-1-1", "tile tile-0 tile-position-1-1"):
            with self.assertRaises(ai2048_browser.PageError, msg=names):
                ai2048_browser.board_from_classes([names])


def run_main(*words):
    """The status, the output and the messages of the command."""
    output, errors = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(output), contextlib.redirect_stderr(errors):
        status = ai2048_browser.main(list(words))
    return status, output.getvalue(), errors.getvalue()


@unittest.skipUnless(importlib.util.find_spec("selenium"), "selenium is not installed")
class NoBrowser(unittest.TestCase):
    def test_a_message_instead_of_a_traceback(self):
        status, output, errors = run_main("file:///", "--driver", os.path.join(HERE, "missing"), "--binary", "missing")
        self.assertEqual((status, output), (1, ""))
        self.assertRegex(errors, r"^ai2048_browser: the browser does not start: .+\n$")


@unittest.skipUnless(importlib.util.find_spec("selenium") and DRIVER, "selenium or chromedriver is not installed")
class Browser(unittest.TestCase):
    """One browser for all tests, because its start takes longer than everything else."""

    @classmethod
    def setUpClass(cls):
        directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(directory.cleanup)
        cls.path = pathlib.Path(directory.name, "page.html")
        from selenium import webdriver

        options = webdriver.ChromeOptions()
        options.add_argument("--headless=new")
        options.add_argument("--no-sandbox")
        cls.driver = webdriver.Chrome(options=options, service=webdriver.ChromeService(executable_path=DRIVER))
        cls.addClassCleanup(cls.driver.quit)

    def show(self, text, patience=5):
        self.path.write_text(text, encoding="utf-8")
        self.driver.get(self.path.as_uri())
        return ai2048_browser.Page(self.driver, patience)

    def test_whole_game(self):
        # The goal 32 makes sure that the message in the middle of the game appears. The game with this seed was
        # calculated by the page alone, without this script.
        page, boards = self.show(make_test_page.page(74, 32)), []
        moves, board = ai2048_browser.play(page, players.OrderedPlayer(), report=lambda _, board: boards.append(board))
        self.assertEqual(moves, 80)
        self.assertEqual(len(boards), 80)
        self.assertIsNone(players.OrderedPlayer().pick_move(board))
        state = page.read()
        self.assertEqual(page.message(state), "over")
        self.assertEqual(state["score"], "584")

    def test_other_pages(self):
        still = '<div class="tile-container"><p class="tile tile-2 tile-position-2-2">2</p></div>'
        for text, message in (
            ("<p>Hello", "this is not a page with 2048"),
            ('<div class="tile-container"><p class="tile big">2</p></div>', "a tile has the classes"),
            ('<div class="tile-container"></div>', "no tile appeared"),
            (still, "did not react to the key for left"),
        ):
            with self.assertRaisesRegex(ai2048_browser.PageError, message):
                ai2048_browser.play(self.show(text, 0.2), players.OrderedPlayer())

    def test_command_line(self):
        self.path.write_text(make_test_page.page(1), encoding="utf-8")
        browser = ("--headless", "--driver", DRIVER, "--browser-option=--no-sandbox", "--player", "ordered")
        status, output, errors = run_main(self.path.as_uri(), *browser, "--moves", "5")
        self.assertEqual((status, errors), (0, ""))
        self.assertRegex(output, r"^ordered: 5 moves, largest tile \d+, score \d+\n$")
        status, output, errors = run_main("no address", *browser)
        self.assertEqual((status, output), (1, ""))
        self.assertRegex(errors, r"^ai2048_browser: no address: .+\n$")


if __name__ == "__main__":
    unittest.main()
