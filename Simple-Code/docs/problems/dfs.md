# dfs

In which order does a depth first search visit the nodes?

## Input

`N M`, then M lines `FROM TO`. Nodes are 1 to N, edges can be used in both directions (`--directed`:
only forwards). `--start S` begins at S instead of 1. `--all` goes on with the next unvisited node.

## Output

The nodes in the order of the visits.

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
1 3 5 2
```

    $ algo dfs --all 6 5 1 3 1 2 3 5 2 5 4 6
    1 3 5 2 4 6

## By hand

Node 1 has the neighbours 3 and 2, in this order. Go to 3, from there to 5, and from there to 2.
Everything around is visited. 4 and 6 are only reached with `--all`.

## Method

Visit a node, then go to its first neighbour that was not visited, and do the same there. If there is
none, go back one step. The neighbours have the order of the input.

## Why it is right

Every edge of a visited node is tried once, so every node that can be reached is reached. It is
visited once, because it is marked at once.

## Time and memory

Time O(N + M), memory O(N + M). A stack of its own replaces the recursion, so a path of 200000 nodes
is no problem.

## Limits

The way it finds to a node is usually not a shortest one; use `bfs` for that.

Source: src/methods/depth_first.cpp
