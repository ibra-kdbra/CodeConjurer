#!/usr/bin/env python3
"""Compare the legal moves and the positions of chess_uci with those of python-chess.

Random games are played from several positions. At each move, both programs must
agree on the list of legal moves and on the FEN string (castling rights, en
passant square, clocks).

    pip install chess
    python3 compare_movegen.py path/to/chess_uci --positions 20000
"""

import argparse
import random
import subprocess
import sys

import chess

STARTS = [
    chess.STARTING_FEN,
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
    "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "4k3/pppppppp/8/8/8/8/PPPPPPPP/4K3 w - - 0 1",
    "8/PPPk4/8/8/8/8/4Kppp/8 w - - 0 1",
    "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
]


class Engine:
    def __init__(self, path):
        try:
            self.process = subprocess.Popen(
                [path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1
            )
        except OSError as error:
            sys.exit(f"The engine can't be started: {error}")

    def ask(self, *commands):
        """Send some commands, and return the lines of the answer."""
        self.process.stdin.write("\n".join(commands) + "\n")
        lines = []
        for line in self.process.stdout:
            lines.append(line.strip())
            if line.startswith("Nodes searched"):
                return lines
        sys.exit("The engine stopped")

    def quit(self):
        self.process.stdin.write("quit\n")
        return self.process.wait(timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("engine")
    parser.add_argument("--positions", type=int, default=20000)
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()

    generator = random.Random(args.seed)
    engine = Engine(args.engine)
    checked = moves_checked = games = 0
    while checked < args.positions:
        start = STARTS[games % len(STARTS)]
        board = chess.Board(start)
        games += 1
        while checked < args.positions and board.ply() < 400:
            history = " ".join(move.uci() for move in board.move_stack)
            # Give either the moves or the resulting position, to test both
            if generator.random() < 0.5:
                command = f"position fen {board.fen()}"
            else:
                command = f"position fen {start}" + (f" moves {history}" if history else "")
            lines = engine.ask(command, "d", "go perft 1")
            fen = next(line[5:] for line in lines if line.startswith("Fen: "))
            moves = sorted(line.split(":")[0] for line in lines if line.endswith(": 1") and len(line) <= 8)
            expected = sorted(move.uci() for move in board.legal_moves)
            if moves != expected or fen != board.fen():
                print(f"Difference after: {command}")
                print(f"  python-chess: {board.fen()}\n  chess_uci:    {fen}")
                print(f"  missing moves: {sorted(set(expected) - set(moves))}")
                print(f"  illegal moves: {sorted(set(moves) - set(expected))}")
                sys.exit(1)
            checked += 1
            moves_checked += len(moves)
            if not expected:
                break
            board.push(chess.Move.from_uci(generator.choice(expected)))

    if engine.quit() != 0:
        sys.exit("The engine didn't end properly")
    print(f"{checked} positions from {games} games, {moves_checked} legal moves: no difference")


if __name__ == "__main__":
    main()
