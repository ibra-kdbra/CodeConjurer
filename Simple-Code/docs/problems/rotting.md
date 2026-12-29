# rotting

Each minute the four neighbours of a rotten orange rot. When are all rotten?

## Input

`ROWS COLUMNS` and the grid: 0 is an empty place, 1 a fresh orange, 2 a rotten one.

## Output

The number of minutes; 0 if there is no fresh orange. `none` if some orange is never reached.

## Example

```input
3 4
2 1 1 0
0 1 0 1
1 1 1 1
```
```output
6
```

    $ algo rotting 1 3 2 0 1
    none

## By hand

The rotten orange is in the upper left corner. The way to the last one, on the right in the second row,
leads down through the second column and along the last row: 6 steps, so 6 minutes. `--steps` shows
the grid after each minute.

## Method

Breadth first search from all rotten oranges at once. Each round is one minute: the oranges that rot in
it are the fresh neighbours of those from the round before.

## Why it is right

An orange rots after as many minutes as it is steps away from the nearest rotten one, and breadth first
search finds exactly these distances.

## Time and memory

Time O(ROWS * COLUMNS), memory O(ROWS * COLUMNS).

## Limits

Starting one search for each rotten orange gives the same result, but may take much longer.

Source: src/methods/rotting.cpp
