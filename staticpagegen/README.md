# staticpagegen

A command line program that publishes a directory tree as static pages. Every directory gets one landing page that
links to its subdirectories, its files and the directory above. The files are copied next to the pages, so the output
can be put on a server as it is.

| Output | Page of a directory | Shown by |
|---|---|---|
| `xhtml/` | `index.xhtml`, XHTML Basic 1.0 | any web server, or a browser that opens the files from disk |
| `gopher/` | `index.gph` | the Gopher server geomyidae |

It is written in C11 for Linux and other POSIX systems and needs nothing but the C library. It does not convert text formats, has no
themes and uploads nothing.

## Build

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build        # /usr/local/bin and the manual page; --prefix chooses another place
```

Without CMake, `make`, `make check` and `make install` do the same, and `make uninstall` removes it again. They respect
`CC`, `CFLAGS`, `LDFLAGS`, `PREFIX` and `DESTDIR`; the result is `build/make/staticpagegen`.

On Ubuntu 24.04, `apt install build-essential cmake` is enough to build. The tests of the finished program need
`python3`; they use `xmllint` (package `libxml2-utils`), `strace` and `mandoc` if these are there.

## Example

```console
$ mkdir -p site/docs/deep
$ echo "Hello" > site/hello.txt
$ echo "Q & A" > "site/docs/Q&A.txt"
$ printf '\211PNG' > site/docs/logo.png
$ echo "end" > site/docs/deep/end.txt
$ staticpagegen -T Files -U host.example site
$ ls
gopher  site  xhtml
```

No message means that all went well. The web page of `docs`:

```console
$ cat xhtml/docs/index.xhtml
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE html PUBLIC "-//W3C//DTD XHTML Basic 1.0//EN" "http://www.w3.org/TR/xhtml-basic/xhtml-basic10.dtd">
<html xmlns="http://www.w3.org/1999/xhtml" xml:lang="en">
<head>
<title>Files</title>
<meta name="generator" content="staticpagegen 1.0.0" />
</head>
<body>
<h1><a href="../index.xhtml">Files</a></h1>
<p>/docs/</p>
<p><a href="../index.xhtml">../</a></p>
<ul>
<li><a href="deep/index.xhtml">deep/</a></li>
<li><a href="Q%26A.txt">Q&amp;A.txt</a></li>
<li><a href="logo.png">logo.png</a></li>
</ul>
</body>
</html>
```

and its Gopher menu:

```console
$ cat gopher/docs/index.gph
[1|Files|/|host.example|port]
[1|../|/|host.example|port]
[1|deep/|/docs/deep/|host.example|port]
[0|Q&A.txt|/docs/Q&A.txt|host.example|port]
[I|logo.png|/docs/logo.png|host.example|port]
```

Later runs bring the output up to date and touch only what differs:

```console
$ echo "Hello again" > site/hello.txt
$ rm -r site/docs/deep
$ staticpagegen -h -v -T Files site
staticpagegen: xhtml/hello.txt: updated
staticpagegen: xhtml/docs/index.xhtml: updated
staticpagegen: xhtml/docs/deep/end.txt: removed
staticpagegen: xhtml/docs/deep/index.xhtml: removed
staticpagegen: xhtml/docs/deep: removed
staticpagegen: xhtml: files copied: 1, pages written: 1, directories created: 0, removed: 3, unchanged: 3
```

A problem with one entry does not stop the rest:

```console
$ ln -s /etc/hostname site/host
$ staticpagegen -h -T Files site
staticpagegen: site/host: left out; the link leads out of the source directory (--allow-outside-links permits that)
$ echo $?
1
```

## Options

`staticpagegen [options] directory`

| Option | Meaning | Default |
|---|---|---|
| `-h` | make web pages (`-h` is not "help") | both kinds, if neither `-h` nor `-g` is given |
| `-g` | make Gopher menus | see above |
| `-o DIR`, `--output DIR` | place `xhtml` and `gopher` in `DIR`; it is created if only its last component is missing | working directory |
| `-T TEXT` | title and heading, may be empty | `Page` |
| `-U HOST` | host name in Gopher links | the word `server` |
| `--gopher-port N` | port in Gopher links, 1 to 65535 | the word `port` |
| `-a`, `--all` | also publish names that start with a dot | they are skipped |
| `-P` | ignore symbolic links | they are followed |
| `--allow-outside-links` | follow symbolic links that lead out of the directory | they are left out |
| `--html-template FILE` | template for web pages | built in |
| `--gopher-template FILE` | template for Gopher menus | built in |
| `--print-template KIND` | print the built-in template, `html` or `gopher` | |
| `--force` | write all files again, even if they are up to date | |
| `-H NAME` | web page standard; only `xhtml_basic_1-0` | `xhtml_basic_1-0` |
| `-G NAME` | Gopher server; only `geomyidae` | `geomyidae` |
| `-v` | say what is done; `-vv` also says what is not done, and why | |
| `-V` | print name and version | |
| `--help` | print a summary | |

Options can stand before or after the directory, and `--` ends them. geomyidae replaces the words `server` and `port`
with its own name and port, so the defaults are right for a tree that is served by one server.

| Exit code | Meaning |
|---|---|
| 0 | everything that was asked for is there and up to date |
| 1 | something failed, and a message says what; every file in the output is complete |
| 2 | the command line is wrong; nothing was written |

## What is published

- **Files** are copied byte for byte and keep their modification time. Permissions are those of the source, limited by
  the umask, as with `cp`: a private file stays private, and a script stays executable. The owner can always read and
  write the copy, and set-user and set-group bits are never copied. The same goes for a directory when it is made for
  the first time. **A web server under another account can only show what others may read in the source.**
- **Names that start with a dot** are skipped, so a `.git` directory does not get published by accident. One line says
  how many there were; `--all` publishes them.
- **Symbolic links** are followed: the output holds the file or directory they lead to and never a link. A link that
  leads nowhere, out of the source directory or to a directory that contains it is reported and left out.
- **Sockets, FIFOs and devices** are ignored without being opened.
- **The program's own output** is never taken for a part of the source, even if the source is the working directory.
- **Your own page**: if a directory of the source contains an `index.xhtml`, that file is its web page, and none is
  generated. The same goes for `index.gph` and the Gopher menu.

Directories come first on a page, then files, each sorted by the bytes of the name. Links on web pages are relative
and name the page file (`docs/index.xhtml`), so the tree works in any place on a server and from disk. Any file name
is possible; what cannot be shown appears as U+FFFD, while the link still leads to the file.

Item types in Gopher menus follow the extension of the name. If that is not known, a file with a NUL byte or invalid
UTF-8 in its first 8 KiB is binary and any other one is text.

## Repeated runs

What the program has made is recorded in `.staticpagegen.state` beside the output directories.

- A file is copied again if size, times or inode of the source have changed or if the copy is missing or was changed.
  A page is written if its content differs.
- What an earlier run has made is removed when it is gone from the source. If somebody has changed such a copy, it stays;
  this is reported once, and from then on the file counts as yours. **Nothing else is ever replaced or
  removed**: a file of yours in the output stays, and if the run needs its name, this is reported as a problem.
- An output directory that is not empty is refused if there is no valid record of it. Remove the directory, or choose
  another place with `--output`.
- `-h` alone leaves the Gopher tree as it is, and `-g` alone the web pages.
- If a file cannot be read or written, the copy of an earlier run stays and stays listed.
- New files are written under temporary names and renamed when they are complete. A run that is interrupted cleans up,
  and after one that was killed the next run does. A second run on the same output at the same time gives up at once.

## Templates

`--print-template html` and `--print-template gopher` print the built-in templates, which are a good start:

```console
$ staticpagegen --print-template gopher
[1|{{title}}|{{root_url}}|{{host}}|{{port}}]
{{#parent}}
[1|../|{{parent_url}}|{{host}}|{{port}}]
{{/parent}}
{{#dirs}}
[1|{{name}}/|{{url}}|{{host}}|{{port}}]
{{/dirs}}
{{#files}}
[{{type}}|{{name}}|{{url}}|{{host}}|{{port}}]
{{/files}}
```

| Tag | Effect |
|---|---|
| `{{name}}` | inserts a value, always escaped for the kind of page |
| `{{#name}} … {{/name}}` | repeats what is in between for each item of a list, or shows it if a condition is true |
| `{{^name}} … {{/name}}` | shows what is in between if the list is empty or the condition is false |
| `{{! text }}` | comment |

A line that holds only one section tag or comment does not appear in the output.

| Name | Kind | Meaning |
|---|---|---|
| `title` | value | text of `-T` |
| `path` | value | directory of this page, with a slash at both ends |
| `root_url`, `parent_url` | value | links to the root page and to the page above; the latter is empty on the root page |
| `generator` | value | name and version of the program |
| `dir_count`, `file_count` | value | number of listed directories and files |
| `host`, `port` | value | link target, only in Gopher templates |
| `parent` | condition | false on the root page only |
| `has_dirs`, `has_files`, `has_entries` | condition | there is at least one |
| `dirs`, `files`, `entries` | list | directories, files, or both in this order |
| `name` | value in a list | name of the entry, without a slash |
| `url` | value in a list | link to the entry; in Gopher templates the selector |
| `size` | value in a list | size in bytes; empty for directories |
| `modified` | value in a list | modification time in UTC, like `2001-02-03T04:05:06Z` |
| `type` | value in a list | item type, only in Gopher templates |
| `is_dir` | condition in a list | true for directories |

```console
$ cat table.template
<!DOCTYPE html>
<title>{{title}}: {{path}}</title>
<table>
{{#entries}}
<tr><td><a href="{{url}}">{{name}}</a></td><td>{{^is_dir}}{{size}} bytes{{/is_dir}}</td></tr>
{{/entries}}
</table>
$ staticpagegen -h -o table --html-template table.template site/docs
$ cat table/xhtml/index.xhtml
<!DOCTYPE html>
<title>Page: /</title>
<table>
<tr><td><a href="Q%26A.txt">Q&amp;A.txt</a></td><td>6 bytes</td></tr>
<tr><td><a href="logo.png">logo.png</a></td><td>4 bytes</td></tr>
</table>
```

Templates are checked before anything is written:

```console
$ echo '<b>{{titel}}</b>' > bad.template
$ staticpagegen -h -o table --html-template bad.template site/docs
staticpagegen: bad.template:1:4: unknown placeholder "titel"
```

Templates cannot read files or start programs. Two opening braces in a row always begin a tag; there is no way to
write them literally. Sections can be nested 64 levels deep, a list cannot be inside of another list, and a template
must not contain a NUL byte. The `modified` value of the directory that holds the output is the time of its newest
entry, because each run changes the time of the directory itself.

## Limits

- A Gopher menu cannot link to a name with a tab, line feed or carriage return, or to a file whose name ends with a
  backslash. Such entries are copied and reported, but not listed.
- A directory named `index.xhtml` cannot be published in `xhtml`, because the page needs this name; the same goes for
  `index.gph` in `gopher`.
- If a file changes each time it is being copied, the program gives up after three attempts: an older copy stays, and
  without one the file is left out.
- Directories that contain links to each other are published once for every path that leads to them. With many such
  links the output gets very large; `-P` ignores them.
- Every change needs some free space, because new pages and the new record are written before old ones go. If the disk
  is completely full, deleting files from the source does not help until there is a little room again.
- The output is safe if the program is killed, but data is not forced to the disk. After a power failure, remove the
  output directories and run the program again.

## Tests

`ctest` runs three tests: `unit` checks the modules of the core library, `program` runs `tests/run.py` on the finished
program, and `manual` checks the manual page. `python3 tests/run.py PROGRAM Pages` runs one class of the program
tests; the class names are in the file. Among other things it kills the program at every single system call that
changes the output, lets each call fail, and compares the output of many random changes with that of a first run. The
tests with hundreds of runs work in `/dev/shm` if it is there, because they would mostly wait for a disk.

The directories in `tests/golden` hold source trees with the expected output. After an intended change of the output
this command writes all of the expected files again:

```sh
python3 tests/run.py build/staticpagegen --regenerate
```

`src/` contains the core library and the thin `main.c`; the comment at the top of `src/publish.c` explains the order
of events in a run.
