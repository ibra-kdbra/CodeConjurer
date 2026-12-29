"""The example programs, started as a reader of the checkout would do it."""

import http.server
import json
import math
import os
import re
import shutil
import signal
import subprocess
import tempfile
import threading
import time
import unittest
import wave

from harness import COMPILER, CXX, PROGRAM, ROOT, CommandTest, finish, needs, main

EXAMPLES = os.path.join(ROOT, "examples")
LIBRARIES = {"commits.c": "-lcurl -ljansson", "cube.c": "-lglut -lGLU -lGL", "robot.c": "-lglut -lGLU -lGL -lm"}


def shared_directory():
    """For everything that is compiled only once for all tests of this file."""
    place = os.path.realpath(tempfile.mkdtemp(prefix="c-test-examples-"))
    unittest.addModuleCleanup(shutil.rmtree, place, ignore_errors=True)
    return place


class ExampleTest(CommandTest):
    """The tests share one checkout and one cache: they are about the examples, not about the compilation."""

    shared = None
    libraries = {}

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        if not ExampleTest.shared:
            ExampleTest.shared = shared_directory()
            shutil.copytree(EXAMPLES, cls.shared + "/checkout/examples")
            os.symlink(PROGRAM, cls.shared + "/checkout/c")

    def setUp(self):
        super().setUp()
        self.checkout = self.shared + "/checkout"
        self.env["C_CACHE_PATH"] = self.shared + "/cache"
        self.env["CC"] = shutil.which(COMPILER)  # the same name in every test
        if "CXX" in self.env:
            self.env["CXX"] = shutil.which(CXX)

    def example(self, name, *words, **more):
        return self.c(*words, program=os.path.join(self.checkout, "examples", name), **more)

    def need_libraries(self, name):
        """Skips the test if the libraries of this example are missing. Whatever else is wrong must not be hidden."""
        words = LIBRARIES[name]
        if words not in self.libraries:
            headers = {"commits.c": "#include <curl/curl.h>\n#include <jansson.h>\n"}.get(name, "#include <GL/freeglut.h>\n")
            self.write("probe.c", headers + "int main(void) { return 0; }\n")
            self.libraries[words] = self.c("--check", "probe.c " + words).returncode == 0
            os.remove(self.path("probe.c"))
        if not self.libraries[words]:
            self.skipTest("not installed: the libraries " + words)

    @staticmethod
    def typed(name):
        """The first argument for somebody who types the command instead of starting the file."""
        return "'%s' -Wall -Wextra %s" % (os.path.join(EXAMPLES, name), LIBRARIES.get(name, ""))


class Console(ExampleTest):
    def test_no_warnings(self):
        tried = 0
        for name in sorted(os.listdir(EXAMPLES)):
            if name.endswith(".sh") or (name.endswith(".cpp") and not CXX):
                continue
            with self.subTest(name=name):
                if name in LIBRARIES:
                    self.need_libraries(name)
                self.check(self.c("--check", self.typed(name)), "")
                tried += 1
        self.assertGreaterEqual(tried, 3)

    def test_greetings(self):
        self.check(self.example("greeting.c"), "Good day from C!\n")
        self.check(self.c(os.path.join(EXAMPLES, "greeting.c")), "Good day from C!\n")
        if CXX:
            self.check(self.example("greeting.cpp", cwd="/"), "Good day from C++!\n")

    def test_numbers(self):
        lines = self.check(self.example("numbers.c")).stdout.decode().splitlines()
        self.assertEqual(len(lines), 10)
        self.assertTrue(all(1 <= int(line) <= 100 for line in lines))
        values = [int(line) for line in self.check(self.example("numbers.c", "6000", "-1", "4")).stdout.split()]
        self.assertEqual(len(values), 6000)
        self.assertEqual(set(values), set(range(-1, 5)))
        for value in range(-1, 5):  # expected 1000, standard deviation 29
            self.assertLess(abs(values.count(value) - 1000), 200)
        lowest, highest = -2**63, 2**63 - 1
        values = [int(line) for line in self.check(self.example("numbers.c", "400", str(lowest), str(highest))).stdout.split()]
        self.assertTrue(all(lowest <= value <= highest for value in values))
        self.assertTrue(min(values) < 0 < max(values))
        for one in (lowest, 0, highest):
            self.check(self.example("numbers.c", "2", str(one), str(one)), "%d\n%d\n" % (one, one))
        self.check(self.example("numbers.c", "0"), "")
        for words in (("x",), ("",), ("-1",), ("3", "4"), ("3", "5", "4"), ("99999999999999999999",), ("1", "2", "3", "4"), ("1 ",)):
            result = self.example("numbers.c", *words)
            self.assertEqual((result.returncode, result.stdout), (1, b""), words)
            self.assertTrue(result.stderr.endswith(b"\n"))
        with open("/dev/full", "w") as full:
            result = subprocess.run([self.checkout + "/examples/numbers.c"], env=self.env, stdout=full, stderr=subprocess.PIPE)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"no space left", result.stderr.lower())

    def test_help(self):
        for name in ("numbers.c", "lookup.c", "tunes.sh"):
            for word in ("-h", "--help"):
                self.assertTrue(self.check(self.example(name, word)).stdout.startswith(b"usage: "))
        for name in LIBRARIES:
            with self.subTest(name=name):
                self.need_libraries(name)
                result = self.check(self.example(name, "--help"))
                self.assertTrue(result.stdout.startswith(b"usage: "))
                self.assertEqual(self.check(self.c(self.typed(name), "-h")).stdout.split(b"\n")[1:], result.stdout.split(b"\n")[1:])

    def test_lookup(self):
        for words, output in ((("127.0.0.1",), "127.0.0.1\n"), (("-4", "127.0.0.1"), "127.0.0.1\n"), (("::1",), "::1\n"),
                              (("0:0:0:0:0:0:0:1", "-6"), "::1\n"), (("2001:DB8:0:0:8:800:200C:417A",), "2001:db8::8:800:200c:417a\n")):
            self.check(self.example("lookup.c", *words), output)
        lines = self.check(self.example("lookup.c", "localhost")).stdout.decode().split("\n")
        self.assertEqual(len(lines), len(set(lines)))
        self.assertTrue(set(lines) & {"127.0.0.1", "::1"})
        messages = set()
        unknown = set()
        for words in (("nothing.invalid",), ("-4", "nothing.invalid"), ("-6", "nothing.invalid"), ("-4", "::1"), ("-6", "127.0.0.1")):
            result = self.example("lookup.c", *words)
            self.assertEqual((result.returncode, result.stdout, result.stderr.count(b"\n")), (1, b"", 1))
            (unknown if "nothing.invalid" in words else messages).add(result.stderr.decode().rsplit(": ", 1)[1])
        self.assertEqual(messages, {"the host has no address of this kind\n"})
        self.assertEqual(len(unknown), 1)  # which reason it is depends on the network
        kinds = {}
        with open("/etc/hosts") as file:
            for words in (line.split("#")[0].split() for line in file):
                for name in words[1:]:
                    kinds.setdefault(name, set()).add(":" in words[0])
        for name, kind in [entry for entry in kinds.items() if "." not in entry[0]][:3]:
            result = self.example("lookup.c", "-4" if kind == {True} else "-6", name)
            if len(kind) == 1 and result.returncode:  # else the name service knows more than the file
                self.assertTrue(result.stderr.decode().endswith(": the host has no address of this kind\n"), result.stderr)
        for words in ((), ("",), ("a", "b"), ("-4", "-6", "localhost"), ("-x",), ("-4",)):
            result = self.example("lookup.c", *words)
            self.assertEqual((result.returncode, result.stdout), (1, b""), words)


STAND_IN = r"""#!/bin/sh
echo compiled >> "%s.cc"
for last; do [ "$option" = -o ] && target=$last; option=$last; done
built=%s/$(cat "${last%%/*}"/*.[ch] | cksum | tr ' ' -)
[ -e "$built" ] || { %s "$@" -O0 -o "$built.$$" && mv "$built.$$" "$built"; } || exit 1
exec cp "$built" "$target"
"""


class Checkout(CommandTest):
    """The file c in the checkout, which compiles the command when it is needed."""

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        cls.built = shared_directory()

    def setUp(self):
        super().setUp()
        self.checkout = os.path.join(self.base, "check out")
        shutil.copytree(ROOT + "/src", self.checkout + "/src")
        shutil.copytree(EXAMPLES, self.checkout + "/examples")
        shutil.copy(ROOT + "/c", self.checkout + "/c")
        # Only the calls of the launcher itself go through this stand-in. It really compiles each version once.
        self.write("../bin/cc", STAND_IN % (self.log, self.built, shutil.which(COMPILER)), 0o755)
        self.env["C_CACHE_PATH"] = None
        self.env = {name: value for name, value in self.env.items() if value}

    def builds(self):
        try:
            with open(self.log + ".cc") as file:
                return len(file.readlines())
        except FileNotFoundError:
            return 0

    def snapshot(self):
        return sorted((directory, names, files) for directory, names, files in os.walk(self.checkout))

    def test_builds_once(self):
        before = self.snapshot()
        greeting = self.checkout + "/examples/greeting.c"
        for directory in (self.work, "/", self.checkout + "/examples"):
            self.check(self.c(program=greeting, cwd=directory), "Good day from C!\n")
        self.assertEqual(self.builds(), 1)
        os.symlink(self.checkout + "/c", self.path("link"))
        os.symlink("link", self.path("link to link"))
        self.check(self.c("--version", program="./link to link"), "c %s\n" % self.version())
        self.assertEqual(self.builds(), 1)
        with open(self.checkout + "/src/version.h", "a") as file:
            file.write("/* changed */\n")
        self.check(self.c("--version", program=self.checkout + "/c"), "c %s\n" % self.version())
        self.assertEqual(self.builds(), 2)
        self.assertEqual(self.snapshot(), before)
        # An older version stays for a day, because another call may just be starting it.
        kept = self.kept(self.base + "/home/.cache/c")
        self.assertEqual(len(kept), 2)
        kept.sort(key=os.path.getmtime)
        os.utime(kept[0], (time.time() - 3 * 86400,) * 2)
        os.remove(kept[1])
        self.check(self.c("--version", program=self.checkout + "/c"), "c %s\n" % self.version())
        self.assertEqual(self.kept(self.base + "/home/.cache/c"), kept[1:])
        self.check(self.c("--cache-clear", program=self.checkout + "/c"), "removed programs: 1\n")
        self.assert_clean()

    @staticmethod
    def kept(place):
        return [os.path.join(directory, name) for directory, _, files in os.walk(place) for name in files if "checkout-" in directory]

    @staticmethod
    def version():
        with open(ROOT + "/src/version.h") as file:
            return re.search(r'C_VERSION "([0-9.]+)"', file.read()).group(1)

    def test_places_and_errors(self):
        call = self.checkout + "/c"
        self.write("a.c", "int main(int n, char **v) { (void)v; return n; }\n")
        own = os.path.join(self.tmp, "c-%d" % os.geteuid())
        shared = os.path.join(self.base, "shared")
        os.mkdir(shared)
        os.chmod(shared, 0o777)
        # Without a usable home the place is below TMPDIR.
        for env in ({"HOME": None}, {"HOME": "/proc"}, {"HOME": shared}, {"XDG_CACHE_HOME": shared, "HOME": None}):
            self.check(self.c("a.c", "x", program=call, env={**env, "C_CACHE_PATH": self.cache}), "", 2)
        self.assertEqual((self.builds(), len(self.kept(own)), os.listdir(shared)), (1, 1, []))
        # What others could have changed is not started: then the command is compiled for one call.
        for place in (os.path.dirname(self.kept(own)[0]), own):
            before = self.builds()
            os.chmod(place, 0o777)
            self.check(self.c("a.c", "x", program=call, env={"HOME": None, "C_CACHE_PATH": self.cache}), "", 2)
            self.assertEqual(self.builds(), before + 1)
            os.chmod(place, 0o700)
        shutil.rmtree(own)
        self.assert_clean()
        os.remove(self.checkout + "/src/base.c")
        for env in ({}, {"XDG_CACHE_HOME": self.base + "/xdg"}):
            result = self.c("a.c", program=call, env=env)
            self.assertEqual((result.returncode, result.stdout), (1, b""))
            self.assertIn(b"c: cannot compile " + self.checkout.encode() + b"/src\n", result.stderr)
        self.assert_clean()

    def test_environment(self):
        """The program finds the variables of the user, also those with names that the launcher uses."""
        with open(self.checkout + "/c") as file:
            names = sorted(set(re.findall(r"^\s*(?:for )?([a-z]+)(?:=| in )", file.read(), re.M)))
        self.assertIn("work", names)
        self.write("a.c", '#include <stdio.h>\n#include <stdlib.h>\n'
                          'int main(int n, char **v) { for (int i = 1; i < n; i++) puts(getenv(v[i])); return 0; }\n')
        self.check(self.c("a.c", *names, "HOME", program=self.checkout + "/c", env={name: "my " + name for name in names}),
                   "".join("my %s\n" % name for name in names) + self.env["HOME"] + "\n")

    def test_together(self):
        self.write("a.c", "int main(void) { return 9; }\n")
        calls = [self.start("a.c", program=self.checkout + "/c") for _ in range(4)]
        for call in calls:
            output, errors = call.communicate(timeout=60)
            self.assertEqual((call.returncode, output, errors), (9, b"", b""))


def service(test):
    """A server that behaves like the real one, for as much as the example uses."""
    base = "/repos/"

    def commits(first, last):
        return [{"sha": "%040x" % (0xabcdef0000 + number), "commit": {"message": "Change %d\n\nMore text" % number}}
                for number in range(first, last)]

    class Handler(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *words):
            pass

        def answer(self, status, body, **headers):
            body = body if isinstance(body, bytes) else json.dumps(body).encode()
            self.send_response(status)
            for name, value in headers.items():
                self.send_header(name.replace("_", "-"), value)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            path, _, query = self.path.partition("?")
            values = dict(part.split("=") for part in query.split("&")) if query else {}
            test.requests.append((path, values, self.headers.get("Authorization")))
            size, page = int(values.get("per_page", 30)), int(values.get("page", 1))
            name = path[len(base):].rsplit("/commits", 1)[0]
            if name.startswith("u/count-"):
                total = int(name[8:])
                more = page * size < total
                self.answer(200, commits((page - 1) * size, min(page * size, total)),
                            **({"Link": '<http://x/>; rel="next", <http://x/>; rel="last"'} if more else {"Link": '<x>; rel="prev"'}))
            elif name == "u/old":
                self.answer(301, {"message": "Moved Permanently"}, Location="/repos/u/count-2/commits?" + query)
            elif name == "u/round":
                self.answer(301, {}, Location=self.path)
            elif name == "u/file":
                self.answer(302, {}, Location="file:///etc/passwd")
            elif name == "u/elsewhere":
                self.answer(302, {}, Location="http://localhost:%d/repos/u/count-1/commits" % test.port)
            elif name == "u/limit":
                self.answer(403, {"message": "API rate limit exceeded"}, X_RateLimit_Remaining="0", X_RateLimit_Reset="2000000000")
            elif name == "u/slow":
                self.answer(429, {}, Retry_After="60")
            elif name == "u/forbidden":
                self.answer(403, {"message": "no"}, X_RateLimit_Remaining="50")
            elif name == "u/empty":
                self.answer(409, {"message": "Git Repository is empty."})
            elif name == "u/token":
                self.answer(401, {"message": "Bad credentials"})
            elif name == "u/broken":
                self.answer(200, b'[{"sha": "0123456789", "commit": {"mess')
            elif name == "u/object":
                self.answer(200, {"sha": "x"})
            elif name == "u/strange":
                self.answer(200, [{"sha": 5, "commit": {"message": "x"}}])
            elif name == "u/nothing":
                self.answer(200, b"")
            elif name == "u/zero":
                self.answer(200, b'[{"sha": "0123456789", "commit": {"message": "a\\u0000b"}}]')
            elif name == "u/long":
                self.answer(200, [{"sha": "f" * 40, "commit": {"message": "x" * 3000000 + "\ny"}}])
            elif name == "u/escape":
                self.answer(200, [{"sha": "f" * 40, "commit": {"message": "\u00fc\u2603\x1b[31m\x9bred\tend\r\nmore"}}, {"sha": "e" * 40, "commit": {"message": ""}}])
            else:
                self.answer(404, {"message": "Not Found"})

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


@unittest.skipIf(COMPILER == "tcc", "not with TCC: the headers of libcurl are made for other compilers")
class Commits(ExampleTest):
    def setUp(self):
        super().setUp()
        self.need_libraries("commits.c")
        self.requests = []
        self.server = service(self)
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.port = self.server.server_address[1]
        self.env["GITHUB_API_URL"] = "http://127.0.0.1:%d" % self.port

    def lines(self, count):
        return "".join("%.8s Change %d\n" % ("%040x" % (0xabcdef0000 + number), number) for number in range(count))

    def fails(self, *words, text, status=1, **more):
        result = self.example("commits.c", *words, **more)
        self.assertEqual((result.returncode, result.stdout), (status, b""), result.stderr)
        self.assertIn(text, result.stderr.decode())
        self.assertEqual(result.stderr.count(b"\n"), 1)
        return result

    def test_lists(self):
        note = "%s/examples/commits.c: there are more commits, -n shows more than %%d\n" % self.checkout
        for total, wanted in ((0, 30), (1, 30), (30, 30), (31, 30), (100, 100), (101, 100), (250, 250), (250, 101), (250, 1000), (5, 2)):
            words = [] if wanted == 30 else ["-n", str(wanted)]
            result = self.example("commits.c", *words, "u", "count-%d" % total)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.decode(), self.lines(min(total, wanted)))
            self.assertEqual(result.stderr.decode(), note % wanted if total > wanted else "", (total, wanted))
        self.assertTrue(all(1 <= int(values["per_page"]) <= 100 for _, values, _ in self.requests))
        self.assertTrue(all(token is None for _, _, token in self.requests))

    def test_contents(self):
        self.check(self.example("commits.c", "u", "old"), self.lines(2))
        self.check(self.example("commits.c", "u", "long"), "ffffffff " + "x" * 3000000 + "\n")
        self.check(self.example("commits.c", "u", "escape"), "ffffffff \u00fc\u2603?[31m?red?end\neeeeeeee \n")
        self.check(self.example("commits.c", "u", "zero"), "01234567 a\n")
        self.check(self.example("commits.c", "u", "count-1", env={"GITHUB_API_URL": self.env["GITHUB_API_URL"] + "//"}), self.lines(1))

    def test_errors(self):
        self.fails("u", "none", text="u/none: there is no such repository")
        when = time.strftime("%Y-%m-%d %H:%M:%S", time.gmtime(2000000000))
        self.fails("u", "limit", text="too many requests; the service answers again from %s on" % when, env={"TZ": "UTC"})
        self.fails("u", "slow", text="too many requests; the service answers again from 20")
        self.fails("u", "forbidden", text="status 403")
        self.fails("u", "empty", text="the repository is empty")
        self.fails("u", "token", text="does not accept the token")
        self.fails("u", "round", text="cannot reach the service")
        self.fails("u", "file", text="cannot reach the service")
        for name in ("broken", "object", "strange", "nothing"):
            self.fails("u", name, text="the answer of the service is not a list of commits")
        self.fails("u", "x", text="cannot reach the service", env={"GITHUB_API_URL": "http://127.0.0.1:1"})
        self.fails("u", "x", text="cannot reach the service", env={"GITHUB_API_URL": "https://nothing.invalid"})
        self.fails("u", "x", text="cannot reach the service", env={"GITHUB_API_URL": "file:///etc/passwd#"})

    def test_names(self):
        count = len(self.requests)
        for user, repository in (("a/b", "c"), ("a", "../c"), ("a", ".."), ("a", "b?x=1"), ("", "b"), ("a", ""), ("a", "b#"), ("a%2f", "b"),
                                 ("a b", "c"), ("a", "\u00fc"), ("a" * 101, "b"), ("a.b", "c")):
            self.fails(user, repository, text="not a possible name", status=2)
        for number in ("0", "-1", "x", "", "1x", "99999999999999999999", " 5"):
            self.fails("-n", number, "a", "b", text="not a number of commits", status=2)
        for words in ((), ("a",), ("a", "b", "c"), ("-n",), ("-n", "3"), ("-n", "3", "a")):
            result = self.example("commits.c", *words)
            self.assertEqual((result.returncode, result.stdout), (2, b""))
            self.assertIn(b"usage: ", result.stderr)
        self.assertEqual(len(self.requests), count)

    def test_token(self):
        token = {"GITHUB_TOKEN": "not-a-real-one"}
        self.check(self.example("commits.c", "u", "count-1", env=token), self.lines(1))
        self.assertEqual(self.requests[-1][2], "Bearer not-a-real-one")
        self.assertNotIn(b"not-a-real-one", self.example("commits.c", "u", "none", env=token).stderr)
        # Another host does not get it, and a token with a line break could add headers.
        self.check(self.example("commits.c", "u", "elsewhere", env=token), self.lines(1))
        self.assertEqual([entry[2] for entry in self.requests[-2:]], ["Bearer not-a-real-one", None])
        result = self.example("commits.c", "u", "count-1", env={"GITHUB_TOKEN": "a\r\nX: b"})
        self.assertEqual((result.returncode, self.requests[-1][2]), (0, None))
        self.assertNotIn(b"X: b", result.stderr)
        result = self.example("commits.c", "u", "x", env={**token, "GITHUB_API_URL": "http://nothing.invalid"})
        self.assertIn(b"not sent without encryption", result.stderr)


class Tunes(ExampleTest):
    # The formulas once more, in another language
    FORMULAS = {
        "steps": lambda t: (t * ((t >> 11) % 5 + 3) & 96) + ((t * ((t >> 13) % 3 + 2) >> 1) & 48),
        "clockwork": lambda t: ((t >> 3) * ((t >> 10) % 7 + 1) & 63) + ((t * 37) & 127 if t % 2000 < 90 else 0),
        "tide": lambda t: ((t & 4095) >> 5) * (((t * (4 + (t >> 14) % 4)) >> 5) & 1) + (((t * 3) >> 2) & 31),
        "marbles": lambda t: (((t * (9 + ((t >> 9) & (t >> 12)) % 6)) & 127) * (2047 - (t & 2047))) >> 11,
    }

    def read_tune(self, path):
        with wave.open(path) as file:
            self.assertEqual((file.getnchannels(), file.getsampwidth(), file.getframerate()), (1, 1, 8000))
            samples = file.readframes(file.getnframes())
        self.assertEqual(os.path.getsize(path), 44 + len(samples))
        return samples

    def test_files(self):
        listed = self.check(self.example("tunes.sh", "-l")).stdout.decode().splitlines()
        self.assertEqual([line.split(":")[0] for line in listed], list(self.FORMULAS))
        for name, formula in self.FORMULAS.items():
            self.check(self.example("tunes.sh", "-s", "9", "-o", name + ".wav", name), "")
            self.assertEqual(self.read_tune(self.path(name + ".wav")), bytes(formula(t) & 255 for t in range(72000)), name)
        self.check(self.example("tunes.sh", "-o", "odd name's.wav", "-s", "1", "-f", "t > 7 ? 9 : t << 5"), "")
        self.assertEqual(self.read_tune(self.path("odd name's.wav")), bytes((t << 5 & 255) if t <= 7 else 9 for t in range(8000)))
        self.check(self.example("tunes.sh", "-o", "-x.wav", "-s", "01", "tide"), "")
        self.assertEqual(sorted(os.listdir(self.work)), sorted([name + ".wav" for name in self.FORMULAS] + ["odd name's.wav", "-x.wav"]))
        self.assert_clean()

    def test_errors(self):
        for words in ((), ("none",), ("steps", "tide"), ("-s", "0", "steps"), ("-s", "3601", "steps"), ("-s", "x", "steps"), ("-s", "99999", "steps"),
                      ("-s", "-1", "steps"), ("-s",), ("-o",), ("-o", "", "steps"), ("-x",), ("-f", "t", "steps"), ("-f", "t'"),
                      ("-o", "none/a.wav", "steps"), ("-o", ".", "steps"), ("-s", "1", "-o", "a.wav", "-f", "t +")):
            result = self.example("tunes.sh", *words)
            self.assertEqual((result.returncode, result.stdout), (1, b""), words)
            self.assertTrue(result.stderr.endswith(b"\n"))
            self.assertEqual(os.listdir(self.work), [], words)

    def with_player(self, name, text):
        """Only the tools of the script and this player can be found."""
        tools = os.path.join(self.base, "tools")
        os.mkdir(tools)
        for tool in ("sh", "cat", "awk", "sed", "dirname", "mv", "rm", "as", "ld", "sleep"):
            os.symlink(shutil.which(tool), os.path.join(tools, tool))
        if name:
            self.write("../tools/" + name, text, 0o755)
        return {"PATH": tools}

    def test_no_player(self):
        result = self.example("tunes.sh", "steps", env=self.with_player(None, ""))
        self.assertEqual((result.returncode, result.stdout), (1, b""))
        self.assertIn(b"no player", result.stderr)

    def test_player(self):
        env = self.with_player("play", '#!/bin/sh\necho "$*" > words\ncat > heard.wav\n')
        self.check(self.example("tunes.sh", "-s", "2", "marbles", env=env), "", errors=b"tunes.sh: playing with play\n")
        self.assertEqual(self.read_tune(self.path("heard.wav")), bytes(self.FORMULAS["marbles"](t) & 255 for t in range(16000)))
        self.write("../tools/play", "#!/bin/sh\ncat > heard.wav\nexit 3\n", 0o755)
        result = self.example("tunes.sh", "-s", "2", "marbles", env=env)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"play reports an error", result.stderr)

    def test_interruption(self):
        env = self.with_player("aplay", "#!/bin/sh\necho > started\nexec sleep 62\n")
        for number, everybody in ((signal.SIGTERM, False), (signal.SIGHUP, False), (signal.SIGINT, True)):
            process = self.start("-s", "3000", "steps", program=self.checkout + "/examples/tunes.sh", env=env, start_new_session=True)
            self.addCleanup(finish, process)
            deadline = time.time() + 20
            while not os.path.exists(self.path("started")) and time.time() < deadline:
                time.sleep(0.02)
            (os.killpg if everybody else os.kill)(process.pid, number)
            self.assertNotEqual(process.wait(timeout=5), 0)
            os.remove(self.path("started"))
            deadline = time.time() + 2
            while self.processes_with(self.base) and time.time() < deadline:
                time.sleep(0.02)
            self.assertEqual(self.processes_with(self.base), [])
        process = self.start("-s", "3600", "-o", "a.wav", "steps", program=self.checkout + "/examples/tunes.sh", start_new_session=True)
        self.addCleanup(finish, process)
        deadline = time.time() + 20
        while not os.listdir(self.work) and time.time() < deadline:
            time.sleep(0.005)
        os.killpg(process.pid, signal.SIGINT)
        process.wait(timeout=20)
        self.assertEqual(os.listdir(self.work), [])
        self.assert_clean()


# Sends events to a window: enough to press a key, change the size, hide the window or cover it.
REMOTE = r"""
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Window find(Display *display, Window window, const char *name)
{
    Window root, parent, *child, found = 0;
    unsigned count = 0;
    char *text = NULL;
    if (XFetchName(display, window, &text) && text && strcmp(text, name) == 0)
        return window;
    if (XQueryTree(display, window, &root, &parent, &child, &count))
        for (unsigned i = 0; i < count && !found; i++)
            found = find(display, child[i], name);
    return found;
}

int main(int count, char **word)
{
    Display *display = XOpenDisplay(NULL);
    Window window = 0;
    if (!display || count < 3)
        return 1;
    for (int i = 0; i < 500 && !window; i++) {
        window = find(display, DefaultRootWindow(display), word[1]);
        if (!window)
            usleep(20000);
    }
    XWindowAttributes now;
    if (!window || !XGetWindowAttributes(display, window, &now))
        return 2;
    for (int i = 0; i < 500 && now.map_state != IsViewable && strcmp(word[2], "map") != 0; i++) {
        usleep(20000);
        XGetWindowAttributes(display, window, &now);
    }
    if (strcmp(word[2], "key") == 0) {
        XKeyEvent event = {.type = KeyPress, .display = display, .window = window, .root = DefaultRootWindow(display),
                           .same_screen = True, .keycode = XKeysymToKeycode(display, XStringToKeysym(word[3]))};
        XSendEvent(display, window, True, KeyPressMask, (XEvent *)&event);
    } else if (strcmp(word[2], "size") == 0) {
        XResizeWindow(display, window, (unsigned)atoi(word[3]), (unsigned)atoi(word[4]));
    } else if (strcmp(word[2], "map") == 0) {
        XMapWindow(display, window);
    } else if (strcmp(word[2], "unmap") == 0) {
        XUnmapWindow(display, window);
    } else if (strcmp(word[2], "wait") != 0) {
        return 3;
    }
    XSync(display, False);
    return 0;
}
"""


class Picture:
    """All pixels, line after line. The text for a failed comparison must be short."""

    def __init__(self, data, width):
        self.data = data
        self.line = width * 3

    def __eq__(self, other):
        return self.data == other.data

    def __getitem__(self, index):
        return self.data[3 * index:3 * index + 3]

    def __repr__(self):
        return "picture of %d bytes, %x" % (len(self.data), hash(self.data) & 0xffffffff)

    def differences(self, other):
        """The numbers of the pixels that differ. Most lines are equal, and comparing them as a whole is fast."""
        found = set()
        for start in range(0, len(self.data), self.line):
            one, two = self.data[start:start + self.line], other.data[start:start + self.line]
            if one != two:
                found.update((start + i) // 3 for i in range(0, self.line, 3) if one[i:i + 3] != two[i:i + 3])
        return found

    def drawn(self):
        """The numbers of the pixels that do not have the colour of the background."""
        return self.differences(Picture(self[0] * (len(self.data) // 3), self.line // 3))


@unittest.skipIf(COMPILER == "tcc", "not with TCC: the examples with a window need another compiler")
@needs("Xvfb")
class Windows(ExampleTest):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        ours, theirs = os.pipe()
        server = subprocess.Popen(["Xvfb", "-displayfd", str(theirs), "-screen", "0", "900x700x24", "-nolisten", "tcp"],
                                  pass_fds=[theirs], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.close(theirs)
        cls.addClassCleanup(server.wait)
        cls.addClassCleanup(server.terminate)
        with os.fdopen(ours) as numbers:
            number = numbers.readline().strip()
        if not number:
            raise unittest.SkipTest("Xvfb does not start here")
        cls.display = ":" + number

    def setUp(self):
        super().setUp()
        self.need_libraries("robot.c")
        self.env["DISPLAY"] = self.display

    def read_image(self, path, width, height):
        with open(path, "rb") as file:
            self.assertEqual([file.readline() for _ in range(3)], [b"P6\n", b"%d %d\n" % (width, height), b"255\n"])
            data = file.read()
        self.assertEqual(len(data), width * height * 3)
        return Picture(data, width)

    def picture(self, name, *words, size=(700, 500)):
        self.check(self.example(name, "--image", "x.ppm", *words, env={"UBSAN_OPTIONS": None}), "")
        return self.read_image(self.path("x.ppm"), *size)

    def test_without_a_display(self):
        for name in ("cube.c", "robot.c"):
            for display in (None, ":987"):
                result = self.example(name, env={"DISPLAY": display})
                self.assertEqual((result.returncode, result.stdout), (1, b""))
                self.assertIn(b"cannot open a window", result.stderr)
                self.assertEqual(result.stderr.count(b"\n"), 1)
            for words in (("x",), ("--frames",), ("--frames", "0"), ("--frames", "x"), ("--image", "x.ppm"), ("--frames", "1", "x")):
                result = self.example(name, *words)
                self.assertEqual((result.returncode, result.stdout), (1, b""))
                self.assertIn(b"usage: ", result.stderr)

    def test_cube(self):
        size = (500, 400)
        first, later = self.picture("cube.c", "--frames", "1", size=size), self.picture("cube.c", "--frames", "40", size=size)
        self.assertNotEqual(first, later)
        self.assertTrue(later == self.picture("cube.c", "--frames", "40", size=size))
        for picture in (first, later):
            inside = picture.drawn()
            columns, rows = {index % 500 for index in inside}, {index // 500 for index in inside}
            self.assertGreater(len(inside), 15000)
            self.assertGreater(len({picture[index] for index in inside}), 30)  # light makes shades
            self.assertTrue(min(columns) > 50 and max(columns) < 450 and min(rows) > 30 and max(rows) < 370)
        result = self.example("cube.c", "--frames", "1", "--image", "none/x.ppm")
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"cannot write none/x.ppm", result.stderr)

    @staticmethod
    def activity(process):
        """How often the program has woken up, and its processor time in clock ticks."""
        with open("/proc/%d/status" % process.pid) as file:
            wakes = int(re.search(r"^voluntary_ctxt_switches:\s*(\d+)", file.read(), re.M).group(1))
        with open("/proc/%d/stat" % process.pid) as file:
            fields = file.read().rsplit(")", 1)[1].split()
        return wakes, int(fields[11]) + int(fields[12])

    def expect_motion(self, process):
        start, deadline = self.activity(process)[0], time.time() + 10
        while self.activity(process)[0] < start + 20:
            self.assertLess(time.time(), deadline, "nothing moves")
            time.sleep(0.02)

    def expect_rest(self, process):
        """After a moment the program must sleep: at most two wakes in 0.4 seconds, where the motion needs 25."""
        deadline = time.time() + 10
        while True:
            wakes, ticks = self.activity(process)
            time.sleep(0.4)
            wakes_later, ticks_later = self.activity(process)
            if wakes_later - wakes <= 2 and ticks_later - ticks <= 1:
                return
            self.assertLess(time.time(), deadline, "the program does not rest")

    def test_window(self):
        """Keys, size, and rest while the window is hidden or the motion is stopped."""
        self.write("remote.c", REMOTE)
        if self.c("--check", "remote.c -lX11").returncode != 0:
            self.skipTest("not installed: the library X11")

        def remote(*words):
            self.check(self.c("remote.c -lX11", *words), "")

        for name, title, stop in (("cube.c", "Cube", "space"), ("robot.c", "Robot", "m")):
            process = self.start(program=self.checkout + "/examples/" + name)
            self.addCleanup(finish, process)
            remote(title, "wait")
            self.expect_motion(process)
            remote(title, "key", stop)
            self.expect_rest(process)
            remote(title, "key", stop)
            self.expect_motion(process)
            remote(title, "unmap")
            self.expect_rest(process)
            remote(title, "map")
            self.expect_motion(process)
            remote(title, "size", "300", "60")
            remote(title, "size", "1", "1")
            time.sleep(0.2)
            self.assertIsNone(process.poll())
            remote(title, "key", "Escape")
            self.assertEqual((process.wait(timeout=10), process.stdout.read(), process.stderr.read()), (0, b"", b""))
        process = self.start("--keys", "p", program=self.checkout + "/examples/robot.c")
        self.addCleanup(finish, process)
        self.assertRegex(process.stdout.readline().decode(), r"^[0-9]+\.[0-9] pictures per second$")
        remote("Robot", "key", "q")
        self.assertEqual(process.wait(timeout=10), 0)

    def test_robot(self):
        known = {}

        def picture(keys, *more):
            call = ("--frames", "1", "--keys", keys, *more)
            if call not in known:
                known[call] = self.picture("robot.c", *call)
            return known[call]

        everything = picture("m")
        self.assertTrue(everything == self.picture("robot.c", "--frames", "1", "--keys", "m"))
        self.assertTrue(everything != self.picture("robot.c", "--frames", "20") == self.picture("robot.c", "--frames", "20"))
        # Shadow and mirror image stay on the floor. Without the limit they do not: with a low light behind the robot
        # the shadow is long, and seen from the side the mirror image would hang below the front edge.
        for keys, switch, limit in (("m" + "-" * 8 + ">" * 24, "s", "1"), ("m" + "(" * 6, "i", "2")):
            only_floor, without = picture(keys + "r"), picture(keys + switch)
            floor = only_floor.drawn()
            changed = picture(keys).differences(without)
            self.assertGreater(len(changed), 500)
            self.assertLessEqual(changed, floor)
            self.assertGreater(len(picture(keys + limit).differences(without) - floor), 100)

        # Where is the shadow of the head? The same thing calculated by hand, for a light at a point and far away.
        angle = math.radians(60)
        lamp = (9 * math.cos(angle), 11, 9 * math.sin(angle))
        head = (4.5, 0.12 + 3.9, 0)
        for keys, factor in (("m", lamp[1] / (lamp[1] - head[1])), ("md", None)):
            if factor:
                x, z = (lamp[i] + (head[i] - lamp[i]) * factor for i in (0, 2))
            else:
                x, z = (head[i] - lamp[i] * head[1] / lamp[1] for i in (0, 2))
            column, row = self.on_screen(x, 0, z)
            index = row * 700 + column
            dark, bright = picture(keys + "i"), picture(keys + "is")
            for one, other in zip(dark[index], bright[index]):
                self.assertAlmostEqual(one, other / 2, delta=2)

        # The mirror image of the antenna is where the antenna would be below the floor.
        column, row = self.on_screen(4.5, -(0.12 + 5.2), 0)
        index = row * 700 + column
        self.assertNotEqual(picture("ms")[index], picture("msi")[index])

        # The other switches and the filters change something, too.
        for keys in ("ml", "mt", "md"):
            self.assertNotEqual(picture(keys), everything, keys)
        for name in ("linear", "mipmap"):
            self.assertNotEqual(picture("m", "--filter", name), everything)
        self.assertTrue(picture("m", "--filter", "nearest") == everything)
        self.assertEqual(self.example("robot.c", "--filter", "none").returncode, 1)
        information = self.check(self.example("robot.c", "--info")).stdout.decode()
        self.assertRegex(information, r"^OpenGL [0-9]+\.[0-9]+.*\npolygon offset: yes\nmipmaps: yes\nstencil bits: [0-9]+\n$")

    @staticmethod
    def on_screen(x, y, z):
        """The camera of the robot, calculated without OpenGL."""
        around, down = math.radians(30), math.radians(25)
        x, z = x * math.cos(around) + z * math.sin(around), -x * math.sin(around) + z * math.cos(around)
        y, z = y * math.cos(down) - z * math.sin(down), y * math.sin(down) + z * math.cos(down)
        y, z = y - 1.2, z - 24
        scale = 250 / math.tan(math.radians(22.5)) / -z
        return int(350 + x * scale), int(250 - y * scale)


if __name__ == "__main__":
    main()
