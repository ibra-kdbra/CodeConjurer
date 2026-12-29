# factorial

What is the product of all whole numbers from 1 to N?

## Input

One number, 0 or more.

## Output

The product, with all digits.

## Example

```input
25
```
```output
15511210043330985984000000
```

    $ algo factorial 0
    1

    $ algo factorial 20
    2432902008176640000

## By hand

1 * 2 = 2, 2 * 3 = 6, 6 * 4 = 24, 24 * 5 = 120. So 5! is 120. `--steps` shows this for every number.

## Method

The result is kept in groups of nine digits. Multiplying by a small number goes over the groups from
the lowest one and carries what is above nine digits to the next group, as on paper.

## Why it is right

It is the definition. 0! is 1, because a product without factors changes nothing.

## Time and memory

Time O(N * digits), memory O(digits). 10000! has 35660 digits.

## Limits

With ordinary 64 bit numbers the result is wrong from 21! on.

Source: src/methods/factorial.cpp
