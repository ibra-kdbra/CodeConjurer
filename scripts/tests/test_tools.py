"""Tests for the repository tools. Run: python3 -m unittest discover scripts/tests"""
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import conjure  # noqa: E402
import order  # noqa: E402


def project(**changes):
    base = {"dir": "Demo", "title": "Demo", "category": "tools", "status": "tested",
            "build": "cmake", "summary": "A demo."}
    return {**base, **changes}


def manifest(*projects):
    return {"categories": {"tools": "Tools"}, "projects": list(projects)}


class Manifest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / "Demo").mkdir()
        (self.root / "Demo" / "README.md").write_text("# Demo\n")

    def problems(self, *projects):
        return conjure.validate_manifest(manifest(*projects), self.root)

    def test_valid(self):
        self.assertEqual(self.problems(project()), [])

    def test_unlisted_directory_is_reported(self):
        (self.root / "Forgotten").mkdir()
        self.assertTrue(any("Forgotten" in p for p in self.problems(project())))

    def test_each_kind_of_mistake_is_reported(self):
        for changes, expected in (
                ({"dir": "Gone"}, "does not exist"), ({"category": "x"}, "unknown category"),
                ({"status": "great"}, "unknown status"), ({"build": "bazel"}, "unknown build system"),
                ({"summary": ""}, "'summary' is missing"),
                ({"summary": ""}, "'summary' is missing"), ({"build": "none"}, "nothing to build"),
                ({"status": "manual"}, "needs a 'reason'"), ({"build": "script"}, "needs 'commands'")):
            with self.subTest(changes):
                self.assertTrue(any(expected in p for p in self.problems(project(**changes))))

    def test_duplicates(self):
        self.assertTrue(any("twice" in p for p in self.problems(project(), project())))

    def test_the_real_manifest(self):
        self.assertEqual(conjure.validate_manifest(conjure.load_manifest()), [])


class Selection(unittest.TestCase):
    data = manifest(project(), project(dir="Chess_Engine", title="Chess Engine"),
                    project(dir="Chess_3D", title="Chess 3D"))

    def test_by_directory_title_and_unique_part(self):
        for name in ("Chess_Engine", "chess engine", "engine", "Chess_Engine/"):
            self.assertEqual(conjure.find_project(self.data, name)["dir"], "Chess_Engine")

    def test_ambiguous_or_unknown(self):
        for name in ("chess", "nothing", ""):
            with self.assertRaises(conjure.ConjureError):
                conjure.find_project(self.data, name)


class Plan(unittest.TestCase):
    root = Path("/repo")

    def commands(self, with_tests=True, variant=None, **changes):
        steps = conjure.plan(project(**changes), variant or conjure.Variant(jobs=2), with_tests, self.root)
        return [" ".join(command) for command, _ in steps]

    def test_cmake_runs_ctest_and_refuses_an_empty_suite(self):
        commands = self.commands()
        self.assertIn("/repo/build/Demo/release", commands[0])
        self.assertIn("--no-tests=error", commands[-1])

    def test_no_tests_without_request_or_without_suite(self):
        self.assertNotIn("ctest", " ".join(self.commands(with_tests=False)))
        self.assertNotIn("ctest", " ".join(self.commands(status="builds")))

    def test_output_never_lands_in_the_project(self):
        for system in ("cmake", "make", "meson"):
            for _, cwd in conjure.plan(project(build=system), conjure.Variant(), True, self.root):
                self.assertNotEqual(cwd, self.root / "Demo")

    def test_sanitizer_variant(self):
        variant = conjure.Variant(sanitize="address,undefined", compiler="clang")
        self.assertEqual(variant.tag, "debug-clang-address+undefined")
        self.assertIn("-fsanitize=address,undefined", self.commands(variant=variant)[0])
        self.assertEqual(variant.environment()["CXX"], "clang++")
        with self.assertRaises(conjure.ConjureError):
            conjure.Variant(sanitize="address; rm")


class Links(unittest.TestCase):
    def test_only_missing_relative_targets_are_reported(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / "a b.md").write_text("## A *part*, with [link](x)\n## Same\n## Same\n```\n# code\n```\n")
            page = root / "README.md"
            page.write_text("[ok](./a%20b.md#a-part-with-link) [web](https://example.org) [here](#top)\n"
                            '<a id="top"></a> [second](a%20b.md#same-1) [none](a%20b.md#code) [no](#same)\n'
                            '[gone](./gone.md) <img src="gone.png"> `[code](no.md)`\n'
                            "```\n[code](no.md)\n```\n")
            self.assertEqual(conjure.broken_links(page), ["a%20b.md#code", "#same", "./gone.md", "gone.png"])


class Documentation(unittest.TestCase):
    def test_slugs_match_github(self):
        for title, slug in (("Dump C++", "dump-c"), ("Chess 3D", "chess-3d"),
                            ("Beneficial-C programming", "beneficial-c-programming")):
            self.assertEqual(order.slugify(title), slug)

    def test_headers_use_the_manifest_title(self):
        text = "### [Chess 3 D](./Chess_3D)\n### [X](./Dump_c%2B%2B/)\n"
        projects = [project(dir="Chess_3D", title="Chess 3D"), project(dir="Dump_c++", title="Dump C++")]
        self.assertEqual(order.normalize_headers(text, projects),
                         "### [Chess 3D](./Chess_3D)\n### [Dump C++](./Dump_c%2B%2B/)\n")

    def test_regions(self):
        text = "a\n<!-- TOC START -->\nold\n<!-- TOC END -->\nb"
        self.assertEqual(order.replace_region(text, "TOC", r"new \1"),
                         "a\n<!-- TOC START -->\nnew \\1\n<!-- TOC END -->\nb")
        with self.assertRaises(ValueError):
            order.replace_region("no markers", "TOC", "x")

    def test_overview_repeats_the_readme_with_links_for_the_wiki(self):
        readme = ("### [Dump C++](./Dump_c%2B%2B)\n\nSee [here](./Dump_c%2B%2B/a.md) and `[code](./b)`.\n"
                  '<img src="./Dump_c%2B%2B/a.png">\n```\n# [c](./d)\n```\n\n<div align="right">\nback\n</div>\n\n#\n\n'
                  "### [Next](./Next)\n\nother\n")
        text = order.build_overview(readme, [project(dir="Dump_c++", title="Dump C++", programs=["abidump"])])
        self.assertIn("## Dump C++\n", text)
        self.assertIn("**Programs**: `abidump`", text)
        self.assertIn(f"See [here]({order.REPOSITORY}/blob/main/Dump_c%2B%2B/a.md) and `[code](./b)`.", text)
        self.assertIn(f'<img src="{order.RAW}/Dump_c%2B%2B/a.png">', text)
        self.assertIn("```\n# [c](./d)\n```", text)
        for other in ("back", "Next", "other"):
            self.assertNotIn(other, text)
        with self.assertRaises(ValueError):
            order.section(readme, "Dump")

    def test_all_projects_are_in_the_table_once(self):
        projects = [project(dir=f"P{i}", title=f"P{i:02}") for i in range(7)]
        table = order.build_toc_table(projects)
        for entry in projects:
            self.assertEqual(table.count(f">{entry['title']}</a>"), 1)


class CommandLine(unittest.TestCase):
    def run_tool(self, *arguments):
        return subprocess.run([sys.executable, str(conjure.ROOT / "scripts" / "conjure.py"), *arguments],
                              capture_output=True, text=True, check=False)

    def test_list_is_valid_json(self):
        result = self.run_tool("list", "--json")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(json.loads(result.stdout))

    def test_errors_are_messages(self):
        for arguments in (("build",), ("build", "no-such-project"), ("info", "no-such-project"),
                          ("test", "--category", "no-such-category"), ("build", "--all", "Chess_Engine")):
            result = self.run_tool(*arguments)
            self.assertEqual(result.returncode, 2, arguments)
            self.assertTrue(result.stderr.startswith("conjure: "), result.stderr)


if __name__ == "__main__":
    unittest.main()
