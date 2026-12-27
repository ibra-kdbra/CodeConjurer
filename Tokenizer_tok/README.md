# Tokenizer_tok

A C library that splits source code into tokens according to a table of language rules, and `tok`, a command line
highlighter built on it. Every token has one of ten types, its exact text and its position. A token list can be
searched, changed and written back; joining the texts of all tokens always gives the source again, also if the
source is malformed. C, C++, Python and JavaScript are ready-made, other languages are a table away. It is not a
parser: it does not judge whether the tokens make sense together.

## Build

Needed are CMake 3.16 or newer, a C11 compiler and, for the tool and the tests, a POSIX system
(`sudo apt install build-essential cmake`).

```
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

`cmake --install build --prefix DIR` installs the library, the header, the tool and a CMake package. Another
project then uses `find_package(tok)` and links `tok::tok`. Options: `-DBUILD_SHARED_LIBS=ON` for a shared
library, `-DBUILD_TESTING=OFF` to leave out the tests, `-DTOK_BUILD_FUZZER=ON` for the libFuzzer target
`tok_fuzz` (Clang only).

## The highlighter

The examples use this file `demo.js`, which has two mistakes:

```
// area of a circle
const area = r => Math.PI * r ** 2;
console.log(`area: ${area(0x10)}`);
let n = 1__0;
let s = "open
```

On a terminal `tok demo.js` prints it in colours. `cat -v` makes the colour codes visible:

```
$ tok --color always demo.js | head -n 2 | cat -v
^[[90m// area of a circle^[[0m
^[[1;34mconst^[[0m area ^[[33m=^[[0m r ^[[33m=>^[[0m Math^[[33m.^[[0mPI ^[[33m*^[[0m r ^[[33m**^[[0m ^[[36m2^[[0m;
$ tok --line-numbers demo.js | tail -n 2
4  let n = 1__0;
5  let s = "open
$ tok --check demo.js
demo.js:4:9: malformed number
demo.js:5:9: unterminated string
$ tok --format tokens demo.js | sed -n '28,35p'
27 3:9 function "log"
28 3:12 separator "("
29 3:13 string "`area: ${"
30 3:22 function "area"
31 3:26 separator "("
32 3:27 number "0x10"
33 3:31 separator ")"
34 3:32 string "}`"
$ printf 'x = 08' | tok --lang c --format json - | tail -n 5
  {"type": "separator", "text": " ", "offset": 3, "length": 1, "line": 1, "column": 4, "malformed": false},
  {"type": "number", "text": "08", "offset": 4, "length": 2, "line": 1, "column": 5, "malformed": true}
], "diagnostics": [
  {"line": 1, "column": 5, "offset": 4, "message": "malformed number"}
]}
$ tok --format html --output demo.html demo.js
$ grep -c '<span class="keyword">' demo.html
3
$ tok --list-languages
c: .c .h
cpp: .cpp .cc .cxx .c++ .C .hpp .hh .hxx .h++ .H .ipp .tpp .inl
python: .py .pyi .pyw
javascript: .js .mjs .cjs
```

| Option | Meaning |
|---|---|
| `--lang NAME` | the language; by default it follows from the file name. Standard input (`-`) needs it |
| `--format FORMAT` | `ansi` (default), `html`, `json` or `tokens` |
| `--color WHEN` | for `ansi`: `auto` (default; on a terminal, unless `NO_COLOR` is set), `always`, `never` |
| `--line-numbers` | show line numbers, for `ansi` and `html` |
| `--check` | print only the problems, as `FILE:LINE:COLUMN: message` |
| `--output FILE` | write to a file; an old one is replaced only when everything is written |
| `--max-size MIB` | refuse larger input; the default is 256, and 0 means no limit |
| `--list-languages`, `--help`, `--version` | print this information |

- Without colours and line numbers the `ansi` format is the input, byte for byte. That includes control characters
  in the source; `--format tokens` escapes them.
- `html` is a complete page with its style inside, for light and dark mode. Bytes that a page must not contain
  become U+FFFD or the picture of the control character.
- `json` is always valid. JSON cannot hold bytes that are not UTF-8; they become U+FFFD in `text`, and the token
  gets `"exact": false`. `offset` and `length` always count the bytes of the source.
- `--output` writes a new file next to the old one and renames it, so the old content survives a full disk or an
  interruption. Permission bits are kept and symbolic links are followed. Devices, pipes and open files without a
  name are written directly.
- Exit codes: 0 success; 1 `--check` found problems; 2 wrong usage or unknown language; 3 a file could not be read
  or written, or is too large.

## The library

Everything is declared in `tok/tok.h`, with comments. This program, `strip.c`, removes the comments from a piece of
C source:

```c
#include <stdio.h>
#include <tok/tok.h>

int main(void)
{
    const char *source = "int a; /* one */ char *s = \"/* two */\";\nint/**/b;\n";
    tok_rules *rules = NULL;
    tok_list *list = NULL;
    char *text = NULL;
    size_t i = 0;
    tok_status status = tok_rules_new(tok_language_by_name("c"), NULL, &rules, NULL);

    if (status == TOK_OK)
        status = tok_tokenize(rules, source, TOK_ZERO_TERMINATED, NULL, &list);
    while (status == TOK_OK && tok_find(list, i, TOK_COMMENT, NULL, 0, &i) == TOK_OK)
        status = tok_replace(list, i, TOK_SEPARATOR, " ", 1);
    if (status == TOK_OK)
        status = tok_write_string(list, &text, NULL);
    if (status == TOK_OK)
        printf("%s", text);
    else
        fprintf(stderr, "%s\n", tok_status_text(status));

    tok_free(text);
    tok_list_free(&list);
    tok_rules_free(&rules);
    return status == TOK_OK ? 0 : 1;
}
```

```
$ cc strip.c -ltok -o strip && ./strip
int a;   char *s = "/* two */";
int b;
```

`examples/rename.c` renames a function, checks that the result still means the same tokens, and asks for the new
positions:

```
$ build/tok_example | tail -n 6
2 replaced, the last one is in line 3, column 28
consistent
int total(int n) /* sum of 1..n */
{
    return n < 1 ? 0 : n + total(n - 1); // "sum"
}
```

| Functions | Purpose |
|---|---|
| `tok_language_by_name`, `_by_file`, `_at`, `_count` | the ready-made tables |
| `tok_rules_new`, `tok_rules_free`, `tok_rule_error_text` | check and prepare a table once |
| `tok_tokenize`, `tok_list_new`, `tok_list_free` | make a list from a text, or an empty one |
| `tok_diagnostic_count`, `tok_diagnostic_at` | what was malformed in the source, and where |
| `tok_count`, `tok_get` | read: type, text, length, offset, line, column, white space, malformed |
| `tok_insert`, `tok_append`, `tok_replace`, `tok_delete`, `tok_list_renumber` | change a list; new tokens have no position until it is renumbered |
| `tok_write_size`, `tok_write_buffer`, `tok_write_string`, `tok_free` | turn a list into text |
| `tok_list_check` | would the text give the same list again, and if not, where does it differ? |
| `tok_find`, `tok_find_level`, `tok_find_partner`, `tok_match` | search by type and text, skip inner brackets, find the other bracket, compare a sequence |
| `tok_dump` | print tokens, as `--format tokens` does |

The types are comment, preprocessor, operator, number, string, separator, type, keyword, function and variable. White
space is one separator token (`is_space`), every bracket, comma or semicolon another. A function is a name that is
no type or keyword and is followed by `(`, with nothing but white space and comments between. Bytes that fit no rule
are variables marked as malformed. Bytes above 0x7F belong to names.

Calls that fail return a code and change nothing. The library does not print, does not exit and has no global
state; prepared rules can be used by several threads at the same time. Memory comes from `realloc` and `free` or from
a function of the caller.

## Rules for a new language

A `tok_language` is constant data. Groups that are left out mean "none", and an incomplete table still works: a
keyword that is not listed is a variable. This is the core of `examples/new_language.c`, a table for some SQL:

```c
static const tok_comment_rule comments[] = {
    { .open = "--" },                                /* to the end of the line */
    { .open = "/*", .close = "*/", .nested = true },
};
static const tok_string_rule strings[] = {
    { .open = "'", .close = "'", .multiline = true, .doubled = true }, /* 'it''s' */
};
static const tok_pattern_rule patterns[] = {
    { TOK_VARIABLE, "\"([^\"]|\"\")+\"" }, /* "a name in quotes" */
    { TOK_VARIABLE, ":[a-z_]\\w*" },       /* :parameter */
};
static const tok_number_rule numbers[] = {
    { "(\\d+(\\.\\d*)?|\\.\\d+)(e[+\\-]?\\d+)?", NULL },
};
static const char *const keywords[] = { "select", "from", "where", "and", "or", "not", "as" };
/* ... operators, separators and types are such lists, too ... */

static const tok_language sql = {
    .comments = comments,
    .comment_count = TOK_COUNT(comments),
    /* ... */
    .keywords = TOK_WORDS(keywords),
    .names_ignore_case = true,
    .patterns_ignore_case = true,
};
```

```
$ build/tok_example_language | head -n 9
0 1:1 keyword "SELECT"
1 1:7 separator " "
2 1:8 function "upper"
3 1:13 separator "("
4 1:14 variable "\"full name\""
5 1:25 separator ")"
6 1:26 separator ","
7 1:27 separator " "
8 1:28 string "'it''s'"
```

`tok_rules_new` checks the table. If there is a mistake it names the group, the entry, the position in the pattern and
the reason; `tok_rule_error_text` makes one line of it, such as `numbers[1], position 4: [ without ]`.

At each position the rules are tried in this order, and within a group the longest match wins:

1. white space;
2. comments: to the end of the line or up to a closing mark, optionally nested, or only at the start of the source;
3. directives: a mark that is the first text of a line, with everything up to the end of the line;
4. a backslash before a line break (`joins_lines`);
5. strings: marks, prefixes, escape character, line breaks inside, doubled closing marks, suffixes, raw strings with a
   tag as in C++, and code inside as in the templates of JavaScript;
6. patterns, for anything else, with a type of your choice;
7. numbers: a pattern for what is taken as one number, and optionally a second one for what is a valid number;
8. names, which become types, keywords, functions or variables. Operators that look like names, such as `and`, are
   compared with whole names here;
9. regular expression literals `/.../`;
10. operators and separators. An exception can say that one does not count before a pattern: `?.` before a digit.

`src/languages/` holds the four ready-made tables as larger examples. The switches for single languages, such as
`name_extra` for `$` in names, are explained in the header.

### Patterns

| Notation | Meaning |
|---|---|
| `a` | this byte |
| `.` | any byte except a line feed or carriage return |
| `[abc]` `[a-z]` `[^a]` | one of these bytes, a range, any byte but these. `]` directly after `[` or `[^` stands for itself |
| `\d` `\w` `\s`, `\D` `\W` `\S` | digit, letter or digit or `_`, white space; any byte but these |
| `\n` `\r` `\t` `\f` `\v` `\x41` | control characters, a byte by its number |
| `\.` `\*` `\\` ... | a punctuation character without its special meaning |
| `(ab)` `a\|b` | group; alternatives, of which the first that leads to a match counts |
| `?` `*` `+` `{2}` `{2,}` `{2,5}` | repeat as often as possible, counts up to 1000 |
| `??` `*?` `+?` `{2,5}?` ... | repeat as rarely as possible |
| `$` | the end of a line or of the text, without taking the line break |

A match is always tried at the current position. Patterns work on bytes, so `.` matches one byte of a UTF-8
character. A pattern that matches the empty text is refused, and so is one that is too large or nested more than 100
groups deep. In C source every backslash must be doubled.

### Time

For the ready-made languages the time grows in proportion to the length of the source, whatever it contains. For
your own table the same is true without patterns. With patterns, one attempt to match costs at most the bytes it
reads times the size of the pattern; it never grows exponentially. But a pattern that reads far ahead, fails, and is
tried again at the next token makes the whole time grow with the square of the length. `[a ]*!` does that in a long
text of `a a a a`. Let patterns fail early, or limit the repeat: `[a ]{0,80}!`. Memory is proportional to the length of
the source plus the number of tokens.

## Limits

General:

- A source is held in memory as a whole. `tok` needs about 25 bytes of memory per byte of ordinary C code, and up to
  about 50 if every byte is a token.
- `--output` needs the right to create files in the directory of the target. Hard links to the old file keep the old
  content. If `tok` is killed with SIGKILL while it writes, a file named `.tok-...` can stay there.
- Columns count bytes, not characters. Only the six ASCII characters are white space; a no-break space is part of a
  name.
- "Function" is a guess from the `(`: `int x(5);` declares a variable but is reported as a function.
- Words that are keywords only in some places are names: `match`, `case` and `type` in Python, `final` and `override` in
  C++, `async`, `of` and `get` in JavaScript.

C and C++:

- A directive is one token up to a comment or the end of the line, and its content is not checked: an unterminated
  string in it is only reported if it swallows the lines behind it.
- A backslash before a line break inside a name, number or operator splits it. Digraphs such as `<:` are not known.

Python:

- A formatted string is one string token, with the code inside. Strings such as `f"{d["k"]}"`, which repeat their own
  quotes inside the braces (Python 3.12 and later), end too early.

JavaScript: whether `/` divides or starts a regular expression is decided from the tokens before it, not by a parser.

- After a name, a value or `]` it divides. After an operator, a keyword such as `return`, `(`, `,` or `;` a regular
  expression starts.
- After `)` it divides, unless the matching `(` follows `if`, `for`, `while` or `with`.
- After `}` a regular expression starts, unless the matching `{` is at a place where a value is expected, as in
  `x = {}`; then it is taken as an object, and `/` divides.
- So these are wrong: a division directly after a function expression (`x = function () {} / 2`), and a regular
  expression directly after `of` or after a block that follows a `:` (`case 1: {} /a/.test(b)`).

## How it works

`src/rules.c` checks a table and sorts its marks and words. `src/pattern.c` translates each pattern into a small
program; the machine that runs it reads the text once and follows all alternatives side by side instead of trying one
after the other. `src/tokenize.c` is the loop over the rules. It keeps open braces in an array and not on the call
stack, so deep nesting is harmless. A list (`src/list.c`) is an array with a gap at the place of the last change:
appending and replacing do not depend on its length, and many changes on one pass through the list are cheap.

## Tests

`ctest` runs tables of sources with their expected tokens, a sample file for each language with a list of all tokens,
every kind of mistake in a table, and random edits compared with a simple array. For every beginning of the samples,
mutated samples, random fragments and random bytes it checks that the texts give the source again and that the
positions are right. Further tests let every single allocation fail, compare the time for texts of 40 kB and 320 kB,
use the same rules in several threads, and run the tool with all formats and exit codes. With a C++ compiler the
header is tested from C++. If Python 3 is there, Python source is compared with its `tokenize` module and patterns with
its `re` module; more files can be named:

```
python3 tests/python_oracle.py build/tok build/tests/pattern_tool FILE.py ...
```
