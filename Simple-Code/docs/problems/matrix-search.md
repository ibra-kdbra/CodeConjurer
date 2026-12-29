# matrix-search

Where is a value in a matrix whose rows and columns are ascending?

## Input

`ROWS COLUMNS`, the rows, then the value.

## Output

Row and column, beginning with 0. If the value occurs several times, it is one of its places.

## Example

```input
3 3
2 7 11
4 9 15
8 12 20
12
```
```output
2 1
```

    $ algo matrix-search 2 2 1 3 5 7 4
    none

## By hand

12: the corner 11 is too small, go down to 15. This is too large, go left to 9. Too small, go down to 12:
found in row 2, column 1.

## Method

Begin in the upper right corner. If the element is too large, go left, and if it is too small, go down.
`--steps` shows the elements that were compared.

## Why it is right

If the element is too large, everything below it in its column is too large as well, so the column can be
removed. If it is too small, the same is true for the rest of its row.

## Time and memory

Time O(ROWS + COLUMNS), memory O(1): at most ROWS + COLUMNS - 1 comparisons.

## Limits

If a row or a column is not ascending, the program names the first such place and ends with status 2.

Source: src/methods/matrix_search.cpp
