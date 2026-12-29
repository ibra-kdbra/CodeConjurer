# bipartite

Can the nodes be divided into two sides, so that no edge connects two nodes of the same side?

## Input

`N M`, then M lines `FROM TO`. Nodes are 1 to N. The direction of an edge has no meaning.

## Output

Two lines with the nodes of both sides. The smallest node of each connected part and all nodes
without edges are on the first side. If it is impossible: `none` and a cycle with an odd number of
nodes.

## Example

```input
5 4
1 4
4 2
2 5
3 5
```
```output
1 2 3
4 5
```

    $ algo bipartite 4 4 1 2 2 3 3 1 3 4
    none
    odd cycle: 1 2 3

## By hand

1 is on the first side, so 4 is on the second one, 2 on the first, 5 on the second and 3 on the
first.

## Method

Breadth first search puts the neighbours of each node on the other side. If an edge connects two
nodes that are on the same side already, the ways back from both to the place where they meet form
an odd cycle together with this edge.

## Why it is right

The side of the first node of a part can be chosen freely; after that every step is forced. And along
an odd cycle the sides cannot alternate, so it proves that there is no solution.

## Time and memory

Time O(N + M), memory O(N + M).

## Limits

With three or more sides the problem is hard: no method is known that is always fast.

Source: src/methods/bipartite.cpp
