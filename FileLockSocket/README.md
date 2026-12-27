# FileLockSocket

`filelock` protects one file with a password. It either writes an encrypted copy next to the original, or hands the
file to another machine over TCP, where it is checked, decrypted and stored. Both ways use the same format:
AES-256-GCM in chunks, with a key derived from the password by scrypt. Any change to the data is detected, a result
appears under its name only when it is complete and verified, and a sender reports success only after the receiver has
proved that the file is stored.

It is a command line program for Linux, written in C++17. All cryptography comes from OpenSSL 3.

## Build

CMake 3.16 or later, a C++17 compiler and the OpenSSL 3 headers are needed; GoogleTest is used for the tests and
downloaded if it is not installed. On Ubuntu 24.04:

```
sudo apt install cmake g++ libssl-dev libgtest-dev
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

The program is `build/filelock`. `-DBUILD_TESTING=OFF` leaves out the tests.

## Files

```
$ printf 'Meet at the harbour, 7 pm.\n' > notes.txt
$ filelock encrypt notes.txt
Password for "notes.txt.fls": 
Repeat the password: 
filelock: encrypted 27 bytes into "notes.txt.fls"
$ rm notes.txt
$ filelock decrypt notes.txt.fls
Password for "notes.txt.fls": 
filelock: verified and decrypted 27 bytes into "notes.txt"
$ cat notes.txt
Meet at the harbour, 7 pm.
```

Nothing is replaced unless `--force` is given, and a changed or incomplete file is never restored:

```
$ filelock decrypt notes.txt.fls
filelock: "notes.txt" already exists
$ cp notes.txt.fls changed.fls && printf '!' | dd of=changed.fls bs=1 seek=390 conv=notrunc status=none
$ filelock decrypt changed.fls
Password for "changed.fls": 
filelock: chunk 1 was damaged or modified, or the data was cut off
```

`filelock info` shows what anybody can see without the password:

```
$ filelock info notes.txt.fls
format            version 1
key derivation    scrypt, N = 2^17, r = 8, p = 1, 128 MiB of memory
encryption        AES-256-GCM, chunks of 65536 bytes
salt              0e14590adda849b097088c5604f4646d0f4303c6c1b6b1f55ccf3ca9ede29276
nonce prefix      338d7df936c993
container size    427 bytes
content size      27 bytes, if nothing is missing
Nothing was verified: these fields can be read, and changed, without the password.
```

## Another machine

The receiving side waits on a port, the sending side connects to it. Both ask for the same password.

```
$ filelock receive 9000 --bind 127.0.0.1 -d inbox
Password for receiving: 
filelock: listening on 127.0.0.1:9000
filelock: 127.0.0.1:44232: wrong password or damaged header
filelock: received and verified 3010560 bytes from 127.0.0.1:44248, stored as "photos.tar"
```

```
$ filelock send photos.tar 127.0.0.1:9000
Password for sending "photos.tar": 
Repeat the password: 
filelock: connected to 127.0.0.1:9000
filelock: the receiver refused: it has another password, or the data was damaged on the way
$ filelock send photos.tar 127.0.0.1:9000
Password for sending "photos.tar": 
Repeat the password: 
filelock: connected to 127.0.0.1:9000
filelock: sent 3010560 bytes; the receiver has verified and stored the file
```

`receive` takes one file and ends. Without `--bind` it listens on all addresses of the computer. Port probes, silent
connections, other programs and wrong passwords do not end it; after ten connections with a wrong password it gives up.
It does end if a sender that knows the password offers something it cannot take: a name that exists, a file that is too
large, or no space.

The receiver uses the name the sender offers, but only if that is harmless: names with a slash, a backslash or control
characters and names that begin with `.` or `-` are refused. `receive -o NAME` chooses the name on the receiving side and
is the way to accept such a file.

## Scripts

`--password-file FILE` and `--password-fd N` take the password from the first line of a file or an open descriptor. `-`
stands for standard input, and pipes work like files:

```
$ (umask 077; head -c 24 /dev/urandom | base64 > key.txt)
$ tar -c photos | filelock encrypt - -o photos.tar.fls --password-file key.txt
filelock: encrypted 3010560 bytes into "photos.tar.fls"
$ filelock decrypt photos.tar.fls --password-file key.txt && tar -tf photos.tar
filelock: verified and decrypted 3010560 bytes into "photos.tar"
photos/
photos/a.raw
```

`info`, `--help` and `--version` write to standard output, everything else goes to standard error.

| Exit code | Meaning |
|---|---|
| 0 | complete success; for `send`, the receiver has confirmed that the file is stored |
| 1 | input, output or system error |
| 2 | wrong usage, which includes a missing or empty password and two different answers at the prompt |
| 3 | wrong password, or data that is damaged, cut off, not a container, or beyond the limits |
| 4 | the output exists |
| 5 | network error or timeout; for `send`, it may be unknown whether the file arrived |
| 6 | the other side reported a failure |

If a signal ends the program (Ctrl-C, `kill`, a limit on processor time; anything but SIGKILL and signals that report a
crash), it first removes its unfinished file, restores the terminal and, as a receiver, tells the sender.

## Options

| Option | Commands | |
|---|---|---|
| `-o`, `--output NAME` | encrypt, decrypt, receive | name of the result; default for `encrypt` is `IN.fls`, for `decrypt` the input without `.fls` |
| `--force` | encrypt, decrypt, receive | replace an existing file; a link is replaced, not followed; everything else stays |
| `--password-file FILE`, `--password-fd N` | all but info | where the password comes from |
| `--quiet` | all but info | no progress and no report of success |
| `--kdf-cost N` | encrypt, send | base-2 logarithm of the scrypt cost, 14 to 20, default 17 |
| `--max-kdf-memory MIB` | decrypt, receive | refuse containers that need more memory for the key, default 256 |
| `--max-size BYTES` | decrypt, receive | refuse more content; default for `receive` 16 GiB, for `decrypt` no limit |
| `--timeout SECONDS` | send, receive | longest time for one chunk, default 60 |
| `-d`, `--directory DIR` | receive | where the file is stored |
| `--bind ADDRESS` | receive | listen on this address only |
| `--wait SECONDS` | receive | how long to wait for a sender; a connection that is open by then is still served |
| `--legacy` | decrypt | read the old `.ufsec` format |

`filelock --help` prints the same as text. `--` ends the options. A value that looks like an option needs the form
`--output=--force`. An IPv6 address is written as `[ADDRESS]:PORT`, and port 0 lets `receive` choose a free one, which it
prints.

The other time limits are 10 seconds for connecting to one address, 30 for everything before the first chunk and 120 for the
answer to a complete file. The first two become shorter if `--timeout` is shorter; the last is always twice the `--timeout`.

A password has 1 to 1024 bytes. Everything on the line counts, spaces included; the one exception are zero bytes at its
end, which cannot be typed and which scrypt does not tell apart from nothing. The bytes are used as they are typed: `ü`
can be written in two ways in Unicode, and two keyboards that disagree about it produce two different passwords.

A higher `--kdf-cost` makes each guess at the password more expensive, for the owner as well: one more doubles time and memory.
Above 18, readers have to raise `--max-kdf-memory`. The default needs 128 MiB and took about half a second of processor time
where this was tested. Memory does not grow with the file: encrypting 1 MiB and 256 MiB both peaked at 136 MiB.

## The old format

`filelock decrypt --legacy` restores files of an older format, usually named `*.ufsec`. There is no way to write it.

```
$ echo 8yl/g0m6PNuG+cOBMgAAAOpsqXj7Xq8CRp1E8JAHkIDQkbt/VfxJFue/0O9JmBSvrYjlnoKhT8SYbXcdMW4evYLX | base64 -d > kettle.ufsec
$ filelock decrypt --legacy kettle.ufsec
filelock: warning: the old format has no real protection against changes and a weak key derivation; encrypt the file again with "filelock encrypt" and delete the old one
Password for "kettle.ufsec": 
filelock: the old format uses only the first word of a password; the rest and the white space were left out
filelock: decrypted 18 bytes into "kettle"
$ cat kettle
The kettle is on.
```

The password typed here was `maple syrup 7`, of which that format uses `maple`. It contains a digest that finds accidents
and a wrong password, but whoever knows or guesses the content of a file can exchange it without knowing the password, and
no reader can notice that. Its salt is the same for all files, so one table of guesses serves them all.

## What it protects, and what it does not

Protected, against anyone who does not know the password:

- the content and the name of the file;
- its integrity: every change, cut, reordering or mixing of containers is detected;
- against replay: a recorded transfer is not accepted a second time;
- the sender against a false confirmation;
- files outside the chosen directory of the receiver;
- memory and time of the reader: a header that asks for too much is refused before any memory is reserved.

Not protected:

- **Weak passwords.** Whoever has the container, records a transfer or poses as the receiver can try passwords without
  limit. scrypt only makes each attempt expensive.
- The approximate size of the file, the time, the addresses, and the fact that this program is used.
- Anything on a computer that is already compromised.
- The identity of the other side beyond "knows the password".
- Earlier transfers once the password becomes known; there is no forward secrecy.
- A transfer against somebody who blocks the connection.
- A stored container against being replaced by another valid one made with the same password, such as an older version.
- Remains of the original file on the disk after it is deleted, and memory that the system writes to its swap space. Core
  dumps are switched off, and passwords and keys are kept in locked memory where the system allows it.
- Files in the old format against deliberate changes.

The design and the code have had no external review.

## How it works

A container consists of a 96-byte header, encrypted metadata, and the content in encrypted chunks. All numbers are
big-endian.

| Offset | Size | Header |
|---|---|---|
| 0 | 8 | magic `46 4C 53 4F 43 4B 0D 0A` |
| 8 | 4 | format version 1, key derivation 1 (scrypt), cipher 1 (AES-256-GCM in chunks), 0 |
| 12 | 4 | base-2 logarithm of scrypt N, scrypt r, scrypt p, base-2 logarithm of the chunk size |
| 16 | 32 | random salt |
| 48 | 7 | random nonce prefix |
| 55 | 9 | 0 |
| 64 | 32 | HMAC-SHA-256 of bytes 0 to 63 |

scrypt turns password and salt into 64 bytes, the first half for AES and the second half for HMAC. Accepted are N from 2^14 to
2^20, r up to 16, p up to 4 and chunks from 2^12 to 2^20 bytes.

Behind the header come parts of the form "ciphertext, 16-byte tag", each with the whole header as additional data and the
nonce `prefix (7 bytes) | counter (4) | kind (1)`:

- the metadata with counter 0 and kind 2: length of the name (1), the name padded with zero bytes (255), size of the content (8,
  all bits set if it was unknown) and 8 zero bytes. Its fixed length hides the length of the name.
- the chunks with counters from 0 on, kind 0, and kind 1 for the last one. This is the STREAM construction: the counter fixes
  the order, and the kind makes a missing end visible. Every chunk but the last one is full.

A container is 384 + content + 16 · (number of chunks) bytes long.

A transfer is one TCP connection. Control messages have 40 bytes: a mark (4), version 1, a status, two zero bytes and a
value (32).

1. The receiver sends `FLSG` with 32 random bytes, the greeting.
2. The sender sends `FLSO` with HMAC(`FileLockSocket/1 offer` | greeting | HMAC of the header), then the container, exactly
   as it would be in a file, and closes its direction.
3. The receiver sends `FLSR` with the outcome. Status 0 means stored; its value is HMAC(`FileLockSocket/1 receipt` | greeting |
   HMAC of the header | tag of the last chunk), which only somebody who knows the password and has this container can
   compute. The others carry zero bytes: 1 wrong password or damaged data, 2 name refused, 3 name exists, 4 too large,
   5 storage error, 6 incompatible or malformed, 7 cancelled.

All of these are HMAC-SHA-256 with the same key as in the header.

A result is first written to a file `.filelock-….part` in the target directory, with mode 0600. It is synced to the disk and
gets its final name in one step that fails if the name exists.

| | |
|---|---|
| `lib/` | the library `filelock_core`: formats, files, protocol. It knows nothing of terminals, arguments or host names |
| `app/` | the program: options, password prompt, signals, addresses |
| `tests/` | unit tests, tests that watch memory or make system calls fail, and tests that run the finished program |

## Tests

`ctest` runs known answers for the primitives and all three formats, every single changed byte and every cut of a small container,
rearranged chunks, limits, 12000 randomly damaged containers, connections cut at every byte, hostile senders and receivers,
system calls that fail, and the finished program with signals, a pseudo-terminal, file size limits, missing permissions and
concurrent runs. The suite passes with GCC 13 and Clang 18, and with the address, undefined-behaviour and thread sanitizers
of GCC. For the sanitizers, configure with

```
cmake -S . -B build-asan -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all"
```

## Limits

- One file per run: no directories, no resuming, no compression. `tar` helps with the first.
- The result has mode 0600 and the current time; owner, times and permissions of the original are not stored.
- `decrypt` does not write to standard output, because data would leave before the whole file is verified.
- If the program is killed with SIGKILL or crashes, or if the power fails, a file named `.filelock-….part` can remain. It may
  hold decrypted content and can be deleted.
- `send -` needs a source that delivers 64 KiB, or its end, within the time limits of the receiver.
- A receiver serves one connection after the other. A stranger who connects and stays silent holds it up for 30 seconds.
  Several of them can make a sender time out, and it then has to be started again.
- Files whose size the system reports wrongly, such as those in `/sys`, have to be read through a pipe:
  `cat FILE | filelock encrypt - -o OUT`.
- A key derivation cannot be interrupted; with `--kdf-cost 20` a signal may take some seconds to act.
- Tested on Linux x86-64 only, and over IPv4; IPv6 has a test, which is skipped on computers without it.
