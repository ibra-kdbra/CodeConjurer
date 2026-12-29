# ropes

All ropes are to be joined to one. Joining two costs the sum of their lengths. What is the lowest total
cost?

## Input

The number of ropes, then their lengths, 0 or more. On the command line: the lengths.

## Output

The cost. One rope, or none, costs 0.

## Example

```input
5
4 8 3 9 2
```
```output
57
```

    $ algo ropes 1 2 3 4
    19

## By hand

4 8 3 9 2: 2 + 3 = 5, 4 + 5 = 9, 8 + 9 = 17, 9 + 17 = 26. The sum of the costs is 5 + 9 + 17 + 26 = 57.

## Method

Always join the two shortest ropes. A heap finds them quickly.

## Why it is right

A rope is paid once for each join it takes part in. In a best plan the two ropes with the most joins can
be exchanged for the two shortest without making it dearer. What remains is the same problem with one
rope less. The method is known from Huffman codes.

## Time and memory

Time O(n log n), memory O(n).

## Limits

If only neighbours may be joined, this method is wrong; that problem needs a table.

Source: src/methods/ropes.cpp
