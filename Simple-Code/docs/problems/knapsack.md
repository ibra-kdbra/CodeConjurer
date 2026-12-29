# knapsack

Which items have the largest total value, if their total weight must not exceed the capacity?

## Input

`N CAPACITY`, then N weights, then N values, all 0 or more. On the command line: CAPACITY, all weights, all
values.

## Output

The value, and in the second line the positions of the items, beginning with 0.

## Example

```input
4 12
7 4 5 6
11 8 6 9
```
```output
19
0 1
```

    $ algo knapsack 10 6 5 5 60 45 45
    90
    1 2

## By hand

Weights 6, 5, 5 and values 60, 45, 45 with capacity 10: the item with the most value for its weight is the
first one, and then nothing else fits. The other two have the value 90 together.

## Method

The program chooses between two methods. The table holds the largest value for each number of items and
each capacity: the item is left out or taken. The search keeps for two halves of the items all choices
that are not useless (another one weighs no more and is worth no less) and then finds the best pair.

## Why it is right

Table: the last item is either in a best choice or not, and the rest is a best choice for the rest of the
capacity. Search: replacing a useless choice by the better one never makes the result worse.

## Time and memory

Table: time O(N * CAPACITY), memory O(N * CAPACITY) bits. Search: at most O(2^(N/2)) for both.

## Limits

Many items with a huge capacity can be too much for both methods; then the program ends with status 3.
Taking the items by value for weight is right only if they can be cut.

Source: src/methods/knapsack.cpp
