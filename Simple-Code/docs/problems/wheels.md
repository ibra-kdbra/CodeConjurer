# wheels

Four wheels show one digit each. One press turns one wheel by one place; 9 and 0 are neighbours. Some
combinations are forbidden. How many presses are needed from the start to the target?

## Input

The start, the target, the number of forbidden combinations and these combinations. The digits may stand
together or apart. On the command line: start, target and the forbidden ones. `--many`: the number of puzzles,
then all of them.

## Output

The number of presses; with `--path` also the combinations of one shortest way. `none` if the target cannot be
reached. With `--many` one line for each puzzle.

## Example

```input
0 0 0 0
0 0 0 3
1
0 0 0 1
```
```output
5
```

    $ algo wheels --path 4711 4713 4712
    4
    4711
    4701
    4702
    4703
    4713

    $ algo wheels 7777 2222
    20

## By hand

From 0000 to 0003 three presses would be enough, but 0001 is forbidden. Another wheel must step aside and come
back, which costs two more: 5.

## Method

The 10000 combinations are the nodes of a graph with 8 neighbours each. A* looks at the combination first for
which the presses so far plus the estimate are smallest. The estimate adds the shorter way round for each
wheel.

## Why it is right

One press moves one wheel by one place, so the estimate is never too large. The tests compare the results
with a breadth first search.

## Time and memory

Time and memory O(10000).

## Limits

If the start or the target is forbidden, there is no way, even if both are the same.

Source: src/methods/wheels.cpp
