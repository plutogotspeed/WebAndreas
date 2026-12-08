#!/usr/bin/env python3
"""How much of src/ compiles for the Linux port: every unit's command from a configured build's
compile_commands.json, platform units (gtasa_survey) included.

usage: compile-report.py BUILD_DIR [--jobs N] [--top N]

BUILD_DIR is a configured `cmake -S port/linux` folder. Each unit is compiled with its own command (writing its
object as the build would); BUILD_DIR/compile-report.tsv gets one row per unit (unit, platform or port, ok/fail,
error count, first error), and it prints the totals and the commonest errors, names masked. Not one of the matching
build's tools (tools/README.md): nothing of tools/ reads it.
"""
import argparse
import collections
import concurrent.futures
import json
import os
import re
import shlex
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
ERROR = re.compile(r"(?:fatal )?error: (.*)$")


def platform_units():
    with open(os.path.join(HERE, "..", "platform-units.cmake")) as f:
        return {line.strip() for line in f if line.strip().startswith("src/")}


def compile_one(entry):
    command = entry.get("arguments") or shlex.split(entry["command"])
    result = subprocess.run(command, cwd=entry["directory"], capture_output=True, text=True, errors="replace")
    errors = [line for line in result.stderr.splitlines() if ERROR.search(line)]
    if result.returncode and not errors:
        errors = [result.stderr.strip().splitlines()[-1] if result.stderr.strip() else f"exit {result.returncode}"]
    return entry["file"], result.returncode == 0, errors


def kind(line):
    match = ERROR.search(line)
    return re.sub(r"'[^']*'", "'_'", match.group(1) if match else line)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("build")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--top", type=int, default=15)
    args = parser.parse_args()
    with open(os.path.join(args.build, "compile_commands.json")) as f:
        entries = [e for e in json.load(f) if "/src/" in e["file"].replace(os.sep, "/")]
    platform = platform_units()
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        results = sorted(pool.map(compile_one, entries))
    totals = collections.Counter()
    kinds, firsts = collections.Counter(), collections.Counter()
    with open(os.path.join(args.build, "compile-report.tsv"), "w") as out:
        for source, ok, errors in results:
            unit = os.path.relpath(source, ROOT).replace(os.sep, "/")
            group = "platform" if unit in platform else "port"
            totals[group, ok] += 1
            out.write(f"{unit}\t{group}\t{'ok' if ok else 'fail'}\t{len(errors)}\t{errors[0] if errors else ''}\n")
            for k in {kind(e) for e in errors}:
                kinds[k] += 1
            if errors:
                firsts[kind(errors[0])] += 1
    port = totals["port", True] + totals["port", False]
    plat = totals["platform", True] + totals["platform", False]
    print(f"{totals['port', True] + totals['platform', True]} of {len(results)} units compile")
    print(f"  port units: {totals['port', True]} of {port}; platform units (to be replaced): "
          f"{totals['platform', True]} of {plat}")
    print("commonest first errors (units):")
    for k, n in firsts.most_common(args.top):
        print(f"  {n:4d}  {k}")
    print("commonest errors (units with one):")
    for k, n in kinds.most_common(args.top):
        print(f"  {n:4d}  {k}")
    return 0 if totals["port", False] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
