"""When a stored program may be used, and what happens to the files of the cache."""

import hashlib
import os
import random
import shutil
import subprocess
import threading
import time
import unittest

from harness import COMPILER, CXX, SHOW, CommandTest, finish, needs, not_with_tcc, main


def returns(value):
    return "int main(void) { return %s; }\n" % value


class Rule(CommandTest):
    """Run, change something, run again: the second run has to show the change."""

    def expect(self, status, *words, compiled=None, **more):
        before = self.compilations()
        self.check(self.c(*words, **more), "", status)
        if compiled is not None:
            self.assertEqual(self.compilations() - before, compiled)

    def unchanged(self, status, *words, **more):
        self.expect(status, *words, compiled=0, **more)

    def rewrite(self, name, text):
        """Another content with the same size and the same time stamp."""
        path = self.path(name)
        old = os.stat(path)
        self.assertEqual(old.st_size, len(text))
        self.write(name, text)
        os.utime(path, ns=(old.st_atime_ns, old.st_mtime_ns))
        self.assertEqual(os.stat(path).st_mtime_ns, old.st_mtime_ns)

    def test_source(self):
        self.write("a.c", returns(1))
        self.expect(1, "a.c", compiled=1)
        for _ in range(3):
            self.unchanged(1, "a.c")
        os.utime(self.path("a.c"))
        self.unchanged(1, "a.c")
        self.rewrite("a.c", returns(2))
        self.expect(2, "a.c", compiled=1)
        self.unchanged(2, "a.c")

    def test_second_source(self):
        self.write("a.c", "int b(void);\n" + returns("b()"))
        self.write("b.c", "int b(void) { return 1; }\n")
        self.expect(1, "a.c b.c", compiled=2)
        self.unchanged(1, "a.c b.c")
        self.rewrite("b.c", "int b(void) { return 2; }\n")
        self.expect(2, "a.c b.c")

    def test_headers(self):
        ways = [("near.h", '"near.h"', "", {}), ("sub/deep.h", '"sub/deep.h"', "", {}),
                ("inc/i.h", "<i.h>", " -I inc", {}), ("inc/i.h", "<i.h>", " -isystem inc", {}),
                ("inc/i.h", "<i.h>", "", {"CPATH": "inc"}), ("inc/i.h", "<i.h>", "", {"C_INCLUDE_PATH": "inc"}),
                ("force.h", None, " -include force.h", {})]
        if COMPILER != "tcc":
            ways.append(("inc/i.h", '"i.h"', " -iquote inc", {}))
        for name, include, options, env in ways:
            with self.subTest(name=name, options=options, env=env):
                self.write(name, '#include "%s.inner"\n' % os.path.basename(name))
                self.write(name + ".inner", "#define N 1\n")
                self.write("a.c", ("#include %s\n" % include if include else "") + returns("N"))
                self.expect(1, "a.c" + options, env=env)
                self.unchanged(1, "a.c" + options, env=env)
                self.rewrite(name + ".inner", "#define N 2\n")
                self.expect(2, "a.c" + options, env=env)
                self.write(name, "#define N 3\n")
                self.expect(3, "a.c" + options, env=env)
                self.unchanged(3, "a.c" + options, env=env)

    def test_odd_names_of_headers(self):
        """The compiler lists the files it has read, and each one has its own way to write such names."""
        names = ["a b#c$d'e.h", "sub dir:1/x%y=*,;\\z.h" if COMPILER == "gcc" else "sub dir:1/x%y=*,;z.h", "\u00fc.h"]
        for number, name in enumerate(names):
            self.write(name, "#define N%d 1\n" % number)
        self.write("a.c", "".join('#include "%s"\n' % name for name in names) + returns("N0 + 10 * N1 + 100 * N2"))
        self.expect(111, "a.c")
        self.unchanged(111, "a.c")
        wanted = 111
        for number, name in enumerate(names):
            self.rewrite(name, "#define N%d 2\n" % number)
            wanted += 10 ** number
            self.expect(wanted, "a.c")

    @unittest.skipIf(COMPILER == "gcc", "it writes all names exactly")
    def test_names_that_the_compiler_does_not_list_exactly(self):
        """The list names a file that exists, but is another one."""
        first, second = ("in\\side", "in/side") if COMPILER == "clang" else ("two\nlines", "lines")
        self.write("a.c", "#include <x.h>\n" + returns("N"))
        for directory in (first, second):
            self.write(directory + "/x.h", "#define N 1\n")
        self.write("two", "")
        self.expect(1, "a.c -I '%s'" % first)
        self.rewrite(first + "/x.h", "#define N 2\n")
        self.expect(2, "a.c -I '%s'" % first)

    def test_new_header_in_front(self):
        self.write("src/a.c", '#include "x.h"\n' + returns("N"))
        self.write("two/x.h", "#define N 2\n")
        self.write("one/other.h", "\n")
        self.expect(2, "src/a.c -I one -I two")
        self.unchanged(2, "src/a.c -I one -I two")
        self.write("one/x.h", "#define N 1\n")
        self.expect(1, "src/a.c -I one -I two")
        self.write("src/x.h", "#define N 0\n")
        self.expect(0, "src/a.c -I one -I two")
        os.remove(self.path("src/x.h"))
        self.expect(1, "src/a.c -I one -I two")
        if COMPILER != "tcc":
            for options in ("-idirafter three -idirafter two", "--include-directory three --include-directory=two"):
                self.expect(2, "src/a.c " + options)
                self.write("three/x.h", "#define N 3\n")
                self.expect(3, "src/a.c " + options)
                os.remove(self.path("three/x.h"))

    @not_with_tcc("it does not go on if such a name is a directory")
    def test_directory_with_the_name_of_a_header(self):
        self.write("a.c", "#include <x.h>\n" + returns("N"))
        self.write("inc/x.h", "#define N 1\n")
        os.makedirs(self.path("first/x.h"))
        self.expect(1, "a.c -I first -I inc")
        self.unchanged(1, "a.c -I first -I inc")
        os.rmdir(self.path("first/x.h"))
        self.unchanged(1, "a.c -I first -I inc")
        self.write("first/x.h", "#define N 2\n")
        self.expect(2, "a.c -I first -I inc")

    def test_new_header_instead_of_a_system_header(self):
        self.write("a.c", '#include "sys/param.h"\n#ifndef MINE\n#define MINE 1\n#endif\n' + returns("MINE"))
        self.expect(1, "a.c")
        os.mkdir(self.path("sys"))
        self.expect(1, "a.c")
        self.write("sys/param.h", "#define MINE 2\n")
        self.expect(2, "a.c")

    @not_with_tcc("it does not know __has_include")
    def test_question_for_a_header(self):
        self.write("a.c", '#if __has_include("maybe.h") || __has_include(<may/be.h>)\n' + returns(1) + "#else\n" + returns(0) + "#endif\n")
        self.expect(0, "a.c -I inc")
        self.unchanged(0, "a.c -I inc")
        self.write("maybe.h", "")
        self.expect(1, "a.c -I inc")
        self.unchanged(1, "a.c -I inc")
        os.remove(self.path("maybe.h"))
        self.expect(0, "a.c -I inc")
        self.write("inc/may/be.h", "")
        self.expect(1, "a.c -I inc")
        self.write("b.c", '#define NAME "maybe.h"\n#if __has_include(NAME)\n' + returns(1) + "#else\n" + returns(0) + "#endif\n")
        self.expect(0, "b.c", compiled=1)
        self.expect(0, "b.c", compiled=1)
        self.write("maybe.h", "")
        self.expect(1, "b.c", compiled=1)

    @needs(CXX)
    def test_question_in_a_system_header(self):
        """The C++ library asks for a header of another package."""
        self.write("a.cc", "#include <cstddef>\nint main() {\n#ifndef _GLIBCXX_USE_TBB_PAR_BACKEND\nreturn 3;\n"
                           "#elif _GLIBCXX_USE_TBB_PAR_BACKEND\nreturn 2;\n#endif\nreturn 1; }\n")
        if self.c("a.cc -std=c++17 -I inc").returncode != 1:
            self.skipTest("the C++ library does not ask, or the package is installed")
        self.unchanged(1, "a.cc -std=c++17 -I inc")
        self.write("inc/tbb/tbb.h", "")
        self.expect(2, "a.cc -std=c++17 -I inc")

    @needs("ar")
    @not_with_tcc("it cannot read such an archive")
    def test_thin_archive(self):
        """It contains only the names of its object files, and those can change."""
        self.write("a.c", "int part(void);\n" + returns("part()"))
        for value in (1, 2):
            self.write("part.c", "int part(void) { return %d; }\n" % value)
            subprocess.run([COMPILER, "-c", "part.c", "-o", "part.o"], cwd=self.work, check=True)
            if value == 1:
                made = subprocess.run(["ar", "rcsT", "libpart.a", "part.o"], cwd=self.work, stderr=subprocess.DEVNULL)
                if made.returncode != 0:
                    self.skipTest("this ar makes no thin archives")
            self.expect(value, "a.c libpart.a")

    @needs("ar")
    def test_objects_and_libraries(self):
        def library(directory, value):
            os.makedirs(self.path(directory), exist_ok=True)
            self.write("part.c", "int part(void) { return %d; }\n" % value)
            subprocess.run([COMPILER, "-c", "part.c", "-o", "part.o"], cwd=self.work, check=True)
            subprocess.run(["ar", "rcsD", directory + "/libpart.a", "part.o"], cwd=self.work, check=True)

        self.write("a.c", "int part(void);\n" + returns("part()"))
        library("libs", 1)
        os.mkdir(self.path("first"))
        ways = ("a.c part.o", "a.c libs/libpart.a", "a.c -Llibs -lpart", "a.c -L first -L libs -l part")
        for way in ways:
            self.expect(1, way)
            self.unchanged(1, way)
        library("libs", 2)
        for way in ways:
            self.expect(2, way)
            self.unchanged(2, way)
        library("first", 3)
        self.expect(3, ways[-1])
        self.expect(3, "a.c -lpart", env={"LIBRARY_PATH": "first"})
        library("first", 4)
        self.expect(4, "a.c -lpart", env={"LIBRARY_PATH": "first"})

    def test_options(self):
        self.write("a.c", "#ifndef N\n#define N 9\n#endif\n" + returns("N"))
        self.expect(9, "a.c")
        self.expect(1, "a.c -DN=1")
        self.expect(2, "a.c -DN=1 -UN -DN=2")
        self.expect(1, "a.c -DN=2 -UN -DN=1")
        self.unchanged(1, "a.c -DN=1")
        for name in ("CFLAGS", "CPPFLAGS"):
            self.expect(5, "a.c", env={name: "-DN=5"})
            self.expect(6, "a.c", env={name: "-DN=6"})
        self.unchanged(9, "a.c")

    @not_with_tcc("it has no option of this kind")
    def test_file_named_in_an_option(self):
        self.write("a.c", "extern char edge[];\nint main(void) { return (int)(unsigned long)edge; }\n")
        self.write("link options", "--defsym=edge=3")
        words = "a.c -fno-pie -no-pie '-Wl,@link options'"
        self.expect(3, words)
        self.unchanged(3, words)
        self.rewrite("link options", "--defsym=edge=4")
        self.expect(4, words)

    def test_options_behind_the_compiler(self):
        """CC may contain options, too."""
        self.write("a.c", "#include <x.h>\n" + returns("N"))
        self.write("inc/x.h", "#ifndef N\n#define N 1\n#endif\n")
        os.mkdir(self.path("first"))
        env = {"CC": self.env["CC"] + " -I first -Iinc"}
        self.expect(1, "a.c", env=env)
        self.unchanged(1, "a.c", env=env)
        self.write("first/x.h", "#define N 2\n")
        self.expect(2, "a.c", env=env)
        self.write("options", "-DN=3 -Iinc")
        env = {"CC": self.env["CC"] + " @options"}
        self.expect(3, "a.c", env=env)
        self.unchanged(3, "a.c", env=env)
        self.rewrite("options", "-DN=4 -Iinc")
        self.expect(4, "a.c", env=env)

    @not_with_tcc("it is its own assembler")
    def test_other_assembler(self):
        """The directories of -B and COMPILER_PATH are searched for the helpers of the compiler."""
        self.write("a.c", returns(1))
        options = "a.c -fno-integrated-as" if COMPILER == "clang" else "a.c"
        used = os.path.join(self.base, "used")
        for words, env in ((options + " -B tools", {}), (options, {"COMPILER_PATH": "tools"})):
            os.makedirs(self.path("tools"))
            self.expect(1, words, env=env)
            self.unchanged(1, words, env=env)
            for version in ("one", "two"):
                self.write("tools/as", '#!/bin/sh\necho %s >> "%s"\nexec %s "$@"\n' % (version, used, shutil.which("as")), 0o755)
                self.expect(1, words, env=env)
                with open(used) as file:
                    self.assertEqual(set(file.read().split()), {version})
                os.remove(used)
                self.unchanged(1, words, env=env)
            shutil.rmtree(self.path("tools"))

    @unittest.skipIf(COMPILER != "clang", "only Clang has this option")
    def test_configuration_file(self):
        self.write("a.c", returns("N"))
        for words in ("a.c --config ./my.cfg", "a.c --config=./my.cfg"):
            self.write("my.cfg", "-DN=1\n")
            self.expect(1, words)
            self.unchanged(1, words)
            self.rewrite("my.cfg", "-DN=2\n")
            self.expect(2, words)

    @needs(CXX)
    def test_variables_for_cxx(self):
        self.write("a.cc", returns("N").replace("void", ""))
        self.expect(5, "a.cc", env={"CXXFLAGS": "-DN=5"})
        self.expect(6, "a.cc", env={"CXXFLAGS": "-DN=6"})
        self.unchanged(6, "a.cc", env={"CXXFLAGS": "-DN=6"})

    def test_compiler(self):
        self.write("a.c", returns("N"))
        def compiler(name, value):
            path = self.write(name, '#!/bin/sh\nexec "%s" -DN=%d "$@"\n' % (self.env["CC"], value), 0o755)
            os.utime(path, (1000000000, 1000000000))
            return path
        one, two = compiler("one", 1), compiler("two", 2)
        self.expect(1, "a.c", env={"CC": one})
        self.expect(2, "a.c", env={"CC": two})
        self.unchanged(1, "a.c", env={"CC": one})
        # A new version under the same name, with the same size and time.
        compiler("one", 3)
        self.expect(3, "a.c", env={"CC": one})
        # The command behind a wrapper is noticed as well.
        wrapper = self.write("wrap", '#!/bin/sh\nexec "$@"\n', 0o755)
        self.expect(3, "a.c", env={"CC": "%s %s" % (wrapper, one)})
        compiler("one", 4)
        self.expect(4, "a.c", env={"CC": "%s %s" % (wrapper, one)})

    def test_same_files_in_different_directories(self):
        for directory, value in (("p", 1), ("q", 2)):
            self.write(directory + "/main.c", '#include "x.h"\n' + returns("N"))
            self.write(directory + "/x.h", "#define N %d\n" % value)
        for _ in range(2):
            self.expect(1, "main.c", cwd=self.path("p"))
            self.expect(2, "main.c", cwd=self.path("q"))
            self.expect(1, "p/main.c")
            self.expect(2, "q/main.c")
        self.assertEqual(self.compilations(), 4)

    def test_names(self):
        self.write("a.c", SHOW)
        for _ in range(2):
            self.check(self.c("a.c"), "[a.c]\n")
            self.check(self.c("./a.c"), "[./a.c]\n")
            self.check(self.c(self.path("a.c")), "[%s]\n" % self.path("a.c"))
        self.assertEqual(self.compilations(), 3)

    def test_compiler_that_tells_nothing(self):
        """Without a list of the files that were read there is no way to know, so every start compiles."""
        silent = self.write("silent", '#!/bin/sh\nfor word; do [ "$word" = -E ] && exit 1; done\nexec "%s" "$@"\n'
                            % self.env["CC"], 0o755)
        self.write("a.c", '#include "x.h"\n' + returns("N"))
        for value in (1, 2):
            self.write("x.h", "#define N %d\n" % value)
            for _ in range(2):
                self.expect(value, "a.c", compiled=1, env={"CC": silent})
        self.assertEqual(self.stored(), [])
        self.assert_clean()

    def compiler_with_a_change(self, commands):
        """During the first compilation, after the compiler has read everything, somebody runs these shell commands."""
        done = os.path.join(self.base, "done")
        if os.path.exists(done):
            os.remove(done)
        return {"CC": self.write("../bin/slow", '#!/bin/sh\n"%s" "$@"\nstatus=$?\ncase " $* " in *" -vv "*) ;; '
                                 '*" -c "*) [ -e "%s" ] || { : > "%s"; %s; };; esac\nexit $status\n'
                                 % (self.env["CC"], done, done, commands), 0o755)}

    def test_change_while_compiling(self):
        """The compiler has read the old text; the program must not be taken for one of the new text."""
        self.write("v1/x.h", "#define N 1\n")
        self.write("v2/x.h", "#define N 2\n")
        os.symlink("v1", self.path("link"))
        os.symlink("../v1", self.path("v2/middle"))
        os.symlink("v2/middle", self.path("long-link"))
        shutil.copytree(self.path("v1"), self.path("moved"))
        shutil.copytree(self.path("v2"), self.path("new"), symlinks=True)
        os.mkdir(self.path("empty"))
        cases = [("v1/x.h", "", "cp v2/x.h v1/x.h"),
                 ("link/x.h", "", "ln -sfn v2 link"),
                 ("long-link/x.h", "", "ln -sfn ../v2 v2/middle"),
                 ("moved/x.h", "", "mv moved old; mv new moved; : > moved/other"),
                 ("x.h", " -I empty -I inc", "cp v2/x.h empty")]
        self.write("inc/x.h", "#define N 1\n")
        for include, options, commands in cases:
            with self.subTest(commands):
                if include != "v1/x.h":
                    self.write("v1/x.h", "#define N 1\n")
                self.write("a.c", "#include <%s>\n" % include + returns("N"))
                env = self.compiler_with_a_change(commands)
                self.expect(1, "a.c -I ." + options, env=env)
                self.expect(2, "a.c -I ." + options, env=env)
                self.unchanged(2, "a.c -I ." + options, env=env)

    @not_with_tcc("it does not know __has_include")
    def test_removal_while_compiling(self):
        self.write("sub/maybe.h", "")
        self.write("a.c", '#if __has_include("sub/maybe.h")\n' + returns(1) + "#else\n" + returns(2) + "#endif\n")
        env = self.compiler_with_a_change("rm -r sub")
        self.expect(1, "a.c", env=env)
        self.expect(2, "a.c", env=env)
        self.unchanged(2, "a.c", env=env)

    def test_other_files_while_compiling(self):
        """New files next to those of the program are no reason to compile again."""
        self.write("sub/x.h", "#define N 1\n")
        self.write("a.c", '#include "sub/x.h"\n' + returns("N"))
        for name in ("a.c", self.path("a.c")):
            env = self.compiler_with_a_change("mkdir -p sub/more; : > sub/other")
            self.expect(1, name, env=env)
            self.unchanged(1, name, env=env)


class Files(CommandTest):
    def info(self, env=None):
        lines = self.check(self.c("--cache-info", env=env)).stdout.decode().splitlines()
        values = dict(line.split(":", 1) for line in lines)
        return {name: value.strip() for name, value in values.items()}

    def used(self, env=None):
        return int(self.info(env)["used"].split()[0])

    def test_info_and_clear(self):
        self.write("a.c", returns(1))
        self.write("b.c", returns(2))
        self.assertEqual((self.info()["programs"], self.used()), ("0", 0))
        place = self.info()["place"]
        self.check(self.c("--cache-clear"), "removed programs: 0\n")
        self.assertFalse(os.path.exists(self.cache))
        self.c("a.c")
        self.c("b.c")
        info = self.info()
        self.assertEqual((info["programs"], info["limit"]), ("2", "5120 KB"))
        self.assertTrue(place.startswith(self.cache + "/"))
        self.assertEqual(info["place"], place)
        self.assertGreater(self.used(), 0)
        self.assertEqual(os.stat(info["place"]).st_mode & 0o777, 0o700)
        self.assertIn(b"2", self.check(self.c("--cache-clear")).stdout)
        self.assertEqual((self.info()["programs"], self.stored()), ("0", []))
        self.check(self.c("a.c"), "", 1)

    def test_place(self):
        self.write("a.c", returns(1))
        home, other, own = (os.path.join(self.base, name) for name in ("home", "xdg", "tmp"))
        self.check(self.c("a.c", env={"C_CACHE_PATH": None}), "", 1)
        self.assertTrue(os.listdir(os.path.join(home, ".cache", "c")))
        self.check(self.c("a.c", env={"C_CACHE_PATH": None, "XDG_CACHE_HOME": other}), "", 1)
        self.assertTrue(os.listdir(os.path.join(other, "c")))
        self.assertEqual(os.listdir(own), [])

    def test_oldest_goes_first(self):
        for number in range(5):
            self.write("p%d.c" % number, returns(number))
        for number in range(3):
            self.check(self.c("p%d.c" % number), "", number)
        limit = {"C_CACHE_SIZE": str(self.used() * 7 // 6)}  # room for three, not for four
        self.assertEqual(self.compilations(), 3)
        self.check(self.c("p0.c", env=limit), "", 0)     # used again, so p1 is the oldest one now
        self.check(self.c("p3.c", env=limit), "", 3)
        self.assertLessEqual(self.used(), int(limit["C_CACHE_SIZE"]))
        self.assertEqual(self.compilations(), 4)
        for number in (0, 2, 3):
            self.check(self.c("p%d.c" % number, env=limit), "", number)
        self.assertEqual(self.compilations(), 4)
        self.check(self.c("p1.c", env=limit), "", 1)
        self.assertEqual(self.compilations(), 5)

    def test_limit(self):
        self.write("a.c", returns(1))
        for size in ("0", "1"):
            for _ in range(2):
                self.check(self.c("a.c", env={"C_CACHE_SIZE": size}), "", 1)
            self.assertEqual(self.stored(), [])
        self.assertEqual(self.compilations(), 4)
        self.assert_clean()
        for size in ("abc", "-5", "1.5", "10MB", " ", "+3"):
            result = self.c("a.c", env={"C_CACHE_SIZE": size})
            self.assertEqual((result.returncode, result.stdout), (1, b""))
            self.assertIn(b"C_CACHE_SIZE", result.stderr)
            self.assertIn(size.encode(), result.stderr)
        self.assertEqual(self.info({"C_CACHE_SIZE": "0100"})["limit"], "100 KB")
        self.check(self.c("a.c", env={"C_CACHE_SIZE": "9" * 60}), "", 1)
        self.assertGreater(int(self.info({"C_CACHE_SIZE": "9" * 60})["limit"].split()[0]), 10 ** 15)
        self.assertEqual(self.compilations(), 5)

    def test_foreign_files(self):
        """The cache in a directory with other content, for example a home directory."""
        home = os.path.join(self.base, "home")
        key = "0123456789abcdef0123456789abcdef01234567"
        for name in ("notes.txt", "sub/deep/file", ".profile", key, key + ".rec", key + "-abcdef/prog"):
            path = os.path.join(home, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w") as file:
                file.write(name * 1000)
            os.utime(path, (1000000000, 1000000000))
        os.chmod(os.path.join(home, "sub"), 0o751)
        os.chmod(home, 0o755)

        def picture():
            found = {}
            for directory, names, files in os.walk(home):
                names[:] = [name for name in names if not name.startswith("programs-v1-")]
                for name in names + files:
                    path = os.path.join(directory, name)
                    status = os.stat(path)
                    content = ""
                    if name in files:
                        with open(path, "rb") as file:
                            content = hashlib.sha256(file.read()).hexdigest()
                    found[path] = (oct(status.st_mode), status.st_mtime_ns if name in files else 0, content)
            return found, oct(os.stat(home).st_mode)

        before = picture()
        for number in range(3):
            self.write("p.c", returns(number))
            self.check(self.c("p.c", env={"C_CACHE_PATH": home, "C_CACHE_SIZE": "30"}), "", number)
        self.check(self.c("--cache-clear", env={"C_CACHE_PATH": home}))
        self.assertEqual(picture(), before)

        # And foreign files within the directory of the cache itself.
        place = self.info({"C_CACHE_PATH": home})["place"]
        with open(os.path.join(place, "mine.txt"), "w") as file:
            file.write("mine")
        self.check(self.c("p.c", env={"C_CACHE_PATH": home, "C_CACHE_SIZE": "1"}), "", 2)
        self.check(self.c("--cache-clear", env={"C_CACHE_PATH": home}))
        self.assertTrue(os.path.exists(os.path.join(place, "mine.txt")))

    @staticmethod
    def overwrite(path, content):
        with open(path, "r+b") as file:
            file.write(content)

    def test_damage(self):
        self.write("a.c", returns(3))
        self.check(self.c("a.c"), "", 3)
        directory, = self.stored()
        program = os.path.join(directory, "a.c")
        record, = [os.path.join(self.info()["place"], name) for name in os.listdir(self.info()["place"])
                   if name.endswith(".rec")]
        damages = {
            "empty program": lambda: os.truncate(program, 0),
            "shorter program": lambda: os.truncate(program, 1000),
            "broken program": lambda: self.overwrite(program, b"\0" * 100),
            "other program": lambda: self.overwrite(program, b"#!/bin/sh\nexit 9\n"),
            "no program": lambda: os.remove(program),
            "no permission": lambda: os.chmod(program, 0o600),
            "empty record": lambda: os.truncate(record, 0),
            "shorter record": lambda: os.truncate(record, os.path.getsize(record) - 40),
            "other record": lambda: self.overwrite(record, b"99999999999999999999:\n" * 9),
        }
        for name, damage in damages.items():
            with self.subTest(name):
                directory, = self.stored()
                program = os.path.join(directory, "a.c")
                damage()
                self.check(self.c("a.c"), "", 3)
                count = self.compilations()
                self.check(self.c("a.c"), "", 3)
                self.assertEqual(self.compilations(), count)
                self.assertEqual(len(self.stored()), 1)

    def test_program_in_use_stays(self):
        self.write("wait.c", '#include <stdio.h>\n#include <unistd.h>\nint main(void) { puts("x"); fflush(stdout); '
                             "char c; while (read(0, &c, 1) == 1); return 5; }\n")
        self.write("a.c", returns(1))
        ours, theirs = os.pipe()
        process = self.start("wait.c", stdin=ours)
        self.addCleanup(finish, process)
        os.close(ours)
        self.assertEqual(process.stdout.readline(), b"x\n")
        self.check(self.c("a.c", env={"C_CACHE_SIZE": "30"}), "", 1)
        names = [os.listdir(directory) for directory in self.stored()]
        self.assertIn(["wait.c"], names)
        os.close(theirs)
        self.assertEqual(process.wait(timeout=10), 5)

    def test_remains_are_removed(self):
        self.write("a.c", returns(1))
        self.check(self.c("a.c"), "", 1)
        place = self.info()["place"]
        key = "f" * 40
        os.mkdir(os.path.join(place, key + "-abcdef"))
        with open(os.path.join(place, key + "-abcdef", "half"), "w") as file:
            file.write("x" * 5000)
        with open(os.path.join(place, key + ".uvwxyz"), "w") as file:
            file.write("x")
        old = os.path.join(self.tmp, "c-%d-build.abcdef" % os.geteuid())
        os.mkdir(old)
        with open(os.path.join(old, "lock"), "w") as file:
            file.write("")
        self.write("b.c", returns(2))
        self.check(self.c("b.c"), "", 2)
        self.assertFalse([name for name in os.listdir(place) if name.startswith(key)])
        self.assert_clean()


class Together(CommandTest):
    def test_first_calls(self):
        self.write("a.c", SHOW)
        processes = [self.start("a.c", str(number)) for number in range(20)]
        for number, process in enumerate(processes):
            output, errors = process.communicate(timeout=60)
            self.assertEqual((process.returncode, output, errors), (1, b"[a.c][%d]\n" % number, b""))
        self.check(self.c("a.c"), "[a.c]\n")
        count = self.compilations()
        self.check(self.c("a.c"), "[a.c]\n")
        self.assertEqual(self.compilations(), count)
        self.assert_clean()

    def test_with_cleaning(self):
        for number in range(6):
            self.write("p%d.c" % number, returns(number))
        failures = []
        limit = {"C_CACHE_SIZE": "60"}

        def work(seed):
            order = random.Random(seed)
            for _ in range(10):
                if order.random() < 0.1:
                    result, wanted = self.c("--cache-clear"), 0
                else:
                    wanted = order.randrange(6)
                    result = self.c("p%d.c" % wanted, env=limit)
                if result.returncode != wanted or result.stderr:
                    failures.append((wanted, result.returncode, result.stderr))

        threads = [threading.Thread(target=work, args=(seed,)) for seed in range(5)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        self.assertEqual(failures, [])
        self.assert_clean()

    def test_killed_calls(self):
        self.write("a.c", '#include <stdio.h>\nint main(void) { puts("whole"); return 0; }\n')
        order = random.Random(4)
        for _ in range(12):
            process = self.start("--rebuild", "a.c", start_new_session=True)
            time.sleep(order.random() * 0.25)
            if process.poll() is None:
                process.kill()
            process.communicate()
            self.check(self.c("a.c"), "whole\n")
        deadline = time.time() + 20
        while self.processes_with(self.base) and time.time() < deadline:  # compilers whose c was killed
            time.sleep(0.05)
        for name in os.listdir(self.tmp):  # what was killed in its first moment is only removed after a minute
            os.utime(os.path.join(self.tmp, name), (time.time() - 100,) * 2)
        self.write("b.c", returns(2))
        self.check(self.c("b.c"), "", 2)
        self.assert_clean()
        self.assertEqual(len(self.stored()), 2)


if __name__ == "__main__":
    main()
