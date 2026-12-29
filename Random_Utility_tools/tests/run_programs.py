#!/usr/bin/env python3
"""Runs the programs as a user does: exit status, standard streams, files, a full disk,
missing permissions, the C header with real compilers, and every command in the README.

Usage: run_programs.py PROGRAM_DIRECTORY SOURCE_DIRECTORY [C++_COMPILER]
"""
import configparser
import os
import re
import shlex
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time
import unittest

PROGRAMS, SOURCE = (os.path.abspath(path) for path in sys.argv[1:3])
COMPILER = sys.argv[3] if len(sys.argv) > 3 else None
POSIX = os.name == "posix"
TOOLS = ["bnk2mml", "bnk2opl", "bnk2sbi", "ibk2mml", "ibk2opl", "ibk2sbi", "csvtowjini", "opndumper", "fmdemo"]


def command(name):
    return os.path.join(PROGRAMS, name + ("" if POSIX else ".exe"))


class Programs(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp(prefix="fmpatches-")
        self.addCleanup(shutil.rmtree, self.folder, ignore_errors=True)
        for kind, name in (("bnk", "demo.bnk"), ("ibk", "demo.ibk"), ("pc98", "demo.bin"), ("csv", "demo.csv")):
            self.check(0, "fmdemo", kind, name)

    def run_tool(self, *arguments, **options):
        options.setdefault("cwd", self.folder)
        options.setdefault("stdin", subprocess.DEVNULL)
        if "input" in options:
            del options["stdin"]
        return subprocess.run([command(arguments[0]), *arguments[1:]], stdout=options.pop("stdout", subprocess.PIPE),
                              stderr=subprocess.PIPE, timeout=60, check=False, **options)

    def check(self, status, *arguments, **options):
        result = self.run_tool(*arguments, **options)
        self.assertEqual(result.returncode, status, (arguments, result.stderr))
        return result

    def path(self, *parts):
        return os.path.join(self.folder, *parts)

    def read(self, name):
        with open(self.path(name), "rb") as file:
            return file.read()

    def write(self, name, data):
        with open(self.path(name), "wb") as file:
            file.write(data)

    def test_streams(self):
        for tool in TOOLS:
            shown = self.check(0, tool, "--help")
            self.assertEqual(shown.stderr, b"")
            self.assertTrue(shown.stdout.startswith(b"Usage: " + tool.encode()))
            wrong = self.check(2, tool)
            self.assertEqual(wrong.stdout, b"")
            self.assertTrue(wrong.stderr.startswith(tool.encode() + b": "))
        silent = self.check(0, "bnk2mml", "demo.bnk", "a.txt", "2", "--melodic-only")
        self.assertEqual((silent.stdout, silent.stderr), (b"", b""))
        self.assertEqual(self.check(0, "bnk2mml", "demo.bnk", "-", "2", "-m").stdout, self.read("a.txt"))
        self.assertEqual(self.check(0, "bnk2mml", "-", "-", "2", "-m", input=self.read("demo.bnk")).stdout.count(b"\r"), 0)
        self.assertEqual(self.check(1, "bnk2mml", "-").stderr, b"bnk2mml: standard input: the file is empty\n")

    def test_programs_txt(self):
        self.write("programs.txt", b"old")
        self.check(0, "opndumper", "demo.bin", "-q")
        self.assertEqual(self.read("programs.txt"), self.check(0, "opndumper", "demo.bin", "-q", "--fmmidi", "-").stdout)

    @unittest.skipUnless(POSIX and os.path.exists("/dev/full"), "needs /dev/full")
    def test_full_disk(self):
        for arguments in (("bnk2mml", "demo.bnk", "/dev/full"), ("ibk2opl", "demo.ibk", "/dev/full"), ("csvtowjini", "demo.csv", "-o", "/dev/full"),
                          ("opndumper", "demo.bin", "--opm", "/dev/full")):
            self.assertIn(b"/dev/full: cannot be written: no space is left", self.check(1, *arguments).stderr)
        with open("/dev/full", "wb") as full:
            for arguments in (("bnk2mml", "demo.bnk"), ("bnk2mml", "demo.bnk", "--list"), ("csvtowjini", "demo.csv"), ("bnk2opl", "--help")):
                self.assertIn(b"standard output: cannot be written", self.check(1, *arguments, stdout=full).stderr)

    @unittest.skipUnless(POSIX, "needs limits")
    def test_limit_for_the_size_of_files(self):
        import resource
        self.write("out", b"old")
        before = sorted(os.listdir(self.folder))

        def limit():
            resource.setrlimit(resource.RLIMIT_FSIZE, (1000, 1000))
        result = self.check(1, "ibk2opl", "demo.ibk", "out", "-q", preexec_fn=limit)
        self.assertIn(b"larger than permitted", result.stderr)
        self.assertEqual(self.read("out"), b"old")
        self.assertEqual(sorted(os.listdir(self.folder)), before)

    @unittest.skipUnless(POSIX, "needs permissions")
    def test_missing_permissions(self):
        options = {"user": 65534} if os.geteuid() == 0 else {}  # root may do everything
        os.chmod(self.folder, 0o755)
        # The directory of the programs may be closed for other users.
        global PROGRAMS
        self.addCleanup(globals().update, PROGRAMS=PROGRAMS)
        os.mkdir(self.path("programs"))
        for tool in ("bnk2mml", "bnk2opl", "bnk2sbi"):
            shutil.copy(command(tool), self.path("programs"))
        PROGRAMS = self.path("programs")
        self.write("secret", b"x")
        self.write("out", b"old")
        os.chmod(self.path("secret"), 0)
        self.assertIn(b"cannot be opened: no permission", self.check(1, "bnk2mml", "secret", **options).stderr)
        os.chmod(self.path("out"), 0o444)
        os.chmod(self.folder, 0o555)
        self.addCleanup(os.chmod, self.folder, 0o755)
        self.assertIn(b"write-protected", self.check(1, "bnk2opl", "demo.bnk", "out", **options).stderr)
        self.assertIn(b"no permission", self.check(1, "bnk2opl", "demo.bnk", "new", **options).stderr)
        self.assertIn(b"no permission", self.check(1, "bnk2sbi", "demo.bnk", **options).stderr)
        self.assertEqual(self.read("out"), b"old")

    @unittest.skipUnless(POSIX, "needs special files")
    def test_special_files(self):
        expected = self.check(0, "bnk2opl", "demo.bnk", "-", "-q").stdout
        self.assertEqual(self.check(0, "bnk2opl", "demo.bnk", "/dev/stdout", "-q").stdout, expected)
        with open(self.path("log"), "wb") as log:
            log.write(b"first ")
            log.flush()
            self.check(0, "bnk2opl", "demo.bnk", "/dev/stdout", "-q", "--no-clobber", stdout=log)
        self.assertEqual(self.read("log"), b"first " + expected)
        self.check(0, "bnk2opl", "demo.bnk", "/dev/null", "-q", "--no-clobber")
        self.assertTrue(stat.S_ISCHR(os.stat("/dev/null").st_mode))
        os.mkfifo(self.path("pipe"))
        reader = subprocess.Popen(["cat", "pipe"], cwd=self.folder, stdout=subprocess.PIPE)
        self.check(0, "bnk2opl", "demo.bnk", "pipe", "-q")
        self.assertEqual(reader.communicate(timeout=20)[0], expected)
        with open(self.path("demo.bnk"), "rb") as bank:
            self.assertIn(b"this is the input file", self.check(1, "bnk2opl", "-", "demo.bnk", "-q", stdin=bank).stderr)

    @unittest.skipUnless(os.path.exists("/dev/fd/1"), "needs /dev/fd")
    def test_a_file_that_is_open_already(self):
        expected = self.check(0, "bnk2opl", "demo.bnk", "-", "-q").stdout
        with open(self.path("log"), "wb") as log:
            log.write(b"first ")
            log.flush()
            self.check(0, "bnk2opl", "demo.bnk", "/dev/fd/%d" % log.fileno(), "-q", "--no-clobber", pass_fds=[log.fileno()])
        self.assertEqual(self.read("log"), b"first " + expected)
        if os.path.isdir("/proc/self/cwd"):  # an ordinary file with an unusual name
            self.check(0, "bnk2opl", "demo.bnk", "/proc/self/cwd/log", "-q")
            self.assertEqual(self.read("log"), expected)

    @unittest.skipUnless(os.path.isdir("/dev/shm") and os.access("/dev/shm", os.W_OK), "needs /dev/shm")
    def test_ordinary_files_below_dev(self):
        with tempfile.TemporaryDirectory(dir="/dev/shm") as folder:
            output = os.path.join(folder, "out")
            for _ in range(2):  # the second one replaces the first one
                self.check(0, "bnk2opl", "demo.bnk", output, "-q")
                self.assertEqual(os.path.getsize(output), 9 * 28)
            self.assertIn(b"exists already", self.check(1, "bnk2opl", "demo.bnk", output, "-q", "--no-clobber").stderr)

    @unittest.skipUnless(POSIX, "needs signals and pipes")
    def test_nothing_is_left_after_an_interruption(self):
        self.write("big.bin", self.read("demo.bin")[:64] * 128)
        self.write("out.opm", b"old")
        os.mkfifo(self.path("pipe"))
        before = sorted(os.listdir(self.folder))
        for number in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            # Nobody reads the pipe, so the program waits after it has written the other file.
            waiting = subprocess.Popen([command("opndumper"), "big.bin", "-q", "--opm", "out.opm", "--fmmidi", "pipe"], cwd=self.folder)
            for _ in range(2000):
                if sorted(os.listdir(self.folder)) != before:
                    break
                time.sleep(0.01)
            self.assertNotEqual(sorted(os.listdir(self.folder)), before)
            waiting.send_signal(number)
            self.assertEqual(waiting.wait(timeout=20), -number)
            self.assertEqual(sorted(os.listdir(self.folder)), before)
        # The reader of the list goes away.
        with subprocess.Popen([command("opndumper"), "big.bin", "-q", "--opm", "out.opm", "--list"], cwd=self.folder, stdout=subprocess.PIPE) as closed:
            closed.stdout.close()
            self.assertNotEqual(closed.wait(timeout=20), 0)
        self.assertEqual(sorted(os.listdir(self.folder)), before)
        self.assertEqual(self.read("out.opm"), b"old")

    @unittest.skipUnless(sys.platform.startswith("linux"), "needs a limit for the memory")
    def test_memory_for_tables(self):
        import resource

        def limit():
            resource.setrlimit(resource.RLIMIT_AS, (100 << 20, 100 << 20))
        if self.run_tool("fmdemo", "csv", "-", preexec_fn=limit).returncode != 0:
            self.skipTest("a program with a sanitizer needs more")
        self.write("lines.csv", self.read("demo.csv") + b"a\n" * (2 << 20))
        self.write("fields.csv", self.read("demo.csv") + b"," * (4 << 20) + b"a")
        for name in ("lines.csv", "fields.csv"):
            result = self.check(0, "csvtowjini", name, "--skip-bad", preexec_fn=limit)
            self.assertEqual(result.stdout, self.check(0, "csvtowjini", "demo.csv").stdout)

    @unittest.skipUnless(POSIX, "other systems have shorter limits")
    def test_long_paths(self):
        deep = os.path.join(*(["d" * 98] * 10))
        os.makedirs(self.path(deep))
        name = "b" * 240 + ".bnk"
        shutil.copy(self.path("demo.bnk"), self.path(deep, name))
        source = self.path(deep, name)
        self.assertGreater(len(source), 1000)
        self.check(0, "bnk2sbi", source, "-q")
        self.assertEqual(len(os.listdir(self.path(deep))), 10)
        self.check(0, "bnk2mml", source, self.path(deep, "c" * 255), "-q")
        self.assertIn(b"the name is too long", self.check(1, "bnk2mml", source, self.path(deep, "c" * 256), "-q").stderr)
        self.assertFalse([name for name in os.listdir(self.path(deep)) if name.startswith(".")])

    @unittest.skipUnless(POSIX, "names are bytes only there")
    def test_a_name_that_is_no_utf8(self):
        name = self.path("").encode() + b"\xff\n.bnk"
        shutil.copy(self.path("demo.bnk"), name)
        result = self.check(0, "bnk2mml", name, "-", "-m", "-q")
        self.assertTrue(result.stdout.startswith(b"#TITLE-E Patches from __.bnk\n#EX-OPL2"))
        self.check(0, "bnk2sbi", name, "-s0")
        self.assertTrue(os.path.exists(name + b"_0.sbi"))

    def test_language_settings_have_no_effect(self):
        for language in ("C", "C.UTF-8", "de_DE.UTF-8", "tr_TR.UTF-8"):
            environment = {**os.environ, "LC_ALL": language, "LANG": language}
            for arguments in (("bnk2mml", "demo.bnk", "-", "5"), ("csvtowjini", "demo.csv"), ("opndumper", "demo.bin", "--list")):
                self.assertEqual(self.check(0, *arguments, env=environment).stdout, self.check(0, *arguments).stdout)

    def test_the_c_header_can_be_compiled(self):
        self.check(0, "ibk2opl", "demo.ibk", "demo.h", "-header", "-q")
        self.check(0, "ibk2opl", "demo.ibk", "demo.op3", "-q")
        self.write("main.c", b"""#include <stdio.h>
typedef unsigned char BYTE;
#define BCODE
typedef struct { BYTE bytes[28]; } patchStruct;
#include "demo.h"
int main(void) {
    size_t i, k;
    if (sizeof glpPatch != 128 * 28) return 1;
    for (i = 0; i < 128; ++i) printf("%d %d\\n", gbPercMap[i][0], gbPercMap[i][1]);
    for (i = 0; i < 128; ++i) for (k = 0; k < 28; ++k) printf("%02x", glpPatch[i].bytes[k]);
    return 0;
}
""")
        compilers = []
        if COMPILER and "cl" not in os.path.basename(COMPILER).lower().split("."):
            compilers.append([COMPILER, "-x", "c++", "-std=c++17"])
        compiler = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if compiler:
            compilers.append([compiler, "-x", "c", "-std=c99"])
        if not compilers:
            self.skipTest("no compiler")
        for compiler in compilers:
            subprocess.run([*compiler, "-Wall", "-Wextra", "-Wno-missing-braces", "-Werror", "main.c", "-o", "main"], cwd=self.folder, check=True)
            lines = subprocess.run([self.path("main")], stdout=subprocess.PIPE, check=True).stdout.decode().split("\n")
            notes = {7: 36, 8: 60, 9: 72}
            self.assertEqual(lines[:128], ["%d %d" % (i, notes.get(i, 0)) for i in range(128)])
            self.assertEqual(lines[128], self.read("demo.op3").hex())

    def test_the_patch_list_is_an_ini_file(self):
        parser = configparser.ConfigParser(interpolation=None, delimiters=("=",))
        parser.optionxform = str
        parser.read_string(self.check(0, "csvtowjini", "demo.csv").stdout.decode())
        listed = [value for key, value in parser["List of Patch Sets"].items() if key.startswith("Set")]
        self.assertEqual(len(listed), int(parser["List of Patch Sets"]["NumSets"]))
        for name in listed:
            for key, value in parser[name].items():
                if key.startswith("Bank"):
                    self.assertEqual(parser[value]["Type"], "Patches")

    @unittest.skipUnless(POSIX, "the examples are for a shell")
    def test_examples_in_the_readme(self):
        with open(os.path.join(SOURCE, "README.md"), encoding="utf-8") as file:
            blocks = re.findall(r"```console\n(.*?)```", file.read(), re.S)
        self.assertGreater(len(blocks), 5)
        folder = self.path("readme")
        os.mkdir(folder)
        environment = {**os.environ, "PATH": PROGRAMS + os.pathsep + os.environ.get("PATH", ""), "LC_ALL": "C"}
        for block in blocks:
            for part in re.split(r"^\$ ", block, flags=re.M)[1:]:
                line, _, expected = part.partition("\n")
                result = subprocess.run(["sh", "-c", line], cwd=folder, env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60, check=False)
                self.assertEqual(result.stdout.decode(), expected, shlex.quote(line))


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1])
