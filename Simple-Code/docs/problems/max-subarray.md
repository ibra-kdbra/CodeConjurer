# max-subarray

Which part of a list without gaps has the largest sum?

## Input

The number of elements, then the elements. On the command line: the elements.

## Output

The sum, and in the second line the first and the last position, beginning with 0. Of several parts it
is the one that begins first, and of these the shortest. A part has at least one element.

## Example

```input
7
3 -5 4 6 -2 5 -9
```
```output
13
2 5
```

    $ algo max-subarray -- -4 -2 -7
    -2
    1 1

## By hand

3 -5 4 6 -2 5 -9: the best parts that end at each place have the sums 3, -2, 4, 10, 8, 13, 4. The largest
is 13, from the 4 to the 5.

## Method

The best part that ends at a place either continues the best part that ended one place before, or begins
new. It is worth continuing unless that sum is negative.

## Why it is right

Every part ends somewhere, and the best one for each end is known. The largest of them is the answer.

## Time and memory

Time O(n), memory O(1).

## Limits

If all numbers are negative, the answer is the largest one of them, not 0. Beginning with a largest sum
of 0 is a frequent mistake.

Source: src/methods/max_subarray.cpp
