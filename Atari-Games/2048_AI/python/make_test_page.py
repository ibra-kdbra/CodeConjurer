"""Writes a small page with the game 2048 for tests of ai2048_browser.py.

    python3 make_test_page.py 2048.html [SEED [GOAL]]

The page needs no server and no other file. The new tiles depend on the seed. The
page says "won" at the tile GOAL, usually 2048.
"""

import sys

PAGE = """<!DOCTYPE html>
<html lang="en">
<meta charset="utf-8">
<title>2048 for tests</title>
<style>
body { font: 16px sans-serif; background: #15171c; color: #eee; }
.tile-container { position: relative; width: 320px; height: 320px; background: #2a2e37; }
.tile { position: absolute; width: 72px; line-height: 72px; text-align: center; background: #246b45; }
COLUMNS_AND_ROWS
.game-message { display: none; }
.game-message.game-over, .game-message.game-won { display: block; }
</style>
<p>Points: <span class="score-container">0</span></p>
<div class="tile-container"></div>
<div class="game-message"><span></span> <button class="keep-playing-button">Keep going</button></div>
<script>
'use strict';
let state = SEEDn, points = 0, over = false, won = false, keep = false;
let cells = Array.from({length: 4}, () => [0, 0, 0, 0]);  // cells[row][column]

function random(limit) {  // xorshift
    const mask = (1n << 64n) - 1n;
    state ^= state << 13n & mask;
    state ^= state >> 7n;
    state ^= state << 17n & mask;
    return Number((state >> 11n) % BigInt(limit));
}

function addTile() {
    const free = [];
    cells.forEach((row, y) => row.forEach((value, x) => { if (value === 0) free.push([y, x]); }));
    const [y, x] = free[random(free.length)];
    cells[y][x] = random(10) === 0 ? 4 : 2;
}

// Each of the four lines in the direction of the move, as lists of [row, column], beginning at the wall.
function lines(key) {
    const four = [0, 1, 2, 3];
    return four.map(line => four.map(step => ({
        ArrowLeft: [line, step], ArrowRight: [line, 3 - step], ArrowUp: [step, line], ArrowDown: [3 - step, line],
    })[key]));
}

function move(key) {
    let changed = false;
    for (const line of lines(key)) {
        const before = line.map(([y, x]) => cells[y][x]);
        const tiles = before.filter(value => value !== 0), after = [];
        for (let i = 0; i < tiles.length; ++i) {
            if (tiles[i] === tiles[i + 1]) {
                after.push(2 * tiles[i]);
                points += 2 * tiles[i++];
            } else {
                after.push(tiles[i]);
            }
        }
        while (after.length < 4) after.push(0);
        line.forEach(([y, x], i) => { cells[y][x] = after[i]; });
        changed = changed || after.some((value, i) => value !== before[i]);
    }
    return changed;
}

function possible() {
    const saved = JSON.stringify(cells), before = points;
    const any = ['ArrowLeft', 'ArrowUp', 'ArrowRight', 'ArrowDown'].some(move);
    cells = JSON.parse(saved);
    points = before;
    return any;
}

function show() {
    const container = document.querySelector('.tile-container');
    container.replaceChildren();
    cells.forEach((row, y) => row.forEach((value, x) => {
        if (value === 0) return;
        const tile = document.createElement('div');
        tile.className = `tile tile-${value} tile-position-${x + 1}-${y + 1}`;
        tile.textContent = value;
        container.append(tile);
    }));
    document.querySelector('.score-container').textContent = points;
    const message = document.querySelector('.game-message');
    message.className = 'game-message' + (over ? ' game-over' : won && !keep ? ' game-won' : '');
    message.querySelector('span').textContent = over ? 'Game over' : 'You have made it';
}

document.addEventListener('keydown', event => {
    if (!event.key.startsWith('Arrow') || over || (won && !keep)) return;
    event.preventDefault();
    if (!move(event.key)) return;
    addTile();
    won = won || cells.flat().some(value => value >= GOAL);
    over = !possible();
    setTimeout(show, 15);  // as slow as a page with animations
});
document.querySelector('.keep-playing-button').addEventListener('click', () => { keep = true; show(); });
addTile();
addTile();
show();
</script>
</html>
"""


def page(seed=1, goal=2048):
    places = "\n".join(
        f".tile-position-{column}-{row} {{ left: {80 * column - 76}px; top: {80 * row - 76}px; }}"
        for row in range(1, 5)
        for column in range(1, 5)
    )
    text = PAGE.replace("COLUMNS_AND_ROWS", places)
    return text.replace("SEED", str(seed * 2654435761 % 2**64 or 1)).replace("GOAL", str(goal))


if __name__ == "__main__":
    if not 2 <= len(sys.argv) <= 4:
        sys.exit(__doc__)
    with open(sys.argv[1], "w", encoding="utf-8") as file:
        file.write(page(*map(int, sys.argv[2:])))
