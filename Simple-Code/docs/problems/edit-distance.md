# edit-distance

How many characters must be inserted, deleted or replaced at least to turn one text into another?

## Input

Two lines, one text in each. Spaces belong to the text, an empty line is an empty text.
On the command line: two values.

## Output

The number of changes.

## Example

```input
table
cables
```
```output
2
```

    $ algo edit-distance form from
    2

    $ algo edit-distance 'red car' 'red cart'
    1

## By hand

`table` becomes `cable` by replacing t with c, and `cables` by adding an s: 2 changes. One is not
enough, because the texts differ in length and also in their first letter.

## Method

A table holds the distance for all pairs of beginnings of the two texts. Each entry follows from
three neighbours: the last character is deleted (entry above, plus 1), inserted (entry on the left,
plus 1), or kept or replaced (entry diagonally above, plus 0 or 1). The smallest of the three counts.
`--steps` prints the table row by row.

## Why it is right

A cheapest way has a last step, and this step is one of the three. What comes before it must be a
cheapest way for the shorter beginnings, because otherwise the whole way could be made cheaper.

## Time and memory

Time O(n * m), memory O(min(n, m)): only one row of the table is kept.

## Limits

Characters are compared by code point. A letter with an accent can be written as one code point or
as two; the two forms count as different.

Source: src/methods/edit_distance.cpp
