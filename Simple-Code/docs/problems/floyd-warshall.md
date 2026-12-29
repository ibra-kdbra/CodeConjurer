# floyd-warshall

What are the shortest distances between all pairs of nodes?

## Input

`N M`, then M lines `FROM TO WEIGHT`. Nodes are 1 to N, edges have a direction (`--undirected`: both
directions). Weights may be negative.

## Output

A table: line i holds the distances from node i to the nodes 1 to N, `-` if there is no way. If there is
a cycle with a negative sum: `none` and the nodes of such a cycle.

## Example

```input
3 4
1 2 5
2 3 -2
3 1 4
1 3 9
```
```output
0 5 3
2 0 -2
4 9 0
```

    $ algo floyd-warshall 2 2 1 2 3 2 1 -4
    none
    negative cycle: 1 2

## By hand

From 1 to 3 the edge has 9, but over node 2 it is 5 - 2 = 3. From 3 to 2 it goes over node 1: 4 + 5 = 9.
From 2 to 1 it goes over node 3: -2 + 4 = 2.

## Method

The nodes 1, 2, 3, ... are allowed one after the other as places on the way. When node k is added,
the distance from i to j becomes the smaller one of the known distance and the way over k.

## Why it is right

A shortest way over k consists of a way to k and a way from k, and both only use nodes that were
allowed before. So both distances are known already.

## Time and memory

Time O(N^3), memory O(N^2). 400 nodes take a fraction of a second.

## Limits

For one start `dijkstra` or `bellman-ford` are much faster. The loop over k must be the outer one;
with another order some ways are missed.

Source: src/methods/floyd_warshall.cpp
