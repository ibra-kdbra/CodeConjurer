# JS-compiler

`jsteps` runs programs written in a subset of JavaScript and shows every step on the way: the tokens,
the syntax tree, the bytecode as readable assembly text, and the execution. There are two engines, an
interpreter that walks through the syntax tree and a compiler with a virtual machine. Both give the same
results, down to the line and column of an error message.

It is written in C++17 without other libraries. It is made for learning how a language works, for looking
at your own programs from the inside, and for running small scripts.

- [Build](#build)
- [One program, step by step](#one-program-step-by-step)
- [Commands](#commands)
- [The language](#the-language)
- [Limits](#limits)
- [How it works](#how-it-works)
- [Speed](#speed)
- [Tests](#tests)

## Build

A compiler for C++17 and CMake 3.16 or newer are needed, on a system with POSIX functions such as Linux.
The tests use GoogleTest (`libgtest-dev` on Debian and Ubuntu); if it is not installed, CMake downloads it.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure   # optional
cmake --install build --prefix ~/.local      # optional
```

The program is `build/jsteps`. With `-DBUILD_TESTING=OFF` the tests are left out.

## One program, step by step

The examples below were run in the folder [examples](examples), with `jsteps` in the search path. `first.js` is this
program:

```js
// The program that the README follows through all steps.
function average(list) {
  let sum = 0;
  for (const n of list) sum += n;
  return sum / list.length;
}
console.log('average:', average([3, 4, 8]));
```

It runs in the virtual machine, or in the interpreter:

```console
$ jsteps first.js
average: 5
$ jsteps interpret first.js
average: 5
```

The first step cuts the text into tokens. Each line has the place, the kind, the text, and the value if it
looks different:

```console
$ jsteps tokens first.js | head -n 9
2:1     keyword    "function"
2:10    name       "average"
2:17    punctuator "("
2:18    name       "list"
2:22    punctuator ")"
2:24    punctuator "{"
3:3     keyword    "let"
3:7     name       "sum"
3:11    punctuator "="
```

The parser makes a tree of them. Each line says which part the node plays for the one above it:

```console
$ jsteps ast first.js | tail -n 14
          Property "length"  @5:21
  ExpressionStatement  @7:1
    Access  @7:1
      base: Name "console"  @7:1
      Property "log"  @7:9
      Call  @7:9
        argument: String "average:"  @7:13
        argument: Access  @7:25
          base: Name "average"  @7:25
          Call  @7:25
            argument: Array  @7:33
              Number 3  @7:34
              Number 4  @7:37
              Number 8  @7:40
```

`tokens --json` and `ast --json` print the same for other programs, the tree in the ESTree format. Both
formats are described in [docs/formats.md](docs/formats.md).

The compiler translates the tree into instructions for registers `r0`, `r1`, ... Comments show the lines
that they come from, and `@` the place for error messages:

```console
$ jsteps compile first.js
source "first.js"

function f0 "<program>" length=0 parameters=0 registers=9 carriers=1
    ; variables: average=r0
    closure r0, f1, c0
    ; 7: console.log('average:', average([3, 4, 8]));
    global r3, "console"               @7:1
    get r2, r3, "log"                  @7:9
    set r4, "average:"
    set r6, r0
    set r7, undefined
    array r8
    append r8, 3
    append r8, 4
    append r8, 8
    call r5, r6, 1                     @7:25 "average"
    call r1, r2, 2                     @7:9 "console.log"
    return undefined

function f1 "average" length=1 parameters=1 registers=4 carriers=2 constructs
    ; variables: list=r0, sum=r1, n=r3
    ; 3: let sum = 0;
    set r1, 0
    ; 4: for (const n of list) sum += n;
    set r2, r0
    iterate c1, r2                     @4:19 "list"
L1:
    next r3, c1, L2
    add r1, r1, r3                     @4:29
    jump L1
    ; 5: return sum / list.length;
L2:
    get r3, r0, "length"               @5:21
    div r2, r1, r3                     @5:14
    return r2
```

All instructions are explained in [docs/bytecode.md](docs/bytecode.md). The assembly text can be changed, or written by
hand like [countdown.jsa](examples/countdown.jsa). `exec` runs it. `assemble` makes a binary file of it, and
`disasm` turns that back into text:

```console
$ jsteps exec countdown.jsa
3
2
1
$ jsteps compile --binary first.js -o first.jsb
$ jsteps exec first.jsb
average: 5
```

With `--trace` the machine reports each instruction and the values that it reads, on standard error:

```console
$ jsteps --trace first.js 2>&1 | head -n 12
f0:0  closure r0, f1, c0
f0:1  global r3, "console"
f0:2  get r2, r3, "log"                 r3={}
f0:3  set r4, "average:"
f0:4  set r6, r0                        r0=[Function: average]
f0:5  set r7, undefined
f0:6  array r8
f0:7  append r8, 3                      r8=[]
f0:8  append r8, 4                      r8=[ 3 ]
f0:9  append r8, 8                      r8=[ 3, 4 ]
f0:10  call r5, r6, 1                   r6=[Function: average], r7=undefined, r8=[ 3, 4, 8 ]
f1:0  set r1, 0
```

The interpreter reports statements and variables:

```console
$ jsteps interpret --trace first.js 2>&1 | head -n 8
2:1  FunctionDeclaration
7:1  ExpressionStatement
2:18  list = [ 3, 4, 8 ]
3:3  Declaration
3:7  sum = 0
4:3  ForOf
4:14  n = 3
4:25  ExpressionStatement
```

Errors come with their place and the calls that led there:

```console
$ jsteps -e 'const area = shape => shape.width * shape.height();
> console.log(area({ width: 2 }));'
<text>:1:43: TypeError: shape.height is not a function
    const area = shape => shape.width * shape.height();
                                              ^
    in area at <text>:1:43
    in <program> at <text>:2:13
$ jsteps check -e 'if (a > 1 { b(); }'
<text>:1:11: SyntaxError: expected ')' but found '{'
    if (a > 1 { b(); }
              ^
```

## Commands

```console
$ jsteps help
Usage: jsteps COMMAND [OPTIONS] FILE
       jsteps [OPTIONS] FILE            the same as jsteps run

Runs programs in a subset of JavaScript and shows the steps on the way.

Commands:
  run FILE             compile the program and run it in the virtual machine
  interpret FILE       run the program by walking through its syntax tree
  check FILE           only look for syntax errors
  tokens FILE          show the tokens
  ast FILE             show the syntax tree
  compile FILE         translate to assembly text or to binary bytecode
  assemble FILE        translate assembly text to binary bytecode
  disasm FILE          translate binary bytecode to assembly text
  exec FILE            run assembly text or binary bytecode in the virtual machine
  bench [FILE...]      compare the speed of both engines
  help [COMMAND]       explain the commands
  --version            show the version

FILE can be - for standard input. -- ends the options.
jsteps help COMMAND lists the options of a command.

Exit status: 0 success, 1 uncaught exception of the script, 2 wrong use or a
file that cannot be read or written, 3 invalid input, 4 a limit was reached.
$ jsteps help run
Usage: jsteps run [OPTIONS] FILE

Compile the program and run it in the virtual machine.

Options:
  -e TEXT              use TEXT as the program instead of a file
  --trace              report each step to standard error
  --max-call-depth N   most nested calls (10000)
  --max-steps N        stop after N steps; 0 means no limit (0)
  --max-memory SIZE    most memory for the script in bytes, or with K, M or G behind the number (1G)
  --seed N             start value of Math.random; without it each run is different
```

Standard output only carries results; messages, traces and `console.error` go to standard error. If the
output cannot be written, for example because the disk is full, the program says so and ends with status 2.

## The language

Programs have the meaning that the ECMAScript standard gives them in strict mode. Syntax and well-known names that
are not supported are refused with a message before the program starts. Functions of the library that are missing are
simply not there (`TypeError: ... is not a function`).

**Statements:** `var`, `let`, `const`, `if`, `while`, `do`, `for`, `for ... of`, `for ... in`, `switch`, `break` and `continue`
with labels, `return`, `throw`, `try`/`catch`/`finally`, functions, blocks. Semicolons may be left out by the rules of the
standard.

**Expressions:** all operators including `**`, `??`, `?.` and all assignments; functions, arrow functions and closures;
default values, rest parameters, spread, destructuring; literals for arrays and objects with methods and computed keys;
template literals; `new` with functions of the script, prototypes, `this`, `arguments`.

**Library:**

| | |
|---|---|
| `console` | `log`, `info`, `debug`; `error` and `warn` write to standard error |
| `Object` | `assign`, `create`, `entries`, `freeze`, `fromEntries`, `getPrototypeOf`, `hasOwn`, `is`, `isFrozen`, `keys`, `values` |
| objects | `hasOwnProperty`, `isPrototypeOf`, `toString`, `valueOf` |
| functions | `apply`, `bind`, `call`, `length`, `name`, `prototype` |
| `Array` | `from`, `isArray`, `of` |
| arrays | `at`, `concat`, `every`, `fill`, `filter`, `find`, `findIndex`, `findLast`, `findLastIndex`, `flat`, `flatMap`, `forEach`, `includes`, `indexOf`, `join`, `lastIndexOf`, `length`, `map`, `pop`, `push`, `reduce`, `reduceRight`, `reverse`, `shift`, `slice`, `some`, `sort`, `splice`, `unshift` |
| `String` | `fromCharCode`, `fromCodePoint` |
| texts | `at`, `charAt`, `charCodeAt`, `codePointAt`, `concat`, `endsWith`, `includes`, `indexOf`, `lastIndexOf`, `length`, `padEnd`, `padStart`, `repeat`, `replace`, `replaceAll`, `slice`, `split`, `startsWith`, `substring`, `toLowerCase`, `toUpperCase`, `trim`, `trimEnd`, `trimStart`; they search for texts |
| `Number` | `isFinite`, `isInteger`, `isNaN`, `isSafeInteger`, `parseFloat`, `parseInt`, and all constants |
| numbers | `toFixed`, `toString` |
| `Math` | `abs`, `acos`, `asin`, `atan`, `atan2`, `cbrt`, `ceil`, `cos`, `exp`, `floor`, `hypot`, `log`, `log10`, `log2`, `max`, `min`, `pow`, `random`, `round`, `sign`, `sin`, `sqrt`, `tan`, `trunc`, and all constants |
| `JSON` | `parse`, `stringify` |
| errors | `Error`, `RangeError`, `ReferenceError`, `SyntaxError`, `TypeError`, with `message`, `name` and `cause` |
| others | `Boolean`, `isFinite`, `isNaN`, `parseFloat`, `parseInt`, `Date.now`, `performance.now` |

**Not supported:** classes, getters and setters, generators, `async`, modules, regular expressions, `BigInt`, `Symbol`, `Map`,
`Set`, `Proxy`, `eval`, `with`, tagged templates, `__proto__`, escapes in names.

Good to know if you come from another language:

- All numbers are floating point numbers with 64 bits: `7 / 2` is `3.5`, and nothing wraps at 32 bits. Comparisons
  give `true` and `false`.
- Of several functions with the same name in the same place the last one counts, however many arguments a call has.
- `010` is an error. Octal numbers are written `0o10`.
- Parameters need commas between them, and a `}` too many is an error.
- `int`, `char` or `sizeof` are ordinary names.
- Results are only shown by `console.log`.

Where a program can notice a difference to node:

- `console.log` always shows an object on one line, errors as `[TypeError: text]`, and does not know formats such as `%s`.
- Errors have no property `stack`. The text of a function is `function name() { [code] }`.
- `toUpperCase` and `toLowerCase` only change letters up to U+00FF.
- `toString(radix)` writes as few digits as are needed to tell the number from its neighbours, node often writes more:
  `(1e21).toString(7)` is `5135235413265003023000000` here and `5135235413265003022600000` in node.
- `**` and functions such as `Math.sin`, `Math.exp` or `Math.cbrt` can differ in the last digit, because the algorithms are
  others: `3.5 ** 3.5` is `80.21178022896636` here and `80.21178022896638` in node.
- The names of errors are the same, but not all messages: `JSON.parse('{')` says `invalid JSON at the end: ...`.
- `({ a: f().x } = null)` does not call `f`, as the standard says; node does. The function that `JSON.parse` can take gets two
  arguments, in node 22 three.
- `JSON.stringify(value, null, 0.5)` writes everything in one line, as the standard says; node 22 breaks the lines.
- The longest text has 268435456 units, in node 22 about twice as many.
- `this` is `undefined` outside of functions. There is no `Function`, so the property `constructor` of a function gives `Object`.
- `String(Math)` and `String(JSON)` are `[object Object]`.
- `sort` of a frozen array with a single element is an error, as the standard says; node allows it. If the function given to `sort`
  contradicts itself, the order can be another one than in node.
- `<!--` is no comment. `x <!--y` compares `x` with `!(--y)`.
- In `list[key]++` and `list[key] += 1` a key that is an object is converted to a text once, as the standard says; node
  does it twice. Likewise `{ ...x, a: 1, b: 2, a: 3 }` has the keys `a, b` in this order, in node 22 `b, a`.
- Every character from U+0080 on that is no white space can be part of a name.

## Limits

| | Default | Option | What happens |
|---|---|---|---|
| nested calls | 10000 | `--max-call-depth` | `RangeError`, which the script can catch |
| memory of the script | 1 GiB | `--max-memory` | message, exit status 4 |
| steps | none | `--max-steps` | message, exit status 4 |
| length of a text | 268435456 units | | `RangeError` |
| nesting of the source text | about 5000 levels | | syntax error |
| registers, instructions of a function | 16777216 | | syntax error with the place |

A step is a statement or a function call in the interpreter and an instruction in the machine, so the numbers of both
cannot be compared.

JSON and arrays inside of arrays count as nested calls while they are converted. The memory limit also counts a text that a
function such as `join` or `replaceAll` is still working on, and it applies to the size of the source file. It is about what the
script holds; the process as a whole takes more. 21 programs that filled 64 MiB in different ways ended with 40 to 114 MB. The native
stack of the interpreter is not counted. With a higher `--max-call-depth` it can take up to 1 GiB.

What a script has written before it reaches a limit is kept.

```console
$ jsteps -e 'function f(n) { return f(n + 1); } try { f(0); } catch (e) { console.log(e.name, e.message); }'
RangeError Maximum call stack size exceeded
$ jsteps --max-steps 1000 -e 'while (true);'
jsteps: the script was stopped after 1000 steps
```

## How it works

| Folder | Content |
|---|---|
| [src/base](src/base) | positions, texts, numbers, output, the large native stack |
| [src/syntax](src/syntax) | tokens, parser, scopes, printed trees |
| [src/runtime](src/runtime) | values, garbage collection, objects, operators, library; used by both engines |
| [src/interpreter](src/interpreter) | the engine that walks through the tree |
| [src/bytecode](src/bytecode) | instructions, compiler, assembler, binary files, the check before a program runs |
| [src/vm](src/vm) | the machine |
| [src/run](src/run) | runs a program and reports its error |
| [src/app](src/app) | command line and benchmark |

- The parser finds out which variables a function inside uses as well. All others live in registers, or in numbered places of the
  interpreter, so no variable is looked up by its name while a program runs.
- Values take 8 bytes: a number, or a pointer or constant hidden in one of the many patterns that mean "not a number".
- Memory that cannot be reached any more is released by a mark and sweep collection, also groups of objects that refer to each
  other. It only happens at function calls and at the end of loop rounds, where all values in use are known.
- Texts that are put together piece by piece are joined when somebody looks at them, so `text += piece` in a loop takes time
  in proportion to the length of the result.
- An array only keeps the elements that exist: `a[4000000000] = 1` takes no more memory than `a[0] = 1`.
- Long sums and long chains of `else if` are lists in the tree and need no nested calls.
- Calls of the script do not use the native stack in the machine. The interpreter needs it, and gets a stack of its own of up
  to 1 GiB; the system only provides the part that is used.

## Speed

`jsteps bench` compares both engines, and with `--node` also node, if it is installed. Without files it takes seven small programs
of its own. Measured on 2026-12-27 with GCC 13.3, build type Release, on a virtual machine with 4 cores (Intel Xeon, 2.1 GHz), node 22.24:

```text
$ jsteps bench --node
milliseconds, median (fastest-slowest) of 5 rounds
program     interpreter             virtual machine         node                    result
calls       70.9 (63.5-101.8)       15.5 (15.4-17.4)        4.0 (2.3-4.4)           same
loops       120.3 (98.0-136.3)      17.1 (16.6-18.7)        9.7 (8.6-11.2)          same
closures    35.7 (31.6-50.1)        12.1 (10.1-16.2)        2.2 (1.8-3.4)           same
text        41.0 (35.4-47.8)        20.0 (18.6-21.2)        13.6 (12.5-26.5)        same
properties  99.2 (80.2-115.0)       44.7 (37.2-49.2)        5.0 (4.3-7.8)           same
sorting     39.5 (37.0-52.6)        17.9 (17.2-19.0)        16.2 (12.5-17.7)        same
sieve       83.0 (79.9-96.1)        15.6 (14.9-16.5)        14.6 (12.3-18.4)        same
```

Other programs were running on the machine, so this is the least disturbed one of 12 runs. node translates programs into
machine code, which this project does not do.

## Tests

`ctest` runs 291 tests. They need about 50 seconds of processor time.

- Every program in [tests/programs](tests/programs) goes four ways: through the interpreter; through the compiler and the machine; through assembly
  text; through a binary file, back to text and to a binary file again. Output, error report and exit status have to be the same,
  and equal to a stored output that comes from node.
- If node is installed, it runs these programs, the examples and random programs as a referee, and the parser inside of node checks
  the trees.
- A generator makes random valid programs. `JSTEPS_RANDOM_PROGRAMS=5000 JSTEPS_RANDOM_SEED=1000` in the environment makes the test
  use more and other ones; a program that fails is stored.
- Source, assembly text and binary files are cut off and damaged at every place, and random bytes and tokens are read. Only the
  exit statuses named above may come out.
- Other tests look at limits, the command line, the documentation, and this page: every example above with a `$` in front is run
  and compared.
- Faults that were put into the program on purpose show whether the tests find something. [docs/tests.md](docs/tests.md) lists
  faults with the tests that failed.

For a run with AddressSanitizer and UndefinedBehaviorSanitizer:

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DJSTEPS_SHORT_TESTS=ON \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

The program does its work in a second thread, which has the large stack. For ThreadSanitizer, take these flags with Clang; without the
second one it records every nested call and has no room for as many as the tests make:

```sh
cmake -S . -B build-tsan -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo -DJSTEPS_SHORT_TESTS=ON \
      -DCMAKE_CXX_FLAGS="-fsanitize=thread -mllvm -tsan-instrument-func-entry-exit=0"
```
