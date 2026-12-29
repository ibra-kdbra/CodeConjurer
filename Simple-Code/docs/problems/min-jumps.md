# min-jumps

A list tells for each position how far one can jump from there at most. How many jumps lead from the
first to the last position?

## Input

The number of elements, then the elements, 0 or more. On the command line: the elements.

## Output

The number of jumps, and in the second line the positions, beginning with 0. `none` if the end cannot
be reached.

## Example

```input
8
2 5 1 1 1 1 2 0
```
```output
3
0 1 6 7
```

    $ algo min-jumps 3 1 4 1 1 5 1 1
    3
    0 2 5 7

    $ algo min-jumps 2 1 0 5 1
    none

## By hand

2 5 1 1 1 1 2 0: from position 0 one gets to 1 or 2. From 1 one gets up to 6, from 2 only to 3. From 6 one
gets to the end. So the way is 0, 1, 6, 7.

## Method

For each number of jumps only the farthest position matters. All positions up to it are looked at, and
the best jump from one of them gives the farthest position with one jump more.

## Why it is right

If a position can be reached, all positions before it can be reached with at most as many jumps. So
nothing is lost by only keeping the farthest one.

## Time and memory

Time O(n), memory O(number of jumps).

## Limits

Always making the longest jump is wrong: in the example it leads from 0 to 2 and needs 6 jumps.

Source: src/methods/min_jumps.cpp
