# dijkstra

What are the shortest distances from one node to all others, if no weight is negative?

## Input

`N M`, then M lines `FROM TO WEIGHT`, then the start. Nodes are 1 to N, edges have a direction
(`--undirected`: both directions). `--to T` asks for one node and the way to it.

## Output

The distances of the nodes 1 to N; `-` if a node cannot be reached.

## Example

```input
5 5
1 2 4
1 3 1
3 2 2
2 4 5
5 1 1
1
```
```output
0 3 1 8 -
```

    $ algo dijkstra --to 4 5 5 1 2 4 1 3 1 3 2 2 2 4 5 5 1 1 1
    8
    1 3 2 4

## By hand

Node 1 has distance 0 and offers 4 to node 2 and 1 to node 3. Node 3 is the nearest one: finished with
1. It offers 1 + 2 = 3 to node 2, which is better than 4. Node 2 is finished with 3 and offers 8 to
node 4. No edge leads to node 5.

## Method

Of all nodes that were found and are not finished, the one with the smallest distance is finished
next, and its edges are tried. A heap finds this node quickly.

## Why it is right

Every other way to the nearest unfinished node leads through an unfinished node that is at least as
far away, and the rest of that way does not make it shorter, because no weight is negative.

## Time and memory

Time O(N + M log M), memory O(N + M).

## Limits

With a negative weight the argument above is wrong. The program refuses such input; use
`bellman-ford`.

Source: src/methods/dijkstra.cpp
