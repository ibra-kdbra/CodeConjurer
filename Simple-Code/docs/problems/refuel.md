# refuel

How many fuel stops are needed at least to get to the destination? One unit of fuel lasts for one unit
of the way, and the tank has no limit.

## Input

`DISTANCE FUEL`, the number of stops, and for each stop its position from the start and the amount of fuel
there. On the command line: DISTANCE, FUEL and the stops without their number.

## Output

The number of stops, and in the second line their positions, ascending. `none` if the destination is out of
reach.

## Example

```input
30 12
3
5 7
11 9
22 4
```
```output
3
5 11 22
```

    $ algo refuel 100 40 30 10 35 50 60 20
    2
    35 60

    $ algo refuel 30 12 5 7 11 9 22 1
    none

## By hand

100 with 40 in the tank: the stops at 30 (10) and 35 (50) are within reach. The larger amount leads to
40 + 50 = 90, the stop at 60 (20) to 110. Two stops are enough.

## Method

Drive as far as the fuel goes and remember all stops on the way. When the fuel is not enough, decide
afterwards that one had stopped at the passed stop with the most fuel.

## Why it is right

Some passed stop must be used, and the one with the most fuel reaches at least as far as any other. So it
is part of a plan with the fewest stops.

## Time and memory

Time O(n log n), memory O(n).

## Limits

Stopping only when the tank is empty is a different rule and may miss a solution. Stops may be given in
any order; those behind the destination do not help.

Source: src/methods/refuel.cpp
