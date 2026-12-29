# grid-path

What is the shortest way through a grid with blocked cells?

## Input

One line for each row, with numbers separated by commas; 0 is free, all others are blocked. A comma at the end
of a line is allowed. On the command line: one value for each row. `--from` and `--to` give the start and the
goal as ROW,COLUMN from 0.

## Output

The number of moves to one of the four neighbours, then the picture: `S` start, `G` goal, `*` way, `#` blocked,
`.` free, and with `--visited` `+` for other cells that the search looked at. `none` if there is no way.

## Example

```input
0,0,0,0,0
0,1,1,1,0
0,0,0,1,0
1,1,0,1,0
```
```output
7
S****
.###*
...#*
##.#G
```

    $ algo grid-path --from 0,2 --to 2,2 0,0,0,0 1,1,1,0 0,0,0,0
    4
    ..S*
    ###*
    ..G*

    $ algo grid-path 0,1 1,0
    none

## By hand

In the example the lower right corner can only be reached along the upper and the right edge: 4 moves to the
right and 3 down.

## Method

A* looks at the cell first for which the moves so far plus an estimate of the rest are smallest. The estimate
is the number of rows plus the number of columns to the goal.

## Why it is right

The estimate is never too large, because one move changes the row or the column by one. So when the goal is
looked at, no other cell can still lead to a shorter way.

## Time and memory

Time O(cells * log(cells)), memory O(cells).

## Limits

If diagonal moves were allowed, this estimate would be too large and the way might not be the shortest.

Source: src/methods/grid_path.cpp
