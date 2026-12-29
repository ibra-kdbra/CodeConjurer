# balance

Machines stand in a row. In one round each may pass one item to its left and one to its right neighbour.
After how many rounds can all have the same number?

## Input

The number of machines, then their items, 0 or more. On the command line: the items.

## Output

The smallest number of rounds. `none` if the items cannot be divided equally.

## Example

```input
4
8 0 2 6
```
```output
4
```

    $ algo balance 1 4 1
    1

    $ algo balance 1 2
    none

## By hand

8 0 2 6: each machine shall have 4. The first one has 4 too many, and all 4 must cross the gap to the
second machine, one in each round. The other gaps are crossed by 0 and by 2 items.

## Method

For each gap between two machines the number of items is calculated that must cross it: what the machines
on its left have too many or too few. The largest of these numbers is the answer.

## Why it is right

Only one item can cross a gap in one direction in each round, so fewer rounds are impossible. The number
is enough, because all gaps work at the same time. A machine that begins empty starts later, but it also
keeps some of what it receives, so it has less to pass on.

## Time and memory

Time O(n), memory O(1).

## Limits

There is a related problem in which a machine may pass only one item in each round, to one side. There
1 4 1 needs 2 rounds and not 1.

Source: src/methods/balance.cpp
