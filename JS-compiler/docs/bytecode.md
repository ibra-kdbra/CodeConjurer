# Bytecode

`jsteps compile` translates a program into instructions for the virtual machine, `jsteps exec` runs
them. The instructions exist as assembly text, which can be read and edited, and as a binary file.
Both hold the same: `compile --binary` gives the same bytes as `compile` followed by `assemble`, and
`disasm` gives back the text without its comments.

- [An example](#an-example)
- [The machine](#the-machine)
- [Instructions](#instructions)
- [Assembly text](#assembly-text)
- [Binary form](#binary-form)
- [What is checked](#what-is-checked)

## An example

The file `demo.js`:

<!-- source -->
```js
function counter(step = 1) {
  let count = 0;
  return () => {
    count += step;
    return count;
  };
}
const next = counter(5);
for (const word of ['a', 'b']) {
  if (word !== 'x') console.log(word, next());
}
```

`jsteps compile demo.js`:

<!-- compile -->
```
source "demo.js"

function f0 "<program>" length=0 parameters=0 registers=11 carriers=2
    ; variables: counter=r0, next=r1, word=r3
    closure r0, f1, c0
    ; 8: const next = counter(5);
    set r2, r0
    set r3, undefined
    set r4, 5
    call r1, r2, 1                     @8:14 "counter"
    ; 9: for (const word of ['a', 'b']) {
    array r2
    append r2, "a"
    append r2, "b"
    iterate c1, r2                     @9:20 "(intermediate value)"
L1:
    next r3, c1, L3
    ; 10: if (word !== 'x') console.log(word, next());
    if.same r3, "x", L2                @10:12
    global r6, "console"               @10:21
    get r5, r6, "log"                  @10:29
    set r7, r3
    set r9, r1
    set r10, undefined
    call r8, r9, 0                     @10:39 "next"
    call r4, r5, 2                     @10:29 "console.log"
L2:
    jump L1
L3:
    return undefined

function f1 "counter" length=0 parameters=1 registers=2 carriers=3 constructs
    ; variables: step=c1.0, count=c2.0
    scope c1, c0, 1
    unset.in c1, 0
    set r1, r0
    if.differ r1, undefined, L1
    set r1, 1
L1:
    store c1, 0, r1
    scope c2, c1, 1
    unset.in c2, 0
    ; 2: let count = 0;
    store c2, 0, 0
    ; 3: return () => {
    closure r1, f2, c2
    return r1

function f2 length=0 parameters=0 registers=3 carriers=1 arrow
    ; 4: count += step;
    fetch.out r0, 0, 0
    need r0, "count"                   @4:5
    fetch.out r1, 1, 0
    need r1, "step"                    @4:14
    add r0, r0, r1                     @4:11
    fetch.out r2, 0, 0
    need r2, "count"                   @4:5
    store.out 0, 0, r0
    ; 5: return count;
    fetch.out r0, 0, 0
    need r0, "count"                   @5:12
    return r0
```

## The machine

A program is a list of functions. `f0` is the program itself, and running it means calling `f0`
without arguments. Each call has its own places:

- **Registers** `r0`, `r1`, ... hold values of the script. The first ones receive the arguments; if
  there are fewer arguments than parameters, the rest is `undefined`. All other registers start as
  `undefined`, too.
- **Carriers** `c0`, `c1`, ... hold things that a script cannot see: scopes, iterators, and exceptions
  on their way through a `finally`. `c0` is the scope in which the function was made.
- `this`, the called function, and the list of all arguments.

Variables that only their own function uses live in registers. Those that a function inside uses as
well live in a **scope**: a row of numbered variables with a link to the next scope outside. A closure
is a function together with such a scope. *Empty* is a state that no script can produce. It stands for
a `let` or `const` whose declaration was not executed yet.

Calls use neighbouring registers: the function, `this`, then the arguments. The machine keeps its
calls in its own memory, so recursion of the script does not use the stack of the process.

An exception looks through the `guard` lines of the function from top to bottom. The first one whose
range contains the instruction puts the exception into its carrier and goes on at its handler. If
there is none, the call ends and the search goes on in the caller. A `finally` block exists once.
Everything that leads into it first notes in a register why, and behind the block `when` instructions
choose where to go on.

## Instructions

The letters say what the operands are:

| Letter | Operand |
|---|---|
| `d` | register that receives the result |
| `r` | register that is read |
| `v` | register that is read, or a constant |
| `c` | carrier |
| `k` | constant text |
| `n` | whole number |
| `l` | label |
| `f` | function |

`d`, `x`, `y`, `z` in the explanations stand for the operands in their order: the first one, if it
receives the result, is called d. Any instruction that calls script code, for example to turn an object
into a text, can end with whatever exception that code throws. The column "Errors" names what the
instruction itself reports.

### Values and variables

| Instruction | Operands | Effect | Errors |
|---|---|---|---|
| `set` | `d, v` | d = x | |
| `unset` | `d` | makes the register empty | |
| `need` | `r, k` | nothing, unless the register is empty; the text is the name of the variable | `ReferenceError` if it is empty |
| `scope` | `c, c, n` | puts a new scope with that many empty variables into the first carrier; the scope in the second one lies outside of it | |
| `renew` | `c` | replaces the scope by a copy; that gives each round of a loop its own variables | |
| `unset.in` | `c, n` | makes a variable of the scope empty | |
| `fetch` | `d, c, n` | d = variable of the scope | |
| `store` | `c, n, v` | variable of the scope = z | |
| `fetch.out` | `d, n, n` | d = variable of an outer scope: the first number says how many links to follow from `c0`, the second one is the variable | |
| `store.out` | `n, n, v` | the same place = z | |
| `global` | `d, k` | d = the built-in object of that name | `ReferenceError` if there is none |
| `probe` | `d, k` | the same, but `undefined` if there is none; for `typeof name` | |
| `global.put` | `k, v` | gives a built-in name another value | `ReferenceError` if there is none, `TypeError` for `undefined`, `NaN` and `Infinity` |
| `locked` | | reports the assignment to a constant | always a `TypeError` |

### Operators

| Instruction | Operands | Effect | Errors |
|---|---|---|---|
| `add` | `d, r, v` | d = x + y, for numbers and texts | `RangeError` for a text that is too long |
| `sub` | `d, r, v` | d = x - y | |
| `mul` | `d, r, v` | d = x * y | |
| `div` | `d, r, v` | d = x / y | |
| `rem` | `d, r, v` | d = x % y | |
| `pow` | `d, r, v` | d = x ** y | |
| `shl` | `d, r, v` | d = x << y | |
| `shr` | `d, r, v` | d = x >> y | |
| `shr.zero` | `d, r, v` | d = x >>> y | |
| `and` | `d, r, v` | d = x & y | |
| `or` | `d, r, v` | d = x \| y | |
| `xor` | `d, r, v` | d = x ^ y | |
| `lt` | `d, r, v` | d = x < y | |
| `le` | `d, r, v` | d = x <= y | |
| `gt` | `d, r, v` | d = x > y | |
| `ge` | `d, r, v` | d = x >= y | |
| `eq` | `d, r, v` | d = x == y | |
| `ne` | `d, r, v` | d = x != y | |
| `same` | `d, r, v` | d = x === y | |
| `differ` | `d, r, v` | d = x !== y | |
| `in` | `d, r, v` | d = x in y | `TypeError` if y is no object |
| `instanceof` | `d, r, v` | d = x instanceof y | `TypeError` if y is no function |
| `neg` | `d, r` | d = -x | |
| `number` | `d, r` | d = +x | |
| `not` | `d, r` | d = !x | |
| `invert` | `d, r` | d = ~x | |
| `typeof` | `d, r` | d = typeof x | |
| `text` | `d, r` | d = x as a text, for templates | |
| `inc` | `d, r` | d = x + 1, always as a number | |
| `dec` | `d, r` | d = x - 1, always as a number | |

### Jumps

| Instruction | Operands | Effect | Errors |
|---|---|---|---|
| `jump` | `l` | goes on at the label | |
| `if` | `r, l` | jumps if the value counts as true | |
| `unless` | `r, l` | jumps if it does not | |
| `if.nullish` | `r, l` | jumps for `undefined` and `null` | |
| `unless.nullish` | `r, l` | jumps for everything else | |
| `if.lt` | `r, v, l` | jumps if x < y | |
| `if.le` | `r, v, l` | jumps if x <= y | |
| `if.gt` | `r, v, l` | jumps if x > y | |
| `if.ge` | `r, v, l` | jumps if x >= y | |
| `unless.lt` | `r, v, l` | jumps unless x < y; for NaN that is not the same as `if.ge` | |
| `unless.le` | `r, v, l` | jumps unless x <= y | |
| `unless.gt` | `r, v, l` | jumps unless x > y | |
| `unless.ge` | `r, v, l` | jumps unless x >= y | |
| `if.eq` | `r, v, l` | jumps if x == y | |
| `if.ne` | `r, v, l` | jumps if x != y | |
| `if.same` | `r, v, l` | jumps if x === y | |
| `if.differ` | `r, v, l` | jumps if x !== y | |
| `when` | `r, n, l` | jumps if the register holds that number | |

### Objects and arrays

| Instruction | Operands | Effect | Errors |
|---|---|---|---|
| `object` | `d` | d = new empty object | |
| `array` | `d` | d = new empty array | |
| `append` | `r, v` | adds an element to the array | |
| `gap` | `r` | adds a hole to the array | |
| `spread` | `r, r` | adds all elements of the second value to the array | `TypeError` if it cannot be iterated |
| `field` | `r, k, v` | defines a property of a new object | |
| `field.at` | `r, r, v` | the same with a computed key | |
| `fields` | `r, r` | copies the own properties of the second value to the object | |
| `get` | `d, r, k` | d = property of x | `TypeError` if x is `undefined` or `null` |
| `get.at` | `d, r, v` | the same with a computed key | the same |
| `put` | `r, k, v` | gives the property of x the value z | `TypeError` if x cannot take it |
| `put.at` | `r, v, v` | the same with a computed key | the same |
| `delete` | `d, r, k` | removes the property, d = true | `TypeError` if x is `undefined`, `null` or frozen |
| `delete.at` | `d, r, v` | the same with a computed key | the same |
| `key` | `d, r, r` | d = the second value as the key of a property of the first one, so that `a[k] += 1` converts k once | `TypeError` if the first one is `undefined` or `null` |
| `need.object` | `r` | nothing, unless the value is `undefined` or `null`; for patterns | `TypeError` in that case |
| `others` | `d, r, r` | d = new object with the own properties of x, without those whose keys stand in the array y; for `{ a, ...rest }` | |

### Functions

| Instruction | Operands | Effect | Errors |
|---|---|---|---|
| `closure` | `d, f, c` | d = the function together with the scope in the carrier; an arrow function also keeps the current `this` | |
| `name` | `r, r` | gives the function in the first register the second value as its name; for computed keys | |
| `this` | `d` | d = `this` | |
| `self` | `d` | d = the function that is running | |
| `arguments` | `d` | d = a new `arguments` object | |
| `surplus` | `d, n` | d = array with the arguments from that number on; for `...rest` | |
| `call` | `d, r, n` | calls the function in register x with `this` from the next register and as many arguments as the number says from the ones behind it | `TypeError` if it is no function, `RangeError` for too many nested calls |
| `call.list` | `d, r` | the same with an array of arguments behind `this` | the same |
| `new` | `d, r, n` | like `call`, but with a new object as `this`, which is also the result unless the function returns an object | `TypeError` if it is no constructor |
| `new.list` | `d, r` | the same with an array of arguments | the same |
| `return` | `v` | ends the call with this result | |

### Exceptions and iteration

| Instruction | Operands | Effect | Errors |
|---|---|---|---|
| `throw` | `v` | throws the value | the value |
| `rethrow` | `c` | goes on with an exception that a guard caught | the exception |
| `caught` | `d, c` | d = the value of the exception in the carrier | |
| `iterate` | `c, r` | puts an iterator for an array or a text into the carrier | `TypeError` if the value cannot be iterated |
| `iterate.keys` | `c, r` | the same for the keys, as `for ... in` sees them | |
| `next` | `d, c, l` | d = next element, or a jump if there is none | |
| `take` | `d, c` | d = next element, or `undefined` | |
| `drain` | `d, c` | d = array of all elements that are left | |

## Assembly text

One instruction stands on each line. Blanks and empty lines do not matter, and a semicolon outside of a
text starts a comment.

```
source "demo.js"                      name for messages; may stand once at the start
function f1 "add" parameters=2        starts a function; they are numbered from f0
top:                                  label for the next instruction
    if.gt r0, 9, top @3:7 "a.b"       instruction, position in the source, description
    guard top, end, handler, c1       exceptions between two labels go to the third one
```

- The properties of a function are `length=` (the property `length` of the function), `parameters=`,
  `registers=`, `carriers=`, `constructs` (the function can be used with `new`) and `arrow`. A missing
  `length` is the number of parameters. Missing numbers of registers and carriers are counted from the
  instructions. The name is optional.
- Labels consist of letters, digits and the characters `.`, `_`, `+`, `-`. They are valid in their function.
- Constants are `undefined`, `null`, `true`, `false`, texts and numbers. Texts use double quotes and the
  escapes of JSON. Numbers are written as in JavaScript, without other radixes, and `NaN`, `Infinity`,
  `-Infinity` and `-0` are numbers as well.
- `@LINE:COLUMN` says which place in the source an instruction belongs to. Instructions without it belong
  to the place of the last one before them. A text behind it says how messages name the operand
  (`a.b is not a function`).

A fault is reported as an `AssemblyError` with line and column and exit status 3. This program was
written by hand:

<!-- small -->
```
source "a"
function f0
    return 1.5 @2:3
```

## Binary form

All numbers are stored with the lowest byte first. A word has 4 bytes. A text is a word with the
number of its UTF-16 units and then 2 bytes for each unit. Everything follows without gaps:

1. the letters `JSTEPS`, the byte `1A`, and a byte with the version of the format, `1`
2. the name of the source, a text
3. a word with the number of constants, and the constants: a byte for the kind (0 `undefined`, 1 `null`,
   2 `false`, 3 `true`, 4 number, 5 text), for a number the 8 bytes of the double, for a text the text
4. a word with the number of functions, and for each function
   - five words: name (number of the constant plus 1, or 0 for none), length, parameters, registers,
     carriers
   - a byte: 1 for `constructs`, 2 for `arrow`, or the sum
   - a word with the number of instructions, and for each one a byte with its number and a word for
     each operand. The numbers count the instructions in the order of the tables above, from 0 for `set`
     to 97 for `drain`. An operand of the kind `v` has the highest bit set if the rest is the number of a
     constant. The operand `l` is the number of an instruction.
   - a word with the number of positions, and for each one four words: instruction, line, column, and
     description (number of the constant plus 1, or 0)
   - a word with the number of guards, and for each one four words: first instruction, instruction behind
     the last one, handler, carrier

Constants are numbered in the order of their first use, so the same source always gives the same bytes.
There is no checksum. These are the 85 bytes of the small program above, with the place of the first byte
in front:

<!-- bytes -->
```
  0  4a 53 54 45 50 53 1a    | JSTEPS and 1A
  7  01                      | version 1
  8  01 00 00 00             | name of the source: 1 unit
 12  61 00                   | "a"
 14  01 00 00 00             | 1 constant
 18  04                      | kind 4, a number
 19  00 00 00 00 00 00 f8 3f | 1.5
 27  01 00 00 00             | 1 function
 31  00 00 00 00             | without a name
 35  00 00 00 00             | length 0
 39  00 00 00 00             | parameters 0
 43  00 00 00 00             | registers 0
 47  01 00 00 00             | carriers 1
 51  00                      | no properties
 52  01 00 00 00             | 1 instruction
 56  59                      | return
 57  00 00 00 80             | constant 0
 61  01 00 00 00             | 1 position
 65  00 00 00 00             | of instruction 0
 69  02 00 00 00             | line 2
 73  03 00 00 00             | column 3
 77  00 00 00 00             | no description
 81  00 00 00 00             | 0 guards
```

## What is checked

A file is not trusted. Before anything runs, the machine makes sure that all sizes fit into the file, that
every instruction is known, that all operands name something that exists, that jumps and guards stay inside
their function, that a function cannot run past its end, and that the arguments of calls lie in registers.
One function can have up to 16777216 registers, carriers and instructions. What fails is refused with the
place and the reason as a `BytecodeError` (or as an `AssemblyError`) and exit status 3.

The rest is looked at while the program runs. An instruction that finds the wrong thing in a register or
a carrier throws a `TypeError` that begins with "faulty bytecode". An empty register that is read like
other values counts as `undefined`.
