"""Do the tests notice a fault? Each case puts one into a copy of the sources and expects that certain tests fail."""

import os
import subprocess
import sys
import tempfile
import unittest

from harness import ROOT, needs, main

HERE = os.path.dirname(os.path.abspath(__file__))


@needs("cc", "gcc")
class Faults(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        scratch = tempfile.TemporaryDirectory(prefix="c-faults-")
        cls.addClassCleanup(scratch.cleanup)
        cls.place = scratch.name
        cls.sources = sorted(name for name in os.listdir(ROOT + "/src") if name.endswith(".c"))
        subprocess.run(["cc", "-c", *(os.path.join(ROOT, "src", name) for name in cls.sources)], cwd=cls.place, check=True)

    def failing_tests(self, name, old, new, tests):
        """Builds the command with this fault and returns those of the tests that fail."""
        with open(os.path.join(ROOT, "src", name)) as file:
            text = file.read()
        self.assertEqual(text.count(old), 1, "%s has changed, this test has to follow: %s" % (name, old))
        changed = os.path.join(self.place, "changed.c")
        with open(changed, "w") as file:
            file.write(text.replace(old, new))
        program = os.path.join(self.place, "c")
        objects = [other[:-2] + ".o" for other in self.sources if other != name]
        subprocess.run(["cc", "-I", ROOT + "/src", "-o", program, changed, *objects], cwd=self.place, check=True)
        failed = []
        for test in tests:
            module, _, method = test.partition(".")
            result = subprocess.run([sys.executable, os.path.join(HERE, module + ".py"), method], stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, env={**os.environ, "C_PROGRAM": program, "C_TEST_COMPILER": "gcc"})
            self.assertIn(b"Ran 1 test", result.stdout, result.stdout.decode())
            self.assertNotIn(b"skipped", result.stdout)
            if result.returncode != 0:
                failed.append(test)
        return failed

    def expect_failures(self, name, old, new, *tests):
        self.assertEqual(self.failing_tests(name, old, new, tests), list(tests))

    def test_no_fault(self):
        """The same tests succeed if nothing is wrong."""
        tests = ["test_cache.Rule.test_source", "test_cache.Rule.test_new_header_in_front", "test_cache.Files.test_damage",
                 "test_calls.Compilation.test_order_of_libraries", "test_running.Signals.test_compiler",
                 "test_running.Places.test_unsafe_places"]
        self.assertEqual(self.failing_tests("main.c", "drop_privileges();\n", "drop_privileges(); /* no change */\n", tests), [])

    def test_changes_are_ignored(self):
        self.expect_failures("store.c", "const char *broken = broken_fact(record);", "const char *broken = NULL;",
                             "test_cache.Rule.test_source", "test_cache.Rule.test_headers",
                             "test_cache.Rule.test_objects_and_libraries")

    def test_new_headers_are_ignored(self):
        self.expect_failures("build.c", "static void record_places_before(struct build *build, const char *path)\n{\n",
                             "static void record_places_before(struct build *build, const char *path)\n{\n    if (path)\n        return;\n",
                             "test_cache.Rule.test_new_header_in_front")

    def test_options_in_front(self):
        self.expect_failures("build.c", "    if (request->add_cxx_library)\n        list_add(&command, \"-lstdc++\");\n",
                             "    for (size_t i = 0; i < next; i++)\n        list_add(&command, units[i].object);\n"
                             "    for (size_t i = 0, kept = 0; i < command.count; i++) {\n"
                             "        bool early = false;\n"
                             "        for (size_t k = 0; k < next; k++)\n"
                             "            early |= i < command.count - next && command.item[i] == units[k].object;\n"
                             "        if (!early)\n            command.item[kept++] = command.item[i];\n"
                             "        if (i + 1 == command.count) {\n            command.count = kept;\n            break;\n        }\n    }\n",
                             "test_calls.Compilation.test_order_of_libraries", "test_calls.Compilation.test_libraries")

    def test_signals_are_kept_from_the_compiler(self):
        self.expect_failures("process.c", "            sigaction(ending[i], &action, NULL);\n",
                             "            (void)action;\n", "test_running.Signals.test_compiler")

    def test_other_users_may_write(self):
        self.expect_failures("place.c", "    const char *why = why_untrusted_one(copy, !may_be_shared);\n",
                             "    const char *why = NULL;\n    if (why_untrusted_one != NULL || may_be_shared)\n        return NULL;\n",
                             "test_running.Places.test_unsafe_places")

    def test_damage_is_ignored(self):
        self.expect_failures("store.c", "        strcmp(digest, record->digest) != 0) {", "        false) {",
                             "test_cache.Files.test_damage")


if __name__ == "__main__":
    main()
