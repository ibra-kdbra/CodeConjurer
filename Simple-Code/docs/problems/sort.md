# sort

What is the order of a list of numbers?

## Input

The number of elements, then the elements. On the command line: the elements.

## Output

The sorted list, smallest first.

## Example

```input
6
17 42 8 23 42 5
```
```output
5 8 17 23 42 42
```

    $ algo sort --method insertion --descending 3 1 2
    3 2 1

    $ algo sort -- -3 5 0
    -3 0 5

## By hand

Insertion sort with 3 1 2: 1 is pushed before 3, which gives 1 3 2. Then 2 is pushed before 3, which gives
1 2 3. `--steps` shows the list after each pass for every method.

## Method

All seven methods give the same result. `--stats` shows how they differ.

    bubble      swap neighbours in the wrong order until there are none
    selection   look for the smallest remaining number and put it in its place
    insertion   push each number before the larger ones in front of it
    merge       join sorted parts of length 1, 2, 4, ... (default)
    quick       divide by a pivot into smaller, equal and larger numbers
    heap        keep the largest number on top of a heap and take it off
    counting    count how often each number occurs

## Why it is right

Each method has a statement that stays true after each pass. For insertion sort: the front part is sorted.
For selection sort: the front part is sorted and holds the smallest numbers. For merge sort: each part of
the current length is sorted. At the end the statement is about the whole list.

## Time and memory

    method      time, best    time, worst     memory
    bubble      O(n)          O(n^2)          O(1)
    selection   O(n^2)        O(n^2)          O(1)
    insertion   O(n)          O(n^2)          O(1)
    merge       O(n log n)    O(n log n)      O(n)
    quick       O(n)          O(n log n) *    O(log n)
    heap        O(n)          O(n log n)      O(1)
    counting    O(n + range)  O(n + range)    O(range)

* expected; the pivot is chosen by a random generator, so sorted lists are no problem.

## Limits

`counting` needs a counter for each number between the smallest and the largest one. If they do not fit into
the memory, it ends with status 3. The first three methods are slow for long lists: twice as many numbers
take four times as long.

Source: src/methods/sort_simple.cpp, sort_merge.cpp, sort_quick.cpp, sort_heap.cpp and sort_counting.cpp
