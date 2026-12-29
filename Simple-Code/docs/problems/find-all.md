# find-all

At which positions does a value occur in a list?

## Input

The number of elements, the elements, then the value. On the command line: the elements and the value.

## Output

All positions, beginning with 0. `none` if there is none.

## Example

```input
6
17 42 8 23 42 5
42
```
```output
1 4
```

    $ algo find-all 1 1 1 1
    0 1 2

## By hand

17 42 8 23 42 5: the value 42 is found at the positions 1 and 4.

## Method

Compare the value with every element and note the positions of those that are equal.

## Why it is right

Every position is looked at, so none can be missed.

## Time and memory

Time O(n), memory O(1) besides the result.

## Limits

If the list is sorted, all matches stand next to each other, and `binary-search` finds the first one faster.

Source: src/methods/linear_search.cpp
