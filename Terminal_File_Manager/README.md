# tfm

A small file manager for the terminal, operated with the keyboard. Three columns show where you are: the parent directory,
the current directory with the selected entry, and what is behind this entry. It is made for servers and slow connections,
and for real files: no command destroys anything without a question or without a way back.

```
~/trip  5/10
 music/                      │ 2 days.csv                  │ Train to Innsbruck  9:12, pl…
 trip/                       │ 10 things to do before ….txt│ Hut booked until Sunday
 .profile                    │ backup.sh*                  │
                             │ map.pdf@!                   │ Bring:
                             │ notes.txt                   │         - map 1:25000
                             │ photos/                     │         - head lamp
                             │ route.bin                   │         - größe Jacke, 2 Paa…
                             │ songs@                      │
                             │ tickets/                    │
                             │ .settings                   │
                             │                             │
                             │                             │
-rw-r--r-- anna users 129 2026-05-17 14:03
```

The sign behind a name tells the kind: `/` directory, `@` link, `@!` link that cannot be followed, `*` executable file,
`|` pipe, `=` socket, `#` device, `?` entry that cannot be examined.

## Build

A C++17 compiler and CMake 3.16 or newer are enough. GoogleTest is needed only for the tests; without it they are left
out with a warning. Nothing is downloaded.

```
sudo apt install g++ cmake libgtest-dev
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build        # tfm and its manual page
```

## Use

`tfm` shows the current directory, `tfm PATH` another one. If PATH is a file, it is selected in its directory.

| Key | Action |
|---|---|
| Up, Down, `k`, `j` | select |
| PageUp, PageDown, Home, End, `g`, `G` | move faster |
| Right, Enter, `l` | open a directory, or a file with `$VISUAL`, `$EDITOR` or `less` |
| Left, Backspace, `h` | parent directory; the directory you come from is selected there |
| `~`, `-` | home directory; the directory before |
| `.` | show or hide entries that begin with a dot |
| `/`, `n`, `N` | search while typing; next and previous match |
| `f` | show only entries that contain a text; Esc ends this |
| Space | mark an entry; the next command works on all marked ones |
| `s` | next order: name, size, time, type, bytes |
| `u` | take the last change back |
| `:` | command line |
| `r`, F5 | read the directory again; changes by other programs also appear by themselves after a second |
| Esc | cancel a running action, end the filter, remove the marks |
| `?`, F1 | help |
| `q`, Ctrl-C | end |

| Command | Effect |
|---|---|
| `rm`, `remove` | moves the selected or marked entries to the trash |
| `delete` | removes them for good, always after a question |
| `rename NAME` | new name in the same directory; without NAME the line opens with the present one |
| `mkdir NAME`, `touch NAME` | creates a directory or an empty file and selects it |
| `cp TARGET`, `mv TARGET` | copies or moves; into TARGET if that is a directory, otherwise TARGET is the new name |
| `cd [PATH]` | goes to PATH, to the home directory, or back with `-` |
| `chmod MODE` | permissions like `644` or `u+x,go-w` |
| `sort KEY [reverse]` | `name`, `size`, `time`, `type` or `bytes` |
| `set SETTING...` | `hidden`, `dirsfirst` (directories first), `bytes` (exact sizes); with `no` in front to switch off |
| `edit`, `open`, `shell` | editor, default program of the desktop (`xdg-open`), shell in this directory |
| `undo` | like the key `u` |
| `messages` | earlier messages |
| `help [COMMAND]` | help |
| `q`, `quit`, `exit` | end |

Everything after the command and one space is the argument, exactly as typed: `rename my new file` gives the name
`my new file`. Quotation marks around the whole are needed only for spaces at the beginning or end. There are no variables
and no wildcards, and nothing is ever given to a shell. Tab completes commands and names, Up and Down show earlier lines.

By name, entries are sorted without regard to case and with numbers by their value: `2 days`, `10 things`. Entries with a dot
come last. `sort bytes` sorts by the plain bytes of the names.

### Options

| Option | Meaning |
|---|---|
| `-a`, `--all`, `--no-hidden` | show entries that begin with a dot (default), or hide them |
| `--sort KEY`, `--reverse` | order at the start |
| `--cwd-file FILE` | write the last directory to FILE at the end |
| `--no-color` | no colours; the variable `NO_COLOR` has the same effect |
| `--read-only` | switch off everything that changes something or starts an editor, a shell or the desktop; Enter shows files with `less`, without its ways to run or write something |
| `-h`, `--help`, `--version` | |

The status is 0 after a normal end; 1 if the program could not go on, for example because the terminal has disappeared; 2 after
wrong use, if PATH cannot be opened, or if input or output is not a terminal.

There is no configuration file. An alias keeps settings: `alias tfm='tfm --no-hidden --sort time'`. These variables count:
`VISUAL` and `EDITOR` (with arguments, for example `vim -n`), `SHELL`, `HOME`, `XDG_DATA_HOME`, `NO_COLOR`, `TERM`, and `LC_ALL`,
`LC_CTYPE` or `LANG` for the character set.

### Staying in the last directory

A program cannot change the directory of the shell that has started it. This function for `~/.bashrc` can:

```sh
t() {
    local file code
    file=$(mktemp) || return
    tfm --cwd-file "$file" "$@"
    code=$?
    [ -s "$file" ] && cd -- "$(cat "$file")"
    rm -f -- "$file"
    return $code
}
```

## What happens to files

**Nothing is replaced without a question.** If a name is taken, this appears:

```
"notes.txt" exists. [r]eplace, [k]eep both, [c]ancel
```

Enter cancels. "Replace" moves the old file to the trash, "keep both" chooses a name like `notes (2).txt`. The check does not
depend on a look beforehand: the system is asked to rename only if the name is free, so a file that another program creates at
the same moment is safe as well.

**`rm` moves to the trash**, as described by freedesktop.org, so desktops and other programs show the entries and can
restore them. `u` brings them back at once. By hand:

```
$ ls ~/.local/share/Trash/files
notes.txt
$ cat ~/.local/share/Trash/info/notes.txt.trashinfo
[Trash Info]
Path=/home/anna/trip/notes.txt
DeletionDate=2026-12-27T12:29:47
$ mv ~/.local/share/Trash/files/notes.txt ~/trip/
$ rm ~/.local/share/Trash/info/notes.txt.trashinfo
```

Files on another file system go to the directory `.Trash-1000` at its top, where 1000 is the number of the user. If that is not
possible either, tfm says why and offers to delete for good. The trash is never emptied by tfm.

**`delete` removes for good** and names what will be lost:

```
Delete "photos" with 12 entries inside for good? This cannot be taken back. [y/N]
```

It removes only what you have seen: if another program has put something else in the place of the entry, that stays. A directory
is not touched at all if something in it would prevent the removal, for example a directory without the permission to write or a
file system that is mounted there.

**`u` takes back** the last 100 changes one after the other: rename, move, copy, trash, new entries and permissions. If a place is
taken in the meantime, there is a message, and it can be tried again later.

- Links are treated as links: `rm` removes the link and not its target, copies stay links.
- Copies keep permissions, times, holes, extended attributes and access control lists. If the file system of the target does not
  know some of these, a message says so. Pipes are created anew; sockets and devices are left out with a message.
- A move to another file system copies, waits until the disk has everything, compares both, and only then removes the
  original. Whatever fails, one of them is complete. What another program changes in the original or the copy meanwhile stays.
- Copies get their name when they are complete. After a cancelled or failed action no half file remains. If the program ends or
  the terminal disappears, a running action gets up to five seconds to tidy up. Only if that is not enough, after `kill -9` or
  after a power failure an unfinished copy can stay behind. Its name begins with `.tfm-`, and it may be deleted.
- If one of several marked entries fails, the others are still processed. The failed ones stay marked, and a message names the
  first reason.

## What is shown

- Text files with their first lines, other files with their kind, size and first bytes, directories with their entries. At
  most 256 KiB are read, whatever the size. Pipes, sockets and devices are never opened.
- Previews and all actions that may take long happen in the background. The list stays usable, the last line shows the progress,
  and Esc cancels.
- The selection belongs to an entry and not to a line: it stays there when the list changes. If the entry disappears, the next
  one is selected. If the directory itself disappears, the next one above it is shown.
- If a directory may be read but not entered, the preview lists its names, but no way leads into it: nothing in it could be
  used, and a shell could not change to it.
- Long names are shortened, and their ending stays visible. Control characters appear as symbols (`␊` for a line break),
  invalid bytes as `�`. The commands always work with the real name. In a locale without UTF-8 everything outside ASCII is
  shown as `?`.
- Below 60 columns the parent directory is left out, below 40 also the preview. The smallest usable size is 10 x 3. The size may
  change at any time.
- The first line warns with `[root]` if the program runs with the rights of the administrator, because then no permission
  protects anything.
- The terminal is given back in good order after every end, also by a signal or an error, and while the program is stopped with
  Ctrl-Z. Only after `kill -9`, which no program can notice, the command `reset` is needed.

## How it is built

```
src/files    entries, order, preview, copying and moving, trash; all system calls go through the class Os
src/model    where the user is, the actions and how they are taken back, work in the background
src/ui       what the keys and commands do; draws the state into a picture in memory
src/term     a small terminal library: characters and their width, pictures, keys, the terminal itself
src/child    runs other programs in the terminal
```

Only `src/term/session.cpp` touches the terminal, and the control sequences are written by the program itself: those of ECMA-48 that
every current terminal understands. Drawing is a function of state and size, so nearly everything can be tested in memory.

The tests work in temporary directories. They let every single system call of a move fail once and check that the original or
the copy is complete; they fill a small file system; they press 10000 random keys while files appear and disappear; they let
system calls fail at random and check that the content of every file is still somewhere; and they run the program in a
pseudo-terminal whose output a small terminal model interprets. `tests/pitfalls.txt` lists mistakes that are easy to make in
such a program, with the tests that find them.

Measured on a virtual machine with 4 busy cores, with 100000 files in one directory: about 0.5 s until the first picture, 1 ms for most
keys and less than 20 ms for each, 45 MB of memory and up to 70 MB while a changed directory is read again, 0.3 % of one core while
nothing happens.

## Limits

- Written for Linux; other POSIX systems are not tested.
- One directory at a time: no tabs, no second panel, no mouse. No preview of images, no look into archives.
- Owner and group are kept when copying if the system permits it.
- Linux cannot remove a file on the condition that nobody has changed it. What another program writes in the instant between the
  last look at a file and its removal is lost. This concerns only `delete` and moves to another file system.
- Several names of one file (hard links) become separate files when they are copied or moved to another file system.
- The current directory and its parent are read in the foreground. If they are on a network drive that does not answer, the program
  waits for it.
- Taking back ends with the program. What is in the trash stays there.
- In directories with more than 1000 entries only those in the window are looked at every second. If another one changes its size,
  an order by size is right again after `r`, or when something is added or removed.
