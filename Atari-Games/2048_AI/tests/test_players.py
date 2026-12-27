"""Tests of the Python module: python3 -m unittest test_players (with the module in the path)."""

import threading
import time
import unittest

import players

BOARD = 0x1200000000000030
FINISHED = 0x1212212112122121


def moved_row(row):
    """A row of four powers after a move towards its first cell."""
    tiles, result = [power for power in row if power], []
    while tiles:
        power = tiles.pop(0)
        if tiles and tiles[0] == power and power < 15:
            tiles.pop(0)
            power += 1
        result.append(power)
    return result + [0] * (4 - len(result))


def possible(board, move):
    cells = [[board >> 4 * (15 - 4 * row - column) & 15 for column in range(4)] for row in range(4)]
    lines = cells if move in (0, 2) else [list(line) for line in zip(*cells)]
    if move in (2, 3):
        lines = [line[::-1] for line in lines]
    return any(moved_row(line) != list(line) for line in lines)


def all_players():
    simple = [players.OrderedPlayer(), players.RandomPlayer(), players.RotatingPlayer(), players.SpamCornerPlayer()]
    rated = []
    for heuristic in range(8):
        rated += [
            players.RandomTrialsStrategy(2, 2, heuristic),
            players.MinimaxStrategy(2, heuristic),
            players.ExpectimaxDepthStrategy(2, heuristic),
            players.ExpectimaxProbabilityStrategy(0.2, heuristic),
        ]
    return simple + [players.MonteCarloPlayer(5)] + rated


class Players(unittest.TestCase):
    def test_moves_are_possible(self):
        boards = [BOARD, 0x1111111111111111, 0xFFFFFFFFFFFFFFF0, 0xFEFEEFEFFEFEEFEE, 0x1000000000000000]
        for player in all_players():
            for board in boards:
                move = player.pick_move(board)
                self.assertIn(move, (0, 1, 2, 3))
                self.assertTrue(possible(board, move), f"{player.name} {board:016x} {move}")

    def test_finished_board(self):
        for player in all_players():
            for board in (FINISHED, 0, 2**64 - 1):
                self.assertIsNone(player.pick_move(board), player.name)

    def test_simple_rules(self):
        self.assertEqual(players.OrderedPlayer().pick_move(BOARD), 0 if possible(BOARD, 0) else 1)
        self.assertEqual(players.OrderedPlayer().pick_move(0x1000200010002000), 2)
        rotating = players.RotatingPlayer()
        self.assertEqual([rotating.pick_move(0x0000011001100000) for _ in range(5)], [1, 2, 3, 0, 1])

    def test_names(self):
        self.assertEqual(players.ExpectimaxDepthStrategy(3, 2).name, "corner-expmx(d=3)")
        self.assertEqual(players.MinimaxStrategy(-1, 1).name, "merge-mnmx(d=-1)")
        self.assertEqual(players.RandomTrialsStrategy(3, 5, 0).name, "score-rnd_t(d=3 t=5)")
        self.assertEqual(players.MonteCarloPlayer(trials=500).name, "monte_carlo (t=500)")
        self.assertEqual(players.ExpectimaxProbabilityStrategy(probability=0.005, heuristic=7).name,
                         "monotonicity-expmx(p=0.005)")
        self.assertEqual(players.ExpectimaxProbabilityStrategy(1, 7).name, "monotonicity-expmx(p=1)")
        self.assertEqual(players.HEURISTICS, ("score", "merge", "corner", "wall_gap", "full_wall", "strict_wall",
                                              "skewed_corner", "monotonicity"))

    def test_from_text(self):
        player = players.from_text("expectimax:depth=2,rating=corner")
        self.assertEqual(player.pick_move(BOARD), players.ExpectimaxDepthStrategy(2, 2).pick_move(BOARD))
        with self.assertRaisesRegex(ValueError, "there is no player"):
            players.from_text("chess")
        with self.assertRaises(OSError):
            players.from_text("model:/does/not/exist")

    def test_wrong_arguments(self):
        wrong = [
            lambda: players.MonteCarloPlayer(0),
            lambda: players.MonteCarloPlayer(1000001),
            lambda: players.MonteCarloPlayer(-(10**30)),
            lambda: players.RandomTrialsStrategy(0, 5, 0),
            lambda: players.RandomTrialsStrategy(8, 1000, 0),
            lambda: players.RandomTrialsStrategy(2, 5, 8),
            lambda: players.MinimaxStrategy(-2, 0),
            lambda: players.MinimaxStrategy(2, -1),
            lambda: players.ExpectimaxDepthStrategy(9, 0),
            lambda: players.ExpectimaxDepthStrategy(10**30, 0),
            lambda: players.ExpectimaxProbabilityStrategy(0.0, 0),
            lambda: players.ExpectimaxProbabilityStrategy(1.5, 0),
            lambda: players.ExpectimaxProbabilityStrategy(float("nan"), 0),
            lambda: players.OrderedPlayer().pick_move(-1),
            lambda: players.OrderedPlayer().pick_move(2**64),
            lambda: players.RandomPlayer().seed(-1),
        ]
        for number, call in enumerate(wrong):
            with self.assertRaises(ValueError, msg=number):
                call()
        for call in (lambda: players.OrderedPlayer().pick_move("1"), lambda: players.OrderedPlayer().pick_move(1.5),
                     lambda: players.MonteCarloPlayer("many"), lambda: players.MonteCarloPlayer()):
            with self.assertRaises(TypeError):
                call()

    def test_random_numbers(self):
        def moves(player):
            return [player.pick_move(0x0000011001100000) for _ in range(100)]

        one, two = players.RandomPlayer(), players.RandomPlayer()
        self.assertNotEqual(moves(one), moves(two))
        one.seed(5)
        two.seed(5)
        self.assertEqual(moves(one), moves(two))

    def test_other_threads_go_on(self):
        player = players.MonteCarloPlayer(20000)
        count, done = 0, threading.Event()

        def calculate():
            player.pick_move(BOARD)
            done.set()

        thread = threading.Thread(target=calculate)
        thread.start()
        while not done.is_set():
            count += 1
            time.sleep(0.001)
        thread.join()
        self.assertGreater(count, 10, "the interpreter was blocked")


if __name__ == "__main__":
    unittest.main()
