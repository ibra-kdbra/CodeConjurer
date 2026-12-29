# brackets

Which sequences of N opening and N closing brackets are balanced?

## Input

The number of pairs. With `--count` only the number of sequences is printed.

## Output

All sequences, one in each line, `(` before `)`. For 0 pairs it is one empty line.

## Example

```input
3
```
```output
((()))
(()())
(())()
()(())
()()()
```

    $ algo brackets --count 6
    132

    $ algo brackets --count 40
    2622127042276492108820

## By hand

With 2 pairs the first bracket must be `(`. Then either `(` follows, which gives `(())`, or `)`, which
gives `()()`.

## Method

Begin with all `(` in front. To get the next sequence, look from the end for the last `(` that can be
turned into `)`, because more brackets are open before it than closed. Turn it, and write the smallest
possible ending behind it: the remaining `(`, then the remaining `)`.

## Why it is right

Two sequences are compared at the first place where they differ. Changing the last possible place
gives the next larger one, and the smallest ending keeps anything in between from being skipped.

## Time and memory

Time O(length of the output), memory O(N): the output is not kept. The number of sequences is the
Catalan number C(N) = C(N-1) * 2 * (2N - 1) / (N + 1).

## Limits

The output grows by nearly a factor of 4 with each pair. 16 pairs give 35357670 lines.

Source: src/methods/brackets.cpp
