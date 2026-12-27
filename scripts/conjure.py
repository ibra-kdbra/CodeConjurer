#!/usr/bin/env python3
"""Build, test and inspect every project in this repository from one place.

    ./conjure list                       what is here, and how well it is covered
    ./conjure info Chess_Engine          details, dependencies, how to run it
    ./conjure deps Chess_Engine          the apt packages it needs
    ./conjure build Chess_Engine         build it (output goes to build/, never into the project)
    ./conjure test --all                 build and test everything
    ./conjure run Chess_Engine chess_uci run one of its programs
    ./conjure check                      verify that manifest, docs and tree agree

The list of projects lives in scripts/projects.json. Only the Python standard
library is used, so nothing has to be installed first.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
import urllib.parse
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "scripts" / "projects.json"
NOT_PROJECTS = {"scripts", "wiki", "build"}

# What a project's status promises. "tested" and "builds" are enforced by CI.
STATUSES = {
    "tested": "builds and has automated tests",
    "builds": "builds, no automated tests",
    "manual": "needs something this tool cannot provide",
}
BUILD_SYSTEMS = {"cmake", "make", "meson", "script", "none"}


class ConjureError(Exception):
    """A problem worth a clear message instead of a traceback."""


# --------------------------------------------------------------------------- manifest

def load_manifest(path=MANIFEST):
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as err:
        raise ConjureError(f"cannot read {path}: {err}") from err
    return data


def validate_manifest(data, root=ROOT):
    """Return a list of human readable problems (empty when all is well)."""
    problems = []
    categories = data.get("categories", {})
    seen = set()
    for project in data.get("projects", []):
        name = project.get("dir", "<missing dir>")
        for key in ("dir", "title", "category", "status", "build", "summary"):
            if not project.get(key):
                problems.append(f"{name}: '{key}' is missing")
        if name in seen:
            problems.append(f"{name}: listed twice")
        seen.add(name)
        if not (root / name).is_dir():
            problems.append(f"{name}: directory does not exist")
        elif not (root / name / "README.md").is_file():
            problems.append(f"{name}: has no README.md")
        if project.get("category") not in categories:
            problems.append(f"{name}: unknown category '{project.get('category')}'")
        if project.get("status") not in STATUSES:
            problems.append(f"{name}: unknown status '{project.get('status')}'")
        if project.get("build") not in BUILD_SYSTEMS:
            problems.append(f"{name}: unknown build system '{project.get('build')}'")
        if project.get("build") == "script" and not project.get("commands"):
            problems.append(f"{name}: build 'script' needs 'commands'")
        if project.get("status") == "manual" and not project.get("reason"):
            problems.append(f"{name}: status 'manual' needs a 'reason'")
        if project.get("status") != "manual" and project.get("build") == "none":
            problems.append(f"{name}: status '{project.get('status')}' but nothing to build")
    for entry in sorted(root.iterdir()):
        if entry.is_dir() and not entry.name.startswith(".") \
                and entry.name not in NOT_PROJECTS and entry.name not in seen:
            problems.append(f"{entry.name}: directory is not listed in {MANIFEST.name}")
    return problems


def find_project(data, name):
    wanted = name.strip("/").lower()
    projects = data["projects"]
    for project in projects:
        if wanted in (project["dir"].lower(), project["title"].lower()):
            return project
    close = [p for p in projects if wanted and wanted in p["dir"].lower()]
    if len(close) == 1:
        return close[0]
    hint = f" Did you mean: {', '.join(p['dir'] for p in close)}?" if close else " Try './conjure list'."
    raise ConjureError(f"no project named '{name}'.{hint}")


def select(data, args):
    """Projects named on the command line, by --category, or --all."""
    if args.projects and (args.all or args.category):
        raise ConjureError("give project names, or --all / --category, not both")
    if args.projects:
        picked = []
        for name in args.projects:
            project = find_project(data, name)
            if project not in picked:
                picked.append(project)
        return picked
    if args.category:
        unknown = [c for c in args.category if c not in data["categories"]]
        if unknown:
            raise ConjureError(f"unknown category '{unknown[0]}'. Known: {', '.join(data['categories'])}")
        return [p for p in data["projects"] if p["category"] in args.category]
    if args.all:
        return list(data["projects"])
    raise ConjureError("name at least one project, or use --all or --category")


# --------------------------------------------------------------------------- building

class Variant:
    """Compiler and flags; each combination gets its own build directory."""

    def __init__(self, debug=False, sanitize="", compiler="", jobs=0):
        self.debug = debug or bool(sanitize)
        self.sanitize = sanitize
        self.compiler = compiler
        self.jobs = jobs or max(1, os.cpu_count() or 1)
        if sanitize and not re.fullmatch(r"[a-z\-]+(,[a-z\-]+)*", sanitize):
            raise ConjureError(f"bad --sanitize value '{sanitize}'")

    @property
    def tag(self):
        parts = ["debug" if self.debug else "release"]
        if self.compiler:
            parts.append(self.compiler)
        if self.sanitize:
            parts.append(self.sanitize.replace(",", "+"))
        return "-".join(parts)

    def environment(self):
        env = dict(os.environ)
        if self.compiler:
            cxx = {"gcc": "g++", "clang": "clang++"}[self.compiler]
            env["CC"], env["CXX"] = self.compiler, cxx
        if self.sanitize:
            env.setdefault("UBSAN_OPTIONS", "halt_on_error=1:print_stacktrace=1")
            env.setdefault("TSAN_OPTIONS", "halt_on_error=1")
        return env

    def cmake_arguments(self):
        arguments = [f"-DCMAKE_BUILD_TYPE={'Debug' if self.debug else 'Release'}"]
        if self.sanitize:
            flags = f"-fsanitize={self.sanitize} -fno-omit-frame-pointer -O1 -g"
            arguments += [f"-DCMAKE_C_FLAGS={flags}", f"-DCMAKE_CXX_FLAGS={flags}",
                          f"-DCMAKE_EXE_LINKER_FLAGS=-fsanitize={self.sanitize}",
                          f"-DCMAKE_SHARED_LINKER_FLAGS=-fsanitize={self.sanitize}"]
        return arguments


def build_dir(project, variant, root=ROOT):
    return root / "build" / project["dir"] / variant.tag


def copy_sources(project, destination, root=ROOT):
    """Makefiles build in place, so they get a private copy to keep the tree clean."""
    if destination.exists():
        shutil.rmtree(destination)
    shutil.copytree(root / project["dir"], destination, symlinks=True)


def plan(project, variant, with_tests, root=ROOT):
    """Commands to run as (command, working directory). Pure, so it can be tested."""
    source, out = root / project["dir"], build_dir(project, variant, root)
    system, jobs = project["build"], str(variant.jobs)
    if system == "cmake":
        source = source / project.get("source", ".")
        generator = ["-G", "Ninja"] if shutil.which("ninja") else []
        steps = [(["cmake", "-S", str(source), "-B", str(out), *generator,
                   *variant.cmake_arguments(), *project.get("cmake_args", [])], root),
                 (["cmake", "--build", str(out), "--parallel", jobs], root)]
        if with_tests and project["status"] == "tested":
            # Without --no-tests=error an empty suite would count as a success.
            steps.append((["ctest", "--test-dir", str(out), "--output-on-failure",
                           "--no-tests=error", "-j", jobs], root))
        return steps
    if system == "meson":
        reconfigure = ["--reconfigure"] if (out / "build.ninja").exists() else []
        steps = [(["meson", "setup", *reconfigure, str(out), str(source)], root),
                 (["meson", "compile", "-C", str(out)], root)]
        if with_tests and project["status"] == "tested":
            steps.append((["meson", "test", "-C", str(out), "--print-errorlogs"], root))
        return steps
    if system == "make":
        steps = [(["make", "-j", jobs, *project.get("make_args", [])], out)]
        if with_tests and project["status"] == "tested":
            steps.append((["make", *project.get("test_args", ["test"])], out))
        return steps
    if system == "script":
        commands = list(project["commands"])
        if with_tests:
            commands += project.get("test_commands", [])
        return [(shlex.split(command), out) for command in commands]
    return []


def run_project(project, variant, with_tests, root=ROOT):
    """Build (and test) one project. Returns (status, seconds, log path, message)."""
    started = time.monotonic()
    out = build_dir(project, variant, root)
    log = out.parent / f"{variant.tag}.log"
    if project["status"] == "manual":
        return "skipped", 0.0, None, project["reason"]
    if variant.sanitize and (project["build"] != "cmake" or project.get("no_sanitize")):
        return "skipped", 0.0, None, project.get("no_sanitize", "sanitizer builds need CMake")
    log.parent.mkdir(parents=True, exist_ok=True)
    if project["build"] in ("make", "script"):
        copy_sources(project, out, root)
    with open(log, "w", encoding="utf-8") as stream:
        for command, cwd in plan(project, variant, with_tests, root):
            stream.write(f"$ {shlex.join(command)}\n")
            stream.flush()
            try:
                code = subprocess.run(command, cwd=cwd, env=variant.environment(), stdout=stream,
                                      stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                      timeout=project.get("timeout", 1800), check=False).returncode
            except FileNotFoundError:
                return "failed", time.monotonic() - started, log, f"'{command[0]}' is not installed"
            except subprocess.TimeoutExpired:
                return "failed", time.monotonic() - started, log, f"timed out: {shlex.join(command)}"
            if code != 0:
                return "failed", time.monotonic() - started, log, f"exit {code}: {shlex.join(command)}"
    return "passed", time.monotonic() - started, log, ""


def tail(path, lines=40):
    text = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
    return "\n".join(text[-lines:])


def build_many(projects, args, with_tests):
    variant = Variant(args.debug, args.sanitize, args.compiler, args.jobs)
    parallel = max(1, args.parallel)
    if parallel > 1:
        variant.jobs = max(1, variant.jobs // parallel)
    results = {}
    with concurrent.futures.ThreadPoolExecutor(parallel) as pool:
        futures = {pool.submit(run_project, p, variant, with_tests): p for p in projects}
        for future in concurrent.futures.as_completed(futures):
            project = futures[future]
            status, seconds, log, message = future.result()
            results[project["dir"]] = status
            mark = {"passed": "ok  ", "failed": "FAIL", "skipped": "skip"}[status]
            print(f"{mark} {project['dir']:<32} {seconds:6.1f}s  {message}", flush=True)
            if status == "failed" and log:
                print(f"---- last lines of {log}\n{tail(log)}\n----", flush=True)
                if project.get("apt"):
                    print(f"     needs: {' '.join(project['apt'])}", flush=True)
    counts = {s: list(results.values()).count(s) for s in ("passed", "failed", "skipped")}
    print(f"\n{counts['passed']} passed, {counts['failed']} failed, {counts['skipped']} skipped")
    return 1 if counts["failed"] else 0


# --------------------------------------------------------------------------- documentation checks

LINK = re.compile(r"\]\(<?([^)>\s]+)>?(?:\s+\"[^\"]*\")?\)|(?:src|href)=\"([^\"]+)\"")


def anchors(document):
    """The names that '#name' can refer to in a Markdown file: headings, as GitHub names them, and ids."""
    text = document.read_text(encoding="utf-8")
    names = set(re.findall(r"\b(?:id|name)=\"([^\"]+)\"", text))
    seen = {}
    for heading in re.findall(r"^#{1,6} +(.+?)(?: +#+)? *$", re.sub(r"^```.*?^```", "", text, flags=re.S | re.M), re.M):
        plain = re.sub(r"!?\[([^\]]*)\]\([^)]*\)|<[^>]+>", r"\1", heading)
        slug = re.sub(r"\s", "-", re.sub(r"[^\w\s-]", "", plain.lower()))
        names.add(f"{slug}-{seen[slug]}" if slug in seen else slug)
        seen[slug] = seen.get(slug, 0) + 1
    return names


def broken_links(document):
    """Relative links in a Markdown file that point at nothing, and links to headings that do not exist."""
    text = re.sub(r"```.*?```", "", document.read_text(encoding="utf-8"), flags=re.S)
    text = re.sub(r"`[^`\n]*`", "", text)
    broken = []
    for match in LINK.finditer(text):
        target = match.group(1) or match.group(2)
        if re.match(r"[a-z][a-z0-9+.\-]*:|//|\.\./\.\./", target, re.I):
            continue
        path = urllib.parse.unquote(target.split("#")[0].split("?")[0])
        if document.parent.name == "wiki" and "." not in Path(path).name:
            path += ".md"  # wiki pages link to each other without an extension
        page = document.parent / path if path else document
        anchor = urllib.parse.unquote(target.partition("#")[2])
        if not page.exists() or (anchor and page.suffix == ".md" and anchor not in anchors(page)):
            broken.append(target)
    return broken


def command_check(data, _args):
    problems = validate_manifest(data)
    documents = [ROOT / "README.md", ROOT / "CONTRIBUTING.md", *sorted((ROOT / "wiki").glob("*.md"))]
    documents += [ROOT / p["dir"] / "README.md" for p in data["projects"]
                  if (ROOT / p["dir"] / "README.md").is_file()]
    for document in documents:
        for target in broken_links(document):
            problems.append(f"{document.relative_to(ROOT)}: broken link '{target}'")
    for problem in problems:
        print(f"error: {problem}", file=sys.stderr)
    if not problems:
        print(f"{len(data['projects'])} projects, manifest and documentation links are consistent")
    return 1 if problems else 0


# --------------------------------------------------------------------------- commands

def command_list(data, args):
    projects = [p for p in data["projects"] if not args.category or p["category"] in args.category]
    if args.json:
        print(json.dumps(projects, indent=2, ensure_ascii=False))
        return 0
    for category, title in data["categories"].items():
        members = [p for p in projects if p["category"] == category]
        if members:
            print(f"\n{title} [{category}]")
            for project in members:
                print(f"  {project['dir']:<32} {project['status']:<7} {project['summary']}")
    print()
    for status, meaning in STATUSES.items():
        print(f"{status:<7} {sum(p['status'] == status for p in projects):>3}  {meaning}")
    return 0


def command_info(data, args):
    project = find_project(data, args.project)
    print(f"{project['title']}  ({project['dir']})\n  {project['summary']}")
    print(f"  status    {project['status']}: {project.get('reason', STATUSES[project['status']])}")
    print(f"  build     {project['build']}")
    for key, label in (("apt", "needs"), ("apt_optional", "optional"), ("programs", "programs")):
        if project.get(key):
            print(f"  {label:<9} {' '.join(project[key])}")
    print(f"  docs      {project['dir']}/README.md")
    return 0


def command_deps(data, args):
    packages = set(data.get("apt_base", []))
    for project in select(data, args):
        packages.update(project.get("apt", []))
        if not args.required_only:
            packages.update(project.get("apt_optional", []))
    print(" ".join(sorted(packages)))
    return 0


def command_run(data, args):
    project = find_project(data, args.project)
    variant = Variant(args.debug)
    out = build_dir(project, variant)
    matches = [p for p in out.rglob(args.program) if p.is_file() and os.access(p, os.X_OK)] if out.is_dir() else []
    if not matches:
        known = ", ".join(project.get("programs", [])) or "none listed"
        raise ConjureError(f"'{args.program}' is not built. Programs: {known}. "
                           f"Build with: ./conjure build {shlex.quote(project['dir'])}")
    program = min(matches, key=lambda p: len(p.parts))
    return subprocess.run([str(program), *args.arguments], check=False).returncode


def command_changed(data, args):
    """Projects touched since a revision, as JSON, for CI."""
    result = subprocess.run(["git", "diff", "--name-only", "-z", f"{args.base}...HEAD"], cwd=ROOT,
                            capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise ConjureError(result.stderr.strip() or "git diff failed")
    touched = {name.split("/", 1)[0] for name in result.stdout.split("\0") if name}
    print(json.dumps([p["dir"] for p in data["projects"] if p["dir"] in touched]))
    return 0


def parse_arguments(argv):
    parser = argparse.ArgumentParser(prog="conjure", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True, metavar="command")

    def add_selection(sub):
        sub.add_argument("projects", nargs="*", metavar="project")
        sub.add_argument("--all", action="store_true", help="every project")
        sub.add_argument("--category", action="append", help="every project of a category (repeatable)")

    sub = commands.add_parser("list", help="list the projects")
    sub.add_argument("--category", action="append")
    sub.add_argument("--json", action="store_true")
    sub = commands.add_parser("info", help="show one project")
    sub.add_argument("project")
    sub = commands.add_parser("deps", help="print apt packages, e.g. sudo apt install $(./conjure deps --all)")
    add_selection(sub)
    sub.add_argument("--required-only", action="store_true", help="leave out optional packages (GUIs)")
    for name, text in (("build", "build projects"), ("test", "build and test projects")):
        sub = commands.add_parser(name, help=text)
        add_selection(sub)
        sub.add_argument("--debug", action="store_true")
        sub.add_argument("--sanitize", default="", metavar="LIST", help="e.g. address,undefined or thread")
        sub.add_argument("--compiler", default="", choices=("gcc", "clang"))
        sub.add_argument("-j", "--jobs", type=int, default=0, help="compiler processes (default: all cores)")
        sub.add_argument("--parallel", type=int, default=1, help="projects handled at the same time")
    sub = commands.add_parser("run", help="run a built program")
    sub.add_argument("--debug", action="store_true")
    sub.add_argument("project")
    sub.add_argument("program")
    sub.add_argument("arguments", nargs=argparse.REMAINDER)
    sub = commands.add_parser("changed", help="projects changed since a revision (JSON)")
    sub.add_argument("--base", default="origin/main")
    commands.add_parser("check", help="check manifest and documentation links")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_arguments(argv)
    try:
        data = load_manifest()
        if args.command in ("build", "test"):
            return build_many(select(data, args), args, args.command == "test")
        return {"list": command_list, "info": command_info, "deps": command_deps, "run": command_run,
                "changed": command_changed, "check": command_check}[args.command](data, args)
    except ConjureError as err:
        print(f"conjure: {err}", file=sys.stderr)
        return 2
    except BrokenPipeError:
        os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
        return 0


if __name__ == "__main__":
    sys.exit(main())
