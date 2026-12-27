# KeyToValue

A C library and a command line tool for K2V ("key to value") configuration files: one setting per line, every
value in quotes, comments with `#`. The library reads a file once, hands out typed values, says exactly what is
wrong and where, and can change single values without disturbing the rest of the file.

```
# Settings of the demo
name = "demo server"
port = "8080"
hosts = ["127.0.0.1", "10.0.0.7"]
greeting = "Hello,\nworld"
timeout = 30
port = "9090"
```

This is the file `app.k2v` of the examples below. Lines 6 and 7 are mistakes made on purpose.

## Build

Needed are CMake 3.16 or newer, a C11 compiler and a POSIX system (`sudo apt install build-essential cmake`).

```
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

`cmake --install build --prefix DIR` installs the library, the header, the tool and a CMake package. Another
project then uses `find_package(k2v)` and links `k2v::k2v`. Options: `-DBUILD_SHARED_LIBS=ON` for a shared
library, `-DBUILD_TESTING=OFF` to leave out the tests, `-DK2V_BUILD_FUZZER=ON` for the libFuzzer target `k2v_fuzz`
(Clang only).

## The tool

Values are printed on standard output, messages on standard error.

```
$ k2v get app.k2v port
8080
$ k2v get app.k2v hosts
127.0.0.1
10.0.0.7
$ k2v get --decode app.k2v greeting
Hello,
world
$ k2v get --default 10 app.k2v timeout
10
$ k2v get --type int app.k2v name
k2v: name: the value is not a number
$ k2v get app.k2v timeout
k2v: timeout: key not found
k2v: app.k2v: 1 malformed line ignored, see "k2v check"
$ k2v check app.k2v
app.k2v:6:11: error: the value must start with '"' or '['
app.k2v:7:1: warning: repeated key, the entry in line 3 is used
$ k2v list app.k2v
scalar name="demo server"
scalar port="8080"
array hosts=["127.0.0.1","10.0.0.7"]
scalar greeting="Hello,\nworld"
$ k2v list --json app.k2v
[
  {"key": "name", "line": 2, "kind": "scalar", "value": "demo server"},
  {"key": "port", "line": 3, "kind": "scalar", "value": "8080"},
  {"key": "hosts", "line": 4, "kind": "array", "value": ["127.0.0.1", "10.0.0.7"]},
  {"key": "greeting", "line": 5, "kind": "scalar", "value": "Hello,\\nworld"}
]
```

Changes touch only the bytes of the value. Comments, spacing, malformed lines and line endings stay:

```
$ k2v set app.k2v port 8081
$ k2v set --array app.k2v hosts 10.0.0.1 10.0.0.2
$ k2v set --encode app.k2v motto 'say "hi"'
$ k2v unset app.k2v greeting
$ cat app.k2v
# Settings of the demo
name = "demo server"
port = "8081"
hosts = ["10.0.0.1","10.0.0.2"]
timeout = 30
port = "9090"
motto="say \"hi\""
```

`export` prints assignments for a POSIX shell, safely quoted. It prints nothing and fails if a key is not a shell
name or a value is an array.

```
$ printf 'USER_NAME="Ann"\nHOME_DIR="/home/ann"\n' | k2v export -
USER_NAME='Ann'
HOME_DIR='/home/ann'
```

| Command | Options |
|---|---|
| `get FILE KEY` | `--type int\|float\|bool\|string\|array`, `--default TEXT`, `--decode` |
| `list FILE` | `--json` |
| `check FILE` | |
| `set FILE KEY VALUE` | `--array` (then any number of items), `--encode`, `--create` |
| `unset FILE KEY` | |
| `export FILE` | `--decode` |

Two options work with every command: `--strict` refuses a file that has a malformed line, and `--max-size MIB`
changes the size above which a file is refused (default 256 MiB, 0 for no limit). `-` as file name is standard
input, except for `set` and `unset`. After `--` nothing is taken for an option, so keys and values may start with
`-`. Bytes that are not UTF-8 appear in JSON as U+FFFD, and the entry is then marked with `"exact": false`.

| Exit code | Meaning |
|---|---|
| 0 | success |
| 1 | key not found, value not convertible or refused, or `check` found an error |
| 2 | wrong usage |
| 3 | file not readable, not writable or too large, or malformed with `--strict` |

## The library

```c
k2v_doc *doc;
k2v_error error;

if (k2v_load_file("server.k2v", NULL, &doc, &error) != K2V_OK) {
    fprintf(stderr, "%s\n", k2v_status_text(error.status));
    return 1;
}
int port;
if (k2v_get_int(doc, "port", &port) != K2V_OK)     /* tells why it failed */
    port = 80;
double timeout = k2v_double_or(doc, "timeout", 10);  /* default on any failure */

k2v_set_int64(doc, "port", port + 1);
k2v_save_file(doc, "server.k2v", NULL);
k2v_doc_free(doc);
```

`examples/server.c` is a complete program; `include/k2v/k2v.h` describes every function.

* **Loading** from memory, a path or a file descriptor. By default malformed lines are kept, reported as
  diagnostics (severity, code, line, column) and otherwise ignored. With `strict` the first one ends the loading.
  `max_size` limits the bytes that are read.
* **Reading** as string, `int`, `int64_t`, `double`, `bool`, or arrays of these except `bool`. Every getter
  returns a status and leaves its output alone on failure; missing keys, wrong kinds, text that is no number and
  numbers out of range are different results. Array getters write at most as many items as fit and always tell the
  full number.
* **Strings** belong to the document and are valid until it is changed or released. `k2v_copy_string()`,
  `k2v_copy_strings()`, `k2v_get_decoded()` and `k2v_write()` return memory for `k2v_free()`.
* **Changing** refuses whatever could not be read back with the same value, for example raw text with an unescaped
  quote. `k2v_set_encoded()` escapes and so stores any string. Removing a key removes its repetitions too.
* **Saving** writes a new file next to the old one, flushes it and renames it, so the old content survives a
  failure. Permission bits are kept, symbolic links are followed. If the group of the file cannot be kept, the new
  group gets no more rights than everybody had. Devices, pipes and open files without a name are written directly.
* No global state, no output, no `exit()`. Any number of threads may read the same document; a change needs
  exclusive access. The header works in C++. The allocator can be replaced.

## File format

```
file      = [ BOM ] , { line , eol } , [ line ] ;
eol       = LF | CR , LF ;
line      = blank | comment | entry ;
blank     = { SP | TAB } ;
comment   = { SP | TAB } , "#" , { any } ;
entry     = { SP } , key , { SP } , "=" , { SP } , value , { SP } ;
key       = key-item , { key-item } ;    (* no SP or "#" at the start, no SP at the end *)
key-item  = "\" , any | any - ( "=" | '"' | "\" ) ;
value     = quoted | array ;
array     = "[" , { SP } , [ quoted , { { SP } , "," , { SP } , quoted } , { SP } ] , "]" ;
quoted    = '"' , { text-item } , '"' ;
text-item = "\" , any | any - ( '"' | "\" ) ;
any       = any byte except LF and NUL ;
```

* Keys are compared byte by byte and may contain spaces, `#`, `.`, `[` and so on: `max size ="1"` has the key
  `max size`. There are no sections. A backslash stays part of the key: `a\=b="1"` is found as `a\=b`. It cannot give
  a key a space at its end: `a\ ="1"` is malformed, and so there is no key that could be read but not written.
* The value is every byte between the quotes. A backslash protects the next character and stays in the raw text, so
  `k="x\"y"` reads as `x\"y`. The decoding functions turn `\\ \" \n \r \t` into the characters meant and leave other
  pairs alone.
* Comments need a line of their own: `a="1" # one` is malformed.
* `[]`, `[ ]` and `[""]` are the empty array. Otherwise empty items are an error, and so are trailing commas and
  nested arrays. Spaces around items and commas have no effect; brackets inside the quotes are text.
* The first entry of a key counts, later ones give a warning. A TAB belongs to the key; at its edge it gives a
  warning.
* A byte order mark is skipped and kept, CR LF is a line ending, a line with a NUL byte is malformed.

Integers are decimal with an optional sign (`010` is ten). Floating point numbers may have a fraction and an
exponent, be hexadecimal, `inf` or `nan`, and always use `.` whatever the locale is. Spaces around a number are
allowed, anything else is an error. Booleans are exactly `true` and `false`. Floating point numbers are written with
the fewest digits that read back as the same value.

### Files from other programs

Points where a looser reader may see something else in the same file:

* A key of one character does not include the space after it: `a ="1"` has the key `a`.
* `["1", "2", "3"]` has three items, and `[ "1" ]` has one, whatever the spaces are.
* `["x\"y","z"]` has the items `x\"y` and `z`; the character after a backslash is never lost.
* Files without any entry, such as empty ones or ones with only comments, load without an error.
* These lines are errors: `a=[abc]`, `a=["a" "b",]`, `a=["1"x,y"2"]`, `a="b"c\"`, `a\ ="1"`.
* TABs before `#` are allowed, the line is still a comment.

## Limits

* A document is held in memory as a whole. Typical files need about 6 bytes of memory per byte, files of very short
  entries up to about 45.
* The library has no limit on sizes besides memory unless `max_size` is set. Set it if the input may never end, as
  with `/dev/zero`; the tool stops at 256 MiB by itself.
* Values have one line. A line break is stored as `\n` with `k2v_set_encoded()` or `set --encode`.
* Two programs that change the same file at the same time do not damage it, but the change that is saved last wins.
* If a program is killed while it saves, a temporary file named `.k2v-...` can stay next to the target.
* Saving needs the right to create files in the directory of the target. Hard links to the old file keep the old
  content.
* Diagnostics describe the text as it was loaded and are not updated by changes.

## How it works

`src/line.c` holds the grammar of one line. A document (`src/document.c`) is a list of nodes that together own every
byte of the file, so writing is copying, and a change replaces one node. Keys are found through a crit-bit tree
(`src/index.c`): the cost of a lookup depends on the length of the key and not on the other keys, so a file cannot
be built to make lookups slow. `src/convert.c` converts numbers and escapes, `src/file.c` reads and saves.

## Tests

`ctest` runs tables for the grammar, all diagnostics and conversions; whole-file comparisons of edits; random edits
against a simple model; random and mutated files; a failure of every single allocation; the growth of the running
time; reading from several threads; and the tool with all commands and exit codes. If Python 3 is there, the tool is
also compared with the grammar written as regular expressions on 20,000 random lines. With a C++ compiler the header
is tested from C++. The check that numbers ignore the locale needs an installed locale with a decimal comma, such as
`de_DE.UTF-8`; `test_values` prints a note if there is none.
