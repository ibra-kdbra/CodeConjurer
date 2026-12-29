# multiply

What is A times B, if only additions are allowed?

## Input

Two numbers of any size.

## Output

The product.

## Example

```input
-37 24
```
```output
-888
```

    $ algo multiply -7 6
    -42

    $ algo multiply 12345678901234567890 98765432109876543210
    1219326311370217952237463801111263526900

## By hand

24 * 37: the digits of 24 are 2 and 4. Begin with 0. Digit 2: 0 * 10 + 37 + 37 = 74. Digit 4:
74 * 10 = 740, and four times 37 more is 888. The signs differ, so the result is -888.

## Method

The digits of the shorter number are read from the left. For each one the product so far is
multiplied by ten and the other number is added as often as the digit says. Ten times p is made of
additions as well: 2p = p + p, 4p = 2p + 2p, 8p = 4p + 4p, 10p = 8p + 2p.

## Why it is right

a = 10 * (a / 10) + a % 10. So a * b is ten times (a / 10) * b plus (a % 10) times b. Reading the digits
from the left does exactly this.

## Time and memory

Time O(digits of A * digits of B), memory O(digits).

## Limits

Adding B to itself A times would take 2^63 additions for numbers with 64 bits.

Source: src/methods/multiply.cpp
