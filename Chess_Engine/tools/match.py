#!/usr/bin/env python3
"""Play a match between chess_uci and another UCI engine, with a real clock.

Each opening is played twice, with the colors reversed. The clocks are kept by
this script: an engine that exceeds its time or plays an illegal move loses the
game, and it is counted in the report.

    pip install chess
    python3 match.py path/to/chess_uci /usr/games/stockfish --games 100 --tc 10+0.1 \\
        --opponent-option UCI_LimitStrength=true --opponent-option UCI_Elo=2000
"""

import argparse
import asyncio
import math
import sys
import time
from concurrent.futures import ProcessPoolExecutor

import chess
import chess.engine
import chess.pgn

OPENINGS = """
e2e4 e7e5 g1f3 b8c6 f1b5 a7a6
e2e4 e7e5 g1f3 b8c6 f1c4 f8c5
e2e4 e7e5 g1f3 g8f6 f3e5 d7d6
e2e4 e7e5 b1c3 g8f6 f2f4 d7d5
e2e4 c7c5 g1f3 d7d6 d2d4 c5d4
e2e4 c7c5 g1f3 b8c6 d2d4 c5d4
e2e4 c7c5 b1c3 b8c6 g2g3 g7g6
e2e4 c7c5 c2c3 g8f6 e4e5 f6d5
e2e4 e7e6 d2d4 d7d5 b1c3 f8b4
e2e4 e7e6 d2d4 d7d5 b1d2 g8f6
e2e4 c7c6 d2d4 d7d5 b1c3 d5e4
e2e4 c7c6 d2d4 d7d5 e4e5 c8f5
e2e4 d7d5 e4d5 d8d5 b1c3 d5a5
e2e4 g8f6 e4e5 f6d5 d2d4 d7d6
e2e4 d7d6 d2d4 g8f6 b1c3 g7g6
d2d4 d7d5 c2c4 e7e6 b1c3 g8f6
d2d4 d7d5 c2c4 c7c6 g1f3 g8f6
d2d4 d7d5 c2c4 d5c4 g1f3 g8f6
d2d4 g8f6 c2c4 e7e6 b1c3 f8b4
d2d4 g8f6 c2c4 e7e6 g1f3 b7b6
d2d4 g8f6 c2c4 g7g6 b1c3 f8g7
d2d4 g8f6 c2c4 g7g6 b1c3 d7d5
d2d4 g8f6 c2c4 c7c5 d4d5 e7e6
d2d4 f7f5 g2g3 g8f6 f1g2 e7e6
c2c4 e7e5 b1c3 g8f6 g1f3 b8c6
c2c4 c7c5 g1f3 g8f6 b1c3 d7d5
g1f3 d7d5 g2g3 g8f6 f1g2 c7c6
e2e4 e7e5 g1f3 b8c6 d2d4 e5d4
e2e4 g7g6 d2d4 f8g7 b1c3 d7d6
d2d4 d7d5 c1f4 g8f6 e2e3 c7c5
""".strip().splitlines()


def play_game(job):
    """Return the points of the first engine, how the game ended, who lost it, the lowest clock of
    the first engine, the game itself, and the seconds spent on each move by both engines."""
    commands, options, opening, first_is_white, base, increment = job
    engines = []
    try:
        for command, engine_options in zip(commands, options):
            engine = chess.engine.SimpleEngine.popen_uci(command, timeout=30)
            # Before anything else can fail: an engine that isn't closed never lets the script end
            engines.append(engine)
            engine.configure(engine_options)
        by_color = {chess.WHITE: engines[0 if first_is_white else 1], chess.BLACK: engines[1 if first_is_white else 0]}
        board = chess.Board()
        for move in opening.split():
            board.push_uci(move)
        clocks = {chess.WHITE: base, chess.BLACK: base}
        lowest = {chess.WHITE: base, chess.BLACK: base}
        used = {chess.WHITE: [], chess.BLACK: []}
        winner = None
        while True:
            outcome = board.outcome(claim_draw=True)
            if outcome:
                winner, reason = outcome.winner, outcome.termination.name.lower()
                break
            color = board.turn
            limit = chess.engine.Limit(
                white_clock=clocks[chess.WHITE], black_clock=clocks[chess.BLACK],
                white_inc=increment, black_inc=increment,
            )
            before = time.perf_counter()
            try:
                move = by_color[color].play(board, limit).move
            except (chess.engine.EngineError, TimeoutError, asyncio.TimeoutError) as error:
                winner, reason = not color, f"illegal move or crash ({str(error) or 'no answer'})"
                break
            used[color].append(time.perf_counter() - before)
            clocks[color] -= used[color][-1]
            lowest[color] = min(lowest[color], clocks[color])
            if clocks[color] < 0:
                winner, reason = not color, "time forfeit"
                break
            # An engine that has nothing to play says 0000, which python-chess reads
            # as a null move: pushing it would let the engine pass its turn
            if not move:
                winner, reason = not color, "no move"
                break
            clocks[color] += increment
            board.push(move)
    finally:
        for engine in engines:
            try:
                engine.quit()
            except (chess.engine.EngineError, TimeoutError, asyncio.TimeoutError):
                engine.close()  # it has already crashed or hangs, which was counted above

    first_color = chess.WHITE if first_is_white else chess.BLACK
    points = 0.5 if winner is None else float(winner == first_color)
    game = chess.pgn.Game.from_board(board)
    names = ("chess_uci", "opponent")
    game.headers["White"], game.headers["Black"] = names if first_is_white else names[::-1]
    game.headers["Result"] = "1/2-1/2" if winner is None else "1-0" if winner else "0-1"
    game.headers["Termination"] = reason
    guilty = None if winner is None else "chess_uci" if winner != first_color else "opponent"
    return points, reason, guilty, lowest[first_color], str(game), used[first_color], used[not first_color]


def option(text):
    name, separator, value = text.partition("=")
    if not name or not separator:
        raise argparse.ArgumentTypeError(f"expected NAME=VALUE instead of '{text}'")
    return name, value


def time_control(text):
    base, _, increment = text.partition("+")
    try:
        base, increment = float(base), float(increment or 0)
    except ValueError:
        base = -1
    # An infinite clock would be refused by the engines
    if not (0 < base < 1e6 and 0 <= increment < 1e6):
        raise argparse.ArgumentTypeError(f"expected SECONDS+INCREMENT instead of '{text}'")
    return base, increment


def positive(text):
    if not text.isdecimal() or int(text) == 0:
        raise argparse.ArgumentTypeError(f"expected a positive number instead of '{text}'")
    return int(text)


def elo(score):
    score = min(max(score, 1e-3), 1 - 1e-3)
    return -400 * math.log10(1 / score - 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("engine")
    parser.add_argument("opponent")
    parser.add_argument("--games", type=positive, default=2 * len(OPENINGS))
    parser.add_argument("--tc", type=time_control, default="10+0.1", help="seconds for the game + seconds for each move")
    parser.add_argument("--option", type=option, action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--opponent-option", type=option, action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--jobs", type=positive, default=1, help="games played at the same time")
    parser.add_argument("--pgn", help="save the games in this file")
    args = parser.parse_args()

    base, increment = args.tc
    options = (dict(args.option), dict(args.opponent_option))
    jobs = [
        ((args.engine, args.opponent), options, OPENINGS[i // 2 % len(OPENINGS)], i % 2 == 0, base, increment)
        for i in range(args.games)
    ]
    results = []
    with ProcessPoolExecutor(args.jobs) as executor:
        try:
            for result in executor.map(play_game, jobs):
                results.append(result)
                if args.pgn:
                    with open(args.pgn, "a", encoding="utf-8") as file:
                        file.write(result[4] + "\n\n")
                print(f"game {len(results)}/{len(jobs)}: {result[0]} ({result[1]})", file=sys.stderr)
        except (OSError, chess.engine.EngineError, asyncio.TimeoutError) as error:
            executor.shutdown(cancel_futures=True)
            sys.exit(f"The match can't be played: {error or 'no answer from an engine'}")

    points = [result[0] for result in results]
    count = len(points)
    score = sum(points) / count
    deviation = math.sqrt(sum((point - score) ** 2 for point in points) / count / count)
    faults = {
        name: sum(result[2] == name and result[1].startswith(("illegal", "time", "no move")) for result in results)
        for name in ("chess_uci", "opponent")
    }
    print(f"chess_uci - opponent, {count} games at {base:g}+{increment:g}: "
          f"+{points.count(1.0)} ={points.count(0.5)} -{points.count(0.0)}, {100 * score:.1f}%")
    if deviation > 0:
        print(f"Elo difference: {elo(score):+.0f} "
              f"(95% interval: {elo(score - 1.96 * deviation):+.0f} to {elo(score + 1.96 * deviation):+.0f})")
    else:
        print("Elo difference: unknown, all the games had the same result")
    print(f"Games lost on time, by an illegal move, a crash or the lack of a move: "
          f"{faults['chess_uci']} by chess_uci, {faults['opponent']} by the opponent")
    # A "Move Overhead" near the increment leaves almost no time to some engines: it shows here
    means = [1000 * sum(times) / max(1, len(times)) for times in (sum((r[i] for r in results), []) for i in (5, 6))]
    print(f"Mean time of a move: {means[0]:.0f} ms by chess_uci, {means[1]:.0f} ms by the opponent")
    print(f"Lowest clock of chess_uci: {min(result[3] for result in results):.2f} s")


if __name__ == "__main__":
    main()
