# reduce

How many steps lead from N to 1, if an even number is halved and an odd one is changed by 1?

## Input

One number of any size, 1 or more.

## Output

The smallest number of steps. `--steps` shows the numbers of one shortest way.

## Example

```input
43
```
```output
8
```

    $ algo reduce 23
    6

    $ algo reduce 2147483647
    32

## By hand

23 -> 24 -> 12 -> 6 -> 3 -> 2 -> 1 are 6 steps. Going down first, 23 -> 22 -> 11 -> 12 -> 6 -> 3 -> 2 -> 1,
takes 7.

## Method

There is only a choice at odd numbers. One of the two neighbours is a multiple of 4 and can be halved
twice in a row: go there. The exception is 3, which goes to 2.

## Why it is right

The numbers of steps for m and m + 1 differ by at most one. With this, the comparison of both ways
from 4k + 1 and from 4k + 3 shows that the multiple of 4 is never worse. The source has the details.

## Time and memory

Time O(digits * digits), memory O(digits). There are at most two steps for each binary digit.

## Limits

Trying both directions without remembering results takes a time that grows quickly with N.

Source: src/methods/reduce_to_one.cpp
