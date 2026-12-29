# vitefa

vitefa keeps the settings of your programs in one place and brings them to many machines. You change a setting once;
within a fraction of a second it is in the shared memory of every machine that belongs to the environment. Programs
read it there without a network request, and go on reading the last known values if the network or all servers are
away.

```
 administrator --- vitefa set/get/... ---> server (primary) ---> server (follower) ...
                                             |                      |
                                             v                      v
                                          agent (machine 1)      agent (machine 2)
                                             |
                                       shared memory file
                                        |      |      |
                                    program  program  vitefa read
```

One program, `vitefa`, is server, agent and administration tool. The library `vitefa_reader` reads the settings in C
and C++ programs. All connections are encrypted, and every administrator, agent and follower has a key of its own.

## Building

Ubuntu 24.04: `sudo apt install g++ cmake libssl-dev libgtest-dev`. GoogleTest is only needed for the tests; if the
package is missing, version 1.14.0 is downloaded. Without `libssl-dev` only the reader library is built.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
sudo ldconfig
```

`-D BUILD_TESTING=OFF` leaves the tests out. The installation has the program, the library with header, CMake and
pkg-config files, manual pages, two systemd units and example configurations in `/usr/local/etc/vitefa`. Configuration
files that are already there are kept.

## Quick start

Everything on one machine and without root. The services write their messages into files here; what the shell itself
says about programs in the background is left out.

```console
$ mkdir demo && cd demo
$ vitefa init store --name main
store: store
administrator key: store/admin.key
$ printf '[server]\nstore = store\nlisten = 127.0.0.1:20000\n' > server.conf
$ vitefa server --config server.conf 2> server.log &
ready, listening on 127.0.0.1:20000
$ export VITEFA_KEY_FILE=$PWD/store/admin.key
$ vitefa env add shop
$ vitefa key add web-1 --role agent --env shop
web-1.key
$ printf '[agent]\nserver = 127.0.0.1:20000\nenvironment = shop\nkey_file = web-1.key\ncache_file = web-1.cache\n' > agent.conf
$ vitefa agent --config agent.conf 2> agent.log &
ready, environment shop, revision 0, shared memory /dev/shm/vitefa-shop
$ vitefa set shop title 'Summer sale'
$ vitefa set shop ports '[443, 8443]' --type list
$ vitefa -v set shop workers 8
shop/workers is now revision 3
$ sleep 0.5
$ vitefa read title --env shop
Summer sale
$ vitefa list shop
ports = [443, 8443]
title = Summer sale
workers = 8
```

## Reading in programs

C++, `examples/shop.cpp`. The header `vitefa/reader.h` offers the same to C and to other languages.

```cpp
// Reads the settings of the environment "shop" from the shared memory of this machine and waits for changes.
// Usage: example_shop [ENVIRONMENT [SECONDS]]
#include <vitefa/reader.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
  const std::string environment = argc > 1 ? argv[1] : "shop";
  const int seconds = argc > 2 ? std::atoi(argv[2]) : 0;
  try {
    const vitefa::Reader settings(environment);

    // Single values: always the newest one, with a default if there is none.
    std::cout << "title: " << settings.get("title", "(no title)") << "\n";
    std::cout << "workers: " << settings.get_int("workers", 4) << "\n";

    // A snapshot: all values belong to the same revision, whatever happens meanwhile.
    vitefa::ReadSnapshot all = settings.snapshot();
    std::cout << "revision " << all.revision() << " has " << all.size() << " settings\n";

    while (seconds > 0 && settings.wait(all.revision(), std::chrono::seconds(seconds))) {
      all = settings.snapshot();
      std::cout << "revision " << all.revision() << ", title: " << all.get("title").value_or("(no title)") << std::endl;
    }
  } catch (const vitefa::ReadError& error) {
    std::cerr << "shop: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
```

After the installation it is built with `g++ -std=c++17 shop.cpp $(pkg-config --cflags --libs vitefa_reader) -o shop`,
or in CMake with `find_package(vitefa_reader)` and `target_link_libraries(shop PRIVATE vitefa::reader)`.

```console
$ ./shop shop
title: Summer sale
workers: 8
revision 3 has 3 settings
```

Shell, `examples/shop.sh`:

```sh
#!/bin/sh
# Reads settings of this machine in a shell script. Usage: shop.sh [ENVIRONMENT]
environment=${1:-shop}

if title=$(vitefa read --env "$environment" title); then
  echo "title: $title"
elif [ $? -eq 3 ]; then
  echo "title: (no title)"
else
  exit 1
fi

# A list or map can be given to any program that understands JSON.
vitefa read --env "$environment" ports | tr -d '[] ' | tr ',' '\n' | while read -r port; do
  echo "port: $port"
done
```

```console
$ ./shop.sh shop
title: Summer sale
port: 443
port: 8443
```

What a reader can rely on:

- It never waits for the agent, and the agent never waits for it. Neither a stopped nor a killed agent disturbs it.
  When the agent is back, readers that are already open see new values.
- A value is never half old and half new. A snapshot belongs to one revision for as long as it is held.
- `state()` tells when the agent heard from a server for the last time, so a program can decide what is too old.
- "There is no such setting" and "the shared memory can not be read" are different results.
- One handle can be used by several threads.

## Several machines

**Another server.** A follower has a complete copy on its own disk, serves agents and answers every reading command.
It refuses changes and names its primary. Any number of followers is possible, but each of them follows the primary.

```console
$ vitefa key add second --role follower
second.key
$ printf '[server]\nrole = follower\nprimary = 127.0.0.1:20000\nstore = copy\nlisten = 127.0.0.1:20001\nkey_file = second.key\n' > follower.conf
$ vitefa server --config follower.conf 2> follower.log &
ready, listening on 127.0.0.1:20001
$ sleep 1
$ vitefa get shop title --server 127.0.0.1:20001
Summer sale
$ vitefa set shop title 'Autumn sale' --server 127.0.0.1:20001
vitefa: this server is a follower and accepts no changes; the primary is 127.0.0.1:20000
$ vitefa set shop title 'Autumn sale' --server 127.0.0.1:20001 --server 127.0.0.1:20000
```

On other machines `listen` needs an address that they can reach, for example `listen = 0.0.0.0:20000`. Each agent gets
its own key file and a `server` line for every server; it uses one of them, chosen at random, and goes to the next one
when it fails.

**What happens when something fails**

| Failure | Effect |
|---|---|
| a server stops | its agents go to another server and get what they have missed |
| all servers are away, or the network | programs keep reading the last values; agents try again after 0.5 s, then more rarely, at least every 30 s; nothing can be changed |
| the agent is killed | programs keep reading; the next agent goes on with the file in shared memory |
| the machine restarts | the agent publishes the last state from its cache file, even if no server answers |
| the primary is away | followers and agents go on; nothing can be changed until it is back or a follower is promoted |
| the server is killed or loses power | every change that was confirmed to an administrator is in the store; one that was not confirmed is there completely or not at all |
| the disk of the server is full | changes are refused with this reason, everything else goes on |
| the store is damaged | the server names file and position and does not start |

If a server knows less than an agent, because it is behind or was restored from a backup, the agent keeps what it has
and asks the others. Only when all servers that answer have been behind for `takeover_delay` (60 s) does it take over
their state.

**Making a follower the primary.** There is no automatic election; you decide. Stop the follower, promote its store,
change its configuration to `role = primary` without the lines `primary` and `key_file`, start it, and let the other
followers follow it. (`kill %3` stops the third program that was started in the background above.) Changes that the
follower had not received are lost; `vitefa status` shows how many are missing as far as the follower knows. The old
primary must not come back with its old store; start it with an empty directory as a follower.

```console
$ kill %3; sleep 0.5
$ vitefa promote --store copy --yes
$ printf '[server]\nstore = copy\nlisten = 127.0.0.1:20001\n' > promoted.conf
$ vitefa server --config promoted.conf 2> promoted.log &
ready, listening on 127.0.0.1:20001
$ vitefa get shop title --server 127.0.0.1:20001
Autumn sale
```

## Commands

`vitefa COMMAND [ARGUMENTS] [OPTIONS]`. Options can stand anywhere, `--name value` and `--name=value` are the same,
and `--` ends the options, which is needed before a value like `-5`. `vitefa help COMMAND` and `vitefa COMMAND --help`
explain each command.

| Command | Options | Effect |
|---|---|---|
| `init DIR` | `--name NAME` | create the store of a new primary and the key of the first administrator |
| `server` | `--config FILE` | run a primary or follower in the foreground |
| `agent` | `--config FILE` | run an agent in the foreground |
| `check-config FILE` | | report every problem of a configuration file |
| `promote` | `--store DIR`, `--yes` | turn the store of a stopped follower into that of a primary |
| `env add ENV` | | create an environment |
| `env delete ENV` | `--force` | delete it; with settings in it only with `--force` |
| `env list` | | list the environments |
| `env show ENV` | | revision, size and times of an environment |
| `set ENV NAME [VALUE]` | `--type`, `--file FILE`, `--if-revision N`, `--comment TEXT` | create or change a setting; `--file -` reads standard input |
| `get ENV NAME` | `--raw`, `--long` | show a value; `--raw` without a line break, `--long` with type, revision and times |
| `list ENV` | `--match PATTERN`, `--limit N`, `--names` | list settings, one in each line; `*` stands for any text, `?` for one character |
| `delete ENV NAME` | `--if-revision N`, `--comment TEXT` | delete a setting |
| `watch ENV [NAME]` | | print every change until Ctrl-C |
| `export ENV` | `--output FILE` | all settings as a JSON document; the same settings always give the same bytes. A new file is readable for its owner only |
| `diff ENV FILE` | `--prune` | show what `apply` would change |
| `apply ENV FILE` | `--prune`, `--dry-run`, `--comment TEXT` | take over an exported file in one revision; `--prune` deletes what is not in it |
| `history ENV [NAME]` | `--limit N` | last changes, newest first |
| `rollback ENV` | `--to N`, `--comment TEXT` | restore the state of revision N as a new revision |
| `agents [ENV]` | | agents of the server that was asked, with their revision; `behind` and `too small` mark problems |
| `status` | | role, version, connections, environments; on a follower also the distance to the primary |
| `key add NAME` | `--role ROLE`, `--env ENV`, `--output FILE` | create a key and write it to `NAME.key` |
| `key list` | | list the keys without their secrets |
| `key delete NAME` | | delete a key and end its connections |
| `read [NAME]` | `--shm FILE`, `--env ENV`, `--all`, `--state`, `--raw` | read the shared memory of this machine, like a program; without `--shm` and `--env` the machine must have exactly one agent |

Every command that talks to a server knows `--server HOST:PORT` (repeatable: the first one that answers is used),
`--key FILE` and `--config FILE`. What is missing comes from the variables `VITEFA_SERVER` (a list with commas) and
`VITEFA_KEY_FILE`, then from `$XDG_CONFIG_HOME/vitefa/client.conf` (`~/.config` without this variable) or
`/etc/vitefa/client.conf`. Commands that show something know `--json` and, if there are times in it, `--local`. `-v`
(`--verbose`) says what a change has done.

Each environment has a revision that starts with 0 and grows by one with every change. A setting carries the revision
of its last change, and `--if-revision N` changes it only if nobody else did meanwhile (0: only if it does not exist).
Setting the value that is already there changes nothing.

```console
$ vitefa set shop workers 9 --if-revision 2
vitefa: setting 'workers' has revision 3, not 2
$ vitefa export shop > shop.json
$ vitefa set shop workers 12
$ vitefa diff shop shop.json
~ workers = 8 (was 12)
$ vitefa rollback shop --to 4
$ vitefa get shop workers
8
```

**Types.** `string` is any text. `json`, `list` (a JSON array) and `map` (a JSON object) are checked when they are
set. A value is stored byte for byte in every case; nothing is converted or guessed.

**Output.** Results go to standard output, messages to standard error. In lists control characters are shown as `\n`,
`\t` or `\x1b`, so that each setting is one line; `get` does that only on a terminal. `--json` prints one document in
one line (`watch`: one for each change) with exact values and these names:

| Command | Names |
|---|---|
| `env list` | `environments` (texts) |
| `env show`, `status` | `name`, `revision`, `oldest_revision`, `settings`, `bytes`, `created`, `changed` for each environment |
| `status` | also `role`, `version`, `uptime_seconds`, `connections`, `environments`, `primary` (null, or `address`, `connected`, `records_behind`, `last_contact`) |
| `get`, `list` | `name`, `type`, `value`, `revision`, `created`, `changed`, `administrator`; `list` puts them into `settings` |
| `history`, `watch` | `revision`, `time`, `administrator`, `comment`, `settings` with `name`, `before`, `after`; `history` puts them into `changes` |
| `diff`, `apply --dry-run` | `environment`, `revision`, `settings` as in `history` |
| `agents` | `agents` with `name`, `address`, `environment`, `revision`, `since`, `state` |
| `key list` | `keys` with `name`, `role`, `environments`, `created` |
| `read` | `name`, `type`, `value`, `revision`; `--all` puts them into `settings`; `--state`: `environment`, `exists`, `revision`, `settings`, `connected`, `last_contact`, `contact_age_ms` |

**Exit status**

| Status | Meaning |
|---|---|
| 0 | done, also if nothing had to be changed |
| 1 | refused or failed; for `diff`: there are differences |
| 2 | wrong usage, invalid name or value, wrong configuration or key file |
| 3 | environment, setting, key or revision does not exist |
| 4 | `--if-revision` does not match |
| 5 | no server can be reached, or the connection was lost before the answer; `vitefa history` shows then whether a change was made |
| 6 | the key is unknown, wrong or has no permission for this |

`watch` ends with 130 after Ctrl-C.

**Limits**

| Item | Limit |
|---|---|
| environment name | 1 to 128 letters, digits, `.`, `_`, `-`; not `-` or `.` at the start |
| setting name | 1 to 255 bytes of UTF-8, no control characters, no space at start or end; compared byte by byte |
| value | up to 1 MiB of UTF-8 without the zero byte |
| settings in an environment | 100000 |
| environments | 10000 |
| names and values of an environment | `max_environment_size`, 64M if nothing is configured, at most 1G |
| depth of JSON | 64 |

## Configuration

`name = value` in the sections `[server]`, `[agent]` and `[client]`. `#` starts a comment at the start of a line or
after a space. Relative paths start at the directory of the file. Sizes are written like `512K` or `64M`, times like
`500ms`, `30s` or `5m`. An unknown name, a duplicate or an invalid value is an error with its line. The files in
`examples/` explain every option.

After `SIGHUP` a service reads its file again and reopens its log file. Options that need a new start are named in the
log.

| `[server]` | Default | |
|---|---|---|
| `role` | `primary` | or `follower` |
| `primary` | | address of the primary, for a follower |
| `key_file` | | key of a follower |
| `store` | required | directory |
| `listen` | `127.0.0.1:20000, [::1]:20000` | repeatable; port 0 takes a free one |
| `max_connections` | `10000` | of administrators, agents and followers that are logged in |
| `max_environment_size` | `64M` | a change that would exceed it is refused |
| `history` | `1000` | changes that are kept for each environment |
| `heartbeat` | `15s` | a connection that is silent three times as long is closed |
| `log_level` | `info` | `error`, `warning`, `info`, `debug` |
| `log_file` | standard error | |

| `[agent]` | Default | |
|---|---|---|
| `server` | required | repeatable; `HOST:PORT`, port 20000 if it is missing |
| `environment` | required | |
| `key_file` | required | |
| `name` | name of the machine | for `vitefa agents` |
| `shm_file` | `/dev/shm/vitefa-ENV` | |
| `shm_size` | no limit | if a state needs more, the last one that fits stays |
| `shm_mode`, `shm_group` | `0640`, group of the agent | who can read the shared memory |
| `cache_file` | `/var/lib/vitefa/ENV.cache` | last known state for the next start |
| `on_change` | | program to start after a change |
| `on_change_timeout` | `30s` | then it is ended |
| `takeover_delay` | `60s` | see "Several machines" |
| `log_level`, `log_file` | as above | |

`[client]` has `server` (repeatable, `127.0.0.1:20000`) and `key_file`.

The program of `on_change` gets the names of the changed settings on standard input, one in a line, and the variables
`VITEFA_ENVIRONMENT` and `VITEFA_REVISION`. It is started directly and not by a shell. Only one runs at a time; what
changes meanwhile is told to the next one.

**systemd.** `vitefa-server.service` and `vitefa-agent.service` run with the user `vitefa`, which `systemd-sysusers`
creates from the installed file. With the prefix `/usr/local` they read `/usr/local/etc/vitefa/server.conf` and
`agent.conf`. Key files must belong to this user. Programs of other users need `shm_group` or membership in the group
`vitefa`.

## Backup

The whole store is the file `store.vfa`. Copying it is enough, also while the server runs: whatever moment the copy
catches, it is a complete store of that moment. The file contains the keys, so protect the copy.

```console
$ mkdir backup && cp store/store.vfa backup/
$ printf '[server]\nstore = backup\nlisten = 127.0.0.1:20002\n' > backup.conf
$ vitefa server --config backup.conf 2> backup.log &
ready, listening on 127.0.0.1:20002
$ vitefa get shop title --server 127.0.0.1:20002
Autumn sale
```

To restore, stop the server, put the file into an otherwise empty directory and start the server. Changes made after
the copy are lost. For a single environment `vitefa export` and `vitefa apply` are easier.

## Security

- Connections use TLS 1.3 (`TLS_AES_256_GCM_SHA384`) with a random 32 byte key for each administrator, agent and
  follower, and with fresh values for each connection, so that a key that becomes known later does not open recorded
  connections. There is no unencrypted mode.
- What a key may do is stored on the server:

  | Role | Permission |
  |---|---|
  | `admin` | everything; only this role can manage keys |
  | `reader` | reading commands, on request limited to environments |
  | `agent` | receive its environments, on request limited; no commands at all |
  | `follower` | receive the complete store, **with all keys** |

- Key files must be readable for their owner only, otherwise the program refuses them. Keys are never accepted as
  arguments, because other users can see those. Unknown names and wrong keys get the same answer.
- Values and keys are never written to the log. The store, the cache file of an agent and the shared memory are not
  encrypted: root on an agent's machine, and every user that `shm_mode` and `shm_group` admit, can read all settings
  of the environment. root on a server can read everything.
- Every user can put files into `/dev/shm`. So programs accept a file there only if it belongs to root, to the user
  `vitefa` or to their own user, and settings of strangers never reach them. A stranger who takes the name first can
  still keep the agent from starting. Where local users are not trusted, use `shm_file = /run/vitefa/shop`: the service
  makes this directory, and only the agent can write there. Programs then open the file by its path.
- Connections that prove no key do not count for `max_connections`. At most 512 can wait for their login, and if more
  arrive, the oldest one has to go.
- Whoever owns the shared memory file could shorten it while programs have it mapped, which ends them with `SIGBUS`.
  The agent never does that.

## Speed

Measured with `build/tests/vitefa_benchmark` and `build/tests/vitefa_benchmark 1000 50`, compiled by GCC 13.3 as
Release, on 4 cores of a Xeon at 2.1 GHz with Ubuntu 24.04, while other programs kept all cores busy (load 10). Server
and agents run in one process and one thread there, but each agent has its own encrypted connection, shared memory
file and cache file. The files are in `/dev/shm`; with a store on a disk each change takes longer by the time that the
disk needs to synchronise.

| | |
|---|---|
| one change, from the request until 100 agents have it in shared memory | median 4 ms, 99 % within 12 ms |
| the same with 1000 agents | median 73 ms, 99 % within 117 ms |
| connecting 1000 agents | 1.4 s |
| reading a value of 100 bytes with `vitefa_get` | 40 ns |
| asking whether anything has changed | 12 ns |
| a new agent receives 10000 settings of 100 bytes | 34 ms |

More than 1000 agents on one server were not tried.

## Limits

- Linux only.
- No automatic election of a new primary.
- Not made for secrets such as passwords, because every program with access to the shared memory reads all values.
- An agent serves one environment. For two environments run two agents.
- `vitefa agents` shows the agents of the server that was asked, not those of the other servers.
- `watch` reports a change only if it is still in the history when the connection has room for it; more than `history`
  changes in the time that a slow receiver needs for one message are not all reported.
- While an environment changes, both revisions need shared memory for a moment, and older ones as long as a program
  holds a snapshot of them.
