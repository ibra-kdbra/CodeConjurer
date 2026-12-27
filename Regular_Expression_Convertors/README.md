# regauto: regular expressions as finite automata

A command line program and a C++17 library for people who learn, teach or check regular languages. It turns a regular
expression into

- an epsilon-NFA (Thompson's construction),
- an NFA without epsilon moves (epsilon elimination),
- a DFA (subset construction) and
- the minimal DFA (Hopcroft's algorithm),

shows each of them as a table, as input for Graphviz, as JSON or as plain numbers, tells whether words are matched, and
tells whether two expressions describe the same language. If they do not, it gives a shortest word that makes the
difference.

"Regular expression" is meant as in the theory of formal languages: an expression describes a set of words and always
covers the whole word. There are no captures, back references, look-around, anchors or lazy quantifiers.

## Build

You need CMake 3.16 or newer and a C++17 compiler. The tests use GoogleTest; if it is not installed, CMake downloads it.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure   # with CMake before 3.20: cd build && ctest
cmake --install build --prefix ~/.local      # optional: program, library, headers, CMake package
```

The program is `build/regauto`. `-DBUILD_TESTING=OFF` leaves the tests out.

## One expression, four automata

`(go|no)+` describes the words that consist of one or more times `go` or `no`.

```console
$ regauto convert '(go|no)+'
Epsilon-NFA of (go|no)+
10 states, start 0, accepting 9

    state | ε     | g | n | o
----------+-------+---+---+---
->  0     | 1     | - | - | -
    1     | {2,3} | - | - | -
    2     | -     | 4 | - | -
    3     | -     | - | 5 | -
    4     | -     | - | - | 6
    5     | -     | - | - | 7
    6     | 8     | - | - | -
    7     | 8     | - | - | -
    8     | {1,9} | - | - | -
  * 9     | -     | - | - | -

-> start   * accepting   - no transition
No transition anywhere on: any other

NFA of (go|no)+
5 states, start 0, accepting 3, 4

    state | g | n | o
----------+---+---+---
->  0     | 1 | 2 | -
    1     | - | - | 3
    2     | - | - | 4
  * 3     | 1 | 2 | -
  * 4     | 1 | 2 | -

-> start   * accepting   - no transition
No transition anywhere on: any other

DFA of (go|no)+
4 states, start 0, accepting 3

    state | g | n | o
----------+---+---+---
->  0     | 1 | 2 | -
    1     | - | - | 3
    2     | - | - | 3
  * 3     | 1 | 2 | -

-> start   * accepting   - no transition
No transition anywhere on: any other
The dead state is left out: where a transition is missing, the word is rejected.

Minimal DFA of (go|no)+
3 states, start 0, accepting 2

    state | [gn] | o
----------+------+---
->  0     | 1    | -
    1     | -    | 2
  * 2     | 1    | -

-> start   * accepting   - no transition
No transition anywhere on: any other
The dead state is left out: where a transition is missing, the word is rejected.
```

The rows are states, the columns are symbols, and the cells are the states that follow. Each step removes something: the
NFA has no silent moves (column `ε`), the DFA has at most one target per cell, and the minimal DFA has joined the states 1
and 2 of the DFA, which accept the same continuations. `g` and `n` have become one column, `[gn]`, because the
automaton does not tell them apart.

States are numbered from 0 in breadth-first order from the start, silent moves first and then symbols in ascending order.
So the same input always gives the same output, byte by byte, and two expressions for the same language over the same
alphabet give identical minimal DFAs.

The dead state, from which no word can be accepted, is left out. `--complete` shows it; then every state has a transition
for every symbol:

```console
$ regauto convert --to min --complete '(go|no)+'
Minimal DFA of (go|no)+
4 states, start 0, accepting 3

    state | any other | [gn] | o
----------+-----------+------+---
->  0     | 1         | 2    | 1
    1     | 1         | 1    | 1
    2     | 1         | 1    | 3
  * 3     | 1         | 2    | 1

-> start   * accepting   - no transition
```

`any other` stands for all symbols that the expression does not tell apart. By default the alphabet is all of Unicode,
and the program never enumerates it. `--alphabet` restricts it:

```console
$ regauto convert --to min --complete --alphabet gno '(go|no)+'
Minimal DFA of (go|no)+
4 states, start 0, accepting 3

    state | [gn] | o
----------+------+---
->  0     | 1    | 2
    1     | 2    | 3
    2     | 2    | 2
  * 3     | 1    | 2

-> start   * accepting   - no transition
```

### Drawing

`--format dot` writes input for Graphviz: `regauto convert -t min -f dot '(go|no)+' | dot -Tsvg -o go.svg`

```console
$ regauto convert --to min --format dot '(go|no)+'
digraph minimal_DFA {
  // The dead state is left out: where a transition is missing, the word is rejected.
  rankdir=LR;
  label="minimal DFA of (go|no)+";
  labelloc=t;
  node [shape=circle];
  entry [shape=point, label=""];
  s0 [label="0"];
  s1 [label="1"];
  s2 [label="2", shape=doublecircle];
  entry -> s0;
  s0 -> s1 [label="[gn]"];
  s1 -> s2 [label="o"];
  s2 -> s1 [label="[gn]"];
}
```

A set that is too long for an arrow is drawn as `set 1` and explained above the drawing.

### For other programs

`--format json` contains the symbol classes as ranges of code points, and the transitions refer to them by number (`null`
is an epsilon move). Without `--to`, the output is an array with all four automata.

```console
$ regauto convert --to min --format json '[^a]b'
{
  "kind": "minimal DFA",
  "expression": "[^a]b",
  "alphabet": [[0, 55295], [57344, 1114111]],
  "classes": [
    {"id": 0, "label": "any other", "symbols": [[0, 96], [99, 55295], [57344, 1114111]]},
    {"id": 1, "label": "a", "symbols": [[97, 97]]},
    {"id": 2, "label": "b", "symbols": [[98, 98]]}
  ],
  "states": 3,
  "start": 0,
  "accepting": [2],
  "complete": false,
  "transitions": [
    {"from": 0, "class": 0, "to": 1},
    {"from": 0, "class": 2, "to": 1},
    {"from": 1, "class": 2, "to": 2}
  ]
}
```

`--format plain` consists of numbers in fixed lines, for the DFA (`--to dfa`) and the minimal DFA (default). The lines are:
number of states; the states; number of symbols that have a transition; these symbols; start state; number of accepting
states; the accepting states; number of transitions; then one line per transition with origin, symbol and target, ordered
by origin and symbol. States count from 1, every item of a list is followed by a space, an empty list is an empty
line, and there is never a dead state. White space and unprintable symbols are written as `\xHH` or `\u{H...}`. Every
symbol gets its own line, so at most 1000 different symbols may have transitions.

```console
$ regauto convert --format plain 'xy*|z'
3
1 2 3
3
x y z
1
2
2 3
3
1 x 2
1 z 3
2 y 2
```

## Matching words

```console
$ regauto match '(go|no)+' gono nogo go now ''
accepted  "gono"
accepted  "nogo"
accepted  "go"
rejected  "now"  stuck at symbol 3, "w": no transition from state 2
rejected  ε  ends in state 0, not accepting
```

Without words on the command line, every line of standard input is a word (or of a file, with `--words FILE`); an empty
line is the empty word, written `ε`. Every answer is written as soon as it is known. `--trace` shows the states after every symbol, and `--use` selects the automaton. All
four give the same answers:

```console
$ regauto match --trace --use nfa '(go|no)+' gonn
rejected  "gonn"  stuck at symbol 4, "n": no transition from state 2
  start {0}
  "g" -> {1}
  "o" -> {3}
  "n" -> {2}
```

A run reads the word once from left to right and never goes back, so its time grows linearly with the word, also for
expressions such as `(p*)*q` that can keep a backtracking matcher busy for ever.

## Comparing expressions

```console
$ regauto compare '(p|q)*' '(p*q*)*'
equivalent

$ regauto compare '(pp)*|(ppp)*' '()|pp+'
not equivalent: "ppppp" is accepted only by the second expression
```

The word is a shortest one, and the first of these in the order of the symbols. Both expressions use the same alphabet.

## Standard notation

From weak to strong: union, concatenation, repetition.

| Form | Meaning |
|---|---|
| `x` | the symbol itself, for every character without a special meaning, including digits, space and non-ASCII letters |
| `RS`, `R\|S`, `(R)` | concatenation, union, grouping |
| `R*` `R+` `R?` | zero or more, one or more, zero or one |
| `R{m}` `R{m,}` `R{m,n}` | exactly m, at least m, between m and n times |
| `()` or `ε` | the empty word |
| `.` | any one symbol of the alphabet |
| `[abc]` `[a-f0-9]` `[^abc]` | one symbol in the set, or not in the set |
| `\d` `\w` `\s`, `\D` `\W` `\S` | ASCII digits, letters with digits and `_`, white space; their complements. Also inside brackets |
| `\n` `\t` `\r` `\f` `\v` `\xHH` `\u{H...}` | control characters, and any character by its hexadecimal number |
| `\` before `\| * + ? { } ( ) [ ] . \ ^ $ - ε` | that character |

Details worth knowing:

- Several operators in a row apply one after the other: `x*?` is "optional `x*`", not a lazy quantifier.
- `^` and `$` have no meaning, because an expression always covers the whole word. They have to be escaped.
- An empty alternative such as `x|` is an error; write `()` for the empty word.
- Inside brackets, `[`, `]` and `\` have to be escaped, `^` only as the first and `-` only between other members.
- `[^...]` can be empty, for example `[^p]` with `--alphabet p`. That is the empty language, not an error.
- `e` is an ordinary letter.

## Textbook notation

`--syntax textbook` reads what many books write: union is `|` or `+`, concatenation is juxtaposition or a dot, repetition is
only `*`, and the empty word is `$`, `ε` or `()`. Letters and digits of all scripts are symbols. Every other character has
to be escaped.

```console
$ regauto match --syntax textbook 'a.b*+$' abb '' b
accepted  "abb"
accepted  ε
rejected  "b"  stuck at symbol 1, "b": no transition from state 0
```

The same text can mean different things. If you know one of these notations:

| You write | and mean | Standard notation | Textbook notation |
|---|---|---|---|
| `a+b` | a or b | `a\|b` (here `a+b` is one or more `a`, then `b`) | `a+b` |
| `a.b` | a, then b | `ab` (here `a.b` has any symbol in the middle) | `a.b` |
| `e` | the empty word | `()` | `$` |
| `$` | the empty word | `()` (here `$` is an error) | `$` |
| `a b` | ab | `ab` (here the space is a symbol) | `ab` (here the space is an error) |

## Errors

```console
$ regauto convert '(day|*night)'
regauto: nothing to repeat at character 6
  (day|*night)
       ^
hint: write \* for the sign itself

$ regauto convert 'früh{3,1}'
regauto: minimum 3 is larger than maximum 1 at character 5
  früh{3,1}
      ^
```

The position counts characters from 1. Results go to standard output and problems to standard error. The exit status is
0 for success, "all words accepted" or "equivalent"; 1 for "a word was not accepted" or "not equivalent"; 2 for wrong usage
or a malformed expression; 3 if a limit was reached or a file could not be read or written. After an error, no part of a
result is written to standard output; only the answers that `match` has given before the error stay. The file of
`--output` is not touched until the result is complete.

An expression that is missing or `-` is read from standard input, one line each, with only the line end removed. All text is
read as UTF-8, and one symbol is one Unicode code point; invalid bytes are an error.
`regauto --help` lists all options.

## Limits

A short expression can need a huge automaton: `(p|q)*p(p|q){k}` needs 2^(k+1) states. Limits stop the program with a
message before that uses up the machine:

```console
$ regauto convert --to dfa '(p|q)*p(p|q){40}'
regauto: the DFA has more states than the limit of 100000
hint: the limit can be raised with --max-states
```

| Limit | Default | Option |
|---|---|---|
| states of an automaton | 100,000 | `--max-states` |
| transitions of an automaton, steps of a comparison, cells of a table (every line of a tall row counts) | 10,000,000 | `--max-transitions` |
| number in `{m,n}` | 10,000 | `--max-repeat` |
| symbols and operators with repetitions written out | 1,000,000 | `--max-size` |
| memory for the sets of the subset construction | 256 MiB | `--max-memory` |
| length of a line of the input, that is of an expression or a word | 16 MiB | `--max-line` |

Nesting has no limit of its own: parsing, converting and freeing work without recursion, and 200,000 nested parentheses
are fine.

Measured with GCC 13.3 in Release mode on one core of a shared virtual machine (Intel Xeon, 2.1 GHz), processor time of the
whole program including output:

| Input | Time | Memory |
|---|---|---|
| `p*` written 4,000 times in a row, minimal DFA | under 0.01 s | under 10 MB |
| `(p\|q)*p(p\|q){17}`, DFA with 262,144 states (`--max-states 300000`) | 0.50 s | 47 MB |
| 200,000 nested parentheses, minimal DFA | 0.02 s | 14 MB |
| `p{10000}{9}`, minimal DFA with 90,001 states | 0.10 s | 18 MB |
| `(p*)*q` against 100,000 times `p`, run with the epsilon-NFA | 0.01 s | under 10 MB |

## Library

```cpp
#include <regauto/regauto.hpp>

regauto::ParseOptions options;
options.alphabet = regauto::SymbolSet::parse("A-Z0-9-");
regauto::Pattern rule("(BUG|TASK)-[1-9][0-9]{0,3}", options);

regauto::Automaton automaton = regauto::convert(rule, regauto::AutomatonKind::minimal_dfa);
if (regauto::match(automaton, "BUG-17")) { /* ... */ }

regauto::Comparison comparison = regauto::compare(rule, regauto::Pattern("(BUG|TASK)-[1-9][0-9]*", options));
if (!comparison) std::cout << regauto::quote_word(comparison.word) << "\n";   // "BUG-10000"
```

[examples/ticket_ids.cpp](examples/ticket_ids.cpp) is this as a complete program:

```console
$ regauto_example
states: 12
BUG-17: valid
TASK-0: invalid
BUG-12345: invalid
the rewritten rule differs, for example on "BUG-10000"
parenthesis is never closed at character 1
  (BUG|TASK-1
  ^
hint: write \( for a parenthesis as a symbol
```

After `cmake --install`, another project uses it with

```cmake
find_package(regauto 1.0 REQUIRED)
target_link_libraries(my_program PRIVATE regauto::regauto)
```

or without installation with `add_subdirectory(path/to/regauto)` instead of `find_package`. That builds the library only.

| Header | Content |
|---|---|
| `pattern.hpp` | `Pattern`: a parsed expression |
| `symbol_set.hpp`, `alphabet.hpp` | sets of symbols, and an alphabet divided into classes of symbols that are treated alike |
| `automaton.hpp` | `Automaton`: states, edges, start, accepting states, alphabet; can also be built by hand |
| `convert.hpp` | `to_epsilon_nfa`, `remove_epsilon`, `determinize`, `minimize`, `complete`, and `convert` for all in one |
| `match.hpp` | `match` for whole words, `Run` for one symbol at a time |
| `compare.hpp` | `compare` for expressions or automata |
| `render.hpp` | the four output formats |
| `error.hpp`, `limits.hpp` | `Error` with kind, position and hint; `describe` makes the message with the marker; `Limits` |

Patterns and automata are values that do not change after construction and can be read from several threads. The library
has no global state and touches no files and no terminal. Everything that goes wrong is reported as `regauto::Error`,
except running out of memory (`std::bad_alloc`).

## How it works

Symbols that no part of the expression distinguishes form a class, and all automata work on classes. `[a-z]` is one
transition, not 26, and "all of Unicode except `p`" is one, too.

The expression is stored as a flat array in which parts come before the whole. Counted repetitions are written out while the
epsilon-NFA is built, so `p{3}` becomes `ppp`; the size this would give is known, and checked, before.

The subset construction keeps only those members of a set that accept or read a symbol, and it computes the set behind
every single state once. A comparison minimizes both sides first. Minimal DFAs are unique, so comparing them decides the
question, and only if they differ a breadth-first search over pairs of states looks for the shortest word. It skips pairs
that follow from pairs it has seen (Hopcroft and Karp), so it visits at most as many pairs as both sides have states
together.

Which symbols are letters, are invisible or take two columns comes from the Unicode character database, version 15.1.
`tools/unicode_tables.py` has written the tables in `src/unicode_tables.hpp`.

## Tests

`ctest` runs unit tests for every part and these cross-checks, all with fixed seeds:

- Random expressions are generated as trees, printed as text and parsed again. All four automata have to agree on every
  short word with a matcher that works on the tree and shares no code with the library, and with `std::regex` where both
  notations mean the same.
- The size of minimal DFAs is compared with a minimization by double reversal, and all pairs of states are proven
  different.
- The result of a comparison is compared with trying all short words.
- Random text as input must give a result or an error with a position.
- Graphviz, if it is installed, has to read the drawings without complaint.

The tests also pass with AddressSanitizer and UndefinedBehaviorSanitizer
(`-DCMAKE_CXX_FLAGS="-fsanitize=address,undefined"`).
