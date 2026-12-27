#!/usr/bin/env python3
"""
Generate the parts of the documentation that list projects.

Everything comes from scripts/projects.json, so a project is described in one
place only. Text between the markers is replaced, the rest is left alone:

    README.md                  <!-- TOC START -->     ... <!-- TOC END -->
                               <!-- STATUS START -->  ... <!-- STATUS END -->
    wiki/Project-Categories.md <!-- CATEGORIES START --> ... <!-- CATEGORIES END -->
    wiki/Project-Overview.md   <!-- OVERVIEW START --> ... <!-- OVERVIEW END -->

The overview in the wiki repeats the sections of README.md, with links that work
from there.

Usage: python3 scripts/order.py          rewrite the files
       python3 scripts/order.py --check  only report whether they are current
"""
import json
import math
import re
import sys
import urllib.parse
from itertools import zip_longest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "scripts" / "projects.json"
README = ROOT / "README.md"
CATEGORIES = ROOT / "wiki" / "Project-Categories.md"
OVERVIEW = ROOT / "wiki" / "Project-Overview.md"
REPOSITORY = "https://github.com/ibra-kdbra/CodeConjurer"
RAW = "https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main"

CELL = 'style="padding:4px 8px; text-align:center; border:1px solid #ddd;"'
HEAD = 'style="padding:4px 8px; text-align:center; font-weight:bold; border:1px solid #ddd;"'
BADGES = {"tested": "✅ tested", "builds": "🔨 builds", "manual": "📖 manual"}


def slugify(title):
    """The anchor GitHub gives to a heading with this text."""
    kept = re.sub(r"[^\w\s-]", "", title.lower())
    return re.sub(r"\s", "-", kept.strip())


def header_range(column):
    """Column header such as 'A–J'."""
    if not column:
        return ""
    return f"{column[0]['title'][0].upper()}–{column[-1]['title'][0].upper()}"


def build_toc_table(projects):
    """Three-column HTML table linking to the README sections."""
    columns_count = 3
    chunk = max(1, math.ceil(len(projects) / columns_count))
    columns = [projects[i * chunk:(i + 1) * chunk] for i in range(columns_count)]
    lines = ['<table style="width:100%; border-collapse: collapse; border:1px solid #ddd;">',
             "  <thead>", "    <tr>"]
    lines += [f"      <th {HEAD}>{header_range(column)}</th>" for column in columns]
    lines += ["    </tr>", "  </thead>", "  <tbody>"]
    for row in zip_longest(*columns):
        lines.append("    <tr>")
        for project in row:
            link = f'<a href="#{slugify(project["title"])}">{project["title"]}</a>' if project else ""
            lines.append(f"      <td {CELL}>{link}</td>")
        lines.append("    </tr>")
    lines += ["  </tbody>", "</table>"]
    return "\n".join(lines)


def build_status_table(data):
    """One row per project, grouped by category."""
    lines = ["| Project | What it is | Status |", "|---|---|---|"]
    for category, name in data["categories"].items():
        members = [p for p in data["projects"] if p["category"] == category]
        if not members:
            continue
        lines.append(f"| **{name}** | | |")
        for project in members:
            link = urllib.parse.quote(project["dir"])
            lines.append(f"| [{project['title']}](./{link}) | {project['summary']} | {BADGES[project['status']]} |")
    return "\n".join(lines)


def build_category_tables(data):
    """The wiki page: one table per category."""
    sections = []
    for category, name in data["categories"].items():
        members = [p for p in data["projects"] if p["category"] == category]
        if not members:
            continue
        rows = [f"| [{p['title']}](Project-Overview#{slugify(p['title'])}) | {p['summary']} "
                f"| {p.get('tech', '')} | {BADGES[p['status']]} |" for p in members]
        sections.append("\n".join([f"## {name}", "", "| Project | Description | Technologies | Status |",
                                   "|---------|-------------|--------------|--------|", *rows]))
    return "\n\n---\n\n".join(sections)


def normalize_headers(content, projects):
    """Give every '### [..](./Dir)' heading the title from the manifest, so anchors match."""
    titles = {p["dir"]: p["title"] for p in projects}

    def replace(match):
        directory = urllib.parse.unquote(match.group(2)).strip("/")
        title = titles.get(directory, match.group(1))
        return f"### [{title}](./{match.group(2)})"

    return re.sub(r"^### \[([^\]]+)\]\(\./([^)]+)\)", replace, content, flags=re.MULTILINE)


def replace_region(content, name, generated):
    """Replace the text between '<!-- NAME START -->' and '<!-- NAME END -->'."""
    region = re.compile(rf"(<!-- {name} START -->)(.*?)(<!-- {name} END -->)", re.S)
    if not region.search(content):
        raise ValueError(f"markers for {name} not found")
    return region.sub(lambda m: f"{m.group(1)}\n{generated}\n{m.group(3)}", content)


def missing_sections(readme, projects):
    """Projects without their own README section."""
    present = {urllib.parse.unquote(d).strip("/")
               for d in re.findall(r"^### \[[^\]]+\]\(\./([^)]+)\)", readme, flags=re.MULTILINE)}
    return [p["dir"] for p in projects if p["dir"] not in present]


def section(readme, directory):
    """The text of a project in README.md, without the heading and the link back to the list."""
    for match in re.finditer(r"^### \[[^\]]+\]\(\./([^)]+)\)[^\n]*\n(.*?)(?=^### \[|^## |\Z)", readme, re.S | re.M):
        if urllib.parse.unquote(match.group(1)).strip("/") == directory:
            return match.group(2).split('<div align="right">')[0].strip()
    raise ValueError(f"README.md has no section for {directory}")


def for_the_wiki(text):
    """Relative links lead to the repository, relative pictures to the files themselves. Code stays as it is."""
    parts = re.split(r"(^```.*?^```|`[^`\n]*`)", text, flags=re.S | re.M)
    for i in range(0, len(parts), 2):
        parts[i] = re.sub(r'(!\[[^\]]*\]\(|src=")\./', rf"\g<1>{RAW}/", parts[i])
        parts[i] = re.sub(r'(\]\(|href=")\./', rf"\g<1>{REPOSITORY}/blob/main/", parts[i])
    return "".join(parts)


def build_overview(readme, projects):
    """The wiki page with one section per project."""
    sections = []
    for project in projects:
        link = f"{REPOSITORY}/tree/main/{urllib.parse.quote(project['dir'])}"
        facts = [f"**Directory**: [`{project['dir']}`]({link})", f"**Written in**: {project.get('tech', 'C++')}"]
        if project.get("programs"):
            facts.append("**Programs**: " + ", ".join(f"`{name}`" for name in project["programs"]))
        sections.append("\n\n".join([f"## {project['title']}", " · ".join(facts),
                                     for_the_wiki(section(readme, project["dir"]))]))
    return "\n\n---\n\n".join(sections)


def generate(data):
    """Return {path: new content}."""
    projects = sorted(data["projects"], key=lambda p: p["title"].lower())
    readme = normalize_headers(README.read_text(encoding="utf-8"), projects)
    absent = missing_sections(readme, projects)
    if absent:
        raise ValueError(f"README.md has no '### [..](./<dir>)' section for: {', '.join(absent)}")
    readme = replace_region(readme, "TOC", build_toc_table(projects))
    readme = replace_region(readme, "STATUS", build_status_table(data))
    categories = replace_region(CATEGORIES.read_text(encoding="utf-8"), "CATEGORIES",
                                build_category_tables(data))
    overview = replace_region(OVERVIEW.read_text(encoding="utf-8"), "OVERVIEW", build_overview(readme, projects))
    return {README: readme, CATEGORIES: categories, OVERVIEW: overview}


def main():
    """Main entry point."""
    check = "--check" in sys.argv[1:]
    try:
        data = json.loads(MANIFEST.read_text(encoding="utf-8"))
        outdated = {path: text for path, text in generate(data).items()
                    if path.read_text(encoding="utf-8") != text}
    except (OSError, ValueError, KeyError) as err:
        print(f"Error: {err}", file=sys.stderr)
        return 1
    for path, text in outdated.items():
        name = path.relative_to(ROOT)
        if check:
            print(f"❌ {name} is out of date, run: python3 scripts/order.py", file=sys.stderr)
        else:
            path.write_text(text, encoding="utf-8")
            print(f"✅ {name} updated")
    if not outdated:
        print("ℹ️  Documentation already up to date")
    return 1 if check and outdated else 0


if __name__ == "__main__":
    sys.exit(main())
