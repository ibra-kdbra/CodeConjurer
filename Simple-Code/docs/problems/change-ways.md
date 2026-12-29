# change-ways

In how many ways can an amount be paid, if there is any number of each coin?

## Input

The amount, then the list of coins with its number of elements in front.
On the command line: the amount and the coins.

## Output

The number of ways, with any number of digits. The order of the coins does not matter: 1 + 2 and
2 + 1 are the same way. 0 means that the amount cannot be paid.

## Example

```input
14
3
3 4 7
```
```output
3
```

    $ algo change-ways 9 2 3 4
    3

    $ algo change-ways 1000 1 2 5 10 20 50 100 200
    321335886

## By hand

9 from 2, 3, 4: 3+3+3, 3+2+2+2 and 4+3+2 are 3 ways.

## Method

One coin after the other is allowed. With the new coin c, the ways for x are the ways without it,
which are known, plus the ways that use it at least once. These are the ways for x - c.

## Why it is right

Each way either contains the new coin or not, so nothing is counted twice and nothing is left out.
If the loops were exchanged, 1 + 2 and 2 + 1 would be counted as two ways.

## Time and memory

Time O(amount * coins), memory O(amount), both times the length of the numbers.

## Limits

The table has an entry for each amount. If it does not fit into the memory, the program ends with
status 3. A coin that is given twice counts once.

Source: src/methods/change_ways.cpp
