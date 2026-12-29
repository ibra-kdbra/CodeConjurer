# window-max

What is the largest of each K neighbours in a list?

## Input

`N K`, then N values. On the command line: K, then the values. K is from 1 to N.

## Output

N - K + 1 numbers.

## Example

```input
6 2
4 1 7 7 0 3
```
```output
4 7 7 7 3
```

    $ algo window-max 3 5 9 2 6 1 8
    9 9 6 8

## By hand

4 1 7 7 0 3 with K = 2: the pairs are (4 1), (1 7), (7 7), (7 0), (0 3), and their maxima 4 7 7 7 3.

## Method

A queue holds the positions that can still become a maximum. A new value removes all values from the back
that are not larger. The front is removed when it leaves the window. The maximum is always at the front.

## Why it is right

A value that is not larger than a newer one leaves the window earlier, so it can never be the maximum
again and may be forgotten.

## Time and memory

Time O(n), because each position enters and leaves the queue once; memory O(K).

## Limits

Looking at all K values for each window takes O(n * K), which is slow for wide windows.

Source: src/methods/window_max.cpp
