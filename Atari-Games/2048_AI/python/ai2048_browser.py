"""Lets a computer player play 2048 on a web page.

The page must show the game in the usual way: every tile is an element with the
classes "tile", "tile-VALUE" and "tile-position-COLUMN-ROW" (counted from 1), and
the end of the game is an element "game-message" that gets the class "game-over"
or "game-won". The arrow keys move the tiles.

Only this one page is opened, and only arrow keys are sent to it. After 2048 the
button "keep-playing-button" of the page is pressed, if there is one.
"""

import argparse
import re
import sys
import time

import players

MOVE_NAMES = ("left", "up", "right", "down")
LARGEST_TILE = 32768

READ_PAGE = """
const message = document.querySelector('.game-message');
return {
    container: document.querySelector('.tile-container') !== null,
    tiles: Array.from(document.querySelectorAll('.tile-container .tile'), tile => tile.className),
    message: message === null ? null : message.className,
    score: (document.querySelector('.score-container') || {textContent: ''}).textContent,
};
"""


class PageError(Exception):
    """The page does not look as expected, or does not react."""


def board_from_classes(tiles):
    """The number for a board, from the class names of all tiles.

    While two tiles merge, the old ones and the new one are in the same cell; the largest value counts.
    """
    values = {}
    for names in tiles:
        value = re.search(r"(?:^| )tile-(\d+)(?: |$)", names)
        place = re.search(r"(?:^| )tile-position-([1-4])-([1-4])(?: |$)", names)
        if not value or not place:
            raise PageError(f'a tile has the classes "{names}"; tile-VALUE and tile-position-COLUMN-ROW are expected')
        number = int(value[1])
        if number < 2 or number & (number - 1):
            raise PageError(f"there is a tile {number}, which is not a power of two")
        if number > LARGEST_TILE:
            raise PageError(f"a tile {number} does not fit into a board of the players, the largest one is {LARGEST_TILE}")
        cell = int(place[1]), int(place[2])
        values[cell] = max(values.get(cell, 0), number)
    board = 0
    for row in range(1, 5):
        for column in range(1, 5):
            number = values.get((column, row), 0)
            board = board << 4 | (number.bit_length() - 1 if number else 0)
    return board


class Page:
    """The game in the browser."""

    def __init__(self, driver, patience):
        self.driver = driver
        self.patience = patience

    def read(self):
        state = self.driver.execute_script(READ_PAGE)
        if not state["container"]:
            raise PageError('there is no element with the class "tile-container"; this is not a page with 2048')
        return state

    def settled(self, before=None):
        """The board and the message when the board does not change any more, and is different from `before`."""
        end = time.monotonic() + self.patience
        last = None
        while time.monotonic() < end:
            state = self.read()
            board = board_from_classes(state["tiles"])
            if board == last and board not in (0, before):
                return board, self.message(state)
            last = board
            time.sleep(0.01)
        if before is None:
            raise PageError("no tile appeared")
        return last, self.message(self.read())

    @staticmethod
    def message(state):
        """The end of the game that the page shows: "over", "won" or nothing."""
        names = (state["message"] or "").split()
        return "over" if "game-over" in names else "won" if "game-won" in names else ""

    def press(self, move):
        from selenium.webdriver.common.by import By
        from selenium.webdriver.common.keys import Keys

        key = (Keys.ARROW_LEFT, Keys.ARROW_UP, Keys.ARROW_RIGHT, Keys.ARROW_DOWN)[move]
        self.driver.find_element(By.TAG_NAME, "body").send_keys(key)

    def go_on_after_2048(self):
        from selenium.webdriver.common.by import By

        buttons = self.driver.find_elements(By.CSS_SELECTOR, ".game-message .keep-playing-button")
        if not buttons or not buttons[0].is_displayed():
            return False
        buttons[0].click()
        return True


def play(page, player, most_moves=None, report=lambda moves, board: None):
    """Plays until the end of the game and returns the number of moves and the last board."""
    board, message = page.settled()
    moves = 0
    while most_moves is None or moves < most_moves:
        if message == "over" or (message == "won" and not page.go_on_after_2048()):
            break
        move = player.pick_move(board)
        if move is None:
            break
        page.press(move)
        after, message = page.settled(before=board)
        if after == board:
            raise PageError(f"the page did not react to the key for {MOVE_NAMES[move]}")
        board = after
        moves += 1
        report(moves, board)
    return moves, board


def open_browser(arguments):
    from selenium import webdriver

    chrome = arguments.browser == "chrome"
    options = webdriver.ChromeOptions() if chrome else webdriver.FirefoxOptions()
    if arguments.headless:
        options.add_argument("--headless=new" if chrome else "-headless")
    if arguments.binary:
        options.binary_location = arguments.binary
    for extra in arguments.browser_option:
        options.add_argument(extra)
    if chrome:
        service = webdriver.ChromeService(executable_path=arguments.driver)
        return webdriver.Chrome(options=options, service=service)
    service = webdriver.FirefoxService(executable_path=arguments.driver)
    return webdriver.Firefox(options=options, service=service)


def main(words=None):
    parser = argparse.ArgumentParser(prog="ai2048_browser", description=__doc__.split("\n\n", maxsplit=1)[0])
    parser.add_argument("address", help="for example file:///home/me/2048.html")
    parser.add_argument("--player", default="expectimax:p=0.01,rating=monotonicity", help='as in "ai2048 list"')
    parser.add_argument("--moves", type=int, help="end after this many moves")
    parser.add_argument("--patience", type=float, default=5, help="seconds to wait for the page, usually 5")
    parser.add_argument("--browser", choices=("chrome", "firefox"), default="chrome")
    parser.add_argument("--headless", action="store_true", help="without a window")
    parser.add_argument("--driver", help="path of chromedriver or geckodriver, if selenium does not find it")
    parser.add_argument("--binary", help="path of the browser, if selenium does not find it")
    parser.add_argument("--browser-option", action="append", default=[], help="given to the browser, may be repeated")
    arguments = parser.parse_args(words)
    try:
        player = players.from_text(arguments.player)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    try:
        from selenium.common.exceptions import WebDriverException
    except ImportError:
        sys.exit("ai2048_browser: selenium is missing; install it with: pip install selenium")

    driver = None
    try:
        driver = open_browser(arguments)
        driver.get(arguments.address)
        page = Page(driver, arguments.patience)
        moves, board = play(page, player, arguments.moves)
        largest = max(board >> shift & 15 for shift in range(0, 64, 4))
        print(f"{player.name}: {moves} moves, largest tile {1 << largest}, score {page.read()['score'].strip() or 'unknown'}")
    except PageError as error:
        print(f"ai2048_browser: {arguments.address}: {error}", file=sys.stderr)
        return 3
    except WebDriverException as error:
        # The first line says what is wrong, the others are places in the browser.
        reason = (error.msg or type(error).__name__).splitlines()[0]
        what = "the browser does not start" if driver is None else arguments.address
        print(f"ai2048_browser: {what}: {reason}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("ai2048_browser: ended early", file=sys.stderr)
        return 130
    finally:
        if driver is not None:
            driver.quit()
    return 0


if __name__ == "__main__":
    sys.exit(main())
