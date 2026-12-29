# InjectHook

A small C++17 library that redirects the calls of a function to another function while the program
is running: to log or measure calls, to replace the clock or the file system in a test, or to extend
a program for which only the binary exists. It works on x86-64 with Linux and Windows and on 32-bit
Windows, and it needs nothing but the system.

A hook overwrites the first five bytes of a function with a jump:

```text
 callers         the function                 memory of the library
                 +-----------------+          +--------------------------+
 add(3, 4) ----> | jump            |--------> | jump to the replacement  |----> logged(3, 4)
                 +-----------------+          +--------------------------+          |
                 | the rest of     |          | the first instructions   |          |
                 | the function    | <--------| of the function, moved   | <--------+
                 +-----------------+          +--------------------------+   guard.original(3, 4)
```

The library changes only the process in which it runs. It cannot get into other processes, and it
does not hide from anybody. **Use it only with programs for which you have permission.**

## Example

`examples/trace.cpp` watches the calls of a function `int add(int a, int b)`:

```cpp
hook::Hook<int(int, int)> guard;

int logged(int a, int b) {
    const int result = guard.original(a, b);  // the function as it was
    std::printf("  add(%d, %d) = %d\n", a, b, result);
    return result;
}

int main() {
    std::printf("before: %d\n", add(3, 4));
    if (auto error = guard.install(&add, &logged)) {
        std::puts(error.message());
        return 1;
    }
    std::printf("with the hook: %d\n", add(3, 4));
    if (auto error = guard.remove()) {
        std::puts(error.message());
        return 1;
    }
    std::printf("after: %d\n", add(3, 4));
}
```

```console
$ examples/trace
before: 7
  add(3, 4) = 7
with the hook: 7
after: 7
```

## Building

Needed are CMake 3.16 and a C++17 compiler; for the tests also GoogleTest, which is downloaded if
it is not installed. On Ubuntu 24.04: `apt install g++ cmake libgtest-dev binutils`.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /some/place
```

`-DBUILD_SHARED_LIBS=ON` builds a shared library. A project that uses the installed library:

```cmake
find_package(InjectHook 1.0 REQUIRED)
add_executable(example ../../examples/trace.cpp)
target_link_libraries(example PRIVATE InjectHook::injecthook)
```

It is also possible to copy `include` and `src` into another project: all files in `src` are
compiled on every system, without special options. If several shared libraries of one Linux program
do that, compile the files with `-fvisibility=hidden`.

## Using hooks

A `hook::Hook<type of the function>` owns a hook and removes it in its destructor; `release()` leaves
the hook in place. A hook can be moved, but not copied. The destructor cannot report an error: a hook
that it could not remove stays in place, so call `remove()` and look at its result if the replacement
will be gone afterwards.

The function, the replacement and `original()` have the same type, including the calling convention
of 32-bit Windows (`Hook<int __stdcall(int)>`); otherwise the program does not compile. For an
address without a type there are `install_address(void*, replacement)` and the class
`hook::UntypedHook`.

`original()` calls the function without the hook. This works while the hook is on, after
`disable()`, and after `remove()`. `disable()` and `enable()` switch the hook.

**By name.** The module must be loaded. A null pointer instead of a name of a module means the main
program, on Linux together with the libraries it was started with.

```cpp
hook::Hook<int(const timespec*, timespec*)> sleep_hook;
int no_sleep(const timespec*, timespec*) { return 0; }

bool skip_all_pauses() { return !sleep_hook.install("libc.so.6", "nanosleep", &no_sleep); }
```

**Member functions.** The replacement is a function with the object as first parameter.
`member_address(object, &Class::function)` finds the function that a virtual call reaches; with
Visual C++ only functions that are not virtual are possible. On 32-bit Windows the type needs
`__thiscall`.

```cpp
hook::Hook<bool THISCALL(Player*, int)> play_hook;

bool THISCALL play_next(Player* player, int track) { return play_hook.original(player, track + 1); }

bool change_player() { return !play_hook.install_address(hook::member_address(&Player::play), &play_next); }
```

**Several hooks at once.** A transaction does everything or nothing.

```cpp
hook::Error mute() {
    hook::Transaction transaction;
    transaction.install(volume_hook, &volume, &silent);
    transaction.install(balance_hook, &balance, &centered);
    return transaction.commit();
}
```

**Errors.** Every function that can fail returns a `hook::Error`. It is true if there is an error,
and has a `code()`, a `message()` with the address and the bytes that are the reason, and the
`system_code()`. Nothing throws, and after an error nothing has changed. The codes are described in
`include/hook/hook.hpp`.

**Functions that are only a jump**, as in import tables, are replaced by the function they lead to.
`Options::follow_jumps = false` hooks the jump itself. With `Options::original = false` functions can
be hooked whose first instructions cannot be moved; there is no `original()` then.

Functions that return structures, have variable arguments or throw exceptions can be hooked.
`original()` of a function with variable arguments can only be called with arguments that are known
when the program is compiled. Constructors have no address in C++ and can only be hooked with
`install_address()`.

### The interface of older programs

`HookLib.h` has two functions without a way to the original:

```cpp
bool use_old_interface() {
    void* target = reinterpret_cast<void*>(&volume);
    void* replacement = reinterpret_cast<void*>(&silent);
    if (!HookLib::InstallHook(target, replacement, HookLib::JMP_LONG)) {
        return false;
    }
    std::printf("volume: %d\n", volume(3));  // volume: 0
    return HookLib::RemoveHook(target);
}
```

`InstallHook` returns true only if the hook is in place. It returns false for null pointers, for an
unknown type, for memory that cannot be executed or changed, for functions with fewer than five
bytes, and if the function is hooked already. It accepts functions whose instructions cannot be
moved. `RemoveHook` returns false if there is no such hook, or if somebody else has changed the
function in the meantime.

## Threads

All functions can be called by several threads at the same time, also in constructors and
destructors of global objects. A hook may be installed and removed while other threads call the
function: the library stops all other threads for a moment, moves those that are in the overwritten
bytes to the same instruction of the copy, and writes the jump. While the threads are stopped, the
library neither allocates memory nor waits for a lock, because a stopped thread could have it.

* On Windows the threads are suspended.
* On Linux each thread gets the highest real-time signal that has no handler, and waits in the
  handler of the library. Therefore calls such as `nanosleep`, `poll`, `select` and `epoll_wait` can
  return early with `EINTR`; reading and writing continue. Threads that block the signal and sleep
  are no problem. A thread that blocks the signal and computes for more than three seconds leads to the
  error `threads_not_stopped`.
* Do not install or remove hooks in a signal handler.
* A signal can interrupt a function in its first bytes. If a hook of just this function is installed
  or removed before the handler returns, the thread continues at the wrong place. This is rare, but
  the library cannot see it.

### Before a library with a replacement is unloaded

The hook must be removed, and no thread may still be inside the replacement. A
`hook::CallCounter` helps to wait for that. `examples/clock/fixed_clock.cpp` is a library that stops
the clock of the program that loads it:

```cpp
int fixed_time(clockid_t clock, timespec* result) {
    hook::CallCounter::Call call(calls);
    if (clock != CLOCK_REALTIME) {
        return guard.original(clock, result);
    }
    *result = {static_cast<time_t>(billion), 0};
    return 0;
}
```

```cpp
// Must be called before the library is unloaded. Returns false if it has to stay loaded.
EXPORT bool stop_fixed_clock() {
    if (hook::remove_all()) {
        return false;
    }
    return calls.wait_until_unused(std::chrono::seconds(1));
}
```

The program `examples/clock` loads the library, calls this function and unloads the library:

```console
$ examples/clock examples/fixed_clock.so
before: the current time
library loaded: 2001-09-09 01:46:40 UTC
library unloaded: the current time
$ LD_PRELOAD=examples/fixed_clock.so date -u +%F
2001-09-09
```

* `wait_until_unused()` also looks whether a thread executes code of the library outside of the
  counted part. The counter must be a global object of the library with the replacement.
* Without such a function the destructor of a global hook still removes it when the library is
  unloaded, but a thread that is inside the replacement at this moment crashes.
* In `DllMain` hooks can be installed and removed. Do not wait there: the thread for which
  `wait_until_unused()` waits may need the lock of the loader, which belongs to `DllMain`. The same
  is true for constructors and destructors of a Linux library.

### Several libraries that hook the same function

One copy of the library refuses a second hook of a function (`already_hooked`). If two libraries with
a copy each hook the same function, the hook that was installed last is called first. Only the last
one can be removed: the library compares the bytes of the function with the ones that it wrote, and
returns `changed_by_others` if they are different. All hooks go on working then, so a library that
gets this error must stay loaded. The only safe order is: last in, first out.

If the module with the function has been unloaded, `remove()` returns `module_gone` and forgets the
hook. The memory is not touched.

## hookinfo

This program shows why a function can be hooked or not: the length and the bytes of its first
instructions, and the reason. The function `hook::describe()` gives the same text for a function of
the own program.

```text
$ hookinfo 'libc.so.6!getpid'
libc.so.6!getpid
0x7ff04a8f5890:
  4   f3 0f 1e fa
  5   b8 27 00 00 00
  2   0f 05
  1   c3
can be hooked: the first 9 bytes are moved
```

The library is loaded into `hookinfo`, so its constructors run.

## Platforms

| | x86 (32-bit) | x86-64 |
|---|---|---|
| Linux, GCC and Clang | no: the build stops with a message | yes |
| Windows, MinGW-w64 | yes | yes |
| Windows, Visual C++ | written for it, not tested | written for it, not tested |

The programs for 64-bit Windows are tested with Wine. There the tests do not start new threads while
code is changed, because Wine 9.0 sometimes gives a wrong handle to a thread that creates another one
at this moment, also without this library. The programs for 32-bit Windows are compiled, but not run,
unless there is a Wine for 32-bit programs; the way in which 32-bit instructions are moved is tested
on Linux too. On Linux the files in `/proc` are needed.

## Limits

* **The compiler decides which calls exist.** A call that was inlined, computed in advance or directed
  to a special copy of the function does not reach the hook. This happens within one file and with
  link-time optimisation. In the example the attributes `noipa` (GCC) or `noinline` and `weak`
  (Clang) prevent it; with `noinline` alone, Clang can still use a constant result of the function
  without looking at what the call returns.
  Functions with the same instructions can be folded into one by the linker; then a hook of one is a
  hook of all.
* **The function needs five bytes.** `int zero() { return 0; }` can have only three. Refused are also
  functions that begin with an instruction that is not known or that works only at its own address,
  with a breakpoint, or that jump back into the overwritten bytes, as far as this can be seen in the
  first 4096 bytes. The bytes behind a jump or `ret` are never counted as a part of the function.
  One case is not seen: a loop back to the very first instruction in the `case` part of a `switch`
  with a table. It calls the replacement again.
  Functions that begin with `endbr64` or with the two-byte filler of Windows for patches are no
  problem.
* **The address of the function stays the same**, but its first bytes are different: programs that
  check their own code notice it.
* A thread that executes the moved instructions is in memory without information for debuggers.
  Exceptions of C++ pass, because a moved call still returns into the function itself. On 64-bit
  Windows an access violation in the moved instructions cannot be handled with `__try`, because the
  system finds no unwind information for them.
* Shadow stacks (CET) do not permit the way in which a call among the moved instructions is done.
  Control Flow Guard, programs that forbid new executable code, and functions of just-in-time
  compilers are not tested. If the system refuses to change the code, there is the error `protection`.
* Memory that is shared with other processes is not changed.
* On Linux every function can be hooked that the library uses itself; there is a test for `mprotect`,
  `munmap`, `malloc`, `free`, `memcpy`, `memset`, `nanosleep`, `sigaction`, `pthread_mutex_lock` and
  `pthread_mutex_unlock`. On Windows the functions that are called while the threads are stopped are
  refused with `needed_by_library`, in `kernel32.dll`, `kernelbase.dll` and `ntdll.dll`:
  `CloseHandle`, `FlushInstructionCache`, `GetCurrentProcess`, `GetCurrentThreadId`,
  `GetExitCodeThread`, `GetLastError`, `GetThreadContext`, `GetThreadId`, `ResumeThread`,
  `SetLastError`, `SetThreadContext`, `SuspendThread`, `VirtualProtect`, `VirtualProtectEx`,
  `VirtualQuery`, `VirtualQueryEx`, `NtClose`, `NtFlushInstructionCache`, `NtGetContextThread`,
  `NtGetNextThread`, `NtProtectVirtualMemory`, `NtQueryInformationThread`, `NtQueryVirtualMemory`,
  `NtResumeThread`, `NtSetContextThread`, `NtSuspendThread`, `RtlGetLastWin32Error`,
  `RtlNtStatusToDosError` and `RtlSetLastWin32Error`.

## Tests

The tests compare the length of 150000 instructions of the C library with `objdump`, execute moved
instructions near the function and more than 2 GiB away, change functions while other threads call
them, load and unload libraries with hooks, and check that nothing changes after each kind of error.
The blocks of code in this file are compiled, and the output of the two examples is compared.

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DHOOK_SANITIZE=address,undefined
cmake -S . -B build-tsan -DHOOK_SANITIZE=thread
cmake -S . -B build -DHOOK_TEST_WINDOWS=ON
cmake -S . -B build-win64 -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-x86_64.cmake
```

The third command adds tests that compile everything for Windows and run it with Wine
(`apt install g++-mingw-w64 wine googletest`), which can take more than ten minutes. The last one only builds the programs for Windows.

## Files

| | |
|---|---|
| `include/hook/hook.hpp` | the interface |
| `include/HookLib.h` | the interface of older programs |
| `src/engine.cpp` | hooks, transactions, errors |
| `src/decoder.cpp` | length and kind of instructions |
| `src/relocation.cpp` | moves instructions to another address |
| `src/system_linux.cpp`, `src/system_windows.cpp` | memory, threads, modules |
| `tools`, `examples`, `tests` | `hookinfo`, `trace` and `clock`, the tests |
