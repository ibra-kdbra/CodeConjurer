# squares

How many square numbers must be added at least to get N?

## Input

One number from 0 to 1000000000000.

## Output

The number of squares, and in the second line the squares: the largest first, and at each place the
largest one that is possible.

## Example

```input
43
```
```output
3
25 9 9
```

    $ algo squares 31
    4
    25 4 1 1

    $ algo squares 1000000000000
    1
    1000000000000

## By hand

31: 25 leaves 6 = 4 + 1 + 1, together four squares. 16 leaves 15, which needs four itself. No way with
three exists, because 31 = 8 * 3 + 7.

## Method

Two old theorems tell the number at once. Four squares are always enough (Lagrange), and three are
enough unless N is 4^a * (8b + 7) (Legendre). One square is tested with a root, two by moving two
roots towards each other. The squares themselves are found by trying the largest root first and
going down until the rest needs one square less. Three squares whose sum is a multiple of 4 are all
even, and so are four squares whose sum is a multiple of 8. Then the factor 4 is taken out first,
because such numbers have few sums, and the search would be long.

## Why it is right

The theorems are proved in books on number theory. The search takes only a rest that really needs
one square less, so the number it ends with is the one from the theorems.

## Time and memory

Time O(sqrt(N)), memory O(1).

## Limits

Taking the largest square each time is wrong: 12 = 9 + 1 + 1 + 1, but also 4 + 4 + 4. The common method
with a table of all numbers up to N needs far too much memory for large N.

Source: src/methods/squares.cpp
