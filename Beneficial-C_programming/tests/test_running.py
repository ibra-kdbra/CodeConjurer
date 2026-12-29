"""The program that runs: its surroundings, signals, terminals, odd names and places, failures, other users."""

import os
import pty
import pwd
import resource
import shutil
import signal
import subprocess
import tempfile
import termios
import time

from harness import COMPILER, CommandTest, finish, main, needs
from test_calls import run_in_terminal

RETURNS_3 = "int main(void) { return 3; }\n"
OTHER_USER = 54321


def as_other_user():
    os.setgroups([])
    os.setgid(OTHER_USER)
    os.setuid(OTHER_USER)


class Surroundings(CommandTest):
    def test_streams(self):
        text = "#include <stdio.h>\nint main(void) { int c, n = 0; while ((c = getchar()) != EOF) { putchar(c); n++; } " \
               'fprintf(stderr, "%d bytes\\n", n); return 0; }\n'
        path = self.script("filter.c", "", text)
        data = bytes(range(256)) * 1000
        for _ in range(2):
            self.check(self.c(program=path, input=data), data, errors=b"256000 bytes\n")
        pipeline = subprocess.run(["sh", "-c", "echo abc | ./filter.c 2>/dev/null | ./filter.c 2>/dev/null"], cwd=self.work,
                                  env=self.env, stdout=subprocess.PIPE)
        self.assertEqual(pipeline.stdout, b"abc\n")

    def test_environment(self):
        self.write("env.c", "#include <stdio.h>\nextern char **environ;\n"
                            "int main(void) { for (char **e = environ; *e; e++) puts(*e); return 0; }\n")
        env = {"comp": "x", "fname": "y", "out": "z", "B": "a\nb", "CFLAGS": "-DX", "PATH": self.env["PATH"], "CC": self.env["CC"],
               "HOME": self.env["HOME"], "C_CACHE_PATH": self.cache}
        env.update({name: self.env[name] for name in ("ASAN_OPTIONS", "UBSAN_OPTIONS") if name in self.env})
        for _ in range(2):
            result = subprocess.run([os.path.join(self.base, "bin", "c"), "env.c"], cwd=self.work, env=env,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.assertEqual(sorted(result.stdout.decode().splitlines()),
                             sorted("\n".join("%s=%s" % pair for pair in env.items()).splitlines()))

    def test_speed(self):
        """An unchanged program starts at most 0.1 s later than without c. The best of ten tries counts."""
        self.write("a.c", RETURNS_3)
        self.check(self.c("a.c"), "", 3)
        directory, = self.stored()

        def seconds(program, *words):
            tries = []
            for _ in range(10):
                begin = time.perf_counter()
                self.assertEqual(subprocess.run([program, *words], cwd=self.work, env=self.env).returncode, 3)
                tries.append(time.perf_counter() - begin)
            return min(tries)

        self.assertLess(seconds(self.base + "/bin/c", "a.c") - seconds(directory + "/a.c"), 0.1)

    def test_descriptors_and_limits(self):
        self.write("fds.c", '#include <stdio.h>\n#include <fcntl.h>\n#include <signal.h>\n#include <sys/stat.h>\n'
                            '#include <sys/resource.h>\n'
                            'int main(void) { FILE *f = fopen("fds.txt", "w"); struct rlimit r; struct sigaction s; sigset_t m;\n'
                            'for (int i = 0; i < 256; i++) if (i != fileno(f) && fcntl(i, F_GETFD) >= 0) fprintf(f, "%d ", i);\n'
                            'getrlimit(RLIMIT_CORE, &r); fprintf(f, "core %d umask %o ignored", (int)r.rlim_cur, umask(0));\n'
                            'for (int i = 1; i < 32; i++) if (sigaction(i, 0, &s) == 0 && s.sa_handler == SIG_IGN) fprintf(f, " %d", i);\n'
                            'sigprocmask(SIG_BLOCK, 0, &m); fprintf(f, " blocked");\n'
                            'for (int i = 1; i < 32; i++) if (sigismember(&m, i)) fprintf(f, " %d", i);\n'
                            'return fclose(f); }\n')

        def prepare(closed):
            def inside():
                os.umask(0o137)
                resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
                for number in (signal.SIGPIPE, signal.SIGXFSZ):
                    signal.signal(number, signal.SIG_DFL)
                signal.signal(signal.SIGCHLD, signal.SIG_IGN)
                signal.signal(signal.SIGINT, signal.SIG_IGN)
                signal.pthread_sigmask(signal.SIG_BLOCK, [signal.SIGUSR1])
                for descriptor in closed:
                    os.close(descriptor)
            return inside

        for closed, wanted in (((), "0 1 2 "), ((0,), "1 2 "), ((0, 1, 2), "")):
            for size in ("0", "5120", "5120"):
                process = self.start("fds.c", env={"C_CACHE_SIZE": size}, preexec_fn=prepare(closed))
                process.communicate(timeout=60)
                self.assertEqual(process.returncode, 0)
                with open(self.path("fds.txt")) as file:
                    self.assertEqual(file.read(), wanted + "core 0 umask 137 ignored 2 17 blocked 10", (closed, size))
        self.assert_clean()

    def test_program_without_a_cache_leaves_nothing(self):
        self.write("a.c", '#include <stdio.h>\n#include <errno.h>\n#include <sys/wait.h>\n#include <unistd.h>\n'
                          'int main(void) { int s; if (wait(&s) >= 0 || errno != ECHILD) puts("a child"); sleep(1);\n'
                          'char p[4096]; long n = readlink("/proc/self/exe", p, 4095); p[n > 0 ? n : 0] = 0; puts(p); return 3; }\n')
        process = self.start("a.c", env={"C_CACHE_SIZE": "0"})
        output, errors = process.communicate(timeout=60)
        self.assertEqual((process.returncode, errors), (3, b""))
        self.assertIn(b"(deleted)", output)
        self.assertNotIn(b"a child", output)
        self.assertFalse(os.path.exists(self.cache))
        self.assert_clean()


class Signals(CommandTest):
    def expect_end(self, process, number):
        self.assertEqual(process.wait(timeout=5), -number)
        deadline = time.time() + 1
        while self.processes_with(self.base) and time.time() < deadline:
            time.sleep(0.02)
        self.assertEqual(self.processes_with(self.base), [])
        self.assert_clean()

    def test_program(self):
        self.write("a.c", '#include <stdio.h>\n#include <unistd.h>\nint main(void) { puts("ready"); fflush(stdout); pause(); return 0; }\n')
        for size in ("5120", "0"):
            for number in (signal.SIGTERM, signal.SIGHUP, signal.SIGINT, signal.SIGQUIT):
                process = self.start(self.path("a.c"), env={"C_CACHE_SIZE": size})
                self.addCleanup(finish, process)
                self.assertEqual(process.stdout.readline(), b"ready\n")
                process.send_signal(number)
                self.expect_end(process, number)

    def test_program_with_a_handler(self):
        self.write("a.c", "#include <signal.h>\n#include <stdio.h>\n#include <unistd.h>\nstatic volatile sig_atomic_t count;\n"
                          "static void note(int n) { (void)n; count++; }\n"
                          'int main(void) { signal(SIGTERM, note); signal(SIGINT, note); puts("ready"); fflush(stdout); while (!count) usleep(10000);\n'
                          'usleep(300000); printf("%d signal\\n", (int)count); return 7; }\n')
        for number in (signal.SIGTERM, signal.SIGINT):
            process = self.start("a.c")
            self.addCleanup(finish, process)
            self.assertEqual(process.stdout.readline(), b"ready\n")
            process.send_signal(number)
            self.assertEqual((process.wait(timeout=10), process.stdout.read()), (7, b"1 signal\n"))

    def slow_compiler(self):
        """Like a real one, this compiler has a helper. The helper would work for a minute."""
        started = os.path.join(self.base, "started")
        path = self.write("slow", '#!/bin/sh\ncase " $* " in *" -c "*) (echo $$ > "%s"; exec sleep 61) & wait;; esac\nexec %s "$@"\n'
                          % (started, self.env["CC"]), 0o755)
        return path, started

    def begin_slowly(self, **more):
        compiler, started = self.slow_compiler()
        self.write("a.c", RETURNS_3)
        process = self.start("a.c", env={"CC": compiler}, **more)
        self.addCleanup(finish, process)
        deadline = time.time() + 20
        while not (os.path.exists(started) and os.path.getsize(started)) and time.time() < deadline:
            time.sleep(0.01)
        with open(started) as file:
            compiler_pid = int(file.read())
        os.remove(started)
        self.addCleanup(self.end_group, compiler_pid)
        return process, compiler_pid

    def end_group(self, group):
        """If a test fails, the slow compiler is still there."""
        if any(pid == group for pid, _ in self.processes_with(self.base)):
            os.killpg(group, signal.SIGKILL)

    def group_states(self, group):
        states = []
        for entry in os.listdir("/proc"):
            if entry.isdigit():
                try:
                    with open("/proc/%s/stat" % entry) as file:
                        fields = file.read().rsplit(")", 1)[1].split()
                except OSError:
                    continue
                if int(fields[2]) == group and fields[0] != "Z":
                    states.append(fields[0])
        return states

    def test_compiler(self):
        for number in (signal.SIGTERM, signal.SIGHUP, signal.SIGINT, signal.SIGQUIT):
            process, group = self.begin_slowly()
            self.assertGreater(len(self.group_states(group)), 1)
            process.send_signal(number)
            self.expect_end(process, number)
            self.assertEqual(self.group_states(group), [])

    def test_stop_and_continue_while_compiling(self):
        process, group = self.begin_slowly()
        def wait_for(states):
            deadline = time.time() + 5
            while time.time() < deadline:
                with open("/proc/%d/stat" % process.pid) as file:
                    own = file.read().rsplit(")", 1)[1].split()[0]
                if set(self.group_states(group)) == states and (own == "T") == (states == {"T"}):
                    return
                time.sleep(0.02)
            self.fail("not %s but %s" % (states, self.group_states(group)))
        process.send_signal(signal.SIGTSTP)
        wait_for({"T"})
        process.send_signal(signal.SIGCONT)
        wait_for({"S"})
        process.send_signal(signal.SIGTERM)
        self.expect_end(process, signal.SIGTERM)

    def test_ignored_signal(self):
        """As with nohup, or in the background of a script."""
        process, group = self.begin_slowly(preexec_fn=lambda: signal.signal(signal.SIGHUP, signal.SIG_IGN))
        process.send_signal(signal.SIGHUP)
        time.sleep(0.2)
        self.assertIsNone(process.poll())
        os.killpg(group, signal.SIGKILL)
        self.assertEqual(process.wait(timeout=10), 1)
        self.assertIn(b"signal 9", process.stderr.read())
        self.assert_clean()

    def test_ctrl_c_in_a_terminal(self):
        compiler, started = self.slow_compiler()
        self.write("a.c", RETURNS_3)
        ours, theirs = pty.openpty()
        self.addCleanup(os.close, ours)
        def own_terminal():
            os.setsid()
            import fcntl
            fcntl.ioctl(0, termios.TIOCSCTTY, 0)
        process = subprocess.Popen([os.path.join(self.base, "bin", "c"), "a.c"], cwd=self.work, stdin=theirs, stdout=theirs, stderr=theirs,
                                   env=self.environment({"CC": compiler}), preexec_fn=own_terminal)
        self.addCleanup(process.wait)
        os.close(theirs)
        deadline = time.time() + 20
        while not os.path.exists(started) and time.time() < deadline:
            time.sleep(0.01)
        os.write(ours, b"\x03")
        self.expect_end(process, signal.SIGINT)

    def test_program_in_a_terminal(self):
        self.write("a.c", '#include <signal.h>\n#include <stdio.h>\n#include <sys/ioctl.h>\n#include <unistd.h>\n'
                          'static void change(int n) { (void)n; }\n'
                          'int main(void) { struct winsize w; char line[100]; signal(SIGWINCH, change);\n'
                          'printf("%d%d%d\\n", isatty(0), isatty(1), isatty(2)); if (!fgets(line, 100, stdin)) return 1;\n'
                          'ioctl(0, TIOCGWINSZ, &w); printf("%d %s", w.ws_col, line); return 0; }\n')
        output = run_in_terminal(self, ["a.c"], {}, send=b"typed\n")
        self.assertIn(b"111\r\n", output)
        self.assertIn(b"0 typed\r\n", output)


class Names(CommandTest):
    ODD = ["with blank", "it's", 'say "x"', "$HOME", "`touch hit`", "$(touch hit)", ";touch hit", "&", "a|b", "line\nbreak", "*",
           "[ab]", "-dash", "@at", "\u00fc\u00f1\u4e2d", "back\\slash", "#hash", "a:b", "tab\tbed", "100%", "a=b", "a,b", "~"]

    def test_files_and_directories(self):
        """Each compiler has its own way to write names in lists of files. If TCC is there, it does half of the work: each
        name in each kind of call goes to both compilers, once with a special first line."""
        compilers = [{}, {"CC": self.counting("tcc")} if shutil.which("tcc") else {}]
        text = '#include "own.h"\nint printf(const char *, ...);\nint main(int n, char **v) { (void)n; printf("%s=%d", v[0], OWN); return 0; }\n'
        for number, name in enumerate(self.ODD):
            for turn, first in enumerate(("", "#!/usr/bin/c\n"), number):
                with self.subTest(name=name, first=first):
                    directory = "d%d%s/%s" % (number, len(first), name)
                    self.write(directory + "/own.h", "#define OWN %d\n" % number)
                    path = self.write("%s/%s.c" % (directory, name), first + text)
                    calls = [(path, "/"), (os.path.relpath(path, self.work), None), (name + ".c", self.path(directory)),
                             ("./" + name + ".c", self.path(directory))]
                    for position, (call, cwd) in enumerate(calls, turn):
                        for _ in range(2):
                            self.check(self.c(call, cwd=cwd, env=compilers[position % 2]), "%s=%d" % (call, number))
        # A line break in a name cannot be told from one between two names in the list of TCC.
        self.assertEqual(self.compilations(), len(self.ODD) * 8 + (4 if compilers[1] else 0))
        names = {name for _, directories, files in os.walk(self.base) for name in directories + files}
        self.assertNotIn("hit", names)

    def test_script_in_an_odd_directory(self):
        for name in ("a b", "it's $x;", "[z]*"):
            self.script("%s/run it" % name, "'part 1.c' -I 'inc 1' --",
                        '#include <value.h>\nint part(void);\nint main(void) { return part() + VALUE; }\n')
            self.write("%s/part 1.c" % name, "int part(void) { return 4; }\n")
            self.write("%s/inc 1/value.h" % name, "#define VALUE 1\n")
            for _ in range(2):
                self.check(self.c(program=self.path("%s/run it" % name), cwd="/"), "", 5)
        self.assertEqual(self.compilations(), 6)

    def test_pattern_results_are_no_options(self):
        self.write("-o.c", "int other(void) { return 1; }\n")
        self.write("a.c", "int other(void);\nint main(void) { return other() + 1; }\n")
        self.check(self.c("*.c"), "", 2)


class Places(CommandTest):
    def test_paths(self):
        self.write("x/y/a.c", '#include "h.h"\n' + "int main(void) { return H; }\n")
        self.write("x/y/h.h", "#define H 6\n")
        os.symlink(self.path("x/y"), self.path("link"))
        os.symlink("y/a.c", self.path("x/a-link.c"))
        for name in ("x/../x/y/a.c", "./x//y/a.c", "../work/x/y/a.c", "link/a.c", "../../" + os.path.relpath(self.path("x/y/a.c"), self.base + "/..")):
            self.check(self.c(name), "", 6)
        self.write("x/h.h", "#define H 7\n")  # headers are looked for near the link, as compilers do it
        self.check(self.c("x/a-link.c"), "", 7)
        outside = set(os.listdir(self.base)) - {"work", "home", "tmp", "bin", "cache", "compiler.log"}
        self.assertEqual(outside, set())

    def test_deleted_directory(self):
        self.write("a.c", RETURNS_3)
        gone = os.path.join(self.base, "gone")
        os.mkdir(gone)
        self.check(self.c(self.path("a.c"), cwd=gone, env={"CC": COMPILER}, preexec_fn=lambda: os.rmdir(gone)), "", 3)
        self.assertFalse(os.path.exists(gone))

    def test_temporary_directory_that_does_not_exist(self):
        self.write("a.c", RETURNS_3)
        self.check(self.c("a.c", env={"TMPDIR": self.path("none"), "C_CACHE_SIZE": "0"}), "", 3)

    def test_unsafe_places(self):
        self.write("a.c", RETURNS_3)
        shared = os.path.join(self.base, "shared")
        os.mkdir(shared)
        os.chmod(shared, 0o777)
        for _ in range(2):
            result = self.c("a.c", env={"C_CACHE_PATH": shared + "/cache"})
            self.assertEqual((result.returncode, result.stdout), (3, b""))
            self.assertIn(b"warning: no cache can be used", result.stderr)
            self.assertIn(shared.encode(), result.stderr)
        self.assertEqual(os.listdir(shared), [])
        self.check_error(self.c("--cache-clear", env={"C_CACHE_PATH": shared + "/cache"}), shared)
        os.chmod(shared, 0o1777)  # with the sticky bit it is like /tmp
        self.check(self.c("a.c", env={"C_CACHE_PATH": shared}), "", 3)
        place, = os.listdir(shared)
        count = self.compilations()
        self.check(self.c("a.c", env={"C_CACHE_PATH": shared}), "", 3)
        self.assertEqual(self.compilations(), count)
        os.chmod(os.path.join(shared, place), 0o770)
        self.assertIn(b"warning", self.c("a.c", env={"C_CACHE_PATH": shared}).stderr)
        file = self.write("file", "")
        self.assertIn(b"warning", self.c("a.c", env={"C_CACHE_PATH": file}).stderr)

    def test_stored_program_that_others_can_write(self):
        self.write("a.c", RETURNS_3)
        self.check(self.c("a.c"), "", 3)
        for name in ("a.c", ""):
            directory, = self.stored()
            os.chmod(os.path.join(directory, name), 0o777)
            count = self.compilations()
            self.check(self.c("a.c"), "", 3)
            self.assertEqual(self.compilations(), count + 1)

    def test_links_are_not_followed(self):
        self.write("a.c", RETURNS_3)
        self.check(self.c("a.c"), "", 3)
        directory, = self.stored()
        victim = self.write("victim", "text")
        os.remove(os.path.join(directory, "a.c"))
        os.symlink(victim, os.path.join(directory, "a.c"))
        os.remove(os.path.join(os.path.dirname(directory), "lock"))
        os.symlink(victim, os.path.join(os.path.dirname(directory), "lock"))
        self.assertEqual(self.c("a.c").returncode, 3)
        with open(victim) as file:
            self.assertEqual(file.read(), "text")


class Failures(CommandTest):
    def test_file_size_limit(self):
        self.write("a.c", RETURNS_3)
        begin = time.time()
        for size in (0, 512, 1024 if COMPILER == "tcc" else 4096):
            process = self.start("a.c", preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_FSIZE, (size, size)))
            output, errors = process.communicate(timeout=10)
            self.assertEqual((process.returncode, output), (1, b""))
            self.assertTrue(errors)
        self.assertLess(time.time() - begin, 10)
        self.assert_clean()

    def mount(self, options):
        if os.geteuid() != 0:
            self.skipTest("only root can mount a file system")
        place = tempfile.mkdtemp(dir=self.base)
        if subprocess.run(["mount", "-t", "tmpfs", "-o", options + ",mode=700", "tmpfs", place], stderr=subprocess.DEVNULL).returncode:
            self.skipTest("mounting is not permitted here")
        self.addCleanup(subprocess.run, ["umount", "-l", place])
        return place

    def test_full_disk(self):
        place = self.mount("size=64k")
        with open(os.path.join(place, "filler"), "wb", buffering=0) as filler:
            with self.assertRaises(OSError):
                while True:
                    filler.write(b"x" * 4096)
        self.write("a.c", RETURNS_3)
        result = self.c("a.c", env={"C_CACHE_PATH": place})
        self.assertEqual((result.returncode, result.stdout), (3, b""))
        self.assertIn(b"no space left on device", result.stderr)
        self.check(self.c("a.c", env={"TMPDIR": place}), "", 3)
        self.assertEqual(sorted(os.listdir(place)), ["filler", "programs-v1-0"])

    def test_disk_without_execution(self):
        place = self.mount("size=20m,noexec")
        self.write("a.c", RETURNS_3)
        for _ in range(2):
            result = self.c("a.c", env={"C_CACHE_PATH": place})
            self.assertEqual((result.returncode, result.stdout), (3, b""))
            self.assertIn(b"warning", result.stderr)
        self.check(self.c("a.c", env={"TMPDIR": place, "C_CACHE_SIZE": "0"}), "", 3)

    def test_read_only_disk(self):
        place = self.mount("size=20m")
        self.write("a.c", RETURNS_3)
        self.check(self.c("a.c", env={"C_CACHE_PATH": place}), "", 3)
        subprocess.run(["mount", "-o", "remount,ro", place], check=True)
        count = self.compilations()
        self.check(self.c("a.c", env={"C_CACHE_PATH": place}), "", 3)
        self.assertEqual(self.compilations(), count)
        self.write("a.c", "int main(void) { return 4; }\n")
        result = self.c("a.c", env={"C_CACHE_PATH": place})
        self.assertEqual((result.returncode, result.stdout), (4, b""))
        self.assertIn(b"read-only file system", result.stderr)


class Users(CommandTest):
    """Two users of one machine."""

    def setUp(self):
        super().setUp()
        if os.geteuid() != 0:
            self.skipTest("only root can become another user")
        os.chmod(self.base, 0o755)
        os.remove(os.path.join(self.base, "bin", "c"))
        shutil.copy(os.path.realpath(os.environ.get("C_PROGRAM", "c")), os.path.join(self.base, "bin", "c"))
        os.chmod(self.log if os.path.exists(self.log) else self.write("../compiler.log", ""), 0o666)
        self.home = os.path.join(self.base, "other")
        os.mkdir(self.home)
        os.chown(self.home, OTHER_USER, OTHER_USER)
        os.chmod(self.tmp, 0o1777)
        self.env.update({"HOME": self.home, "C_CACHE_PATH": None})
        self.env = {name: value for name, value in self.env.items() if value}
        self.write("a.c", RETURNS_3)
        if subprocess.run(["test", "-r", self.path("a.c")], preexec_fn=as_other_user).returncode:
            self.skipTest("another user cannot reach " + self.base)

    def other(self, *words, **more):
        return self.c(*words, preexec_fn=as_other_user, **more)

    def test_own_cache(self):
        self.check(self.other("a.c"), "", 3)
        self.assertTrue(os.listdir(self.home + "/.cache/c"))
        for directory, names, files in os.walk(self.home + "/.cache"):
            for name in names + files:
                self.assertEqual(os.stat(os.path.join(directory, name)).st_uid, OTHER_USER)

    def as_root_with_an_empty_home(self, *words, **more):
        """The command may fall back to the home directory in the user database, and that one is real. So these calls see an
        empty one, in a mount namespace of their own."""
        home = pwd.getpwuid(0).pw_dir
        if os.path.commonpath([self.base, home]) == home:
            self.skipTest("the temporary directory is below the home directory of root")
        inside = 'mount -t tmpfs tmpfs "$1" && shift && "$@"; status=$?; ls -A "$ROOT_HOME" >&2; exit $status'
        command = ["unshare", "-m", "sh", "-c", inside, "sh", home, os.path.join(self.base, "bin", "c"), *words]
        if subprocess.run(["unshare", "-m", "mount", "-t", "tmpfs", "tmpfs", home], stderr=subprocess.DEVNULL).returncode:
            self.skipTest("a mount namespace is not permitted here")
        env = self.environment({**more.pop("env", {}), "ROOT_HOME": home})
        return subprocess.run(command, cwd=self.work, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)

    @needs("unshare", "mount")
    def test_root_with_the_home_of_the_other_user(self):
        """What sudo does if it keeps HOME: root must not use or change that cache."""
        self.check(self.other("a.c"), "", 3)
        place = self.home + "/.cache"
        before = sorted(os.walk(place))
        # Root's own home is used instead.
        for env in ({}, {"XDG_CACHE_HOME": place}):
            self.check(self.as_root_with_an_empty_home("a.c", env=env), "", 3, errors=b".cache\n")
            self.assertEqual(sorted(os.walk(place)), before)
        result = self.c("a.c", env={"C_CACHE_PATH": place + "/c"})
        self.assertIn(b"warning", result.stderr)
        self.assertEqual(sorted(os.walk(place)), before)

    def test_prepared_directory(self):
        """Without a home the cache is below TMPDIR. Somebody else has made that directory first."""
        trap = os.path.join(self.tmp, "c-%d" % OTHER_USER)
        os.mkdir(trap, 0o777)
        os.chown(trap, OTHER_USER + 1, OTHER_USER + 1)
        env = {"HOME": None, "TMPDIR": self.tmp, "USER": None}
        second_choice = "/tmp/c-%d" % OTHER_USER
        if not os.path.exists(second_choice):
            self.addCleanup(shutil.rmtree, second_choice, ignore_errors=True)
        result = self.other("a.c", env=env)
        self.assertEqual((result.returncode, result.stdout), (3, b""))
        self.assertEqual(os.listdir(trap), [])

    def test_shared_place(self):
        """The same C_CACHE_PATH for everybody."""
        shared = os.path.join(self.base, "shared")
        os.mkdir(shared)
        os.chmod(shared, 0o1777)
        for _ in range(2):
            self.check(self.c("a.c", env={"C_CACHE_PATH": shared}), "", 3)
            self.check(self.other("a.c", env={"C_CACHE_PATH": shared}), "", 3)
        self.assertEqual(self.compilations(), 2)
        self.assertEqual(len(os.listdir(shared)), 2)

    def test_unreadable_source(self):
        self.write("secret.c", RETURNS_3, 0o600)
        self.check_error(self.other("secret.c"), "cannot read secret.c: permission denied")
        os.mkdir(self.path("closed"), 0o700)
        self.check_error(self.other("closed/a.c"), "cannot read closed/a.c: permission denied")

    def test_cache_without_write_permission(self):
        os.chmod(self.home, 0o500)
        os.chown(self.home, 0, 0)
        os.chmod(self.home, 0o755)
        result = self.other("a.c", env={"C_CACHE_PATH": self.home + "/cache"})
        self.assertEqual((result.returncode, result.stdout), (3, b""))
        self.assertIn(b"permission denied", result.stderr)
        self.assertEqual(result.stderr.count(b"\n"), 1)
        os.chown(self.home, OTHER_USER, OTHER_USER)

    def test_entry_that_cannot_be_removed(self):
        limit = {"C_CACHE_SIZE": "30"}
        self.check(self.other("a.c", env=limit), "", 3)
        directory, = [d for d, _, files in os.walk(self.home) if "a.c" in files]
        os.chmod(directory, 0o500)
        self.write("b.c", "int main(void) { return 4; }\n")
        begin = time.time()
        self.check(self.other("b.c", env=limit), "", 4)
        self.assertLess(time.time() - begin, 10)
        self.assertEqual(self.other("--cache-clear").returncode, 0)

    def test_set_user_id(self):
        program = os.path.join(self.base, "bin", "c")
        os.chmod(program, 0o4755)
        self.write("id.c", '#include <stdio.h>\n#include <unistd.h>\nint main(void) { printf("%d %d\\n", (int)getuid(), (int)geteuid()); return 0; }\n')
        self.check(self.other("id.c", env={"ASAN_OPTIONS": None}), "%d %d\n" % (OTHER_USER, OTHER_USER))


if __name__ == "__main__":
    main()
