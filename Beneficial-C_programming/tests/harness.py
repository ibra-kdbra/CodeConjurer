"""What all tests of the finished command have in common.

Environment: C_PROGRAM is the program under test, C_TEST_COMPILER is gcc, clang or tcc.
Every test has its own directory, cache, home and temporary directory, and removes them.
"""

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

PROGRAM = os.path.abspath(os.environ.get("C_PROGRAM", "c"))
COMPILER = os.environ.get("C_TEST_COMPILER", "gcc")
CXX = {"gcc": "g++", "clang": "clang++"}.get(COMPILER)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SHOW = r"""
int printf(const char *, ...), puts(const char *);
int main(int count, char **word)
{
    for (int i = 0; i < count; i++)
        printf("[%s]", word[i]);
    puts("");
    return count - 1;
}
"""


def needs(*tools):
    missing = [tool for tool in tools if not tool or not shutil.which(tool)]
    return unittest.skipIf(missing, "not installed: " + ", ".join(str(tool) for tool in missing))


def not_with_tcc(why):
    return unittest.skipIf(COMPILER == "tcc", "not with TCC: " + why)


class CommandTest(unittest.TestCase):
    maxDiff = 4000

    def setUp(self):
        self.base = os.path.realpath(tempfile.mkdtemp(prefix="c-test-"))
        self.addCleanup(self.remove_all)
        for name in ("work", "home", "tmp", "bin"):
            os.mkdir(os.path.join(self.base, name))
        self.work = os.path.join(self.base, "work")
        self.tmp = os.path.join(self.base, "tmp")
        self.cache = os.path.join(self.base, "cache")
        self.log = os.path.join(self.base, "compiler.log")
        os.symlink(PROGRAM, os.path.join(self.base, "bin", "c"))
        self.env = {
            "PATH": os.path.join(self.base, "bin") + ":" + os.environ.get("PATH", "/usr/bin:/bin"),
            "HOME": os.path.join(self.base, "home"),
            "TMPDIR": self.tmp,
            "C_CACHE_PATH": self.cache,
            "CC": self.counting(COMPILER),
        }
        if CXX and shutil.which(CXX):
            self.env["CXX"] = self.counting(CXX)
        for name in ("ASAN_OPTIONS", "UBSAN_OPTIONS"):
            if name in os.environ:
                self.env[name] = os.environ[name]

    def remove_all(self):
        for directory, _, _ in os.walk(self.base):
            try:
                os.chmod(directory, 0o700)
            except FileNotFoundError:
                pass  # a helper of c was faster
        shutil.rmtree(self.base, ignore_errors=True)

    # -- files --

    def path(self, name):
        return os.path.join(self.work, name)

    def write(self, name, text, mode=0o644):
        path = self.path(name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as file:
            file.write(text if isinstance(text, bytes) else text.encode())
        os.chmod(path, mode)
        return path

    def script(self, name, words, text, mode=0o755):
        line = "#!" + os.path.join(self.base, "bin", "c") + (" " + words if words else "")
        return self.write(name, line + "\n" + text, mode)

    def counting(self, compiler):
        """A stand-in for a compiler that writes down each compilation."""
        path = os.path.join(self.base, "bin", "counting-" + os.path.basename(compiler))
        with open(path, "w") as file:
            # With -vv TCC is only asked for the names of the files it reads.
            file.write('#!/bin/sh\ncase " $* " in *" -vv "*) ;; *" -c "*) echo compiled >> "%s";; esac\nexec %s "$@"\n'
                       % (self.log, shutil.which(compiler)))
        os.chmod(path, 0o755)
        return path

    def compilations(self):
        try:
            with open(self.log) as file:
                return len(file.readlines())
        except FileNotFoundError:
            return 0

    # -- calls --

    def environment(self, changes):
        env = dict(self.env)
        for name, value in (changes or {}).items():
            if value is None:
                env.pop(name, None)
            else:
                env[name] = value
        return env

    def c(self, *words, env=None, cwd=None, input=b"", program=None, **more):
        command = [program or os.path.join(self.base, "bin", "c"), *words]
        return subprocess.run(command, cwd=cwd or self.work, env=self.environment(env), input=input,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60, **more)

    def start(self, *words, env=None, cwd=None, program=None, **more):
        command = [program or os.path.join(self.base, "bin", "c"), *words]
        more.setdefault("stdin", subprocess.DEVNULL)
        more.setdefault("stdout", subprocess.PIPE)
        more.setdefault("stderr", subprocess.PIPE)
        return subprocess.Popen(command, cwd=cwd or self.work, env=self.environment(env), **more)

    def check(self, result, output=None, status=0, errors=None):
        """Output and errors are exact texts; an error text of None means: nothing on standard error."""
        details = "status %s\nout: %s\nerr: %s" % (result.returncode, result.stdout.decode(errors="replace"),
                                                  result.stderr.decode(errors="replace"))
        self.assertEqual(result.returncode, status, details)
        if output is not None:
            self.assertEqual(result.stdout, output if isinstance(output, bytes) else output.encode(), details)
        self.assertEqual(result.stderr, errors or b"", details)
        return result

    def check_error(self, result, *parts):
        """An error of c itself: one line, status 1, nothing on standard output."""
        text = result.stderr.decode(errors="replace")
        self.assertEqual(result.returncode, 1, text)
        self.assertEqual(result.stdout, b"")
        self.assertTrue(text.startswith("c: "), text)
        self.assertEqual(text.count("\n"), 1, text)
        for part in parts:
            self.assertIn(part, text)
        return text

    def stored(self):
        """The directories of stored programs."""
        found = []
        for directory, _, files in os.walk(self.cache):
            found += [directory for name in files if name not in ("lock",) and not name.endswith(".rec")]
        return found

    def assert_clean(self):
        """No private directory is left."""
        deadline = time.time() + 5
        while os.listdir(self.tmp) and time.time() < deadline:
            time.sleep(0.02)
        self.assertEqual(os.listdir(self.tmp), [])

    def processes_with(self, text):
        found = []
        for entry in os.listdir("/proc"):
            if entry.isdigit() and int(entry) != os.getpid():
                try:
                    with open("/proc/%s/cmdline" % entry, "rb") as file:
                        line = file.read()
                    with open("/proc/%s/stat" % entry) as file:
                        state = file.read().rsplit(")", 1)[1].split()[0]
                except OSError:
                    continue
                if text.encode() in line and state != "Z":
                    found.append((int(entry), line.replace(b"\0", b" ")))
        return found


def main():
    # "nohup" and the background of a script ignore some signals, and every program would inherit that.
    for number in (signal.SIGHUP, signal.SIGINT, signal.SIGQUIT, signal.SIGTERM):
        signal.signal(number, signal.SIG_DFL)
    signal.pthread_sigmask(signal.SIG_SETMASK, [])
    if not shutil.which(COMPILER):
        print("not installed: " + COMPILER)
        sys.exit(77)  # CTest reports such a test as skipped
    unittest.main(verbosity=2)


def finish(process):
    """Kills a process that a failed test has left."""
    if process.poll() is None:
        process.send_signal(signal.SIGKILL)
    process.communicate()
