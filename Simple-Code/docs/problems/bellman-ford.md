# bellman-ford

What are the shortest distances from one node to all others, if weights may be negative?

## Input

`N M`, then M lines `FROM TO WEIGHT`, then the start. Nodes are 1 to N, edges have a direction
(`--undirected`: both directions). `--to T` asks for one node and the way to it.

## Output

The distances of the nodes 1 to N; `-` if a node cannot be reached. If a cycle with a negative sum can
be reached from the start, there are no shortest ways: `none`, and the nodes of such a cycle.

## Example

```input
4 5
1 2 6
1 3 2
3 2 1
2 4 -3
3 4 5
1
```
```output
0 3 2 0
```

    $ algo bellman-ford --to 4 4 5 1 2 6 1 3 2 3 2 1 2 4 -3 3 4 5 1
    0
    1 3 2 4

## By hand

From 1: node 3 has distance 2. Over 3, node 2 gets 2 + 1 = 3, which is better than 6. Over 2, node 4
gets 3 - 3 = 0, which is better than 2 + 5 = 7.

## Method

Each node keeps the best distance known so far. A queue holds the nodes that were improved. The node
at its front tries to improve its neighbours, and those that get better enter the queue. The
method ends when the queue is empty.

## Why it is right

At the end no edge can improve anything, so no way is shorter than the distances. If there is a
negative cycle, the notes about where each improvement came from form a cycle sooner or later; this is
tested from time to time.

## Time and memory

Time O(N * M) at worst, for most graphs far less; memory O(N + M). If the nodes are improved in an
unfavourable order, 100000 nodes and 200000 edges take more than a minute.

## Limits

If no weight is negative, `dijkstra` is faster in the worst case. With `--undirected` each negative
edge is a negative cycle by itself: forth and back.

Source: src/methods/bellman_ford.cpp
