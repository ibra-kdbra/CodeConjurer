# lca-bst

Values are inserted one after the other into a binary search tree. Which is the lowest node that has both of
two values below it?

## Input

The number of values, the values in the order of insertion, then the two values.
On the command line: the same without the number.

## Output

The value of the node. A node counts as its own ancestor.

## Example

```input
6
40 25 60 10 33 50
10 33
```
```output
25
```

    $ algo lca-bst 40 25 60 10 33 50 33 25
    25

## By hand

The tree has 40 on top, 25 and 60 below it, and 10 and 33 below 25. 10 and 33 are both smaller than 40: go
left. 25 lies between them: this is the answer.

## Method

Go down from the root as long as both values are on the same side. The first node between them is the
answer. The nodes on this way can be read off the list, so the tree is not even built: each one is the
first inserted value inside the limits that the nodes above it have set.

## Why it is right

At a node between the two values they go into different branches, or one of them is the node. Above it both
are in the same branch, so a lower node has both of them.

## Time and memory

Time O(n), memory O(1).

## Limits

It only works for search trees. For any tree the window program `algoview` shows two other methods. A value
that was inserted twice counts once.

Source: src/methods/search_tree_ancestor.cpp
