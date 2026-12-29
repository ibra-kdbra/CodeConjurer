# centroid

Which nodes of a tree leave no part with more than half of the nodes when they are removed?

## Input

The number of nodes N, then N - 1 lines with the two nodes of an edge, in any order.

## Output

All centroids, ascending. There are one or two.

## Example

```input
6
1 2
2 3
3 4
4 5
5 6
```
```output
3 4
```

    $ algo centroid 7 2 1 2 3 2 4 4 5 5 6 6 7
    4

## By hand

In the path 1-2-3-4-5-6 half of the nodes is 3. Without 3 the parts are 1-2 and 4-5-6, without 4 they
are 1-2-3 and 5-6. Without 2 one part has 4 nodes, which is too many.

## Method

Node 1 is taken as the root. From the leaves upwards the nodes below each node are counted. The parts
that are left without a node are the trees below its children, and all nodes that are not below
it.

## Why it is right

This is the definition; the count only makes it fast. The program first tests whether the edges are a
tree, and says why if they are none.

## Time and memory

Time O(N), memory O(N).

## Limits

A centroid is not the middle of the longest way: that is called the center.

Source: src/methods/centroid.cpp
