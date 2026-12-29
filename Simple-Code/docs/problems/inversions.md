# inversions

How many pairs of a list stand in the wrong order, the larger one in front?

## Input

The number of elements, then the elements. On the command line: the elements.

## Output

The number of pairs, and in the second line the sorted list. Equal values are no inversion.

## Example

```input
5
9 1 8 2 7
```
```output
6
1 2 7 8 9
```

    $ algo inversions 3 3 3
    0
    3 3 3

## By hand

9 stands before four smaller numbers, 1 before none, 8 before two (2 and 7), 2 before none: 6 pairs.

## Method

The list is sorted by merging. When a value of the right part is taken before the rest of the left part,
it has overtaken all values of this rest, and their number is added.

## Why it is right

Each pair is in two different parts exactly once, namely when these parts are merged. It is counted then
if and only if the right value is smaller.

## Time and memory

Time O(n log n), memory O(n).

## Limits

Comparing all pairs is simpler and takes O(n^2): for a million numbers this means 500 billion pairs.

Source: src/methods/inversions.cpp
