# bfs

In which order does a breadth first search visit the nodes, and how many edges away are they?

## Input

`N M`, then M lines `FROM TO`. Nodes are 1 to N, edges can be used in both directions (`--directed`:
only forwards). `--start S` begins at S instead of 1. `--all` goes on with the next unvisited node.

## Output

The nodes in the order of the visits. With `--distances` the number of edges from the start to the
nodes 1 to N, `-` if a node cannot be reached.

## Example

```input
6 5
1 3
1 2
3 5
2 5
4 6
```
```output
1 3 2 5
```

    $ algo bfs --distances 6 5 1 3 1 2 3 5 2 5 4 6
    0 1 1 - 2 -

## By hand

Node 1 has distance 0, its neighbours 3 and 2 have distance 1, and 5, the neighbour of both, has
distance 2. No way leads to 4 and 6.

## Method

A queue holds the nodes that were found. The one at the front is visited, and its new neighbours
enter at the back.

## Why it is right

Nodes enter the queue in the order of their distance. So the first way that is found to a node is a
shortest one.

## Time and memory

Time O(N + M), memory O(N + M).

## Limits

It counts edges. If edges have weights, use `dijkstra`.

Source: src/methods/breadth_first.cpp
