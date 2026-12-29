# linear-search

Where does a value occur first in a list?

## Input

The number of elements, the elements, then the value. On the command line: the elements and the value.

## Output

The first position, beginning with 0. `none` if the value does not occur.

## Example

```input
6
17 42 8 23 42 5
42
```
```output
1
```

    $ algo linear-search 17 42 8 9
    none

## By hand

17 is not 42, 42 is: position 1.

## Method

Compare the value with each element from the front until one is equal.

## Why it is right

All elements before the match were compared and are different, so it is the first one.

## Time and memory

Time O(n), memory O(1).

## Limits

It works for every list. If the list is sorted, `binary-search` needs about 20 comparisons for a million
elements.

Source: src/methods/linear_search.cpp
