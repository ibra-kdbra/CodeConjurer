# missing-subsequence

What is the shortest text that can be made from A by leaving out characters, but not from B?

## Input

Two lines, A and B. On the command line: two values.

## Output

The length, and in the second line the text. Of several shortest ones it is the first in the order
of the code points. `none` if everything that can be made from A can also be made from B.

## Example

```input
abba
baab
```
```output
3
aba
```

    $ algo missing-subsequence abca bacab
    3
    aba

    $ algo missing-subsequence noon nonono
    none

## By hand

`abca` and `bacab`: every single letter of A and every pair of them can be found in B (`ab`, `ac`,
`aa`, `bc`, `ba`, `ca`). Of the texts with three letters `aba` is the first one, and in `bacab` there
is no a behind the last b.

## Method

To test a text against B, one takes for each character its next place in B. The table holds, for each
place in A and each place in B, the length of the shortest answer from there on: either the character
of A is left out, or it is used and B is used up to its next place there. If there is no next place,
the answer is complete.

## Why it is right

Taking the next place in B, and not a later one, leaves the most of B for the rest. So if this test
fails, every other way of matching fails, too.

## Time and memory

Time O(n * m), memory O(n * m).

## Limits

Two texts of 22000 characters need about 970 MB. For more, raise `--max-memory`. If both texts have more
than 65533 characters, the program ends with status 3 in any case.

Source: src/methods/missing_subsequence.cpp
