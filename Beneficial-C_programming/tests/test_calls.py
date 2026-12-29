"""Command line, scripts, compilation, messages: what the caller sees."""

import os
import pty
import re
import select
import subprocess
import unittest

from harness import COMPILER, CXX, ROOT, SHOW, CommandTest, needs, not_with_tcc, main

# TCC does not know __has_include.
HAS_INCLUDE = "#if %s\n" % ("1" if COMPILER == "tcc" else '__has_include("own.h") && !__has_include("none.h")')

BAD = """#include <stdio.h>

int main(void) {
    int x = 1 + ;
    return x;
}
"""


class Calls(CommandTest):
    def test_arguments(self):
        self.write("a.c", SHOW)
        self.check(self.c("a.c", "x", "y z", ""), "[a.c][x][y z][]\n", 3)
        self.check(self.c("./a.c", "1"), "[./a.c][1]\n", 1)
        self.check(self.c("a.c -O3", "1"), "[a.c][1]\n", 1)
        self.check(self.c("-O3 a.c", "1"), "[a.c][1]\n", 1)
        self.check(self.c("-Wall --", "a.c", "1", "2"), "[a.c][1][2]\n", 2)
        self.check(self.c("--", "a.c", "1"), "[a.c][1]\n", 1)
        self.check(self.c("a.c", "-h"), "[a.c][-h]\n", 1)
        self.check(self.c("a.c", "--"), "[a.c][--]\n", 1)
        odd = [b"-x", b"--", b"\xff\xfe", b"line\nbreak", b"*", b"$HOME", b"'"]
        self.check(self.c("a.c", *odd), b"[a.c]" + b"".join(b"[" + word + b"]" for word in odd) + b"\n", len(odd))

    def test_several_files(self):
        self.write("m1.c", '#include <stdio.h>\nint two(void);\n'
                           'int main(int n, char **v) { printf("%s %s %d\\n", v[0], v[1], two()); return n; }\n')
        self.write("m2.c", "int two(void) { return 2; }\n")
        self.check(self.c("m1.c m2.c", "q"), "m1.c q 2\n", 2)
        self.check(self.c("m*.c", "q"), "m1.c q 2\n", 2)
        self.check(self.c("m[12].c", "q"), "m1.c q 2\n", 2)
        self.check(self.c("m?.c", "q"), "m1.c q 2\n", 2)
        self.check(self.c("m2.c m1.c", "q"), "m2.c q 2\n", 2)
        self.check(self.c("m2.c --", "m1.c", "q"), "m1.c q 2\n", 2)

    def test_directory_of_the_caller(self):
        self.write("lib/a.c", '#include <stdio.h>\n#include <unistd.h>\nint main(int n, char **v)'
                              '{ char d[4096]; printf("%s %s\\n", v[0], getcwd(d, sizeof d)); return n - 1; }\n')
        self.check(self.c("lib/a.c"), "lib/a.c %s\n" % self.work)
        self.check(self.c(self.path("lib/a.c"), cwd="/"), "%s /\n" % self.path("lib/a.c"))

    def test_quotes(self):
        self.write("my prog.c", SHOW)
        self.write("util.c", "int unused_here;\n")
        self.check(self.c("my prog.c", "1"), "[my prog.c][1]\n", 1)
        self.check(self.c("'my prog.c' util.c"), "[my prog.c]\n")
        self.check(self.c('my\\ prog.c "util.c"'), "[my prog.c]\n")
        self.write("title.c", '#include <stdio.h>\nint main(void) { puts(TITLE); return 0; }\n')
        self.check(self.c("title.c -DTITLE='\"Two words\"'"), "Two words\n")
        self.write("my inc/head.h", '#define TITLE "from a header"\n')
        self.write("head.c", '#include <stdio.h>\n#include <head.h>\nint main(void) { puts(TITLE); return 0; }\n')
        self.check(self.c("head.c -I 'my inc'"), "from a header\n")
        self.check(self.c("head.c '-Imy inc'"), "from a header\n")

    def test_help_and_version(self):
        help_text = self.check(self.c("--help")).stdout
        self.assertEqual(self.check(self.c("-h")).stdout, help_text)
        for word in (b"#!/usr/bin/c", b"CC", b"CXX", b"CFLAGS", b"CXXFLAGS", b"CPPFLAGS", b"C_CACHE_SIZE",
                     b"C_CACHE_PATH", b"--check", b"--rebuild", b"--verbose", b"--cache-info", b"--cache-clear"):
            self.assertIn(word, help_text)
        nothing = self.c()
        self.assertEqual((nothing.returncode, nothing.stdout, nothing.stderr), (1, b"", help_text))
        with open(os.path.join(ROOT, "src", "version.h")) as file:
            version = re.search(r'C_VERSION "([0-9.]+)"', file.read()).group(1)
        self.check(self.c("--version"), "c %s\n" % version)

    def test_errors_of_c_itself(self):
        self.write("main.c", SHOW)
        self.write("head.h", "int x;\n")
        os.mkdir(self.path("src"))
        self.check_error(self.c("none.c"), "no such file: none.c")
        self.check_error(self.c("main.c none.c"), "no such file: none.c")
        self.check_error(self.c("src"), "src is a directory")
        self.check_error(self.c("main.c src"), "src is a directory")
        self.check_error(self.c('main.c -DX="a'), "unclosed quote")
        self.check_error(self.c("main.c $(touch hit).c"), "no such file: $(touch")
        self.assertFalse(os.path.exists(self.path("hit")))
        self.check_error(self.c("*.x"), "*.x")
        self.check_error(self.c("main.c -DX=a[3]"), "-DX=a[3]")
        self.check_error(self.c("-O3"), "no source file")
        self.check_error(self.c(""), "no source file")
        self.check_error(self.c("  "), "no source file")
        self.check_error(self.c("--"), "--")
        self.check_error(self.c("-Wall --"), "--")
        self.check_error(self.c("-Wall --", "none.c"), "no such file: none.c")
        self.check_error(self.c("-Wall --", "src"), "src is a directory")
        self.check_error(self.c("--unknown"), "--unknown")
        self.check_error(self.c("--verbose"), "--verbose")
        self.check_error(self.c("main.c -- main.c"), "--")
        self.check_error(self.c("main.c -I"), "-I")
        self.check_error(self.c("head.h"), "head.h", "header")
        self.check_error(self.c("main.c -"), "standard input")
        for option in ("-c", "-S", "-E", "-M", "-MM", "-MD", "-o", "-o x", "-ox", "-shared", "-fsyntax-only", "--compile", "--output x",
                       "--output=x", "--target-help"):
            self.check_error(self.c("main.c " + option), "option " + option.split()[0], "not possible")
        # Such a program would write its files where it was compiled, and that is gone.
        for option in ("--coverage", "-fprofile-arcs"):
            self.check_error(self.c("main.c " + option), option, "files would be lost")
            self.check_error(self.c("main.c", env={"CC": self.env["CC"] + " " + option}), option, "files would be lost")
        self.assertEqual(sorted(os.listdir(self.work)), ["head.h", "main.c", "src"])

    def test_errors_about_variables(self):
        self.write("a.c", SHOW)
        self.check_error(self.c("a.c", env={"CC": "nope"}), "CC", "nope")
        self.check_error(self.c("a.c", env={"CC": "nope -x"}), "CC", "nope -x")
        self.check_error(self.c("a.c", env={"CC": "'x"}), "CC", "unclosed quote")
        self.check_error(self.c("a.c", env={"CFLAGS": "-O'"}), "CFLAGS", "unclosed quote")
        self.check_error(self.c("a.c", env={"CPPFLAGS": "-c"}), "CPPFLAGS", "-c")
        self.check_error(self.c("a.c", env={"CFLAGS": "word"}), "CFLAGS", "word")
        empty = self.path("empty")
        os.mkdir(empty)
        self.check_error(self.c("a.c", env={"CC": None, "PATH": empty}), "cc", "build-essential")
        self.write("b.cpp", "int main() {}\n")
        self.check_error(self.c("b.cpp", env={"CC": None, "CXX": None, "PATH": empty}), "c++", "build-essential")
        self.check_error(self.c("b.cpp", env={"CXX": "nope"}), "CXX", "nope")

    @unittest.skipIf(os.geteuid() == 0, "root can read everything (see test_running.py for another user)")
    def test_unreadable(self):
        self.write("secret.c", SHOW, 0)
        self.check_error(self.c("secret.c"), "cannot read secret.c: permission denied")

    def test_exit_status(self):
        self.write("a.c", "#include <stdlib.h>\n#include <signal.h>\n"
                          "int main(int n, char **v) { if (n > 2) raise(atoi(v[2])); return atoi(v[1]); }\n")
        for value in (0, 1, 127, 128, 255, 300):
            self.check(self.c("a.c", str(value)), "", value % 256)
        for number in (6, 9, 11, 15):
            self.check(self.c("a.c", "0", str(number)), "", -number)

    def test_other_actions(self):
        self.write("a.c", SHOW)
        self.write("bad.c", BAD)
        self.check(self.c("--check", "a.c"), "")
        self.check(self.c("--check", "-Wall --", "a.c"), "")
        self.assertEqual(self.c("--check", "bad.c").returncode, 1)
        self.check_error(self.c("--check", "a.c", "more"), "more")
        count = self.compilations()
        self.check(self.c("a.c"), "[a.c]\n")
        self.assertEqual(self.compilations(), count)
        self.check(self.c("--rebuild", "a.c", "1"), "[a.c][1]\n", 1)
        self.assertEqual(self.compilations(), count + 1)
        told = self.c("--verbose", "a.c", "1")
        self.assertEqual((told.returncode, told.stdout), (1, b"[a.c][1]\n"))
        self.assertIn(b"up to date", told.stderr)
        told = self.c("--verbose", "--rebuild", "a.c")
        self.assertEqual(told.stdout, b"[a.c]\n")
        self.assertIn(b"-O2", told.stderr)
        self.assertIn(b"linking", told.stderr)
        self.write("b.c", SHOW)
        told = self.c("--check", "--verbose", "b.c")
        self.assertEqual((told.returncode, told.stdout), (0, b""))
        self.assertIn(b"c: stored: ", told.stderr)


class Scripts(CommandTest):
    def test_plain(self):
        path = self.script("tool.c", "", SHOW)
        self.check(self.c("1", "2 3", program=path), "[%s][1][2 3]\n" % path, 2)
        self.check(self.c("1", program="./tool.c"), "[./tool.c][1]\n", 1)
        self.check(self.c("tool.c", "1"), "[tool.c][1]\n", 1)

    def test_words(self):
        self.script("one.c", "two.c 'three four.c' -std=c99 -Wall -DRUN=5 -lm --",
                    '#include <math.h>\n#include <stdio.h>\nint two(void), three(void);\n'
                    'int main(int n, char **v) { printf("%s %d %.0f\\n", v[0], two() + three() + RUN, sqrt(n)); return 0; }\n')
        self.write("two.c", "int two(void) { return 2; }\n")
        self.write("three four.c", "int three(void) { return 3; }\n")
        self.check(self.c("a", "b", "c", program="./one.c"), "./one.c 10 2\n")

    def test_words_belong_to_the_directory_of_the_script(self):
        self.script("tool/one.c", "two.c -I inc -Lsub -include first.h ./part*.c --",
                    '#include <stdio.h>\n#include <value.h>\nint two(void), part(void);\n'
                    'int main(void) { printf("%d %d %d %d\\n", VALUE, FIRST, two(), part()); return 0; }\n')
        self.write("tool/two.c", "int two(void) { return 2; }\n")
        self.write("tool/part_a.c", "int part(void) { return 3; }\n")
        self.write("tool/inc/value.h", "#define VALUE 7\n")
        self.write("tool/first.h", "#define FIRST 1\n")
        for directory in (self.work, "/", self.path("tool")):
            relative = os.path.relpath(self.path("tool/one.c"), directory)
            relative = relative if "/" in relative else "./" + relative
            self.check(self.c(program=self.path("tool/one.c"), cwd=directory), "7 1 2 3\n")
            self.check(self.c(program=relative, cwd=directory), "7 1 2 3\n")
        os.mkdir(self.path("links"))
        os.symlink("../tool/one.c", self.path("links/run"))
        self.check(self.c(program="links/run"), "7 1 2 3\n")
        # Typed by hand, names are relative to the current directory.
        self.check_error(self.c("two.c --", "tool/one.c"), "no such file: two.c")

    def test_absolute_script_is_compiled_once_for_all_directories(self):
        self.script("tool/one.c", "two.c --", "int two(void);\nint main(void) { return two(); }\n")
        self.write("tool/two.c", "int two(void) { return 2; }\n")
        for directory in ("/", self.work, self.base):
            self.check(self.c(program=self.path("tool/one.c"), cwd=directory), "", 2)
        self.assertEqual(self.compilations(), 2)

    @needs("zsh")
    def test_alias_of_zsh(self):
        """The line of the README, for a file that is not executable."""
        with open(os.path.join(ROOT, "README.md")) as file:
            line, = re.findall(r"^alias -s .*", file.read(), re.M)
        self.write("../home/.zshrc", line + "\n")
        self.write("my file.c", SHOW)
        result = subprocess.run(["zsh", "-i"], input=b"./my\\ file.c 'x  y'\nexit 5\n", cwd=self.work, env=self.env,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
        self.assertEqual((result.returncode, result.stdout), (5, b"[./my file.c][x  y]\n"), result.stderr)

    def test_missing_separator(self):
        self.script("a.c", "-Wall", SHOW)
        self.check_error(self.c(program="./a.c"), "'--' is missing", "./a.c")
        self.script("b.c", "a.c", SHOW)
        self.check_error(self.c(program="./b.c"), "'--' is missing", "./b.c")
        self.script("c.c", "-DLONG=" + "x" * 400 + " --", SHOW)
        self.assertEqual(self.c(program="./c.c").returncode, 1)

    def test_words_in_separate_arguments(self):
        path = self.write("a.c", "#!/usr/bin/env -S c b.c '-DWORD=\"x y\"' --\n#include <stdio.h>\nint b(void);\n"
                                 "int main(int n, char **v) { printf(\"%s %d %s\\n\", WORD, b(), v[n - 1]); return 0; }\n", 0o755)
        self.write("b.c", "int b(void) { return 4; }\n")
        self.check(self.c("last", program=path), "x y 4 last\n")
        # As systems do it that split the line at blanks.
        self.write("d.c", "#!/usr/bin/c b.c -DN=3 --\nint b(void);\nint main(int n, char **v) { (void)v; return N + b() + n; }\n")
        self.check(self.c("b.c", "-DN=3", "--", "d.c", "x"), "", 9)
        # But these words are not those of the first line of d.c.
        self.write("e.c", SHOW)
        self.check(self.c("e.c", "--", "d.c"), "[e.c][--][d.c]\n", 2)

    def test_first_line_is_left_out(self):
        """With both kinds of line ends, with and without a mark for UTF-8, and with and without an end of the last line. All
        are sources of one program."""
        self.write("a.c", b"\xef\xbb\xbfint main(void) { return 3; }\n")
        self.check(self.c("a.c"), "", 3)
        text = '#include <stdio.h>\nvoid %s(void) { printf("%%s:%%d %%s\\n", __FILE__, __LINE__, __BASE_FILE__); }'
        names = []
        for start in (b"", b"\xef\xbb\xbf"):
            for end in (b"\n", b"\r\n"):
                for last in (b"", end, end * 5):
                    names.append("part%d" % len(names))
                    lines = [b"#!/usr/bin/c"] + (text % names[-1]).encode().split(b"\n")
                    self.write(names[-1] + ".c", start + end.join(lines) + last)
        self.write("plain.c", text % "plain")
        names.append("plain")
        self.write("main.c", "#!/usr/bin/c\nvoid %s(void);\nint main(void) { %s(); return __LINE__; }"
                   % ("(void), ".join(names), "(); ".join(names)))
        for directory in ("./", "") if COMPILER != "gcc" else ("./",):
            files = [directory + name + ".c" for name in names]
            result = self.c(" ".join([directory + "main.c"] + files))
            output = result.stdout
            if COMPILER == "tcc":  # with a mark for UTF-8 it names another file as __BASE_FILE__
                output = re.sub(rb"(?m)^(\S*part(?:[6-9]|1[01])\.c)(:\d+) .*", rb"\1\2 \1", output)
            self.assertEqual(output.decode(), "".join("%s:%d %s\n" % (file, 2 if "plain" in file else 3, file) for file in files))
            self.assertEqual((result.returncode, result.stderr), (3, b""))

    def test_every_source_may_have_a_first_line(self):
        self.write("a.c", "#!/x\nint b(void);\nint main(void) { return b(); }\n")
        self.write("b.c", "#!/y\nint b(void) { return __LINE__; }\n")
        self.check(self.c("a.c b.c"), "", 2)

    def test_without_extension(self):
        self.script("my tool", "", '#include "own.h"\nint main(void) { return OWN; }\n')
        self.write("own.h", "#define OWN 9\n")
        self.check(self.c(program="./my tool"), "", 9)
        self.script("odd.name", "", SHOW)
        self.check(self.c("1", program="./odd.name"), "[./odd.name][1]\n", 1)
        self.script("odd.words", "-Wall --", SHOW)
        self.check(self.c("1", program="./odd.words"), "[./odd.words][1]\n", 1)


class Compilation(CommandTest):
    @needs(CXX)
    def test_cxx(self):
        text = '#include <iostream>\nint main() { std::cout << "hello " << __cplusplus / 100 << std::endl; }\n'
        self.write("a.cpp", text)
        self.assertIn(b"hello 20", self.check(self.c("a.cpp")).stdout)
        self.script("tool.C", "", '#include <cstdio>\nint main() { std::puts("hello"); }\n')
        self.check(self.c(program="./tool.C"), "hello\n")
        small = "class A { public: int x; };\nint main() { A a; a.x = 3; return a.x; }\n"
        for extension in ("cc", "cp", "cxx", "c++", "CPP"):
            self.write("b." + extension, small)
            self.check(self.c("b." + extension), "", 3)
        # One C++ file makes C++ of all.
        self.write("m.c", "int other();\nint main() { return other() + (sizeof 'a' == 1); }\n")
        self.write("o.cc", "int other() { return 4; }\n")
        self.check(self.c("m.c o.cc"), "", 5)
        self.write("text.txt", small)
        self.check(self.c("-x c++ text.txt"), "", 3)
        self.check(self.c("-xc++ --", "text.txt"), "", 3)

    @unittest.skipIf(COMPILER != "gcc", "about the choice between commands, not about the compiler")
    @needs("g++")
    def test_cxx_with_a_c_compiler(self):
        only = self.path("only")
        os.mkdir(only)
        for tool in ("cc", "as", "ld", "collect2"):
            target = subprocess.run(["sh", "-c", "command -v " + ("gcc" if tool == "cc" else tool)],
                                    stdout=subprocess.PIPE).stdout.decode().strip()
            if target:
                os.symlink(target, os.path.join(only, tool))
        self.write("a.cpp", '#include <string>\nint main(int n, char **) { std::string s(n + 3, 120); return s.size(); }\n')
        self.check(self.c("a.cpp", env={"CC": None, "CXX": None, "PATH": only}), "", 4)

    def test_compiler_with_options(self):
        self.write("a.c", "int main(void) { return N; }\n")
        self.check(self.c("a.c", env={"CC": self.env["CC"] + " -DN=6"}), "", 6)
        odd = os.path.join(self.base, "my compiler")
        os.symlink(self.env["CC"], odd)
        self.check(self.c("a.c", env={"CC": "'%s' -DN=7" % odd}), "", 7)

    def test_order_of_options(self):
        self.write("a.c", "int main(void) { return N; }\n")
        variables = {"CPPFLAGS": "-DN=1"}
        self.check(self.c("a.c", env=variables), "", 1)
        variables["CFLAGS"] = "-UN -DN=2"
        self.check(self.c("a.c", env=variables), "", 2)
        self.check(self.c("a.c -UN -DN=3", env=variables), "", 3)
        self.check(self.c("a.c", env={"CFLAGS": "-DN=4", "CXXFLAGS": "-DN=5"}), "", 4)
        self.check(self.c("a.c", env={"CPPFLAGS": "'-DN=5' "}), "", 5)

    @needs(CXX)
    def test_variables_for_cxx(self):
        self.write("a.cc", "int main() { return N; }\n")
        self.check(self.c("a.cc", env={"CFLAGS": "-DN=4", "CXXFLAGS": "-DN=5"}), "", 5)
        self.check(self.c("a.cc", env={"CPPFLAGS": "-DN=6"}), "", 6)

    @not_with_tcc("it does not optimise")
    def test_optimisation(self):
        self.write("a.c", "int main(void) {\n#ifdef __OPTIMIZE__\nreturn 1;\n#endif\nreturn 0; }\n")
        self.check(self.c("a.c"), "", 1)
        self.check(self.c("a.c -O0 -g"), "", 0)
        self.check(self.c("a.c", env={"CFLAGS": "-O0"}), "", 0)

    def test_libraries(self):
        self.write("a.c", '#include <math.h>\n#include <stdio.h>\n#include <stdlib.h>\n'
                          'int main(int n, char **v) { (void)n; printf("%.4f\\n", sin(atof(v[1]))); return 0; }\n')
        self.check(self.c("a.c -lm", "1"), "0.8415\n")
        self.check(self.c("a.c -l m", "1"), "0.8415\n")
        self.check(self.c("-lm --", "a.c", "1"), "0.8415\n")

    @needs("ar")
    def test_order_of_libraries(self):
        self.write("main.c", "int first(void);\nint main(void) { return first(); }\n")
        self.write("first.c", "int second(void);\nint first(void) { return second() + 1; }\n")
        self.write("second.c", "int second(void) { return 2; }\n")
        os.mkdir(self.path("lib"))
        for name in ("first", "second"):
            subprocess.run([COMPILER, "-c", name + ".c", "-o", name + ".o"], cwd=self.work, check=True)
            subprocess.run(["ar", "rcs", "lib/lib%s.a" % name, name + ".o"], cwd=self.work, check=True)
        self.check(self.c("main.c -L lib -lfirst -lsecond"), "", 3)
        self.check(self.c("main.c -Llib -lfirst -lsecond"), "", 3)
        self.check(self.c("main.c lib/libfirst.a lib/libsecond.a"), "", 3)
        self.check(self.c("main.c first.o second.o"), "", 3)
        if COMPILER != "tcc":  # it reads archives again as often as needed
            self.assertEqual(self.c("main.c -L lib -lsecond -lfirst").returncode, 1)

    @not_with_tcc("it has no assembler for all instructions")
    def test_assembler(self):
        self.write("a.c", "int value(void);\nint main(void) { return value(); }\n")
        self.write("b.S", "#!/usr/bin/c\n#define GLOBAL .globl\nGLOBAL value\nvalue:\n"
                          "#if defined __x86_64__\nmovl $8, %eax\nret\n#elif defined __aarch64__\nmov w0, #8\nret\n#endif\n"
                          '.section .note.GNU-stack,"",%progbits\n')
        self.check(self.c("a.c b.S"), "", 8)

    def test_options_from_a_file(self):
        self.write("options", "-DA=1\n\"-DB=2\" 'b c.c'\n")
        self.write("a.c", "int b(void);\nint main(void) { return A + B + b(); }\n")
        self.write("b c.c", "int b(void) { return 4; }\n")
        self.check(self.c("a.c @options"), "", 7)
        self.write("options", "-DA=2 -DB=2 'b c.c'")
        self.check(self.c("a.c @options"), "", 8)
        self.write("options", "@options")
        self.check_error(self.c("a.c @options"), "options")
        self.check_error(self.c("a.c @none"), "none")

    def test_source_from_a_pipe(self):
        for value in (3, 4):
            text = b"#!/usr/bin/c\nint main(void) { return %d; }\n" % value
            self.check(self.c("/dev/stdin", input=text), "", value)
            result = subprocess.run(["bash", "-c", 'c <(echo "int main(void) { return %d; }")' % value],
                                    env=self.env, cwd=self.work)
            self.assertEqual(result.returncode, value)
        limited = self.c("/dev/zero")
        self.check_error(limited, "/dev/zero", "too large")

    def test_headers(self):
        self.write("src/a.c", '#include "own.h"\n#include "deep/other.h"\n#include "../common/up.h"\n' +
                              HAS_INCLUDE + 'int seen = 1;\n#else\nint seen = 0;\n#endif\n'
                              'int main(void) { return OWN + OTHER + UP + seen; }\n')
        self.write("src/own.h", "#define OWN 1\n")
        self.write("src/deep/other.h", '#include "near.h"\n#define OTHER NEAR\n')
        self.write("src/deep/near.h", "#define NEAR 2\n")
        self.write("common/up.h", "#define UP 4\n")
        self.check(self.c("src/a.c"), "", 8)
        self.check(self.c(self.path("src/a.c"), cwd="/"), "", 8)
        with open(self.path("src/a.c")) as file:
            text = file.read()
        self.script("src/b.c", "", text)
        self.check(self.c(program="src/b.c"), "", 8)
        self.check(self.c(program="./b.c", cwd=self.path("src")), "", 8)
        self.check(self.c("b.c", cwd=self.path("src")), "", 8)

    def test_own_header_with_the_name_of_a_system_header(self):
        for name in ("string.h", "search.h"):
            self.write("p/" + name, "#define MINE 5\n")
            self.write("p/a.c", '#include "%s"\n#include <stdio.h>\nint main(void) { return MINE; }\n' % name)
            self.check(self.c("p/a.c"), "", 5)
            self.script("p/b.c", "", '#include "%s"\n#include <stdio.h>\nint main(void) { return MINE; }\n' % name)
            self.check(self.c(program="p/b.c"), "", 5)
            self.check(self.c("b.c", cwd=self.path("p")), "", 5)

    def test_order_of_header_directories(self):
        """Headers near the other sources and in the current directory are found, but never instead of others."""
        for script in ("", "#!/usr/bin/c\n"):
            self.write("one/a.c", script + '#include "x.h"\n#include "y.h"\nint b(void);\nint main(void) { return X * 10 + Y + b(); }\n')
            self.write("two/b.c", script + '#include "x.h"\nint b(void) { return X * 100; }\n')
            self.write("y.h", "#define Y 3\n")
            self.write("one/x.h", "#define X 1\n")
            self.write("two/x.h", "#define X 2\n")
            self.check(self.c("one/a.c two/b.c"), "", 213)
            os.remove(self.path("two/x.h"))
            self.check(self.c("one/a.c two/b.c"), "", 113)
            os.remove(self.path("one/x.h"))
            self.write("x.h", "#define X 0\n")
            self.write("inc/x.h", "#define X 2\n")
            self.check(self.c("one/a.c two/b.c"), "", 3)
            self.check(self.c("one/a.c two/b.c -I inc"), "", 223)

    def test_a_directory_in_the_options_keeps_its_place(self):
        """Also if it is the current one or that of another source."""
        for script in ("", "#!/usr/bin/c\n"):
            self.write("a.c", script + "#include <x.h>\nint b(void);\nint main(void) { return X * 10 + b(); }\n")
            self.write("two/b.c", script + "#include <x.h>\nint b(void) { return X; }\n")
            for number, name in enumerate((".", "two", "inc"), 1):
                self.write(name + "/x.h", "#define X %d\n" % number)
            if not os.path.lexists(self.path("link")):
                os.symlink("two", self.path("link"))
            for options, status in (("-I two -I inc", 22), ("-I inc -I two", 33), ("-I. -Iinc", 11), ("-I ./two/ -I inc", 22),
                                    ("-I link -I inc", 22), ("-I inc", 33)):
                self.check(self.c("a.c two/b.c " + options), "", status)
            self.check(self.c("a.c two/b.c", env={"CPATH": "two:inc"}), "", 22)
            self.check(self.c("a.c two/b.c", env={"CPATH": ".:inc"}), "", 11)
            if COMPILER != "tcc":  # which ignores the empty part
                self.check(self.c("a.c two/b.c", env={"CPATH": ":inc"}), "", 11)

    def test_names_in_headers(self):
        self.write("name.h", "static const char *name(void) { return __FILE__; }\n")
        text = '#include <stdio.h>\n#include "name.h"\nint main(void) { puts(name()); puts(__FILE__); return 0; }\n'
        self.write("a.c", text)
        self.write("b", "#!/usr/bin/c\n" + text)
        subprocess.run([COMPILER, "a.c", "-o", "direct"], cwd=self.work, check=True)
        direct = subprocess.run(["./direct"], cwd=self.work, stdout=subprocess.PIPE).stdout
        self.check(self.c("a.c"), direct)
        self.check(self.c("b"), direct.replace(b"a.c", b"b"))
        os.remove(self.path("direct"))

    @not_with_tcc("it has no .incbin")
    def test_included_data(self):
        text = ('__asm__(".section .rodata\\n.globl blob\\nblob: .incbin \\"data.bin\\"\\n.byte 0\\n.previous\\n");\n'
                '#include <stdio.h>\nextern const char blob[];\nint main(void) { puts(blob); return 0; }\n')
        for first in ("", "#!/usr/bin/c\n"):
            self.write("a.c", first + text)
            self.write("data.bin", "some data")
            self.check(self.c("a.c -fno-pie -no-pie"), "some data\n")
            self.write("data.bin", "more data")
            self.check(self.c("a.c -fno-pie -no-pie"), "more data\n")

    def test_nothing_is_written_near_the_source(self):
        self.write("ro/a.c", '#!/usr/bin/c\n#include "x.h"\nint main(void) { return X; }\n', 0o444)
        self.write("ro/x.h", "#define X 6\n", 0o444)
        os.chmod(self.path("ro"), 0o555)
        self.check(self.c("ro/a.c"), "", 6)
        self.check(self.c("a.c", cwd=self.path("ro")), "", 6)
        self.assertEqual(sorted(os.listdir(self.path("ro"))), ["a.c", "x.h"])


class Messages(CommandTest):
    def test_names_and_lines(self):
        for first, name, line in (("", "bad.c", 4), ("#!/usr/bin/c\n", "bad.c", 5), ("#!/usr/bin/c\n", "dir/bad.c", 5)):
            self.write(name, first + BAD)
            for call in (name, "./" + name, self.path(name)):
                result = self.c(call)
                text = result.stderr.decode()
                self.assertEqual((result.returncode, result.stdout), (1, b""), text)
                place = r"^%s:%d:" % (re.escape(call), line if COMPILER != "tcc" else line + 1)
                self.assertRegex(text, re.compile(place, re.M))
                self.assertNotIn(self.tmp, text)
        if COMPILER != "tcc":
            self.assertIn(":5:17: error", text)
            self.assertIn("int x = 1 + ;", text)

    def test_assert(self):
        for first, line in (("", 3), ("#!/usr/bin/c\n", 4)):
            self.write("a.c", first + "#include <assert.h>\nint main(int n, char **v) { (void)v;\nassert(n > 5);\nreturn 0; }\n")
            result = self.c("./a.c")
            self.assertEqual(result.returncode, -6)
            self.assertIn(b"./a.c:%d: " % line, result.stderr)

    @not_with_tcc("it gives no such warning")
    def test_warnings(self):
        self.write("a.c", "#include <stdio.h>\nint main(void) { int unused; puts(\"out\"); return 0; }\n")
        result = self.c("a.c -Wall")
        self.assertEqual((result.returncode, result.stdout), (0, b"out\n"))
        self.assertIn(b"unused variable", result.stderr)
        self.check(self.c("a.c -Wall"), "out\n")
        again = self.c("--verbose", "a.c -Wall")
        self.assertEqual(again.stdout, b"out\n")
        self.assertIn(result.stderr, again.stderr)
        self.assertEqual(self.compilations(), 1)
        self.assertIn(result.stderr, self.c("--check", "a.c -Wall").stderr)

    def test_all_errors_at_once(self):
        self.write("a.c", BAD)
        self.write("b.c", BAD)
        text = self.c("a.c b.c").stderr
        self.assertIn(b"a.c:", text)
        self.assertIn(b"b.c:", text)

    def test_compiler_that_fails_without_a_word(self):
        self.write("a.c", SHOW)
        self.check_error(self.c("a.c", env={"CC": "false"}), "false ended with status 1 and did not say why")

    def test_linker_error(self):
        self.write("a.c", "void missing(void);\nint main(void) { missing(); return 0; }\n")
        result = self.c("a.c")
        self.assertEqual((result.returncode, result.stdout), (1, b""))
        self.assertIn(b"missing", result.stderr)
        self.assertEqual(result.stderr.count(b"undefined"), 1)
        self.assert_clean()

    @not_with_tcc("it has no colours")
    def test_colours_follow_the_terminal(self):
        self.write("bad.c", BAD)
        self.assertNotIn(b"\x1b[", self.c("bad.c").stderr)
        on_terminal = run_in_terminal(self, ["bad.c"], {"TERM": "xterm"})
        direct = run_in_terminal(self, ["-c", "bad.c", "-o", "/dev/null"], {"TERM": "xterm"}, program=self.env["CC"])
        self.assertIn(b"\x1b[", on_terminal)
        self.assertEqual(on_terminal, direct)
        self.assertNotIn(b"\x1b[", run_in_terminal(self, ["bad.c"], {"TERM": "dumb"}))
        # Stored warnings, too.
        self.write("a.c", "int main(void) { int unused; return 0; }\n")
        self.assertIn(b"\x1b[", run_in_terminal(self, ["a.c -Wall"], {"TERM": "xterm"}))
        self.assertIn(b"\x1b[", run_in_terminal(self, ["--verbose", "a.c -Wall"], {"TERM": "xterm"}))
        piped = self.c("--verbose", "a.c -Wall", env={"TERM": "xterm"}).stderr
        self.assertIn(b"up to date", piped)
        self.assertIn(b"unused variable", piped)
        self.assertNotIn(b"\x1b", piped)


def run_in_terminal(test, words, env, program=None, send=b""):
    ours, theirs = pty.openpty()
    process = subprocess.Popen([program or os.path.join(test.base, "bin", "c"), *words], cwd=test.work,
                               env=test.environment(env), stdin=theirs, stdout=theirs, stderr=theirs,
                               start_new_session=True)
    os.close(theirs)
    output = b""
    if send:
        os.write(ours, send)
    while select.select([ours], [], [], 30)[0]:
        try:
            piece = os.read(ours, 65536)
        except OSError:
            break
        if not piece:
            break
        output += piece
    process.wait(timeout=30)
    os.close(ours)
    return output


if __name__ == "__main__":
    main()
