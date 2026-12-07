#!/usr/bin/env python3
"""Checks that the build's tools don't need the decompiling tools (#3738).

usage: check-build-tools.py [--list]

tools/README.md sorts every file of tools/ into groups, and its first, "The build", is what a build needs: what
tools/modern.py and the ports' CMake (port/linux/CMakeLists.txt) run, and everything they import or run in turn. This checks that:

- every file of tools/ (other than README.md) is in exactly one group, and every file a group names exists;
- no build tool imports or runs a tool outside the build group. A tool reaches another by `import x` or `from x
  import ...` (at any depth, so the imports inside functions count), `importlib.import_module("x-y")`, a path to it
  given to `importlib.util.spec_from_file_location`, or a string that is the other's file name (`"linksymbols.py"`,
  `"tools/libsource.py"`), as a subprocess's arguments are; a shell or batch file by naming it outright. Comments and
  docstrings don't count, and nor do names inside longer messages ("run tools/libsource.py").

A few reaches are allowed because the build never takes them, each with its reason in ALLOWED.

--list prints the build's tools, one per line, and checks nothing. It exits 1 if anything is wrong, else 0.
"""
import ast
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(ROOT, "tools")
README = os.path.join(TOOLS, "README.md")
BUILD_GROUP = "The build"

# (tool, what it reaches): why the build never takes that path
ALLOWED = {}


def groups():
    """{group heading: [file]} from tools/README.md's `## ` sections, each file a table row's first cell."""
    result = {}
    group = None
    for line in open(README, encoding="utf-8"):
        if line.startswith("## "):
            group = line[3:].strip()
            result[group] = []
        elif group and line.startswith("|"):
            match = re.match(r"\|\s*`([^`]+)`", line)
            if match:
                result[group].append(match.group(1))
    return result


def strings_and_imports(path):
    """(modules imported by name, string constants that aren't docstrings) of a Python file."""
    tree = ast.parse(open(path, encoding="utf-8").read(), path)
    docstrings = set()
    for node in ast.walk(tree):
        if isinstance(node, (ast.Module, ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)) and node.body:
            first = node.body[0]
            if isinstance(first, ast.Expr) and isinstance(first.value, ast.Constant):
                docstrings.add(id(first.value))
    modules, strings = set(), set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            modules.update(alias.name.split(".")[0] for alias in node.names)
        elif isinstance(node, ast.ImportFrom) and node.module and not node.level:
            modules.add(node.module.split(".")[0])
        elif isinstance(node, ast.Call) and getattr(node.func, "attr", getattr(node.func, "id", "")) == "import_module":
            if node.args and isinstance(node.args[0], ast.Constant) and isinstance(node.args[0].value, str):
                modules.add(node.args[0].value)
        elif isinstance(node, ast.Constant) and isinstance(node.value, str) and id(node) not in docstrings:
            strings.add(node.value)
    return modules, strings


def reaches(name, files):
    """The files of tools/ that tools/<name> imports or runs."""
    path = os.path.join(TOOLS, name)
    found = set()
    if name.endswith(".py"):
        modules, strings = strings_and_imports(path)
        for other in files:
            stem = other[:-3] if other.endswith(".py") else None
            if stem and (stem in modules or stem.replace("-", "_") in modules):
                found.add(other)
            elif any(s == other or (" " not in s and s.replace("\\", "/").endswith("tools/" + other)) for s in strings):
                found.add(other)
    elif name.endswith((".sh", ".cmd", ".bat")):
        text = "\n".join(line for line in open(path, encoding="utf-8")
                         if not line.lstrip().startswith(("#", "rem ", "REM ")))
        for other in files:
            if re.search(r"(^|[\s\"'/\\])" + re.escape(other) + r"($|[\s\"'])", text, re.M):
                found.add(other)
    found.discard(name)
    return found


def main():
    listed = groups()
    if "--list" in sys.argv:
        print("\n".join(listed.get(BUILD_GROUP, [])))
        return 0
    problems = []
    files = sorted(name for name in os.listdir(TOOLS)
                   if os.path.isfile(os.path.join(TOOLS, name)) and name != "README.md")
    if BUILD_GROUP not in listed:
        problems.append(f'tools/README.md has no "## {BUILD_GROUP}" section')
    seen = {}
    for group, names in listed.items():
        for name in names:
            if name in seen:
                problems.append(f"{name} is in both {seen[name]!r} and {group!r}")
            seen[name] = group
            if name not in files:
                problems.append(f"{name} is in {group!r} but isn't in tools/")
    problems += [f"{name} isn't in any group of tools/README.md" for name in files if name not in seen]
    build = set(listed.get(BUILD_GROUP, []))
    for name in sorted(build & set(files)):
        for other in sorted(reaches(name, files) - build):
            if (name, other) not in ALLOWED:
                problems.append(f"{name}, a build tool, imports or runs {other}, which isn't in {BUILD_GROUP!r}")
    for problem in problems:
        print(problem)
    print(f"{len(build)} build tools of {len(files)}, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
