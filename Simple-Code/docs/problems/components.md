# components

Which nodes of a directed graph can reach each other in both directions?

## Input

`N M`, then M lines `FROM TO`. Nodes are 1 to N.

## Output

One line for each strongly connected component. They are ordered by their smallest node, and the
nodes in each are ascending.

## Example

```input
5 6
1 2
2 4
4 1
4 3
3 5
5 3
```
```output
1 2 4
3 5
```

    $ algo components 3 2 1 2 2 3
    1
    2
    3

## By hand

1 -> 2 -> 4 -> 1 is a cycle, and 3 -> 5 -> 3 is one. From 4 one can get to 3, but never back.

## Method

Depth first search numbers the nodes. For each node it remembers the smallest number that can be
reached from it and from the nodes below it, without finished components. If this is its own
number, the node and everything found after it that is still open form a component.

## Why it is right

If a node can reach one with a smaller number that is still open, both lie on a common cycle and the
component is not complete yet. If it cannot, no node below it can leave the group upwards.

## Time and memory

Time O(N + M), memory O(N + M).

## Limits

For graphs without directions this is a simpler question: all nodes that one search with `bfs` finds
belong together.

Source: src/methods/strong_components.cpp
