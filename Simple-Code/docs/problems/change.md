# change

What is the smallest number of coins that pays an amount exactly?

## Input

The amount. The option `--coins` gives the coins, separated by commas. Without it they are
1, 2, 5, 10, 20, 50, 100, 200, 500 and 2000.

## Output

The number of coins, and in the second line the coins, largest first. `none` if it is impossible.

## Example

```input
289
```
```output
7
200 50 20 10 5 2 2
```

    $ algo change --coins 1,7,10 14
    2
    7 7

    $ algo change --coins 4,6 7
    none

## By hand

14 from 1, 7, 10: the largest coin first gives 10 + 1 + 1 + 1 + 1, five coins. But 7 + 7 needs only two.

## Method

For the usual coins the largest one that fits is taken again and again. For other sets a table holds
the smallest number for each amount x: one coin more than the best x - c over all coins c.

## Why it is right

The last coin of a best way is some coin c, and what is left is paid in the best way, too. For the
usual coins two smaller coins are never better than a larger one that fits; the tests compare
them with the table.

## Time and memory

Usual coins: O(number of coins). Other sets: time O(table * coins), memory O(table). The table has
at most (largest coin) * (second largest coin) entries, however large the amount is, because
a best way contains fewer than `largest` coins of the other kinds.

## Limits

Taking the largest coin first is wrong for many sets, as the example shows. With 4 and 6 it does not
even find 4 + 4 for the amount 8.

Source: src/methods/change.cpp
