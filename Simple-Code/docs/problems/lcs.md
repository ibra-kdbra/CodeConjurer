# lcs

What is the longest text that can be made from each of two texts by leaving out characters?

## Input

Two lines, one text in each. A line with the two lengths may stand in front of them; then the
lengths must be right. On the command line: two values.

## Output

The length, and in the second line one longest common subsequence (there may be several).

## Example

```input
stone bridge
strong bride
```
```output
10
ston bride
```

    $ algo lcs 'blue whale' whole
    4
    whle

## By hand

For `whole` and `blue whale`: w, h, l and e occur in this order in both. The o does not occur in
`blue whale` at all, so 4 is the most that is possible.

## Method

The table holds the length for all pairs of endings of the two texts. If the first characters are
equal, they are taken together, and the rest is looked up diagonally below. If not, one of the two is
left out: the better of the entries below and on the right. Notes about these decisions lead
from the first entry to the text itself.

## Why it is right

If both endings begin with the same character, there is a best solution that uses this pair: a
solution that uses neither or only one of them can be changed to use both without getting shorter.

## Time and memory

Time O(n * m), memory n * m bytes for the notes.

## Limits

Two texts of 30000 characters need about 900 MB. For more, raise `--max-memory`.

Source: src/methods/longest_common_subsequence.cpp
