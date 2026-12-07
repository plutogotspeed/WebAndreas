#!/usr/bin/env python3
"""Counts the bare numeric literals left in src/, for #4452's named constants.

usage: bare-literals.py [paths...] [--by DEPTH | --per-file [--top N]] [--list CATEGORY|all] [--file SUBSTR]

Each literal is put in one of #4452's categories by a heuristic on its line: `arraysize` (a declaration's bound),
`index` (a constant subscript), `loop` (a for/while bound), `case` (a label), `mask` (hex, or beside & | ^ ~),
`colour` (a CRGBA component), `screen` (CFont, CSprite2d, SCALE_HUD_*, the screen), `timer`, `file` (reads, seeks,
buffers, sizeof), `id` (a model, anim, sound, event, slot or index on the line), then `float` (mostly tuning) and `int`.

Left out: comments, strings, preprocessor lines (so a #define's value), enum bodies, inline asm, `NAME = value` and
`const` declarations (named in place), the scripts' positional `ScriptParams[n]` and their counts
(`CollectParameters(n)`, `StoreParameters(n)`: a command's argument count), shift counts, and the obvious
arithmetic (0, 1, 2, -1, 0.0, 0.5, 1.0, 2.0). Literals in brace initialisers are data tables, counted as `data` and
left out of the totals. A literal on a line with a comment is also counted as `commented`: it may say why it's bare.

With no option it prints the totals per directory two levels under each path (--by sets the depth); --per-file prints
them per file; --list prints each literal of a category (or all) with its line.
"""
import argparse
import collections
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TRIVIAL = {0.0, 1.0, 2.0, 0.5, -1.0}
NUMBER = re.compile(r"(?<![\w.])(0[xX][0-9a-fA-F]+[uUlL]*|(?:\d+\.\d*|\.\d+|\d+)(?:[eE][+-]?\d+)?[fFuUlL]*)(?![\w.])")
CATEGORIES = ["arraysize", "index", "loop", "case", "mask", "id", "timer", "screen", "colour", "file", "float", "int"]

ID = re.compile(r"(?i)model|anim|sound|sfx|audio|event|bank|slot|text|weapon|task|pedtype|stat\b|blip|colour|color|"
                r"radio|track|mission|component|node|_id\b|\bid\b|index")
TIMER = re.compile(r"(?i)time|timer|duration|delay|CTimer|\bms\b|period|frames?\b")
SCREEN = re.compile(r"(?i)SCREEN|SCALE_|CFont|Sprite2d|CRect|HUD|Print|SetScale|Wrapx|CentreSize|RsGlobal|DrawRect|"
                    r"SetDropShadow|SetEdge")
FILE = re.compile(r"(?i)CFileMgr|\bRead\w*\(|\bWrite\w*\(|Seek|fread|fwrite|offset|buffer|memcpy|memset|strncpy|sizeof|"
                  r"Load\w*\(|Save\w*\(")
DECLARATION = re.compile(r"\s*(static\s+|extern\s+|const\s+|unsigned\s+|signed\s+|struct\s+|class\s+)*[A-Za-z_][\w:<>]*"
                         r"[\s*&]+\**[A-Za-z_]\w*(\s*\[[^\]]*\])*\s*\[\s*$")


def strip(text):
    """Blanks comments and string and character literals, keeping the lines; returns the text and the lines with a
    comment."""
    out, commented = [], set()
    i, n, line = 0, len(text), 1
    while i < n:
        c = text[i]
        if c == "\n":
            line += 1
            out.append(c)
            i += 1
        elif text.startswith("//", i):
            commented.add(line)
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            seg = text[i:j]
            commented.update(range(line, line + seg.count("\n") + 1))
            line += seg.count("\n")
            out.append(re.sub(r"[^\n]", " ", seg))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            out.append(c + " " * (j - i - 2) + c if j - i >= 2 else text[i:j])
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out), commented


def value(token):
    t = token.rstrip("fFuUlL")
    try:
        return float(int(t, 16)) if t.lower().startswith("0x") else float(t)
    except ValueError:
        return None


def block_kinds(text):
    """Each line's innermost brace block that isn't code: 'enum', 'asm' or 'init' (a brace initialiser)."""
    kinds, line_kind, line = [], {}, 1
    for idx, ch in enumerate(text):
        if ch == "\n":
            line += 1
            continue
        if ch == "{":
            before = text[max(0, idx - 200):idx].rstrip()
            prev = before[-1:]
            if re.search(r"\benum\b[^;{}()]*$", before):
                kind = "enum"
            elif re.search(r"\b(__asm|_asm|asm)\s*$", before):
                kind = "asm"
            elif prev and prev in "=,{" and (not kinds or kinds[-1] != "code" or prev == "="):
                kind = "init"
            elif kinds and kinds[-1] != "code":
                kind = kinds[-1]
            else:
                kind = "code"
            kinds.append(kind)
        elif ch == "}" and kinds:
            kinds.pop()
        if kinds and kinds[-1] != "code":
            line_kind[line] = kinds[-1]
    return line_kind


def classify(line, before, after, token):
    s = line.strip()
    if re.search(r"\[\s*$", before) and re.match(r"\s*\]", after):
        return "arraysize" if DECLARATION.match(before) else "index"
    if re.match(r"\s*(for|while)\s*\(", s) and re.search(r"[<>]=?\s*$", before):
        return "loop"
    if re.match(r"\s*case\b", s):
        return "case"
    if token.lower().startswith("0x") or re.search(r"(&|\||\^|~)=?\s*$", before) or re.match(r"\s*(&|\||\^)", after):
        return "mask"
    if re.search(r"CRGBA|SetColor|Colour\(|Color\(|RwRGBA", line) and "." not in token and value(token) <= 255:
        return "colour"
    if SCREEN.search(line):
        return "screen"
    if TIMER.search(line):
        return "timer"
    if FILE.search(line):
        return "file"
    if ID.search(line) and "." not in token:
        return "id"
    if "." in token or token.lower().endswith("f"):
        return "float"
    return "int"


def scan(path):
    """The file's literals: (line number, token, category, on a commented line, source line)."""
    raw = open(path, encoding="latin-1").read()
    text, commented = strip(raw)
    lines, raw_lines = text.split("\n"), raw.split("\n")
    skip, continued = set(), False
    for number, line in enumerate(lines, 1):
        if continued or line.lstrip().startswith("#"):
            skip.add(number)
            continued = line.rstrip().endswith("\\")
    line_kind = block_kinds(text)
    hits = []
    for number, line in enumerate(lines, 1):
        kind = line_kind.get(number)
        if number in skip or kind in ("enum", "asm") or re.search(r"\b(__asm|_asm)\b", line):
            continue
        for m in NUMBER.finditer(line):
            token, before, after = m.group(1), line[:m.start()], line[m.end():]
            v = value(token)
            if v is None or v in TRIVIAL:
                continue
            if re.search(r"(^|[=(,?:<>+\-*/!&|])\s*-\s*$", before) and -v in TRIVIAL:
                continue
            if re.search(r"(<<|>>)=?\s*$", before) or re.search(r"\b(ScriptParams\s*\[|(Collect|Store)Parameters\s*\()\s*$", before):
                continue
            if re.search(r"\b[A-Z][A-Z0-9_]{2,}\s*=\s*-?\s*$", before) or re.match(r"\s*(static\s+)?const\b", line):
                continue
            category = "data" if kind == "init" else classify(line, before, after, token)
            hits.append((number, token, category, number in commented, raw_lines[number - 1].strip()))
    return hits


def table(rows, columns):
    print("| | " + " | ".join(columns) + " | total |")
    print("|-" * (len(columns) + 2) + "|")
    for name, counts in rows:
        print(f"| {name} | " + " | ".join(str(counts[c]) for c in columns) + f" | {sum(counts[c] for c in CATEGORIES)} |")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("paths", nargs="*", default=["src/Game", "src/RenderWare"])
    ap.add_argument("--by", type=int, default=2, help="directory depth under each path for the totals (default 2)")
    ap.add_argument("--per-file", action="store_true", help="totals per file")
    ap.add_argument("--top", type=int, default=0, help="with --per-file, only the N files with the most")
    ap.add_argument("--list", metavar="CATEGORY", help="print each literal of this category, or all")
    ap.add_argument("--file", help="only the files whose path has this in it")
    args = ap.parse_args()

    files = []
    for path in args.paths:
        full = path if os.path.isabs(path) else os.path.join(ROOT, path)
        if os.path.isfile(full):
            files.append((path, full))
        for root, _, names in os.walk(full):
            files += [(os.path.relpath(os.path.join(root, n), ROOT), os.path.join(root, n))
                      for n in names if n.endswith((".c", ".cpp", ".h"))]
    per_file = {}
    for name, full in sorted(files):
        if args.file and args.file not in name:
            continue
        hits = scan(full)
        counts = collections.Counter(h[2] for h in hits)
        counts["commented"] = sum(1 for h in hits if h[3] and h[2] != "data")
        per_file[name] = counts
        if args.list:
            for number, token, category, on_comment, source in hits:
                if args.list in ("all", category):
                    print(f"{name}:{number}: [{category}{'*' if on_comment else ''}] {token}: {source[:150]}")
    if args.list:
        return 0

    columns = CATEGORIES + ["data", "commented"]
    if args.per_file:
        rows = sorted(per_file.items(), key=lambda kv: -sum(kv[1][c] for c in CATEGORIES))
        rows = [r for r in rows if sum(r[1][c] for c in CATEGORIES)]
        table(rows[:args.top] if args.top else rows, columns)
    else:
        areas = collections.defaultdict(collections.Counter)
        for name, counts in per_file.items():
            parts = name.replace(os.sep, "/").split("/")
            areas["/".join(parts[:min(len(parts) - 1, 1 + args.by)])].update(counts)
        table(sorted(areas.items(), key=lambda kv: -sum(kv[1][c] for c in CATEGORIES)), columns)
    total = collections.Counter()
    for counts in per_file.values():
        total.update(counts)
    print("total: " + ", ".join(f"{c} {total[c]}" for c in columns) + f"; {sum(total[c] for c in CATEGORIES)} in all")
    return 0


if __name__ == "__main__":
    sys.exit(main())
