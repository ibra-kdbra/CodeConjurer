# jump-search

Where does a value occur first in a sorted list, if going back is expensive?

## Input

The number of elements, the elements, then the value. On the command line: the elements and the value.

## Output

The first position in the sorted list, beginning with 0. `none` if the value does not occur.

## Example

```input
6
5 8 17 23 42 42
23
```
```output
3
```

    $ algo jump-search 5 8 17 23 42 42 9
    none

## By hand

23 in a list of 6: the blocks have 3 elements. The first block ends with 17, which is smaller: jump. The next
one ends with 42: look inside. Its first element is 23, position 3.

## Method

Jump from block to block until the last element of a block is not smaller than the value. Then look at the
elements of this block one by one.

## Why it is right

All blocks that were jumped over only have smaller elements. The first element that is not smaller is in the
block where the jumping ended.

## Time and memory

Time O(sqrt(n)), memory O(1). Blocks of sqrt(n) elements make the sum of jumps and single steps smallest.

## Limits

`binary-search` needs fewer comparisons, but it goes back and forth; here there is only one way back. An
unsorted list is sorted first, and the program says so.

Source: src/methods/jump_search.cpp
