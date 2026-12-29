# binary-search

Where does a value occur first in a sorted list?

## Input

The number of elements, the elements, then the value. On the command line: the elements and the value.

## Output

The first position in the sorted list, beginning with 0. `none` if the value does not occur.

## Example

```input
6
5 8 17 23 42 42
42
```
```output
4
```

    $ algo binary-search 5 8 17 23 42 42 9
    none

## By hand

42 in 5 8 17 23 42 42: the middle is 23 (position 3) and smaller, so go on with the positions 4 and 5. The
middle is position 5, which is not smaller. Position 4 is not smaller either. So 4 is the first one.

## Method

Two borders enclose the open part: everything before it is smaller than the value, nothing behind it is. The
middle element decides which half remains.

## Why it is right

The statement about the two borders is true at the beginning and after each step. When the open part is
empty, the border is the first element that is not smaller.

## Time and memory

Time O(log n), memory O(1).

## Limits

The list must be sorted. If it is not, the program sorts it first and says so; the position is then the one
in the sorted list.

Source: src/methods/binary_search.cpp
