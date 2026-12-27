# JsonConverter

A C++17 library that reads, builds, changes and writes JSON, and `jsonconv`, a command line tool that
does the same for people and shell scripts and converts between JSON, JSON Lines and CSV.

- What is read is exactly what the text says: strict RFC 8259, 64-bit integers without rounding, the
  nearest double for everything else, all escapes, checked UTF-8.
- What is written is always valid JSON, or an error that names the value that cannot be written.
- Errors have a code, a line and a column, and a message for people.
- It needs only the standard library.

## Build

You need CMake 3.16 and a compiler with a standard library that reads and writes `double` with
`<charconv>`, for example GCC 11 or newer, or Clang with the library of GCC. GCC 11.5, GCC 13.3 and
Clang 18.1 are tested. On Ubuntu 24.04:

```sh
sudo apt install g++ cmake libgtest-dev
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

`libgtest-dev` is only for the tests; without it a fixed version of GoogleTest is downloaded, and with
`-DBUILD_TESTING=OFF` no tests are built. Before CMake 3.20, `ctest` has no `--test-dir`; run it inside
`build` instead.

| CMake option | Default | Meaning |
|---|---|---|
| `BUILD_SHARED_LIBS` | `OFF` | shared instead of static library |
| `BUILD_TESTING` | `ON` | build the tests |
| `JSONCONVERTER_BUILD_TOOL` | `ON` | build `jsonconv` |
| `JSONCONVERTER_INSTALL` | `ON` | add install rules |
| `JSONCONVERTER_BUILD_BENCHMARK` | `OFF` | build the program behind the numbers under [Speed](#speed) |
| `JSONCONVERTER_BUILD_FUZZER` | `OFF` | build a libFuzzer target (Clang) |

As a part of another project, only the library is built: the tests, the tool and the install rules are off
until `JSONCONVERTER_BUILD_TESTS`, `JSONCONVERTER_BUILD_TOOL` and `JSONCONVERTER_INSTALL` are set.

## Use in your project

The include line and the target name are the same in every case:

```cmake
find_package(JsonConverter 2 REQUIRED)   # after installation
# or: add_subdirectory(JsonConverter)    # as a part of your source tree

target_link_libraries(my_program PRIVATE JsonConverter::JsonConverter)
```

The version may be left out. A request for 2.x is met by every later 2.y. Without CMake, use the
pkg-config file: `c++ -std=c++17 program.cpp $(pkg-config --cflags --libs jsonconverter)`.

If you install the **shared** library into a standard directory such as `/usr/local/lib`, run
`sudo ldconfig` once; after that, programs start without further settings. For any other directory, tell
the program where the library is: link with `-Wl,-rpath,/that/directory` (CMake does this by itself for
programs in the build tree; for installed ones set `INSTALL_RPATH`), or set `LD_LIBRARY_PATH`. The
installed `jsonconv` finds the library by itself.

## A first program

```cpp
#include <jsonconverter/json.hpp>
#include <iostream>
namespace json = jsonconverter;

int main() {
    json::Value motor = json::read(R"({"name": "M1", "rpm": 3000, "tags": ["test", null]})");
    motor["rpm"] = motor["rpm"].as<int>() + 500;
    motor["tags"].append("fast");
    std::cout << motor << '\n';
}
```

```text
{"name":"M1","rpm":3500,"tags":["test",null,"fast"]}
```

## Reading and errors

`read` takes a text or a stream, `read_file` a path. They throw a `json::Error`, which is a
`std::exception`. `try_read` and `try_read_file` return a result that holds either the value or the
error, for programs that expect wrong input.

```cpp
#include <jsonconverter/json.hpp>
#include <iostream>
namespace json = jsonconverter;

int main() {
    try {
        json::read("{\n  \"port\": 8080,\n  \"host\" \"example\"\n}");
    } catch (const json::Error& error) {
        std::cout << error.what() << '\n';
    }

    const json::ReadResult result = json::try_read("[1, 2");
    if (!result) {
        const json::Error& error = result.error();
        std::cout << json::to_string(error.code()) << " at byte " << error.position()->offset << '\n';
    }

    json::ReadOptions options;
    options.allow_comments = true;
    options.allow_trailing_commas = true;
    std::cout << json::read("[1, /* two */ 2,]", options) << '\n';

    std::cout << json::try_read_file("missing.json").error().what() << '\n';
}
```

```text
line 3, column 10: expected ':' but found '"'
unexpected_end at byte 5
[1,2]
missing.json: cannot read the file: No such file or directory
```

| `ReadOptions` | Default | Meaning |
|---|---|---|
| `max_depth` | 1000 | levels of arrays and objects inside each other |
| `max_bytes` | no limit | size of the text |
| `repeated_names` | `use_last` | for `{"a":1,"a":2}`: `use_last` (at the place of the first), `use_first` or `refuse` |
| `huge_integers` | `use_nearest_double` | for integers beyond 64 bits; `refuse` makes them an error |
| `allow_comments` | `false` | `//` and `/* */` |
| `allow_trailing_commas` | `false` | one comma after the last element |
| `replace_lone_surrogates` | `false` | U+FFFD for `\ud800` to `\udfff` without a partner, instead of an error |

The codes are listed in [`error.hpp`](include/jsonconverter/error.hpp). Their numbers do not change.

## Building and changing values

```cpp
#include <jsonconverter/json.hpp>
#include <iostream>
#include <vector>
namespace json = jsonconverter;

int main() {
    json::Value user = json::object({
        {"name", "Ada"},
        {"born", 1815},
        {"tags", json::array({"math", "engines"})},
        {"scores", std::vector<double>{1, 2.5}},
    });
    user["address"]["city"] = "London";       // makes the inner object
    user["tags"].insert(0, user["name"]);
    user.erase("scores");

    for (const auto& [name, value] : user.as_object()) {
        std::cout << name << " = " << value << '\n';
    }
    for (const json::Value& tag : user["tags"].as_array()) {
        std::cout << tag.as_string() << ' ';
    }
    std::cout << '\n';

    if (const json::Value* phone = user.find("phone")) {
        std::cout << "phone: " << *phone << '\n';
    }
    try {
        user.at("born").as<std::string>();
    } catch (const json::Error& error) {
        std::cout << error.what() << '\n';
    }
}
```

```text
name = "Ada"
born = 1815
tags = ["Ada","math","engines"]
address = {"city":"London"}
Ada math engines 
expected string, found integer
```

A value is null, a boolean, an integer, a floating point number, a string, an array or an object.

| To read it | If it does not suit |
|---|---|
| `value.as<T>()` | throws |
| `value.as_or(fallback)` | returns the fallback |
| `value.try_as<T>()` | returns an empty `std::optional` |
| `value.as_string()`, `as_array()`, `as_object()` | throws; they return references, to read without a copy or to change |

`T` is `bool`, an integer type, `float`, `double`, `std::string`, `std::string_view`, `json::Array` or
`json::Object`. A number is only read as an integer type if it fits: `300` is no `std::uint8_t` and `1.5`
no `int`, but `2.0` is. Every number is a `double`. Nothing else is converted; null is never 0 or "".

| To reach a member or an item | If there is none |
|---|---|
| `value.at("name")`, `value.at(3)` | throws |
| `value.find("name")`, `value.find(3)` | returns a null pointer |
| `value["name"]` | adds it with the value null, and makes an object out of null; throws if `value` is constant |
| `value[3]` | throws |

- `{...}` alone is never an array or an object; `json::array` and `json::object` say which one it is.
- All integer types up to 64 bits can be assigned. Pointers, `char` and `long double` do not compile.
- `doc = doc["part"]`, `list.append(list[0])` and `doc["new"] = doc["old"]` do what they say.
- `==` compares data: the order of members does not matter, `1` equals `1.0`, and `9007199254740993` does
  not equal `9007199254740992.0`.
- To ask an array for a name or an object for an index, null pointers and negative indexes are errors, never
  undefined behaviour. A `std::string_view` of a temporary value does not compile.

## Paths

A path is a JSON Pointer (RFC 6901): `/tags/0` is the first item of `tags`, `/a~1b` the member `a/b`,
`/m~0n` the member `m~n`, and the empty text the whole value. Errors say which part is wrong.

```cpp
#include <jsonconverter/json.hpp>
#include <iostream>
namespace json = jsonconverter;

int main() {
    json::Value config = json::read(R"({"server": {"port": 8080, "names": ["a"]}})");
    std::cout << config.get<int>("/server/port") << ' '
              << config.get_or("/server/timeout", 30) << '\n';

    config.set_path("/server/names/-", "b");  // "-" is the place after the last item
    config.remove_path("/server/port");
    json::merge_patch(config, json::read(R"({"server": {"tls": true}, "log": "info"})"));
    std::cout << config << '\n';

    for (const char* path : {"/server/names/7", "/sever/names", "/server/tls"}) {
        try {
            std::cout << config.get<std::string>(path) << '\n';
        } catch (const json::Error& error) {
            std::cout << error.what() << '\n';
        }
    }
}
```

```text
8080 30
{"server":{"names":["a","b"],"tls":true},"log":"info"}
/server/names/7: no such item in an array of 2
/sever: no such member
/server/tls: expected string, found boolean
```

`merge_patch` follows RFC 7396. `first_difference(a, b)` gives the path at which two values differ.

## Writing

`write(value, options)` returns a text, `write(stream, value, options)` writes to a stream, and
`write_file(path, value, options)` replaces a file.

```cpp
#include <jsonconverter/json.hpp>
#include <iostream>
#include <limits>
namespace json = jsonconverter;

int main() {
    json::Value value = json::object({{"b", json::array({1, 2.0, 0.1})}, {"a", json::object()}});
    json::WriteOptions options;
    options.layout = json::Layout::spaces;
    options.sort_names = true;
    options.one_line_width = 40;
    std::cout << json::write(value, options) << '\n';

    json::write_file("value.json", value);
    std::cout << (json::read_file("value.json") == value) << '\n';

    value["b"][1] = std::numeric_limits<double>::infinity();
    try {
        json::write_file("value.json", value);  // the file stays as it is
    } catch (const json::Error& error) {
        std::cout << error.what() << '\n';
    }
}
```

```text
{
  "a": {},
  "b": [1, 2.0, 0.1]
}
1
/b/1: JSON has no notation for infinity
```

| `WriteOptions` | Default | Meaning |
|---|---|---|
| `layout` | `compact` | `compact`, `spaces` or `tabs` |
| `indent_width` | 2 | for `spaces` |
| `one_line_width` | 0 (off) | keep arrays of simple values on one line of up to so many characters |
| `sort_names` | `false` | sort members by Unicode code points, on all levels |
| `ascii_only` | `false` | write other characters as `\u` escapes |
| `escape_for_html` | `false` | also escape `<`, `>`, `&`, U+2028 and U+2029 |
| `final_line_break` | `false` | end with a line feed |
| `replace_invalid_utf8` | `false` | U+FFFD for bytes that are not UTF-8, instead of an error |
| `non_finite_as_null` | `false` | null for not-a-number and infinity, instead of an error |
| `max_depth` | 1000 | deeper values are an error |

`write_file` writes a new file next to the old one, flushes it to the disk and then renames it, so a
failure leaves the old file as it was. On Linux, most file systems let the new file have no name until it
is complete, so nothing is left behind even if the program is killed while it writes; elsewhere the
unfinished file can remain. Permission bits are kept, the owner if the system allows it, and a symbolic
link stays a link. Hard links, access control lists and extended attributes are not carried over.
Pipes, devices and names of open files such as `/dev/stdout` are written directly.

## The tool

```console
$ cat > server.json <<'END'
> {"name": "alpha", "ports": [80, 443], "motd": "say \"hi\"\n"}
> END
$ jsonconv format server.json
{
  "name": "alpha",
  "ports": [
    80,
    443
  ],
  "motd": "say \"hi\"\n"
}
$ jsonconv get /ports/1 server.json
443
$ jsonconv get --raw /motd server.json
say "hi"

$ jsonconv set --in-place /ports/- 8080 server.json
$ jsonconv set --in-place --string /name "beta 2" server.json
$ jsonconv remove /motd server.json | jsonconv compact
{"name":"beta 2","ports":[80,443,8080]}
$ echo '{"ports": [80, 443], "name": "beta 2"}' | jsonconv equal server.json -
/ports/2
$ echo '[1, 2,, 3]' | jsonconv check; echo "status $?"
<stdin>:1:7: expected a value but found ','
status 1
$ jsonconv get /port/0 server.json
server.json: /port: no such member
```

`-` or no file name means standard input. Results go to standard output, with `-o FILE` to a file, or with
`--in-place` back to where they came from; files are replaced in the safe way described above. Messages
go to standard error, and there is no output if the input is invalid. An argument that begins with `-`
goes after `--`:

```console
$ echo '{}' | jsonconv set --one-line 40 -- /offsets '[-5, 5]'
{
  "offsets": [-5, 5]
}
```

Conversions:

```console
$ printf 'name,born,note\nAda,1815,"first, in a way"\nAlan,1912,\n' > people.csv
$ jsonconv convert --from csv --to jsonl --numbers people.csv | tee people.jsonl
{"name":"Ada","born":1815,"note":"first, in a way"}
{"name":"Alan","born":1912,"note":""}
$ jsonconv convert --from jsonl --to json --one-line 80 people.jsonl | jsonconv get /1
{
  "name": "Alan",
  "born": 1912,
  "note": ""
}
$ echo '[{"a": 1}, {"b": "x,y", "a": null}]' | jsonconv convert --from json --to csv
a,b
1,
,"x,y"
$ echo '[{"a": 1}, {"a": [2]}]' | jsonconv convert --from json --to csv
<stdin>: /1/a: expected a value without parts, found array
```

CSV follows RFC 4180, so the lines that are written end with CR LF. The first line has the names. Without
`--numbers` all fields become strings. An array can only become CSV if it consists of objects without
nested values. An option for writing that the target format does not have, such as `--ascii` for CSV, is
wrong use.

| Exit status | Meaning |
|---|---|
| 0 | success |
| 1 | invalid data, value not found, or not equal |
| 2 | wrong use |
| 3 | a file, or standard input or output, could not be read or written |

If the program that reads the output ends early, as in `jsonconv format big.json | head -1`, the tool ends
without a message. `jsonconv --help` lists all options.

## Good to know

- Members keep the order in which they stand in the text or were added.
- If a name occurs twice, the last value counts, unless the options say otherwise.
- A text that is not JSON is an error that has to be handled; there is no value that stands for it. Text
  around the value, a comma before a closing bracket, numbers like `007`, line breaks inside strings and
  shortened words are not JSON.
- The library prints nothing, never ends the program, and has no global state. Different values can be used
  in different threads at the same time, and one value can be read by several threads. It neither changes
  the locale nor depends on it.
- An integer in the text stays an integer and `1.0` stays `1.0`. Floating point numbers are written with
  the fewest digits that give the same number again, with an exponent below 0.00001 and from 1e16 on.
- `1e400` is an error, because no `double` can hold it. `1e-400` is zero.
- References to members stay valid while other members are added. References to items of an array do not.
- If memory runs out, `std::bad_alloc` is thrown and nothing leaks.

## How it works

- **Values** (`value.hpp`) take 16 bytes: the kind, and a number or a pointer to the string, array or object.
- **Nesting without recursion.** Reading, writing, copying, comparing, merging and destroying keep a list of
  the open containers instead of calling themselves, so deep nesting cannot overflow the stack. Destroying
  must not need memory either: it notes the way back in the tree that it takes apart.
- **Objects** keep their members in a list. From 13 members on, a crit-bit tree finds a name by looking at
  the few bits in which the names differ. The number of steps is limited by the length of the name, so
  names cannot be chosen to collide, as they can for a hash table whose function is known.
- **Numbers** go through `std::from_chars` and `std::to_chars`, which round correctly and ignore the locale.
- **Positions** are only worked out when there is an error.

## Speed

An array of small objects such as `{"id":7,"name":"item 7","ratio":7.25,"active":false}`, best of nine
runs of `jsonconverter_benchmark`:

| | 80,000 objects, 5.1 MB | 320,000 objects, 21.3 MB |
|---|---|---|
| read | 40 ms | 191 ms |
| write, compact | 16 ms | 66 ms |
| copy | 24 ms | 123 ms |
| compare | 5 ms | 24 ms |

To add 100,000 members to one object took 55 ms, to look up each of them 23 ms. Measured on 2026-12-27 on one
core of an Intel Xeon at 2.10 GHz that was also doing other work, with GCC 13.3 and the build type
`Release`. Reading and copying include destroying the result.

## Limits

- The whole text and the whole value are in memory; there is no reading piece by piece.
- Integers beyond 64 bits lose digits, unless the options refuse them.
- Windows has its own code for files. Compiled with MinGW-w64, the tests of the library pass under Wine and
  the tool has been tried there by hand; its own test suite needs a POSIX system. Nothing has been tested on
  Windows itself or with the compiler of Visual Studio.

## Tests

`ctest --test-dir build --output-on-failure` runs them all. Some take a while, because they build small
programs; leave those out with `-E 'package|headers'`. The tests

- compare 30,000 random and damaged texts with the `json` module of Python, if `python3` is there;
- compare random numbers with `strtod`, bit for bit, when they are read and after they were written;
- let every single request for memory fail once, to see that nothing leaks or breaks;
- use the library from outside: installed, as a part of a project and from the build tree, static and shared;
- compile and run all programs and shell examples of this page and compare their output.

One test needs a locale with a decimal comma. If `localedef` can make one, the test `locale` runs it; the
same test inside the main program is reported as skipped when the system has no such locale.

To run them with sanitizers, add for example `-DCMAKE_CXX_FLAGS="-fsanitize=address,undefined"`.
