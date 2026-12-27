#!/usr/bin/env python3
"""Tests of the finished program, with golden files and with trees that are made on the spot.

    python3 tests/run.py PROGRAM                 run everything
    python3 tests/run.py PROGRAM Repeated Pages  run some of the classes below
    python3 tests/run.py PROGRAM --regenerate    write tests/golden/*/expected again

Only the standard library is needed. xmllint checks the pages in addition if it is installed.
"""

import fcntl
import html.parser
import os
import pathlib
import random
import re
import resource
import shutil
import signal
import socket
import stat
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.parse
import zlib

GOLDEN = pathlib.Path(__file__).resolve().parent / "golden"
STATE = ".staticpagegen.state"
XMLLINT = shutil.which("xmllint")
FIXED_TIME = 981173106  # 2001-02-03T04:05:06Z
NOBODY = 65534
STRACE = shutil.which("strace")
program = None


def make(root, tree):
    """Creates files from bytes or text, directories from dicts and symbolic links from Link objects."""
    os.makedirs(root, exist_ok=True)
    for name, content in tree.items():
        path = os.path.join(os.fsencode(root), os.fsencode(name))
        if isinstance(content, dict):
            make(path, content)
        elif isinstance(content, Link):
            os.symlink(content.target, path)
        else:
            with open(path, "wb") as f:
                f.write(content.encode() if isinstance(content, str) else content)


class Link:
    def __init__(self, target):
        self.target = target


def read_tree(root):
    """Maps each path below root to the content of the file, or to None for a directory."""
    result = {}
    root = os.fsencode(root)
    for directory, dirs, files in os.walk(root):
        for name in dirs + files:
            path = os.path.join(directory, name)
            mode = os.lstat(path).st_mode
            key = os.path.relpath(path, root)
            if stat.S_ISDIR(mode):
                result[key] = None
            elif stat.S_ISREG(mode):
                with open(path, "rb") as f:
                    result[key] = f.read()
            else:
                result[key] = "neither a file nor a directory"
    return result


def identities(root):
    """Maps each path below root to something that changes whenever the file is replaced or written."""
    result = {}
    for directory, dirs, files in os.walk(os.fsencode(root)):
        for name in dirs + files:
            path = os.path.join(directory, name)
            st = os.lstat(path)
            change = None if stat.S_ISDIR(st.st_mode) else (st.st_mtime_ns, st.st_ctime_ns, st.st_size)
            result[os.path.relpath(path, os.fsencode(root))] = (st.st_ino, change)
    return result


def changed(before, after):
    return sorted(name for name in before.keys() | after.keys() if before.get(name) != after.get(name))


class Links(html.parser.HTMLParser):
    def __init__(self):
        super().__init__()
        self.found = []
        self.text = []
        self.inside = False

    def handle_starttag(self, tag, attrs):
        if tag == "a":
            self.found.append(dict(attrs)["href"])
            self.text.append("")
            self.inside = True

    def handle_endtag(self, tag):
        if tag == "a":
            self.inside = False

    def handle_data(self, data):
        if self.inside:
            self.text[-1] += data


class Case(unittest.TestCase):
    maxDiff = None
    WELL_FORMED = set()
    # Tests with many runs or directories use a file system in memory if there is one, all others the usual place.
    IN_MEMORY = False

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="staticpagegen-", dir=self.memory() if self.IN_MEMORY else None)
        self.addCleanup(self.remove_dir)

    @staticmethod
    def memory():
        usable = os.path.ismount("/dev/shm") and os.access("/dev/shm", os.W_OK | os.X_OK)
        return "/dev/shm" if usable and shutil.disk_usage("/dev/shm").free > 2**25 else None

    def remove_dir(self):
        def writable(function, path, _):
            os.chmod(os.path.dirname(path), 0o700)
            os.chmod(path, 0o700)
            function(path)

        shutil.rmtree(self.dir, onerror=writable)

    def path(self, *names):
        return os.path.join(self.dir, *names)

    def run_program(self, *arguments, code=0, silent=None, **options):
        """Runs the program in the test directory and checks the exit code. Returns the messages."""
        options.setdefault("cwd", self.dir)
        done = subprocess.run([program, *arguments], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=300,
                              **options)
        messages = done.stderr.decode("utf-8", "surrogateescape")
        self.assertEqual(done.returncode, code, messages)
        for line in messages.splitlines():
            self.assertRegex(line, r"^staticpagegen: ")
        self.assertNotRegex(messages.replace("\n", ""), r"[\x00-\x1f\x7f]")
        if silent if silent is not None else code == 0:
            self.assertEqual(messages, "")
        self.assertEqual(done.stdout, b"")
        self.check_no_leftovers(options["cwd"])
        return messages

    def little_memory(self):
        """Options for run_program() that protect the machine if the program asks for more and more memory."""
        def limit():
            resource.setrlimit(resource.RLIMIT_AS, (2**30, 2**30))

        if subprocess.run([program, "-V"], preexec_fn=limit, stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL).returncode == 0:
            return {"preexec_fn": limit}
        # AddressSanitizer needs far more address space than that, but has a limit of its own.
        return {"env": {**os.environ, "ASAN_OPTIONS": os.environ.get("ASAN_OPTIONS", "") + ":hard_rss_limit_mb=1024"}}

    def check_no_leftovers(self, root):
        for directory, dirs, files in os.walk(os.fsencode(root)):
            for name in dirs + files:
                self.assertFalse(name.startswith(b".staticpagegen") and name != os.fsencode(STATE), name)

    def check_web(self, root="xhtml", complete=True, broken=()):
        """Resolves every link of every page without help from the program. Returns the files that can be reached.

        After a run that failed, directories may have no page yet, and links to the entries in `broken` may lead nowhere.
        """
        root = os.fsencode(self.path(root))
        pages = {}
        reached = set()
        for directory, _, files in os.walk(root):
            if b"index.xhtml" not in files:
                self.assertFalse(complete, "no page in %r" % directory)
                continue
            page = os.path.join(directory, b"index.xhtml")
            with open(page, encoding="utf-8") as f:
                text = f.read()
            pages[text] = page
            parser = Links()
            parser.feed(text)
            for link in parser.found:
                parts = urllib.parse.urlsplit(link)
                self.assertEqual((parts.scheme, parts.netloc, parts.query, parts.fragment), ("", "", "", ""), link)
                self.assertFalse(parts.path.startswith("/"), link)
                target = os.path.normpath(os.path.join(directory, urllib.parse.unquote_to_bytes(parts.path)))
                if os.path.relpath(target, root).split(b"/")[0].decode("utf-8", "replace") in broken:
                    continue
                self.assertTrue(os.path.isfile(target), (page, link))
                self.assertTrue(target.startswith(root + b"/"), (page, link))
                reached.add(os.path.relpath(target, root))
        if XMLLINT:
            # Many tests make the same pages again and again. Each text is checked once.
            new = [page for text, page in pages.items() if text not in self.WELL_FORMED]
            for start in range(0, len(new), 200):
                subprocess.run([XMLLINT, "--noout", "--nonet", *new[start:start + 200]], check=True)
            self.WELL_FORMED.update(pages)
        return reached

    def check_gopher(self, root="gopher"):
        """The same for menus; also compares the item types with what is there."""
        root = os.fsencode(self.path(root))
        reached = set()
        for directory, _, files in os.walk(root):
            self.assertIn(b"index.gph", files)
            with open(os.path.join(directory, b"index.gph"), "rb") as f:
                for line in f.read().split(b"\n")[:-1]:
                    self.assertTrue(line.startswith(b"[") and line.endswith(b"]"), line)
                    fields = re.split(rb"(?<!\\)\|", line[1:-1])
                    self.assertEqual(len(fields), 5, line)
                    self.assertTrue(fields[2].startswith(b"/"), line)
                    target = root + fields[2].replace(b"\\|", b"|")
                    self.assertEqual(fields[2].endswith(b"/"), fields[0] == b"1", line)
                    if fields[0] == b"1":
                        self.assertTrue(os.path.isdir(target), line)
                    else:
                        self.assertTrue(os.path.isfile(target), line)
                    reached.add(os.path.normpath(os.path.relpath(target, root)))
        return reached

    def link_texts(self, page):
        parser = Links()
        with open(self.path(page), encoding="utf-8") as f:
            parser.feed(f.read())
        return list(zip(parser.found, parser.text))

    def snapshot(self):
        return identities(self.path("xhtml")), identities(self.path("gopher"))


class Golden(Case):
    """Each directory in tests/golden: `args` has one argument per line, `empty-dirs` the names of directories that
    are created in `in`, because git does not store them, and `expected` the output, the messages and the exit code."""

    def prepare(self, case):
        shutil.copytree(case, self.dir, dirs_exist_ok=True, ignore=shutil.ignore_patterns("expected"))
        os.makedirs(self.path("in"), exist_ok=True)
        if (case / "empty-dirs").exists():
            for name in (case / "empty-dirs").read_text().splitlines():
                os.makedirs(self.path("in", name), exist_ok=True)
        for directory, dirs, files in os.walk(self.path("in")):
            for name in dirs + files:
                os.utime(os.path.join(directory, name), (FIXED_TIME, FIXED_TIME))
        arguments = (case / "args").read_text().splitlines()
        done = subprocess.run([program, *arguments], cwd=self.dir, stderr=subprocess.PIPE, timeout=60)
        with open(self.path("messages"), "wb") as f:
            f.write(done.stderr + b"exit code %d\n" % done.returncode)

    def test_cases(self):
        cases = sorted(path for path in GOLDEN.iterdir())
        self.assertGreaterEqual(len(cases), 7)
        for case in cases:
            with self.subTest(case.name):
                self.remove_dir()
                self.prepare(case)
                for part in ("xhtml", "gopher"):
                    self.assertEqual(read_tree(self.path(part)), read_tree(case / "expected" / part))
                    self.assertEqual(os.path.exists(self.path(part)), (case / "expected" / part).exists())
                self.assertEqual(pathlib.Path(self.path("messages")).read_text(),
                                 (case / "expected" / "messages").read_text())
                if os.path.exists(self.path("xhtml")):
                    self.check_web()

    def regenerate(self):
        for case in sorted(GOLDEN.iterdir()):
            self.remove_dir()
            self.prepare(case)
            shutil.rmtree(case / "expected", ignore_errors=True)
            (case / "expected").mkdir()
            for part in ("xhtml", "gopher", "messages"):
                if os.path.exists(self.path(part)):
                    shutil.move(self.path(part), case / "expected" / part)
            print(case.name)


class Names(Case):
    # name: link and visible text on the web page
    TABLE = {
        b"a&b <c>#1?.txt": ("a%26b%20%3Cc%3E%231%3F.txt", "a&b <c>#1?.txt"),
        b"100%25": ("100%2525", "100%25"),
        b"x:y": ("x%3Ay", "x:y"),
        b'q"uote': ("q%22uote", 'q"uote'),
        b"it's": ("it%27s", "it's"),
        b"\xff\xfe": ("%FF%FE", "\ufffd\ufffd"),
        b"gr\xc3\xbc\xc3\x9fe": ("gr%C3%BC%C3%9Fe", "gr\u00fc\u00dfe"),
        b"a|b.txt": ("a%7Cb.txt", "a|b.txt"),
        b" -T": ("%20-T", " -T"),
        b"-h": ("-h", "-h"),
        b"tab\there": ("tab%09here", "tab\ufffdhere"),
        b"line\nfeed": ("line%0Afeed", "line\ufffdfeed"),
        b"return\r": ("return%0D", "return\ufffd"),
        b"bell\x07": ("bell%07", "bell\ufffd"),
        b"end\\": ("end%5C", "end\\"),
        b"mid\\dle": ("mid%5Cdle", "mid\\dle"),
        b"xhtml": ("xhtml", "xhtml"),
        b"<!--": ("%3C%21--", "<!--"),
        b"{{title}}": ("%7B%7Btitle%7D%7D", "{{title}}"),
    }

    def test_files_on_web_pages(self):
        make(self.path("in"), {os.fsdecode(name): name for name in self.TABLE})
        self.run_program("-h", "in")
        links = self.link_texts("xhtml/index.xhtml")
        self.assertEqual(links[1:], [self.TABLE[name] for name in sorted(self.TABLE)])
        self.assertEqual(self.check_web(), set(self.TABLE) | {b"index.xhtml"})
        raw = pathlib.Path(self.path("xhtml/index.xhtml")).read_text()
        self.assertIn(">a&amp;b &lt;c&gt;#1?.txt<", raw)
        self.assertIn(">q&quot;uote<", raw)
        for name in self.TABLE:
            with open(os.path.join(os.fsencode(self.path("xhtml")), name), "rb") as f:
                self.assertEqual(f.read(), name)

    def test_directories_on_web_pages(self):
        make(self.path("in"), {os.fsdecode(name): {os.fsdecode(name): name} for name in self.TABLE})
        self.run_program("-h", "in")
        links = self.link_texts("xhtml/index.xhtml")
        self.assertEqual(links[1:], [(self.TABLE[name][0] + "/index.xhtml", self.TABLE[name][1] + "/")
                                     for name in sorted(self.TABLE)])
        self.assertEqual(len(self.check_web()), 2 * len(self.TABLE) + 1)

    def test_gopher(self):
        unlisted = {b"tab\there", b"line\nfeed", b"return\r", b"end\\"}
        tree = {os.fsdecode(name): name for name in self.TABLE}
        tree["dir\\"] = {"x|y": "text"}
        tree["dir\tab"] = {"below": "text", "sub": {"deeper": "text"}}
        make(self.path("in"), tree)
        messages = self.run_program("-g", "in", code=1)
        # One line for each name that cannot be listed, and none for what is below such a directory.
        self.assertEqual(messages.count("\n"), len(unlisted) + 1)
        for shown in ("in/tab\\there: ", "in/line\\nfeed: ", "in/return\\r: ", "in/end\\\\: ", "in/dir\\tab: "):
            self.assertIn("staticpagegen: " + shown, messages)
        reached = self.check_gopher()
        self.assertEqual(reached, (set(self.TABLE) - unlisted) | {b".", b"dir\\", b"dir\\/x|y"})
        with open(self.path("gopher/index.gph"), "rb") as f:
            lines = f.read().split(b"\n")
        self.assertEqual(lines[0], b"[1|Page|/|server|port]")
        self.assertIn(b"[1|dir\\/|/dir\\/|server|port]", lines)
        self.assertIn(b"[0|a\\|b.txt|/a\\|b.txt|server|port]", lines)
        self.assertIn(b"[9|\xff\xfe|/\xff\xfe|server|port]", lines)
        self.assertEqual(read_tree(self.path("gopher", "dir\tab"))[b"sub/deeper"], b"text")
        # The page of a directory with an impossible parent leads to the nearest possible one.
        self.assertEqual(pathlib.Path(self.path("gopher", "dir\tab", "sub", "index.gph")).read_bytes(),
                         b"[1|Page|/|server|port]\n[1|../|/|server|port]\n")

    def test_example_of_a_menu(self):
        make(self.path("in"), {"docs": {"deep": {}, "a|b.txt": "text", "logo.png": b"\x89PNG"}})
        self.run_program("-g", "-T", "Files", "-U", "host.example", "in")
        self.assertEqual(pathlib.Path(self.path("gopher/docs/index.gph")).read_text(),
                         "[1|Files|/|host.example|port]\n"
                         "[1|../|/|host.example|port]\n"
                         "[1|deep/|/docs/deep/|host.example|port]\n"
                         "[0|a\\|b.txt|/docs/a\\|b.txt|host.example|port]\n"
                         "[I|logo.png|/docs/logo.png|host.example|port]\n")

    def test_titles(self):
        make(self.path("in"), {})
        for title, menu in (("a|b", "a\\|b"), ("end\\", "end\\ "), ("", ""), ("a\\|", "a\\\\|"), ("\u00fc & <b>", None)):
            self.run_program("-T", title, "in")
            first = pathlib.Path(self.path("gopher/index.gph")).read_text().split("\n")[0]
            self.assertEqual(first, "[1|%s|/|server|port]" % (title if menu is None else menu))
            self.assertEqual(self.link_texts("xhtml/index.xhtml")[0], ("index.xhtml", title))
            self.check_web()

    def test_item_types(self):
        cut = b"x" * 8191 + "\u00fc".encode()
        expected = {"a.gif": ("g", b""), "a.JPG": ("I", b""), "a.htm": ("h", b""), "a.txt": ("0", b"\0"),
                    "a.zip": ("9", b"text"), "text": ("0", b"text"), "nul": ("9", b"a\0"), "latin": ("9", b"\xfc"),
                    "empty": ("0", b""), "cut": ("0", cut), "late": ("0", b"x" * 8192 + b"\0")}
        make(self.path("in"), {name: content for name, (_, content) in expected.items()})
        for options in ((), (), ("--force",)):  # the type is also right for files that are not copied again
            self.run_program("-g", *options, "in")
            lines = pathlib.Path(self.path("gopher/index.gph")).read_text().split("\n")[1:-1]
            self.assertEqual({line.split("|")[1]: line[1] for line in lines},
                             {name: kind for name, (kind, _) in expected.items()})

    def test_messages_cannot_reach_the_terminal(self):
        make(self.path("in"), {"\x1b[31mred\x07\n\u009b": Link("nowhere")})
        messages = self.run_program("in", code=1)
        self.assertIn("in/\\x1b[31mred\\x07\\n\\xc2\\x9b: ", messages)


class Trees(Case):
    SAMPLE = {"docs": {"deep": {"end.txt": "end"}, "a.txt": "a", "b.bin": b"\0\xff\xfe\0"}, "empty": {}, "zero": b"",
              "big": bytes(range(256)) * 2000}

    def expected(self, tree, page):
        result = {}

        def add(prefix, part):
            result[prefix + os.fsencode(page)] = "page"
            for name, content in part.items():
                name = os.fsencode(name)
                if isinstance(content, dict):
                    result[prefix + name] = None
                    add(prefix + name + b"/", content)
                else:
                    result[prefix + name] = content.encode() if isinstance(content, str) else content

        add(b"", tree)
        return result

    def check_output(self, tree, base=""):
        for kind, page in (("xhtml", "index.xhtml"), ("gopher", "index.gph")):
            actual = read_tree(self.path(base, kind))
            expected = self.expected(tree, page)
            for name, content in expected.items():
                if content == "page":
                    expected[name] = actual.get(name)
            self.assertEqual(actual, expected)
        self.check_web(os.path.join(base, "xhtml"))
        self.check_gopher(os.path.join(base, "gopher"))

    def test_nested(self):
        make(self.path("in"), self.SAMPLE)
        before = identities(self.path("in"))
        self.run_program("in")
        self.check_output(self.SAMPLE)
        self.assertEqual(identities(self.path("in")), before)

    def test_ways_to_name_the_source(self):
        make(self.path("in"), self.SAMPLE)
        os.symlink("in", self.path("link"))
        for source in ("in", "in/", "in//", "./in", self.path("in"), "link", "link/"):
            self.run_program("--output", "out", source)
            self.check_output(self.SAMPLE, "out")
        self.run_program("-P", "-o", "out", "link")
        self.check_output(self.SAMPLE, "out")
        self.run_program("-oout", ".", cwd=self.path("in"))
        self.check_output(self.SAMPLE, "in/out")

    def test_source_is_the_working_directory(self):
        make(self.dir, self.SAMPLE)
        for _ in range(3):
            self.run_program(".")
            self.check_output(self.SAMPLE)
        # Also when only one kind is made, the other one is not taken for a part of the source.
        self.run_program("-h", "--all", ".")
        self.run_program("-g", "--all", ".")
        self.check_output(self.SAMPLE)

    def test_source_is_above_the_output(self):
        make(self.dir, {**self.SAMPLE, "site": {"own.txt": "own"}})
        for _ in range(3):
            self.run_program("--all", "-o", "site", ".")
            actual = read_tree(self.path("site/xhtml"))
            self.assertEqual(actual[b"site/own.txt"], b"own")
            self.assertEqual({name for name in actual if name.startswith(b"site/")},
                             {b"site/own.txt", b"site/index.xhtml"})
        os.remove(self.path("site/own.txt"))
        self.run_program("-o", "site", ".")
        self.check_output(self.SAMPLE, "site")
        # The directory for the output is dropped from the source; what is read after it must not be mixed up with it.
        make(self.dir, {"z": {"sub": {"x": "x", "y": {"z": "z"}}}})
        self.run_program("-o", "site", ".")
        self.check_output({**self.SAMPLE, "z": {"sub": {"x": "x", "y": {"z": "z"}}}}, "site")

    def test_time_of_the_directory_that_holds_the_output(self):
        """The run itself changes this time, and a page that shows it has to come to rest nevertheless."""
        make(self.dir, {"a": "a", "site": {"own.txt": "own"},
                        "template": "{{#entries}}{{url}} {{modified}}\n{{/entries}}"})
        os.utime(self.path("site/own.txt"), (FIXED_TIME, FIXED_TIME))
        arguments = ("-h", "--html-template", "template", "-o", "site", ".")
        self.run_program(*arguments)
        self.assertIn(b"site/index.xhtml 2001-02-03T04:05:06Z\n", read_tree(self.path("site/xhtml"))[b"index.xhtml"])
        before = identities(self.path("site"))
        time.sleep(1.1)
        self.run_program(*arguments)
        self.assertEqual(identities(self.path("site")), before)

    def test_output_is_known_by_identity(self):
        # Directories of these names are normal content, and a link to the output is not.
        tree = {"xhtml": {"x": "1"}, "gopher": {"y": "2"}}
        make(self.path("in"), tree)
        self.run_program("in")
        self.check_output(tree)
        make(self.path("deep"), {"in": {"a": "a"}})
        self.run_program("-o", "deep", "deep/in")
        make(self.path("deep/in"), {"latest": Link("../../deep/xhtml"), "page": Link("../xhtml/index.xhtml"),
                                    "state": Link("../" + STATE)})
        for _ in range(2):
            messages = self.run_program("-vv", "-o", "deep", "deep/in", silent=False)
        self.assertEqual(read_tree(self.path("deep/xhtml")).keys(), {b"a", b"index.xhtml"})
        self.assertIn("deep/in/latest: ignored", messages)

    def test_source_inside_of_the_output(self):
        make(self.path("in"), self.SAMPLE)
        self.run_program("in")
        before = self.snapshot()
        for source in ("xhtml", "gopher/docs"):
            messages = self.run_program(source, code=1)
            self.assertIn("inside of the output", messages)
            self.assertIn("--output", messages)
        self.assertEqual(self.snapshot(), before)

    def test_missing_source(self):
        for source in ("nowhere", "file"):
            make(self.dir, {"file": "x"})
            messages = self.run_program(source, code=1)
            self.assertIn("staticpagegen: %s: " % source, messages)
            self.assertEqual(os.listdir(self.dir), ["file"])

    def test_output_directory(self):
        make(self.dir, {"in": self.SAMPLE, "file": "x"})
        self.run_program("-o", "new", "in")
        self.check_output(self.SAMPLE, "new")
        self.run_program("-o", "a/b", "in", code=1)
        self.run_program("-o", "file", "in", code=1)
        self.assertFalse(os.path.exists(self.path("a")))
        os.mkdir(self.path("real"))
        os.symlink("real", self.path("link"))
        self.run_program("-o", "link", "in")
        self.check_output(self.SAMPLE, "real")

    def test_dot_entries(self):
        make(self.path("in"), {".git": {"config": "secret"}, ".profile": "secret", "a": "a", "d": {".x": "x"}})
        messages = self.run_program("in", silent=False)
        self.assertEqual(messages, "staticpagegen: 3 entries whose names start with a dot were skipped; --all publishes "
                                   "them\n")
        self.check_output({"a": "a", "d": {}})
        self.run_program("--all", "in")
        self.check_output({".git": {"config": "secret"}, ".profile": "secret", "a": "a", "d": {".x": "x"}})
        self.run_program("in", silent=False)
        self.check_output({"a": "a", "d": {}})

    def test_special_files(self):
        make(self.path("in"), {"a": "a"})
        os.mkfifo(self.path("in/fifo"))
        os.mkfifo(self.path("in/index.xhtml"))
        listener = socket.socket(socket.AF_UNIX)
        self.addCleanup(listener.close)
        here = os.getcwd()
        os.chdir(self.path("in"))  # the name of a socket must not be long
        listener.bind("socket")
        os.symlink("fifo", "link")
        os.chdir(here)
        self.run_program("in")
        self.check_output({"a": "a"})

    def test_modes_and_times(self):
        make(self.path("in"), {"d": {}, "closed": {"a": "z"}, "run": "x", "old": "y", "key": "k", "fixed": "f"})
        for name, mode in (("run", 0o6755), ("d", 0o755), ("closed", 0o2700), ("old", 0o664), ("key", 0o600), ("fixed", 0o444)):
            os.chmod(self.path("in", name), mode)
        os.utime(self.path("in/old"), ns=(5, 123456789012345678))
        self.run_program("in", umask=0o022)
        for name, mode in (("run", 0o755), ("old", 0o644), ("key", 0o600), ("fixed", 0o644), ("index.xhtml", 0o644),
                           ("d", 0o755), ("d/index.xhtml", 0o644), ("closed", 0o700), ("closed/a", 0o644)):
            self.assertEqual(stat.S_IMODE(os.stat(self.path("xhtml", name)).st_mode), mode, name)
        self.assertEqual(stat.S_IMODE(os.stat(self.path("xhtml")).st_mode), 0o755)
        self.assertEqual(os.stat(self.path("xhtml/old")).st_mtime_ns, 123456789012345678)
        # A file that becomes private is copied again, although its content is the same.
        os.chmod(self.path("in/old"), 0o600)
        self.run_program("in", umask=0o022)
        self.assertEqual(stat.S_IMODE(os.stat(self.path("xhtml/old")).st_mode), 0o600)
        self.run_program("-o", "private", "in", umask=0o077)
        self.assertEqual(stat.S_IMODE(os.stat(self.path("private/xhtml/run")).st_mode), 0o700)
        self.assertEqual(stat.S_IMODE(os.stat(self.path("private/xhtml/d")).st_mode), 0o700)

    def test_order(self):
        names = ["b", "a", "B", "_", "Z", "10", "9", "\u00e4", "z", "a-b", "a b", "aB", "ab"]
        pages = []
        for seed in range(4):
            shuffled = names[:]
            random.Random(seed).shuffle(shuffled)
            root = self.path("in%d" % seed)
            os.mkdir(root)
            for name in shuffled:
                make(root, {name: "x"} if len(name) % 2 else {name: {}})
            for locale in ("C", "C.UTF-8", "de_DE.UTF-8", "en_US.UTF-8"):
                out = "out-%d-%s" % (seed, locale)
                self.run_program("-o", out, "in%d" % seed, env={**os.environ, "LC_ALL": locale})
                pages.append((read_tree(self.path(out, "xhtml"))[b"index.xhtml"],
                              read_tree(self.path(out, "gopher"))[b"index.gph"]))
        self.assertEqual(len(set(pages)), 1)
        links = [urllib.parse.unquote(link) for link, _ in self.link_texts("out-0-C/xhtml/index.xhtml")[1:]]
        order = sorted(names, key=lambda name: (len(name) % 2, name.encode()))
        self.assertEqual(links, [name if len(name) % 2 else name + "/index.xhtml" for name in order])

    def test_wide_directory(self):
        os.mkdir(self.path("in"))
        for i in range(5000):
            with open(self.path("in", "file %d" % i), "w") as f:
                f.write(str(i))
        for i in range(300):
            os.mkdir(self.path("in", "dir %d" % i))
        self.run_program("in")
        self.assertEqual(len(self.check_web()), 5301)
        self.assertEqual(len(self.check_gopher()), 5301)
        before = self.snapshot()
        self.run_program("in")
        self.assertEqual(self.snapshot(), before)

    def test_long_name(self):
        tree = {"n" * 255: "file", "d" * 255: {"m" * 251 + ".txt": "deep"}}
        make(self.path("in"), tree)
        self.run_program("in")
        self.check_output(tree)


class DeepTrees(Case):
    IN_MEMORY = True

    def make_chain(self, name, depth):
        """A path of any length has to be made step by step."""
        os.mkdir(self.path("in"))
        here = os.getcwd()
        os.chdir(self.path("in"))
        try:
            for _ in range(depth):
                os.mkdir(name)
                os.chdir(name)
            make(".", {"bottom": "found"})
        finally:
            os.chdir(here)

    def read_chain(self, name, depth, file):
        fd = os.open(self.path("xhtml"), os.O_RDONLY)
        for _ in range(depth):
            below = os.open(name, os.O_RDONLY, dir_fd=fd)
            os.close(fd)
            fd = below
        content = os.open(file, os.O_RDONLY, dir_fd=fd)
        os.close(fd)
        with open(content, "rb") as f:
            return f.read()

    def remove_chain(self):
        subprocess.run(["rm", "-rf", self.path("in"), self.path("xhtml")], check=True)

    def test_long_path(self):
        self.addCleanup(self.remove_chain)
        self.make_chain("d" * 250, 20)  # 5020 bytes
        for _ in range(2):
            done = subprocess.run([program, "-h", "in"], cwd=self.dir, stderr=subprocess.PIPE)
            self.assertEqual((done.returncode, done.stderr), (0, b""))
        self.assertEqual(self.read_chain("d" * 250, 20, "bottom"), b"found")
        self.assertIn(b"../" * 20 + b"index.xhtml", self.read_chain("d" * 250, 20, "index.xhtml"))

    def test_deep_tree(self):
        """Deeper than the number of files that may be open, and with a small stack."""
        def limits():
            resource.setrlimit(resource.RLIMIT_NOFILE, (40, 40))
            resource.setrlimit(resource.RLIMIT_STACK, (512 * 1024, 512 * 1024))

        self.addCleanup(self.remove_chain)
        self.make_chain("d", 1500)
        for _ in range(2):
            done = subprocess.run([program, "-h", "in"], cwd=self.dir, stderr=subprocess.PIPE, preexec_fn=limits)
            self.assertEqual((done.returncode, done.stderr), (0, b""))
        self.assertEqual(self.read_chain("d", 1500, "bottom"), b"found")
        # And away with it again.
        subprocess.run(["rm", "-rf", self.path("in", "d")], check=True)
        done = subprocess.run([program, "-h", "in"], cwd=self.dir, stderr=subprocess.PIPE, preexec_fn=limits)
        self.assertEqual((done.returncode, done.stderr), (0, b""))
        self.assertEqual(os.listdir(self.path("xhtml")), ["index.xhtml"])


class SymbolicLinks(Case):
    def setUp(self):
        super().setUp()
        make(self.dir, {
            "outside": {"secret": "secret", "sub": {"more": "more"}, "back": Link("../in/dir")},
            "in": {"file": "file", "dir": {"x": "x", "up": {}}, "to-file": Link("file"), "to-dir": Link("dir"),
                   "chain": Link("to-file"), "absolute": Link(self.path("in/dir/x")),
                   "round": Link("../outside/../in/file")}})

    GOOD = {b"file", b"dir", b"dir/x", b"dir/up", b"to-file", b"to-dir", b"to-dir/x", b"to-dir/up", b"chain", b"absolute",
            b"round"}

    def published(self, root="xhtml"):
        page = b"index.xhtml" if root.endswith("xhtml") else b"index.gph"
        tree = read_tree(self.path(root))
        self.assertNotIn("neither a file nor a directory", tree.values())
        return {name for name in tree if os.path.basename(name) != page}

    def test_inside(self):
        self.run_program("in")
        self.assertEqual(self.published(), self.GOOD)
        self.assertEqual(self.published("gopher"), self.GOOD)
        tree = read_tree(self.path("xhtml"))
        self.assertEqual((tree[b"to-file"], tree[b"absolute"], tree[b"round"]), (b"file", b"x", b"file"))
        self.assertEqual(self.check_web() - {b"index.xhtml"} & self.GOOD,
                         {name for name in self.GOOD if tree[name] is not None})

    def test_ignored(self):
        make(self.path("in"), {"dangling": Link("nowhere"), "outside": Link("../outside"), "loop": Link(".")})
        self.run_program("-P", "in")
        self.assertEqual(self.published(), {b"file", b"dir", b"dir/x", b"dir/up"})
        # Published before, but not wanted any more.
        os.remove(self.path("in/dangling")), os.remove(self.path("in/outside")), os.remove(self.path("in/loop"))
        self.run_program("in")
        self.assertEqual(self.published(), self.GOOD)
        self.run_program("-P", "in")
        self.assertEqual(self.published(), {b"file", b"dir", b"dir/x", b"dir/up"})
        self.check_web()

    def problem(self, name, target, reason, *options, where="in", published=None):
        make(self.path(where), {name: Link(target)})
        messages = self.run_program(*options, "in", code=1)
        self.assertEqual(messages.count("\n"), 1, messages)
        self.assertTrue(messages.startswith("staticpagegen: %s/%s: " % (where, name)), messages)
        self.assertIn(reason, messages)
        self.assertEqual(self.published(), self.GOOD if published is None else published)
        self.assertEqual(self.published("gopher"), self.GOOD if published is None else published)
        self.check_web()
        self.check_gopher()
        os.remove(self.path(where, name))

    def test_dangling(self):
        self.problem("bad", "nowhere", "does not exist")
        self.problem("bad", "file/below", "does not exist")
        self.problem("bad", "file/", "does not exist")
        self.problem("bad", "../in/nowhere", "does not exist")

    def test_loops(self):
        self.problem("bad", "bad", "leads back to itself")
        make(self.path("in"), {"one": Link("two")})
        make(self.path("in"), {"two": Link("one")})
        messages = self.run_program("in", code=1)
        self.assertEqual(messages.count("leads back to itself"), 2)
        os.remove(self.path("in/one")), os.remove(self.path("in/two"))
        # Found in dir and in to-dir, which are two directories of the output.
        make(self.path("in/dir"), {"loop": Link("..")})
        messages = self.run_program("in", code=1)
        self.assertEqual([line.split(": ")[1] for line in messages.splitlines()], ["in/dir/loop", "in/to-dir/loop"])
        self.assertIn("a directory that contains it", messages)
        self.assertEqual(self.published(), self.GOOD)
        os.remove(self.path("in/dir/loop"))
        self.problem("self", ".", "a directory that contains it")
        self.problem("self", self.path("in"), "a directory that contains it")

    def test_outside(self):
        for target in ("../outside/secret", "../outside", "/etc/hostname", "..", "/", self.path("outside/sub")):
            if os.path.exists(os.path.join(self.path("in"), target)):
                self.problem("bad", target, "--allow-outside-links")
        # The way does not matter, only the end.
        make(self.path("in"), {"fine": Link("../outside/back/x")})
        self.run_program("in")
        self.assertEqual(self.published(), self.GOOD | {b"fine"})

    def test_outside_allowed(self):
        make(self.path("in"), {"secret": Link("../outside/secret"), "tree": Link("../outside")})
        self.run_program("--allow-outside-links", "in")
        self.assertEqual(self.published(), self.GOOD | {b"secret", b"tree", b"tree/secret", b"tree/sub", b"tree/sub/more",
                                                        b"tree/back", b"tree/back/x", b"tree/back/up"})
        self.check_web()
        # The directory above holds the source again. That is where the loop ends.
        make(self.path("in"), {"up": Link("..")})
        messages = self.run_program("--allow-outside-links", "in", code=1)
        self.assertEqual(messages, "staticpagegen: in/up/in: left out; the link leads to a directory that contains it\n")
        self.assertIn(b"up/outside/secret", self.published())
        self.assertNotIn(b"up/xhtml", self.published())
        os.remove(self.path("in/up"))
        # Without the option they go away again.
        messages = self.run_program("in", code=1)
        self.assertEqual(messages.count("--allow-outside-links"), 2)
        self.assertEqual(self.published(), self.GOOD)

    def test_file_that_is_longer_than_its_size(self):
        """The system says that files in /proc are empty."""
        if not os.path.exists("/proc/version") or os.path.getsize("/proc/version") != 0:
            self.skipTest("there is no such file")
        make(self.path("in"), {"version": Link("/proc/version")})
        for _ in range(2):
            self.run_program("--allow-outside-links", "in")
            self.assertEqual(read_tree(self.path("xhtml"))[b"version"], pathlib.Path("/proc/version").read_bytes())
        # Its arguments are separated by NUL bytes, so this is a binary file.
        make(self.path("in"), {"arguments": Link("/proc/self/cmdline")})
        self.run_program("--allow-outside-links", "-g", "in")
        self.assertIn(b"[9|arguments|", pathlib.Path(self.path("gopher/index.gph")).read_bytes())

    def test_new_target(self):
        self.run_program("in")
        make(self.path("in"), {"other": "other"})
        os.remove(self.path("in/to-file"))
        make(self.path("in"), {"to-file": Link("other")})
        self.run_program("in")
        self.assertEqual(read_tree(self.path("xhtml"))[b"to-file"], b"other")
        self.assertEqual(read_tree(self.path("xhtml"))[b"chain"], b"other")

    def test_planted_in_the_output(self):
        make(self.path("in"), {"deep": {"a": {"b": "b"}}})
        self.run_program("in")
        victim = {"keep": "keep", "b": "mine", "index.xhtml": "mine"}
        make(self.path("victim"), victim)
        before = identities(self.path("victim"))
        # Instead of a directory, of a file, of a page and of a name that is new.
        shutil.rmtree(self.path("xhtml/deep/a"))
        os.symlink("../../victim", self.path("xhtml/deep/a"))
        os.remove(self.path("xhtml/file"))
        os.symlink("../victim/keep", self.path("xhtml/file"))
        os.remove(self.path("xhtml/dir/index.xhtml"))
        os.symlink("../../victim/index.xhtml", self.path("xhtml/dir/index.xhtml"))
        os.symlink("../victim/b", self.path("xhtml/new"))
        make(self.path("in"), {"new": "new"})
        make(self.path("in/deep/a"), {"c": "c"})
        for options in ((), ("--force",), ("-h",)):
            messages = self.run_program(*options, "in", code=1)
            self.assertEqual(sorted(line.split(": ")[1] for line in messages.splitlines()),
                             ["xhtml/deep/a", "xhtml/dir/index.xhtml", "xhtml/file", "xhtml/new"])
            self.assertEqual(identities(self.path("victim")), before)
            names = [link for link, _ in self.link_texts("xhtml/index.xhtml")]
            for name in ("file", "new", "dir/index.xhtml"):
                self.assertNotIn(name, names)
        # Removing the links is all that has to be done.
        for name in ("deep/a", "file", "dir/index.xhtml", "new"):
            os.remove(self.path("xhtml", name))
        self.run_program("in")
        self.assertEqual(self.published(), self.GOOD | {b"new", b"deep", b"deep/a", b"deep/a/b", b"deep/a/c"})
        # Removing entries does not go through links either.
        shutil.rmtree(self.path("xhtml/deep/a"))
        os.symlink("../../victim", self.path("xhtml/deep/a"))
        shutil.rmtree(self.path("in/deep"))
        self.run_program("in")
        self.assertEqual(identities(self.path("victim")), before)
        self.assertTrue(os.path.islink(self.path("xhtml/deep/a")))

    def test_output_directory_is_a_link(self):
        os.mkdir(self.path("victim"))
        os.symlink("victim", self.path("xhtml"))
        messages = self.run_program("in", code=1)
        self.assertIn("staticpagegen: xhtml: it is a symbolic link", messages)
        self.assertEqual(os.listdir(self.path("victim")), [])
        self.assertFalse(os.path.exists(self.path("gopher")))


class Pages(Case):
    def test_page_from_the_source(self):
        make(self.path("in"), {"a": {"index.xhtml": "mine", "x": "x"}, "b": {"index.gph": "mine"}, "index.html": "y"})
        for _ in range(2):
            messages = self.run_program("in", silent=False)
            self.assertEqual(messages, "staticpagegen: in/a/index.xhtml: used as the page of its directory in xhtml/\n"
                                       "staticpagegen: in/b/index.gph: used as the page of its directory in gopher/\n")
        web, gopher = read_tree(self.path("xhtml")), read_tree(self.path("gopher"))
        self.assertEqual((web[b"a/index.xhtml"], gopher[b"b/index.gph"]), (b"mine", b"mine"))
        self.assertIn(b'href="index.gph"', web[b"b/index.xhtml"])
        self.assertIn(b"[h|index.xhtml|/a/index.xhtml|", gopher[b"a/index.gph"])
        # There and back again.
        os.remove(self.path("in/a/index.xhtml")), os.remove(self.path("in/b/index.gph"))
        self.run_program("in")
        self.assertIn(b'href="x"', read_tree(self.path("xhtml"))[b"a/index.xhtml"])
        self.assertNotIn(b"mine", read_tree(self.path("gopher"))[b"b/index.gph"])
        make(self.path("in"), {"a": {"index.xhtml": "mine"}})
        self.run_program("in", silent=False)
        self.assertEqual(read_tree(self.path("xhtml"))[b"a/index.xhtml"], b"mine")

    def test_directory_with_the_name_of_the_page(self):
        make(self.path("in"), {"index.xhtml": {"x": "x"}, "a": "a"})
        messages = self.run_program("in", code=1)
        self.assertEqual(messages.count("\n"), 1)
        self.assertTrue(messages.startswith("staticpagegen: in/index.xhtml: "))
        self.assertEqual(read_tree(self.path("xhtml")).keys(), {b"a", b"index.xhtml"})
        self.assertEqual(read_tree(self.path("gopher"))[b"index.xhtml/x"], b"x")
        self.check_web()
        self.check_gopher()

    def test_built_in_templates(self):
        make(self.path("in"), {"d": {"x": "x"}, "a&b": "y"})
        self.run_program("-o", "plain", "in")
        for kind in ("html", "gopher"):
            done = subprocess.run([program, "--print-template", kind], stdout=subprocess.PIPE, check=True)
            make(self.dir, {kind: done.stdout})
        self.run_program("-o", "given", "--html-template", "html", "--gopher-template=gopher", "in")
        self.assertEqual(read_tree(self.path("plain/xhtml")), read_tree(self.path("given/xhtml")))
        self.assertEqual(read_tree(self.path("plain/gopher")), read_tree(self.path("given/gopher")))

    def test_template_errors(self):
        make(self.dir, {"in": {"a": "a"}, "bad": "one\n  {{#files}}{{nmae}}{{/files}}", "open": "{{#files}}\n",
                        "nul": b"a\n\0", "good": "{{title}}"})
        for name, message in (("bad", "bad:2:13: unknown placeholder \"nmae\""),
                              ("open", "open:1:1: the section \"files\" is not closed"),
                              ("nul", "nul:2:1: the template contains a NUL byte"),
                              ("missing", "missing: the template cannot be read: No such file or directory"),
                              ("in", "in: the template cannot be read: Is a directory")):
            for option in ("--html-template", "--gopher-template"):
                self.assertEqual(self.run_program(option, name, "in", code=1), "staticpagegen: %s\n" % message)
                self.assertEqual(sorted(os.listdir(self.dir)), ["bad", "good", "in", "nul", "open"])

    def test_endless_template(self):
        make(self.path("in"), {})
        self.assertEqual(self.run_program("--html-template", "/dev/zero", "in", code=1, **self.little_memory()),
                         "staticpagegen: /dev/zero:1:1: the template contains a NUL byte\n")

    def test_large_template(self):
        make(self.dir, {"in": {"a": "a"}, "large": b"\xff\x01 text\n" * 300000 + b"{{file_count}}"})
        self.run_program("-h", "--html-template", "large", "in")
        self.assertEqual(read_tree(self.path("xhtml"))[b"index.xhtml"], b"\xff\x01 text\n" * 300000 + b"1")


class CommandLine(Case):
    def reject(self, *arguments):
        done = subprocess.run([program, *arguments], cwd=self.dir, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        messages = done.stderr.decode("utf-8", "surrogateescape")
        self.assertEqual(done.returncode, 2, (arguments, messages))
        self.assertIn("--help", messages)
        self.assertRegex(messages, r"^staticpagegen: ")
        self.assertEqual(done.stdout, b"")
        self.assertEqual(os.listdir(self.dir), ["in"])

    def test_rejected(self):
        make(self.path("in"), {"a": "a"})
        for arguments in (
                (), ("",), ("--",), ("in", "in"), ("in", "--", "-x"), ("-x", "in"), ("--bogus", "in"), ("--al", "in"),
                ("-hx", "in"), ("in", "-T"), ("in", "-o"), ("in", "--output"), ("-o", "", "in"), ("--output=", "in"),
                ("--all=yes", "in"), ("--help=x",), ("-H", "html5", "in"), ("-H", "", "in"), ("-G", "gophernicus", "in"),
                ("--gopher-port", "0", "in"), ("--gopher-port", "65536", "in"), ("--gopher-port", "", "in"),
                ("--gopher-port", "70x", "in"), ("--gopher-port", "-1", "in"), ("--gopher-port", " 70", "in"),
                ("--gopher-port", "99999999999999999999999", "in"), ("--gopher-port", "+70", "in"),
                ("-T", "a\nb", "in"), ("-T", "a\tb", "in"), ("-T", "\x7f", "in"), ("-T", "\u0085", "in"),
                ("-U", "", "in"), ("-U", "a/b", "in"), ("-U", "a b", "in"), ("-U", "a\tb", "in"), ("-U", "a|b", "in"),
                ("-U", "a]", "in"), ("-U", "a\n", "in"), ("-U", "a\\", "in"), ("-h", "-U", "a|b", "in"),
                ("--html-template", "", "in"), ("--gopher-template", "in"), ("--print-template", "pdf"),
                ("--print-template",)):
            with self.subTest(arguments):
                self.reject(*arguments)

    def test_information(self):
        for arguments, pattern in ((("-V",), rb"^staticpagegen \d+\.\d+\.\d+\n$"), (("--help",), rb"^Usage: staticpagegen "),
                                   (("in", "-V", "--bogus"), rb"^staticpagegen \d"), (("-hvV",), rb"^staticpagegen \d"),
                                   (("--print-template", "gopher"), rb"^\[1\|\{\{title\}\}")):
            done = subprocess.run([program, *arguments], cwd=self.dir, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.assertEqual((done.returncode, done.stderr), (0, b""))
            self.assertRegex(done.stdout, pattern)
        self.assertEqual(os.listdir(self.dir), [])
        with open("/dev/full", "w") as full:
            done = subprocess.run([program, "--help"], stdout=full, stderr=subprocess.PIPE)
        self.assertEqual(done.returncode, 1)
        self.assertIn(b"No space left", done.stderr)

    def test_help_names_every_option(self):
        text = subprocess.run([program, "--help"], stdout=subprocess.PIPE, check=True).stdout.decode()
        for option in ("-h", "-g", "-H", "-G", "-P", "-T", "-U", "-V", "-v", "--help", "-o", "--output", "-a", "--all",
                       "--html-template", "--gopher-template", "--print-template", "--gopher-port",
                       "--allow-outside-links", "--force"):
            self.assertRegex(text, r"(?m)(^  |, )%s\b" % re.escape(option))

    def test_kinds(self):
        make(self.path("in"), {"d": {"x": "x"}})
        self.run_program("-o", "none", "in")
        expected = read_tree(self.path("none/xhtml")), read_tree(self.path("none/gopher"))
        for i, options in enumerate((["-gh"], ["-hg"], ["-ghg"], ["-hgh"], ["-h", "-g"], ["-g", "-h", "-h"])):
            out = "both%d" % i
            self.run_program(*options, "-o", out, "in")
            self.assertEqual((read_tree(self.path(out, "xhtml")), read_tree(self.path(out, "gopher"))), expected)
        for option, present, absent in (("-h", "xhtml", "gopher"), ("-g", "gopher", "xhtml")):
            self.run_program(option, "-o", option[1:], "in")
            self.assertTrue(os.path.isdir(self.path(option[1:], present)))
            self.assertFalse(os.path.exists(self.path(option[1:], absent)))

    def test_forms_and_places(self):
        make(self.path("-in"), {"x": "x"})
        self.run_program("-gTName", "-Uhost", "--gopher-port=0070", "-H", "xhtml_basic_1-0", "-Ggeomyidae", "--output=a",
                         "--", "-in")
        self.run_program("-g", "./-in", "-T", "Other", "-T", "Name", "-U", "host", "--gopher-port", "70", "-o", "b")
        first = pathlib.Path(self.path("a/gopher/index.gph")).read_text()
        self.assertEqual(first, "[1|Name|/|host|70]\n[0|x|/x|host|70]\n")
        self.assertEqual(first, pathlib.Path(self.path("b/gopher/index.gph")).read_text())
        for host in ("192.0.2.1", "2001:db8::1", "fe80::1%eth0", "a-b.example"):
            self.run_program("-g", "-U", host, "-o", "a", "./-in")
            self.assertIn("|%s|" % host, pathlib.Path(self.path("a/gopher/index.gph")).read_text())

    def test_verbose(self):
        make(self.path("in"), {"d": {"x": "x"}, "y": "y"})
        messages = self.run_program("-v", "-h", "in", silent=False)
        for line in ("xhtml: created", "xhtml/d: created", "xhtml/d/x: created", "xhtml/index.xhtml: created",
                     "xhtml: files copied: 2, pages written: 2, directories created: 1, removed: 0, unchanged: 0"):
            self.assertIn("staticpagegen: %s\n" % line, messages)
        make(self.path("in"), {"y": "new"})
        shutil.rmtree(self.path("in/d"))
        messages = self.run_program("-vv", "-h", "in", silent=False)
        self.assertEqual(messages, "".join("staticpagegen: xhtml%s\n" % line for line in (
            "/y: updated", "/index.xhtml: updated", "/d/index.xhtml: removed", "/d/x: removed", "/d: removed",
            ": files copied: 1, pages written: 1, directories created: 0, removed: 3, unchanged: 0")))
        self.assertEqual(self.run_program("-vv", "-h", "in", silent=False).count("unchanged"), 3)

    def test_nobody_reads_the_messages(self):
        make(self.path("in"), {"a": "a", "bad1": Link("nowhere"), "bad2": Link("nowhere")})
        reading, writing = os.pipe()
        os.close(reading)
        done = subprocess.run([program, "in"], cwd=self.dir, stderr=writing)
        os.close(writing)
        self.assertEqual(done.returncode, 1)
        self.assertEqual(self.check_web(), {b"index.xhtml", b"a"})

    def test_closed_standard_files(self):
        """A message must not end up in a file that took the number of standard error."""
        make(self.path("in"), {"a": "a", "bad": Link("nowhere")})
        done = subprocess.run(["sh", "-c", 'exec "$0" in <&- >&- 2>&-', program], cwd=self.dir)
        self.assertEqual(done.returncode, 1)
        self.assertEqual(read_tree(self.path("xhtml"))[b"a"], b"a")


class Repeated(Case):
    def setUp(self):
        super().setUp()
        make(self.path("in"), {"a.txt": "one", "d": {"b.txt": "two", "e": {"c.txt": "three"}}})
        self.run_program("in")
        self.before = self.snapshot()

    def check_changes(self, web, gopher=None, *arguments, **options):
        """Runs the program and compares which files of the two trees were replaced, added or removed."""
        if not arguments:
            arguments = ("in",)
        messages = self.run_program(*arguments, **options)
        after = self.snapshot()
        gopher = [name.replace("index.xhtml", "index.gph") for name in web] if gopher is None else gopher
        for number, expected in enumerate((web, gopher)):
            self.assertEqual(changed(self.before[number], after[number]), sorted(map(os.fsencode, expected)))
        self.before = after
        self.check_web()
        self.check_gopher()
        return messages

    def test_nothing_changed(self):
        # Without the marks for new files, which go away as soon as the files are some seconds old.
        self.edit_state(lambda text: text.replace(b" r ", b" s "))
        state = self.identity_of_state()
        for _ in range(3):
            self.check_changes([])
        self.assertEqual(self.identity_of_state(), state)

    def identity_of_state(self):
        st = os.stat(self.path(STATE))
        return st.st_ino, st.st_mtime_ns

    def test_file_that_is_not_new_any_more(self):
        """Files that were new are compared with their copies, but not in each run for ever."""
        old = os.path.realpath(os.__file__)
        if os.stat(old).st_ctime > time.time() - 10:
            self.skipTest("there is no old file")
        make(self.path("in"), {"old": Link(old)})
        arguments = ("--allow-outside-links", "in")
        self.run_program(*arguments)
        self.before = self.snapshot()
        self.assertRegex(pathlib.Path(self.path(STATE)).read_bytes(), rb"(?m)^f t s .* old$")
        self.edit_state(lambda text: re.sub(rb"(?m)^f t s (.* old)$", rb"f t r \1", text))
        self.check_changes([], [], *arguments)
        self.assertRegex(pathlib.Path(self.path(STATE)).read_bytes(), rb"(?m)^f t s .* old$")
        # Those that are still new stay marked.
        make(self.path("in"), {"a.txt": "new"})
        self.check_changes(["a.txt"], None, *arguments)
        self.assertRegex(pathlib.Path(self.path(STATE)).read_bytes(), rb"(?m)^f t r .* a\.txt$")

    def test_file_edited(self):
        make(self.path("in"), {"a.txt": "longer than before"})
        self.check_changes(["a.txt"])
        self.assertEqual(read_tree(self.path("xhtml"))[b"a.txt"], b"longer than before")

    def test_edits_that_are_hard_to_see(self):
        path = self.path("in/a.txt")
        for i in range(30):  # the same size, and so fast that the clock may not have moved
            make(self.path("in"), {"a.txt": "%03d" % i})
            self.run_program("in")
            self.assertEqual(read_tree(self.path("xhtml"))[b"a.txt"], b"%03d" % i)
        # The same size, inode and modification time; only the change time is different.
        old = os.stat(path)
        self.edit_state(lambda text: text.replace(b" r ", b" s "))
        time.sleep(0.05)
        make(self.path("in"), {"a.txt": "xyz"})
        os.utime(path, ns=(old.st_atime_ns, old.st_mtime_ns))
        self.assertEqual((os.stat(path).st_ino, os.stat(path).st_mtime_ns), (old.st_ino, old.st_mtime_ns))
        self.run_program("in")
        self.assertEqual(read_tree(self.path("xhtml"))[b"a.txt"], b"xyz")

    def test_edit_within_one_step_of_the_clock(self):
        """All that the state knows about a source file fits, although the content is another one."""
        make(self.path("in"), {"a.txt": "xyz"})
        source = self.stamp(self.path("in/a.txt"))
        for mark in (b"s", b"r"):
            self.edit_state(lambda text: re.sub(rb"f t [rs] (\S+) \S+ a\.txt", b"f t %s \\1 %s a.txt" % (mark, source), text))
            self.run_program("in")
            # Only for a source that was new at that time the content is compared.
            self.assertEqual(read_tree(self.path("xhtml"))[b"a.txt"], b"one" if mark == b"s" else b"xyz")

    def test_every_part_of_a_version_counts(self):
        source = self.stamp(self.path("in/a.txt"))
        for part in range(6):
            numbers = [int(number) for number in re.split(rb"[,.]", source)]
            numbers[part] = (numbers[part] + 1) % 10**9 if part in (3, 5) else numbers[part] + 1
            other = b"%d,%d,%d.%d,%d.%d" % tuple(numbers)
            with self.subTest(other):
                self.edit_state(lambda text: text.replace(source + b" a.txt", other + b" a.txt"))
                self.check_changes(["a.txt"])

    def test_file_added(self):
        make(self.path("in/d"), {"new": "new"})
        self.check_changes(["d/new", "d/index.xhtml"])

    def test_file_deleted(self):
        os.remove(self.path("in/d/b.txt"))
        self.check_changes(["d/b.txt", "d/index.xhtml"])

    def test_directory_added_and_deleted(self):
        make(self.path("in"), {"new": {"x": {"y": {"z": "z"}}}})
        names = ["new", "new/x", "new/x/y", "new/x/y/z", "new/index.xhtml", "new/x/index.xhtml", "new/x/y/index.xhtml",
                 "index.xhtml"]
        self.check_changes(names)
        shutil.rmtree(self.path("in/new"))
        self.check_changes(names)

    def test_new_options(self):
        pages = ["index.xhtml", "d/index.xhtml", "d/e/index.xhtml"]
        self.check_changes(pages, None, "-T", "Title", "in")
        self.check_changes([], None, "-T", "Title", "in")
        self.check_changes([], ["index.gph", "d/index.gph", "d/e/index.gph"], "-T", "Title", "-U", "other", "in")
        make(self.dir, {"template": "<p>{{title}}</p>"})
        self.run_program("--html-template", "template", "-T", "Title", "-U", "other", "in")
        after = self.snapshot()
        self.assertEqual(changed(self.before[0], after[0]), sorted(map(os.fsencode, pages)))
        self.assertEqual(changed(self.before[1], after[1]), [])

    def test_force(self):
        names = ["a.txt", "d/b.txt", "d/e/c.txt", "index.xhtml", "d/index.xhtml", "d/e/index.xhtml"]
        self.check_changes(names, None, "--force", "in")

    def test_output_damaged(self):
        self.edit_state(lambda text: text.replace(b" r ", b" s "))  # new files would be compared anyway
        make(self.path("xhtml"), {"a.txt": "broken", "index.xhtml": "broken"})
        os.remove(self.path("xhtml/d/b.txt"))
        os.remove(self.path("xhtml/d/index.xhtml"))
        shutil.rmtree(self.path("gopher"))
        expected = read_tree(self.path("in"))
        self.run_program("in")
        for kind in ("xhtml", "gopher"):
            tree = read_tree(self.path(kind))
            self.assertEqual({name: tree[name] for name in expected}, expected)
        self.check_web()
        self.check_gopher()

    def test_file_becomes_directory(self):
        os.remove(self.path("in/a.txt"))
        shutil.rmtree(self.path("in/d"))
        make(self.path("in"), {"a.txt": {"x": {"y": "y"}}, "d": "now a file"})
        self.check_changes(["a.txt", "a.txt/x", "a.txt/x/y", "a.txt/index.xhtml", "a.txt/x/index.xhtml", "d", "d/b.txt",
                            "d/e", "d/e/c.txt", "d/index.xhtml", "d/e/index.xhtml", "index.xhtml"])
        shutil.rmtree(self.path("in"))
        make(self.path("in"), {"a.txt": "one", "d": {"b.txt": "two"}})
        self.run_program("in")
        self.assertEqual(read_tree(self.path("xhtml")).keys(),
                         {b"a.txt", b"d", b"d/b.txt", b"index.xhtml", b"d/index.xhtml"})
        self.check_web()

    def test_many_random_changes(self):
        """However the source got into its state, the output is the same as that of a first run."""
        chance = random.Random(7)
        names = ["a", "b", "c.txt", "index.xhtml", "index.gph", "x y", "\udcff", "end.d"]

        def new_entry(depth):
            if depth < 3 and chance.random() < 0.4:
                return {name: new_entry(depth + 1) for name in chance.sample(names, chance.randrange(4))
                        if not name.startswith("index.")}
            return "%d" % chance.randrange(1000)

        def change(directory, depth):
            path = os.path.join(directory, chance.choice(names))
            entries = os.listdir(directory)
            if os.path.isdir(path) and chance.random() < 0.7:
                return change(path, depth + 1)
            if chance.random() < 0.2 and entries:
                return os.rename(os.path.join(directory, chance.choice(entries)), self.path("moved"))
            if os.path.isdir(path):
                shutil.rmtree(path)
            elif os.path.exists(path):
                os.remove(path)
            if chance.random() < 0.8:
                content = new_entry(depth)
                if os.path.basename(path).startswith("index."):
                    content = "<p>%d</p>" % chance.randrange(1000)
                make(directory, {os.path.basename(path): content})

        for step in range(60):
            for _ in range(chance.randrange(1, 4)):
                change(self.path("in"), 0)
                if os.path.lexists(self.path("moved")):
                    target = self.path("in", "moved%d" % chance.randrange(3))
                    subprocess.run(["rm", "-rf", target], check=True)
                    os.rename(self.path("moved"), target)
            kind = chance.choice(["-h", "-g", "-hg"])
            self.run_program(kind, "in", silent=False)
            self.run_program("-o", "fresh%d" % step, kind, "in", silent=False)
            for letter, part in (("h", "xhtml"), ("g", "gopher")):
                if letter in kind:
                    self.assertEqual(read_tree(self.path(part)), read_tree(self.path("fresh%d" % step, part)), step)
        self.run_program("in", silent=False)
        self.check_web()
        self.check_gopher()
        before = self.snapshot()
        self.run_program("in", silent=False)
        self.assertEqual(self.snapshot(), before)

    def test_foreign_files(self):
        """What the program did not make is never replaced or removed."""
        make(self.path("xhtml"), {"mine": "mine", "taken": "mine", "d": {"mine": {"x": "mine"}}, "taken.d": {"x": "mine"},
                                  "file.d": "mine"})
        make(self.path("in"), {"taken": "new", "taken.d": {"y": "new"}, "file.d": {"z": "new"}})
        for options in ((), ("--force",)):
            messages = self.run_program(*options, "in", code=1)
            self.assertEqual([line.split(": ")[1] for line in messages.splitlines()],
                             ["xhtml/file.d", "xhtml/taken", "xhtml/taken.d"])
            tree = read_tree(self.path("xhtml"))
            self.assertEqual({tree[name] for name in (b"mine", b"taken", b"d/mine/x", b"taken.d/x", b"file.d")}, {b"mine"})
            self.assertEqual({link for link, _ in self.link_texts("xhtml/index.xhtml")},
                             {"index.xhtml", "a.txt", "d/index.xhtml"})
        self.assertEqual(read_tree(self.path("gopher"))[b"taken.d/y"], b"new")
        shutil.rmtree(self.path("in/d"))
        for name in ("taken", "taken.d", "file.d"):
            path = self.path("in", name)
            shutil.rmtree(path) if os.path.isdir(path) else os.remove(path)
        state = None
        for _ in range(3):
            self.run_program("in")
            self.assertEqual(read_tree(self.path("xhtml/d")), {b"mine": None, b"mine/x": b"mine"})
            now = os.stat(self.path(STATE)).st_ino
            self.assertIn(state, (None, now))
            state = now
        # As soon as the directory is empty it can go, because the program made it.
        shutil.rmtree(self.path("xhtml/d/mine"))
        self.run_program("in")
        self.assertFalse(os.path.exists(self.path("xhtml/d")))

    def test_foreign_page(self):
        make(self.path("in"), {"n": {"x": "x"}})
        make(self.path("xhtml"), {"n": {}})
        messages = self.run_program("-h", "in", code=1)
        self.assertIn("staticpagegen: xhtml/n: ", messages)
        os.rmdir(self.path("xhtml/n"))
        self.run_program("-h", "in")
        # A page of the user where the page of a directory belongs: it stays, and links to it work.
        os.remove(self.path("in/n/x"))
        make(self.path("in/n"), {"index.xhtml": "own"})
        self.run_program("-h", "in", silent=False)
        self.assertEqual(read_tree(self.path("xhtml/n")), {b"index.xhtml": b"own"})

    def test_deleted_file_that_was_edited_in_the_output(self):
        make(self.path("xhtml"), {"a.txt": "edited by hand"})
        os.remove(self.path("in/a.txt"))
        messages = self.run_program("in", code=1)
        self.assertEqual(messages.count("\n"), 1)
        self.assertTrue(messages.startswith("staticpagegen: xhtml/a.txt: "))
        self.assertEqual(read_tree(self.path("xhtml"))[b"a.txt"], b"edited by hand")
        self.assertFalse(os.path.exists(self.path("gopher/a.txt")))
        self.run_program("in")
        self.assertEqual(read_tree(self.path("xhtml"))[b"a.txt"], b"edited by hand")

    def test_one_kind_leaves_the_other_alone(self):
        make(self.path("in"), {"a.txt": "changed", "new": "new"})
        self.check_changes(["a.txt", "new", "index.xhtml"], [], "-h", "in")
        self.check_changes([], ["a.txt", "new", "index.gph"], "-g", "in")
        self.check_changes([])

    def refuse(self, *arguments):
        before = self.snapshot()
        messages = self.run_program(*arguments, "in", code=1)
        self.assertIn("--output", messages)
        self.assertEqual(self.snapshot(), before)
        return messages

    def test_state_missing_or_damaged(self):
        path = self.path(STATE)
        good = pathlib.Path(path).read_bytes()
        os.remove(path)
        self.assertEqual(self.refuse().count("\n"), 2)
        self.refuse("--force")
        self.refuse("-h")
        self.assertFalse(os.path.exists(path))
        for bad, reason in ((b"", "damaged"), (good[:-1], "damaged"), (good[:200], "damaged"),
                            (good.replace(b"a.txt", b"b.txt"), "damaged"), (b"\0" * 5000, "damaged"),
                            (good.replace(b"state 1", b"state 2"), "version"), (os.urandom(100), "damaged")):
            pathlib.Path(path).write_bytes(bad)
            messages = self.refuse()
            self.assertIn("staticpagegen: %s: ignored; " % STATE, messages)
            self.assertIn(reason, messages)
            self.assertEqual(pathlib.Path(path).read_bytes(), bad)
        # Without output there is nothing to protect.
        shutil.rmtree(self.path("xhtml")), shutil.rmtree(self.path("gopher"))
        os.mkdir(self.path("xhtml"))
        self.run_program("in", silent=False)
        self.before = self.snapshot()
        self.check_changes([])

    def test_huge_state(self):
        """A file full of holes needs no space on the disk, so it must not need its size in memory either."""
        os.truncate(self.path(STATE), 2**40)
        self.assertIn("%s: ignored; it is damaged\n" % STATE, self.run_program("in", code=1, **self.little_memory()))
        self.assertEqual(self.snapshot(), self.before)

    def test_state_is_not_a_file(self):
        os.remove(self.path(STATE))
        make(self.dir, {"victim": "victim", STATE: Link("victim")})
        self.assertIn("symbolic link", self.refuse())
        shutil.rmtree(self.path("xhtml")), shutil.rmtree(self.path("gopher"))
        self.run_program("in", silent=False)
        self.assertEqual(pathlib.Path(self.path("victim")).read_text(), "victim")
        self.assertFalse(os.path.islink(self.path(STATE)))
        os.remove(self.path(STATE))
        os.mkfifo(self.path(STATE))
        self.assertIn("not a regular file", self.refuse())

    @staticmethod
    def stamp(path):
        """A version of a file as it is written in the state."""
        st = os.stat(path)
        return b"%d,%d,%d.%d,%d.%d" % (st.st_ino, st.st_size, *divmod(st.st_mtime_ns, 10**9), *divmod(st.st_ctime_ns, 10**9))

    def edit_state(self, change):
        lines = pathlib.Path(self.path(STATE)).read_bytes().splitlines(keepends=True)
        self.write_state(change(b"".join(lines[1:-1])))

    def write_state(self, lines):
        """Writes a state whose last line is right, as an attacker would."""
        text = b"staticpagegen-state 1\n" + lines
        pathlib.Path(self.path(STATE)).write_bytes(text + b"end %d %08x\n" % (text.count(b"\n"), zlib.crc32(text)))

    def test_hostile_state(self):
        make(self.dir, {"victim": "victim", "in": {"v": "v"}})
        for name in (b"..%2Fvictim", b"%2E%2E%2Fvictim", b"../victim", b"/etc/passwd", b"..", b"d/../../victim"):
            for lines in (b"f t s 1,2,3.4,5.6 - %s\n", b"p 1,2,3.4,5.6 %s\n", b"d %s\nu\n", b"d d\nd ..\np 1,2,3.4,5.6 victim\nu\nu\n",
                          b"?f 1,2,3.4,5.6 %s\n"):
                lines = lines % name if b"%s" in lines else lines
                self.write_state(b"tree web\n" + lines + b"tree gopher\n")
                self.assertIn("damaged", self.refuse())
        # Structure and names are valid, but the entries lead through a link.
        shutil.rmtree(self.path("xhtml/d"))
        os.symlink("..", self.path("xhtml/d"))
        stamp = self.stamp(self.path("victim"))
        for start in (b"", b"unfinished 0123456789abcdef0123456789abcdef\n"):
            self.write_state(start + b"tree web\nd d\nf t s " + stamp + b" - victim\nu\ntree gopher\n")
            self.run_program("-h", "in", code=1)
            self.assertEqual(pathlib.Path(self.path("victim")).read_text(), "victim")

    def test_unfinished_and_then_changed_by_someone(self):
        """A run was killed, and before the next one directories of the output are removed or replaced."""
        def unfinished(text):
            return b"unfinished 0123456789abcdef0123456789abcdef\n" + text

        before = read_tree(self.path("xhtml"))
        self.edit_state(unfinished)
        shutil.rmtree(self.path("xhtml/d"))
        self.run_program("in")
        self.assertEqual(read_tree(self.path("xhtml")), before)
        self.edit_state(unfinished)
        shutil.rmtree(self.path("xhtml/d"))
        make(self.path("xhtml"), {"d": "mine"})
        self.assertIn("staticpagegen: xhtml/d: left out; ", self.run_program("in", code=1))
        self.assertEqual(read_tree(self.path("xhtml"))[b"d"], b"mine")

    def test_locked(self):
        lock = open(self.path(".staticpagegen.lock"), "w")
        fcntl.lockf(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        make(self.path("in"), {"new": "new"})
        done = subprocess.run([program, "in"], cwd=self.dir, stderr=subprocess.PIPE)
        self.assertEqual(done.returncode, 1)
        self.assertIn(b"another run is writing", done.stderr)
        self.assertEqual(self.snapshot(), self.before)
        # The lock file of a run that was killed is no obstacle.
        lock.close()
        self.check_changes(["new", "index.xhtml"])

    def test_lock_that_lost_its_name(self):
        """Another run ends and a third one begins between the moments when this one opens and locks the file."""
        if not STRACE:
            self.skipTest("strace is not there")
        path = self.path(".staticpagegen.lock")
        for delay in (0.3, 3, 30):
            start = time.monotonic()
            run = subprocess.Popen([STRACE, "-o", self.path("trace"), "-e", "trace=fcntl", "-e",
                                    "inject=fcntl:delay_enter=%d:when=4" % (delay * 10**6), program, "in"], cwd=self.dir,
                                   stderr=subprocess.PIPE)
            while run.poll() is None and not os.path.exists(path):
                time.sleep(0.001)
            if run.poll() is not None:
                break
            os.remove(path)
            with open(path, "w") as lock:
                fcntl.lockf(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                in_time = time.monotonic() - start < delay
                messages = run.communicate()[1]
            os.remove(path)
            if in_time:
                self.assertEqual(run.returncode, 1, messages)
                self.assertIn(b"another run is writing", messages)
                return
        self.skipTest("strace may not be used, or the machine is too slow")

    def test_two_runs_at_once(self):
        make(self.path("in"), {"n%d" % i: {"x": "x" * i} for i in range(200)})
        runs = [subprocess.Popen([program, "in"], cwd=self.dir, stderr=subprocess.PIPE) for _ in range(6)]
        codes = [(run.communicate()[1], run.returncode) for run in runs]
        self.assertIn(0, [code for _, code in codes])
        for messages, code in codes:
            self.assertTrue(code == 0 or (code == 1 and b"another run" in messages), messages)
        self.run_program("in")
        self.assertEqual(len(self.check_web()), 200 * 2 + 1 + 2 + 3)

    def test_names_that_are_reserved(self):
        for name in (".staticpagegen.lock", ".staticpagegen.state.new"):
            make(self.dir, {name: "mine"})
            done = subprocess.run([program, "in"], cwd=self.dir, stderr=subprocess.PIPE)
            self.assertEqual(done.returncode, 1)
            self.assertIn(b"move it away", done.stderr)
            self.assertEqual(pathlib.Path(self.path(name)).read_text(), "mine")
            os.remove(self.path(name))
        # The beginning of a state file that could not be completed is nobody else's.
        make(self.dir, {".staticpagegen.state.new": "staticpagegen-sta"})
        self.run_program("in")
        # Names that only look like temporary ones belong to the user.
        name = ".staticpagegen-0123456789abcdef0123456789abcdef-1.tmp"
        make(self.path("xhtml"), {name: "mine"})
        done = subprocess.run([program, "in"], cwd=self.dir, stderr=subprocess.PIPE)
        self.assertEqual((done.returncode, done.stderr), (0, b""))
        self.assertEqual(pathlib.Path(self.path("xhtml", name)).read_text(), "mine")


class Failures(Case):
    def test_write_error(self):
        """The limit for file sizes makes a write fail in the middle of a file."""
        make(self.path("in"), {"big": "old" * 1000, "small": "small", "never": "x"})
        self.run_program("in")
        make(self.path("in"), {"big": "new" * 40000, "small": "changed", "other": "y" * 100000})
        before = read_tree(self.path("xhtml"))[b"big"]

        def limit():
            resource.setrlimit(resource.RLIMIT_FSIZE, (20480, 20480))

        for _ in range(2):
            messages = self.run_program("in", code=1, preexec_fn=limit)
            self.assertEqual([line.split(": ")[1] for line in messages.splitlines()],
                             ["xhtml/big", "xhtml/other", "gopher/big", "gopher/other"])
            self.assertIn("xhtml/big: cannot be written: File too large; the output of an earlier run stays", messages)
            self.assertIn("xhtml/other: cannot be written: File too large; left out", messages)
            tree = read_tree(self.path("xhtml"))
            self.assertEqual((tree[b"big"], tree[b"small"], tree.get(b"other")), (before, b"changed", None))
            self.assertEqual(self.check_web(), {b"index.xhtml", b"big", b"small", b"never"})
            self.check_gopher()
        self.run_program("in")
        self.assertEqual(read_tree(self.path("xhtml"))[b"big"], b"new" * 40000)

    def test_page_cannot_be_written(self):
        make(self.path("in"), {"d": {"f%d" % i: "x" for i in range(300)}, "a": "a"})

        def limit():
            resource.setrlimit(resource.RLIMIT_FSIZE, (9000, 9000))

        # The state gets too large as well; the run ends, and the next one completes the output.
        done = subprocess.run([program, "-h", "in"], cwd=self.dir, stderr=subprocess.PIPE, preexec_fn=limit)
        self.assertEqual(done.returncode, 1)
        self.assertIn(b"File too large", done.stderr)
        self.run_program("-h", "in")
        self.assertEqual(len(self.check_web()), 303)

    def test_template_makes_a_page_too_large(self):
        """Only one page fails. Its directory is not listed, because the link would lead nowhere."""
        make(self.path("in"), {"many": {"f%d" % i: "x" for i in range(30)}, "few": {"x": "x"}})
        make(self.dir, {"template": "{{#entries}}<a href='{{url}}'>{{name}}</a>\n%s{{/entries}}" % ("-" * 600)})

        def limit():
            resource.setrlimit(resource.RLIMIT_FSIZE, (16000, 16000))

        messages = self.run_program("-h", "--html-template", "template", "in", code=1, preexec_fn=limit)
        self.assertEqual(messages, "staticpagegen: xhtml/many/index.xhtml: cannot be written: File too large; the "
                                   "directory has no page and is not listed\n")
        self.assertEqual([link for link, _ in self.link_texts("xhtml/index.xhtml")], ["few/index.xhtml"])
        self.run_program("-h", "in")
        self.assertEqual(len(self.check_web()), 30 + 1 + 3)

    def run_as_nobody(self, *arguments):
        """Permissions mean nothing to root, so the program runs as another user if the tests run as root."""
        if os.getuid() != 0:
            return self.run_program(*arguments, code=1)
        subprocess.run(["chown", "-R", str(NOBODY), self.dir], check=True)
        # The program is started through an open file, because the way to it may be closed for that user.
        fd = os.open(program, os.O_RDONLY)

        def become_nobody():
            os.setgroups([])
            os.setgid(NOBODY)
            os.setuid(NOBODY)

        done = subprocess.run([program, *arguments], executable="/proc/self/fd/%d" % fd, pass_fds=[fd], cwd=self.dir,
                              stderr=subprocess.PIPE, preexec_fn=become_nobody, env={**os.environ, "HOME": "/"})
        os.close(fd)
        messages = done.stderr.decode()
        self.assertEqual(done.returncode, 1, messages)
        self.check_no_leftovers(self.dir)
        return messages

    def test_unreadable(self):
        make(self.path("in"), {"file": "file", "locked": "locked", "dir": {"x": "x"}, "closed": {"y": "y"},
                               "listed": {"z": "z"}, "page": {"index.xhtml": "own", "p": "p"}})
        os.chmod(self.path("in/locked"), 0)
        os.chmod(self.path("in/closed"), 0)
        os.chmod(self.path("in/listed"), 0o400)  # names can be read, but nothing else
        os.chmod(self.path("in/page/index.xhtml"), 0)
        for _ in range(2):
            messages = self.run_as_nobody("-h", "in")
            self.assertEqual(messages, "".join(
                "staticpagegen: in/%s: cannot be read: Permission denied; left out\n" % name
                for name in ("closed", "listed", "locked", "page/index.xhtml")))
            # The page of the user cannot be read, so the directory gets a generated one.
            self.assertEqual(self.check_web(), {b"index.xhtml", b"file", b"dir/index.xhtml", b"dir/x", b"page/index.xhtml",
                                                b"page/p"})
        for name in ("locked", "closed", "listed", "page/index.xhtml"):
            os.chmod(self.path("in", name), 0o700)
        self.run_program("-h", "in", silent=False)
        self.assertEqual(len(read_tree(self.path("xhtml"))), 3 + 4 + 3 * 2 + 2)

    def test_unreadable_later(self):
        """What was published before stays and stays listed."""
        make(self.path("in"), {"locked": "old", "closed": {"y": {"z": "z"}}, "gone": "x"})
        self.run_program("in")
        before = self.snapshot()
        make(self.path("in"), {"locked": "new"})
        os.remove(self.path("in/gone"))
        os.chmod(self.path("in/locked"), 0)
        os.chmod(self.path("in/closed"), 0)
        messages = self.run_as_nobody("in")
        self.assertEqual(messages, "".join(
            "staticpagegen: in/%s: cannot be read: Permission denied; the output of an earlier run stays\n" % name
            for name in ("closed", "locked")))
        after = self.snapshot()
        # Giving the files to another user changes the inode, so only the content is compared here.
        self.assertEqual(sorted(before[0].keys() - after[0].keys()), [b"gone"])
        tree = read_tree(self.path("xhtml"))
        self.assertEqual((tree[b"locked"], tree[b"closed/y/z"]), (b"old", b"z"))
        self.assertEqual(self.check_web(), {b"index.xhtml", b"locked", b"closed/index.xhtml", b"closed/y/index.xhtml",
                                            b"closed/y/z"})
        self.check_gopher()
        os.chmod(self.path("in/locked"), 0o600)
        os.chmod(self.path("in/closed"), 0o700)
        self.run_program("in")
        self.assertEqual(read_tree(self.path("xhtml"))[b"locked"], b"new")

    def test_kind_changed_and_unreadable(self):
        """What was a file is a directory now, or the other way round, but cannot be read."""
        make(self.path("in"), {"file": "file", "dir": {"x": "x"}, "shut": {"f": "f", "d": {"y": "y"}},
                               "link-f": Link("shut/f"), "link-d": Link("shut/d")})
        self.run_program("in")
        os.remove(self.path("in/file"))
        shutil.rmtree(self.path("in/dir"))
        make(self.path("in"), {"file": {"z": "z"}, "dir": "new"})
        for name in ("file", "dir", "shut"):
            os.chmod(self.path("in", name), 0)
        before = read_tree(self.path("xhtml"))
        for _ in range(2):
            messages = self.run_as_nobody("in")
            self.assertEqual(messages, "".join(
                "staticpagegen: in/%s: cannot be read: Permission denied; the output of an earlier run stays\n" % name
                for name in ("dir", "file", "link-d", "link-f", "shut")))
            self.assertEqual(read_tree(self.path("xhtml")), before)
            self.check_web()
            self.check_gopher()
        # Without an earlier run there is nothing that could stay.
        messages = self.run_as_nobody("-o", "in/../fresh", "in")
        self.assertEqual(messages.count("left out"), 5)
        self.assertEqual(read_tree(self.path("fresh/xhtml")).keys(), {b"index.xhtml"})
        for name in ("file", "dir", "shut"):
            os.chmod(self.path("in", name), 0o700)
        self.run_program("in")
        self.assertEqual(set(read_tree(self.path("xhtml"))) - set(before), {b"file/index.xhtml", b"file/z"})

    def test_killed_and_then_changed_by_someone(self):
        """A file of the user that takes an announced name is not mistaken for one of the program."""
        make(self.path("in"), {"a": "a", "d": {"b": "b"}})
        self.run_program("-h", "in")
        make(self.path("xhtml"), {"mine": "mine", "dir": {"x": "mine"}})
        token = b"0123456789abcdef0123456789abcdef"
        text = (b"staticpagegen-state 1\nunfinished " + token + b"\ntree web\n?f 1,4,3.4,5.6 a\n?d 1 d\n?f 2,1,3.4,5.6 b\nu\n"
                b"?d 1 dir\n?f 1,4,3.4,5.6 x\nu\n?f 1,4,3.4,5.6 mine\n")
        pathlib.Path(self.path(STATE)).write_bytes(text + b"end %d %08x\n" % (text.count(b"\n"), zlib.crc32(text)))
        temporary = ".staticpagegen-%s-" % token.decode()
        make(self.path("xhtml"), {temporary + "1.tmp": "half", temporary + "2.tmp": {"n": {"m": {}}},
                                  ".staticpagegen-other-1.tmp": "mine"})
        messages = self.run_program_with_leftover("-h", "in")
        # None of the numbers fit, so everything there counts as foreign.
        self.assertEqual([line.split(": ")[1] for line in messages.splitlines()], ["xhtml/a", "xhtml/d", "xhtml/index.xhtml"])
        self.assertEqual({name for name in read_tree(self.path("xhtml"))},
                         {b"a", b"d", b"d/b", b"d/index.xhtml", b"index.xhtml", b"mine", b"dir", b"dir/x",
                          b".staticpagegen-other-1.tmp"})

    def run_program_with_leftover(self, *arguments):
        done = subprocess.run([program, *arguments], cwd=self.dir, stderr=subprocess.PIPE)
        self.assertEqual(done.returncode, 1, done.stderr)
        return done.stderr.decode()


class Stopped(Case):
    """Runs with many files that are stopped at some moment. Faults does the same at exact places, but with few files."""

    IN_MEMORY = True

    def large_source(self):
        make(self.path("in"), {"a%03d" % i: "x" * i for i in range(150)})
        make(self.path("in"), {"d%03d" % i: {"e": {"f": "f"}} for i in range(40)})

    def stop_with(self, number, delays):
        """Stops runs at different moments. Returns how many ended before the signal came."""
        self.large_source()
        self.run_program("-o", "expected", "in")
        completed = 0
        for delay in delays:
            for change in range(2):
                run = subprocess.Popen([program, "in"], cwd=self.dir, stderr=subprocess.PIPE)
                # The lock shows that the program has got as far as to handle signals.
                while run.poll() is None and not os.path.exists(self.path(".staticpagegen.lock")):
                    time.sleep(0.0005)
                time.sleep(delay)
                run.send_signal(number)
                messages = run.communicate()[1]
                if run.returncode == 0:
                    completed += 1
                elif number == signal.SIGKILL:
                    self.assertEqual(run.returncode, -number)
                else:
                    self.assertEqual(run.returncode, 1, messages)
                    self.assertIn(b"interrupted", messages)
                    self.check_no_leftovers(self.dir)
                # Every file that has its final name is complete.
                for kind in ("xhtml", "gopher"):
                    for name, content in read_tree(self.path(kind)).items():
                        if os.path.basename(name).startswith((b"a", b"f")):
                            with open(os.path.join(os.fsencode(self.path("in")), name), "rb") as f:
                                self.assertEqual(content, f.read())
                if change:
                    self.run_program("in")
                    for kind in ("xhtml", "gopher"):
                        self.assertEqual(read_tree(self.path(kind)), read_tree(self.path("expected", kind)))
                    shutil.rmtree(self.path("xhtml")), shutil.rmtree(self.path("gopher"))
        return completed

    def delays(self, count):
        self.large_source()
        start = time.monotonic()
        self.run_program("-o", "timing", "in")
        whole = time.monotonic() - start
        return [whole * (i + 0.5) / count for i in range(count)]

    def test_killed(self):
        self.assertLess(self.stop_with(signal.SIGKILL, self.delays(6)), 12)

    def test_interrupted(self):
        self.assertLess(self.stop_with(signal.SIGTERM, self.delays(3)), 6)
        self.stop_with(signal.SIGINT, [0, 0.01])


class Faults(Case):
    """strace ends the program at each system call that changes something, or lets single calls fail."""

    IN_MEMORY = True

    CHANGES = ("mkdirat", "openat", "write", "linkat", "unlinkat", "renameat,renameat2")
    OTHERS = ("utimensat", "close", "read", "getdents64", "newfstatat,fstatat64,statx")
    BEFORE = {"stays": "1", "edited": "old", "gone": "x", "file": "was a file", "dir": {"was": {"a": "directory"}},
              "own": {"index.xhtml": "<p>mine</p>"}}
    AFTER = {"stays": "1", "edited": "new", "added": "a", "file": {"now": {"a": "directory"}}, "dir": "now a file",
             "own": {"x": "x"}}

    def setUp(self):
        super().setUp()
        if not STRACE or not self.strace_works():
            self.skipTest("strace is not there or may not be used")
        # With this, only the calls in question are stopped and not all. Signals get lost then, so it is for errors only.
        self.quick = ["-f", "--seccomp-bpf"] if self.strace_works("-f", "--seccomp-bpf") else []
        os.remove(self.path("trace"))
        make(self.path("before"), self.BEFORE)
        make(self.path("in"), self.AFTER)

    def strace_works(self, *options):
        return subprocess.run([STRACE, *options, "-o", self.path("trace"), "true"],
                              stderr=subprocess.DEVNULL).returncode == 0

    def prepare(self, *options):
        self.options = options
        self.run_program(*options, "-o", "old", "before", silent=False)
        self.run_program(*options, "-o", "new", "in")
        self.old = self.trees("old")
        self.new = self.trees("new")

    def trees(self, base):
        return [read_tree(self.path(base, kind)) for kind in ("xhtml", "gopher")]

    def update(self, *options):
        """Updates a fresh copy of the old output while strace looks on."""
        shutil.rmtree(self.path("out"), ignore_errors=True)
        subprocess.run([program, *self.options, "-o", "out", "before"], cwd=self.dir, stderr=subprocess.DEVNULL, check=True)
        # Leaks cannot be looked for in a program that is traced.
        environment = {**os.environ, "ASAN_OPTIONS": os.environ.get("ASAN_OPTIONS", "") + ":detect_leaks=0"}
        if not any(":signal=" in option for option in options):
            options = (*self.quick, *options)
        return subprocess.run([STRACE, "-o", self.path("trace"), *options, program, *self.options, "-o", "out", "in"],
                              cwd=self.dir, stderr=subprocess.PIPE, env=environment, timeout=60)

    def traced(self):
        """The calls in the trace, without the process numbers that strace may put before them."""
        return [line.lstrip("0123456789 ")
                for line in pathlib.Path(self.path("trace")).read_text(errors="replace").splitlines()]

    def numbers(self, calls, wanted):
        """The numbers of the calls that the program itself makes, and not the system before it begins."""
        done = self.update("-e", "trace=rt_sigaction," + calls)
        self.assertEqual(done.returncode, 0, done.stderr)
        lines = self.traced()
        first = next(i for i, line in enumerate(lines) if line.startswith("rt_sigaction(SIGPIPE"))
        names = tuple(name.strip("?") + "(" for name in calls.split(","))
        ours = [(i > first, line) for i, line in enumerate(lines) if line.startswith(names)]
        return [number for number, (started, line) in enumerate(ours, 1) if started and wanted(line)]

    def each_call(self, groups, what, examine, wanted=lambda line: True):
        for group in groups:
            calls = ",".join("?" + name for name in group.split(","))
            for number in self.numbers(calls, wanted):
                with self.subTest(calls=calls, number=number):
                    done = self.update("-e", "trace=" + calls, "-e", "inject=%s:%s:when=%d" % (calls, what, number))
                    # Every file that has its final name is complete, either the old or the new one.
                    for old, new, now in zip(self.old, self.new, self.trees("out")):
                        for name, content in now.items():
                            base = os.path.basename(name)
                            if content is not None and not base.startswith((b".staticpagegen-", b"index.")):
                                self.assertIn(content, (old.get(name), new.get(name)), name)
                    # Between the removal of a file and the arrival of a directory of the same name there is nothing.
                    self.check_web("out/xhtml", complete=False, broken=("file", "dir"))
                    examine(done)
                    # The next run needs no help.
                    done = subprocess.run([program, *self.options, "-o", "out", "in"], cwd=self.dir,
                                          stderr=subprocess.PIPE)
                    self.assertEqual((done.returncode, done.stderr), (0, b""))
                    self.assertEqual(self.trees("out"), self.new)
                    self.assertEqual(sorted(os.listdir(self.path("out"))), sorted(os.listdir(self.path("new"))))

    def test_killed_at_each_change(self):
        codes = []
        self.prepare()
        # Opening a file changes nothing unless it is created, so the end at such a call is the end at the next change.
        self.each_call(self.CHANGES, "signal=KILL", lambda done: codes.append(done.returncode),
                       lambda line: not line.startswith("openat(") or "O_CREAT" in line)
        self.assertGreater(len(codes), 50)
        self.assertNotIn(0, codes)

    def test_no_hard_links(self):
        """Some file systems do not know them."""
        self.prepare()
        done = self.update("-e", "trace=linkat", "-e", "inject=linkat:error=EPERM")
        self.assertEqual((done.returncode, done.stderr), (0, b""))
        self.assertIn("EPERM", pathlib.Path(self.path("trace")).read_text())
        self.assertEqual(self.trees("out"), self.new)
        self.check_no_leftovers(self.path("out"))

    def test_source_that_never_stands_still(self):
        """Each read is slowed down, so that the file is changed for sure while it is copied."""
        script = "import sys\nwhile True:\n    open(sys.argv[1], sys.argv[2]).write(b'y')\n"
        path = self.path("source/log")
        for mode in ("ab", "r+b"):  # the file grows, or keeps its size
            shutil.rmtree(self.path("source"), ignore_errors=True)
            make(self.path("source"), {"log": "x" * 10**6, "a": "a"})
            before = os.stat(path).st_mtime_ns
            writer = subprocess.Popen([sys.executable, "-c", script, path, mode])
            try:
                while os.stat(path).st_mtime_ns == before:
                    time.sleep(0.001)
                done = subprocess.run([STRACE, *self.quick, "-o", self.path("trace"), "-e", "trace=read", "-e",
                                       "inject=read:delay_enter=20000", program, "-h", "-o", "still", "source"],
                                      cwd=self.dir, stderr=subprocess.PIPE, timeout=60,
                                      env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})
            finally:
                writer.kill()
                writer.wait()
            self.assertEqual((done.returncode, done.stderr),
                             (1, b"staticpagegen: source/log: cannot be read: it changes all the time; left out\n"))
            self.assertEqual(self.check_web("still/xhtml"), {b"index.xhtml", b"a"})

    def test_error_when_a_file_is_closed(self):
        """Some file systems report only then that there is no space left. Every file that was written counts."""
        self.prepare()
        self.update("-e", "trace=openat,close")
        written, numbers, closed = set(), [], 0
        for line in self.traced():
            if line.startswith("openat(") and "O_CREAT" in line and ".staticpagegen.lock" not in line:
                written.add(line.split(" = ")[-1].strip())
            elif line.startswith("close("):
                closed += 1
                fd = line[len("close("):].split(")")[0]
                if fd in written:
                    written.remove(fd)
                    numbers.append(closed)
        self.assertGreater(len(numbers), 10)
        for number in numbers:
            with self.subTest(number=number):
                done = self.update("-e", "trace=close", "-e", "inject=close:error=ENOSPC:when=%d" % number)
                self.assertEqual(done.returncode, 1)
                self.assertRegex(done.stderr, b"cannot be written: No space left on device")

    def test_foreign_files_that_appear_late(self):
        """The first look at a name finds nothing, as if the file of the user had been made a moment later."""
        def plant():
            for name in ("late", "source"):
                shutil.rmtree(self.path(name), ignore_errors=True)
            os.mkdir(self.path("late"))
            make(self.path("source"), {"d": {"x": "x"}, "e": {"y": "y"}})
            self.run_program("-h", "-o", "late", "source")
            make(self.path("source"), {"a": "a", "f": {"z": "z"}, "g": {"z": "z"}})
            make(self.path("late/xhtml"), mine)

        mine = {"a": "mine", "f": {"mine": "mine"}, "g": "mine"}
        hidden = 0
        for error in ("EEXIST", "EPERM"):
            number = 0
            while True:
                number += 1
                plant()
                done = subprocess.run([STRACE, *self.quick, "-o", self.path("trace"), "-e",
                                       "trace=linkat,?newfstatat,?fstatat64,?statx", "-e",
                                       "inject=?newfstatat,?fstatat64,?statx:error=ENOENT:when=%d" % number,
                                       *(("-e", "inject=linkat:error=EPERM") if error == "EPERM" else ()),
                                       program, "-h", "-o", "late", "source"], cwd=self.dir, stderr=subprocess.PIPE,
                                      env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})
                hit = [line for line in self.traced() if "INJECTED" in line and not line.startswith("linkat")]
                if not hit:
                    break
                tree = read_tree(self.path("late/xhtml"))
                self.assertEqual((tree[b"a"], tree[b"f/mine"], tree[b"g"]), (b"mine",) * 3, (hit, done.stderr))
                # An entry of the source that is gone when it is looked at has just been deleted. That is no problem.
                self.assertNotIn(b"source/", done.stderr)
                hidden += b"did not make" in done.stderr
        self.assertGreater(hidden, 10)

    def test_problems_are_reported_once(self):
        """The page of `d` cannot get its name, so the page above is written again without a link to it."""
        make(self.path("source"), {"d": {"x": "x"}, "tab\t": "x", "end\\": "x"})
        lost = 0
        for number in range(1, 13):
            done = subprocess.run([STRACE, *self.quick, "-o", self.path("trace"), "-e", "trace=linkat,?renameat,?renameat2",
                                   "-e", "inject=linkat:error=EPERM", "-e",
                                   "inject=?renameat,?renameat2:error=EIO:when=%d" % number, program, "-g", "-o",
                                   "once%d" % number, "source"], cwd=self.dir, stderr=subprocess.PIPE,
                                  env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})
            lines = done.stderr.decode().splitlines()
            self.assertEqual(sorted(lines), sorted(set(lines)))
            if any("/d/index.gph: cannot get its name" in line for line in lines):
                lost += 1
                self.assertEqual(read_tree(self.path("once%d/gopher" % number))[b"index.gph"],
                                 b"[1|Page|/|server|port]\n")
        self.assertEqual(lost, 1)

    def test_interrupt_ends_soon(self):
        """Neither the source is read to its end first, nor everything removed that has to go."""
        make(self.path("source"), {"d%d" % i: {"x": "x"} for i in range(30)})
        self.run_program("-h", "-o", "many", "source")
        for call, most in (("getdents64", 6), ("unlinkat", 8)):
            if call == "unlinkat":
                shutil.rmtree(self.path("source"))
                make(self.path("source"), {"e": {}})
            done = subprocess.run([STRACE, "-o", self.path("trace"), "-e", "trace=" + call, "-e",
                                   "inject=%s:signal=TERM:when=4" % call, program, "-h", "-o", "many", "source"],
                                  cwd=self.dir, stderr=subprocess.PIPE, env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})
            self.assertEqual((done.returncode, done.stderr),
                             (1, b"staticpagegen: interrupted; run it again to complete the output\n"))
            self.assertLessEqual(sum(line.startswith(call) for line in self.traced()), most)
        self.run_program("-h", "-o", "many", "source")
        self.assertEqual(read_tree(self.path("many/xhtml")).keys(), {b"index.xhtml", b"e", b"e/index.xhtml"})
        # Started with nohup, the program does not care about the signal.
        done = subprocess.run([STRACE, "-o", self.path("trace"), "-e", "trace=getdents64", "-e",
                               "inject=getdents64:signal=HUP:when=2", program, "-h", "-o", "many", "source"],
                              cwd=self.dir, stderr=subprocess.PIPE, env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"},
                              preexec_fn=lambda: signal.signal(signal.SIGHUP, signal.SIG_IGN))
        self.assertEqual((done.returncode, done.stderr), (0, b""))

    def test_error_of_each_call(self):
        codes = []

        def examine(done):
            codes.append(done.returncode)
            self.assertIn(done.returncode, (0, 1), done.stderr)
            self.assertEqual(done.returncode == 1, b"No space left" in done.stderr, done.stderr)
            if b"cannot be removed" not in done.stderr:
                self.check_no_leftovers(self.path("out"))
            if done.returncode == 0:
                self.assertEqual(self.trees("out"), self.new)

        self.prepare("-h")
        self.each_call(self.CHANGES + self.OTHERS, "error=ENOSPC", examine)
        self.assertGreater(codes.count(1), 50)


def main():
    global program
    arguments = sys.argv[1:]
    if not arguments:
        sys.exit(__doc__)
    program = os.path.abspath(arguments.pop(0))
    if arguments == ["--regenerate"]:
        case = Golden()
        case.setUp()
        try:
            case.regenerate()
        finally:
            case.doCleanups()
        return
    unittest.main(argv=[sys.argv[0], *arguments])


if __name__ == "__main__":
    main()
