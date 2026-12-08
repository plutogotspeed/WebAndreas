#!/usr/bin/env python3
"""Compiles the game's scripts, main.scm and script.img, from source (#5055).

usage: build-scm.py [--base] [--check] [--originals DIR] [--rev REV] [--out DIR]

The sources are Almamu/sa_scm_sources (submodule scm/sources): the PC 1.0 scripts as .sc files, the base, with one
commit per fix on top. The compiler is Almamu/sa_script_compiler (submodule scm/compiler), the decompiled sc.exe,
built here with its Linux command line (tools/build-linux.sh --sergeanur-patch: PC's 32 locals). Run
`git submodule update --init scm/compiler scm/sources` first.

- With no option: compiles scm/sources' checked-out commit, the fixed scripts, into build/scm/main.scm and
  build/scm/script.img (what the releases ship in data/script).
- --base: compiles the base instead (scm/base-commit, the last commit before the fixes) into build/scm/base/.
- --check (implies --base): the base's two files have to be scm/originals.sha256's "zeroed" sha256s: the 1.0 files'
  with the bytes after their string arguments' terminating zero zeroed, which Rockstar's compiler left as its stack
  had them and this one writes as zeros (sa_scm_sources' readme, "Matching the 1.0 files"). No game file is needed.
- --originals DIR (implies --base): also compares the base with the game's own files in DIR (data/script of a 1.0
  install): their sha256 has to be scm/originals.sha256's, and every differing byte has to be such a byte. It prints
  the zeroed sha256s, which is how scm/originals.sha256 was written.
- --rev REV: compiles that commit of scm/sources instead (any commit its history has).

script.img is the streamed scripts (the compiler's streamed/*.scm, aaa.scm first) in a VER2 archive as the 1.0 file
has them: sorted by their names in upper case, from the third sector on, each padded to a 2048-byte sector, and each
directory entry's name field over the same background as Rockstar's archive tool left (16-bit words counting up from
0xa6). It needs Python 3.8 or later, bash, git and a C++17 compiler; Linux and macOS (the compiler's command line is
POSIX only).
"""
import argparse
import hashlib
import io
import os
import shutil
import struct
import subprocess
import sys
import tarfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCM = os.path.join(ROOT, "scm")
COMPILER = os.path.join(SCM, "compiler")
SOURCES = os.path.join(SCM, "sources")
ORIGINALS_SHA256 = os.path.join(SCM, "originals.sha256")
BASE_COMMIT = os.path.join(SCM, "base-commit")
# the 1.0 files' compile id (main.scm's header and aaa.scm)
COMPILE_ID = 574
SECTOR = 2048


def run(args, **kwargs):
    print("+", " ".join(args), flush=True)
    return subprocess.run(args, check=True, **kwargs)


def build_compiler():
    """Builds sa_script_compiler's Linux command line, PC's layout; returns its path."""
    if not os.path.isfile(os.path.join(COMPILER, "tools", "build-linux.sh")):
        sys.exit("scm/compiler is empty: git submodule update --init scm/compiler scm/sources")
    # its warnings are the decompiled code's own (sprintf into fixed buffers, as sc.exe does): not shown
    env = dict(os.environ, CXXFLAGS=os.environ.get("CXXFLAGS", "-w"))
    run(["bash", os.path.join(COMPILER, "tools", "build-linux.sh"), "--sergeanur-patch"], env=env)
    return os.path.join(COMPILER, "build", "linux-patched", "sc")


def base_commit():
    for line in open(BASE_COMMIT):
        line = line.strip()
        if line and not line.startswith("#"):
            return line
    sys.exit(f"{BASE_COMMIT} names no commit")


def export_sources(rev, directory):
    """scm/sources' tree at rev, into directory."""
    if not os.path.isdir(os.path.join(SOURCES, "main")) and not os.path.exists(os.path.join(SOURCES, ".git")):
        sys.exit("scm/sources is empty: git submodule update --init scm/compiler scm/sources")
    shutil.rmtree(directory, ignore_errors=True)
    os.makedirs(directory)
    archive = subprocess.run(["git", "-C", SOURCES, "archive", "--format=tar", rev], check=True,
                             capture_output=True).stdout
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        try:
            tar.extractall(directory, filter="data")
        except TypeError:  # a Python without extraction filters (before 3.8.17)
            tar.extractall(directory)
    return subprocess.run(["git", "-C", SOURCES, "rev-parse", rev], check=True, capture_output=True,
                          text=True).stdout.strip()


def pack_img(streamed, path):
    """The VER2 archive of the streamed scripts, as the 1.0 script.img is laid out."""
    names = sorted((name for name in os.listdir(streamed) if name.lower().endswith(".scm")), key=str.upper)
    files = [open(os.path.join(streamed, name), "rb").read() for name in names]
    sector = (8 + 32 * len(names) + SECTOR - 1) // SECTOR
    directory = bytearray(b"VER2" + struct.pack("<I", len(names)))
    body = bytearray()
    background = b"".join(struct.pack("<H", 0xA6 + k) for k in range(12))
    for name, data in zip(names, files):
        size = (len(data) + SECTOR - 1) // SECTOR
        field = bytearray(background)
        encoded = name.encode("ascii")
        if len(encoded) > 23:
            sys.exit(f"{name}: a script.img name has at most 23 characters")
        field[:len(encoded) + 1] = encoded + b"\0"
        directory += struct.pack("<IHH", sector, size, 0) + field
        body += data + bytes(size * SECTOR - len(data))
        sector += size
    directory += bytes(-len(directory) % SECTOR)
    with open(path, "wb") as f:
        f.write(directory + body)


def compile_scripts(compiler, rev, out):
    """Compiles scm/sources at rev into out/main.scm and out/script.img; returns the commit."""
    work = os.path.join(out, "src")
    commit = export_sources(rev, work)
    run([compiler, "--data-dir", "compiler/data", "-san_andreas_pc", "--compile-id", str(COMPILE_ID),
         "--uppercase-strings", "-f", "main.sc"], cwd=work, stdout=subprocess.DEVNULL)
    shutil.copyfile(os.path.join(work, "main.scm"), os.path.join(out, "main.scm"))
    pack_img(os.path.join(work, "streamed"), os.path.join(out, "script.img"))
    with open(os.path.join(out, "commit.txt"), "w") as f:
        f.write(commit + "\n")
    print(f"compiled sa_scm_sources {commit[:12]}: {out}/main.scm, {out}/script.img")
    return commit


def sha256(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def expected():
    """{(file, kind): sha256} from scm/originals.sha256, kind "original" or "zeroed"."""
    result = {}
    for line in open(ORIGINALS_SHA256):
        line = line.strip()
        if line and not line.startswith("#"):
            digest, name, kind = line.split()
            result[(name, kind)] = digest
    return result


def string_padding(ours, at):
    """Whether the byte at `at` is after the terminating zero of a fixed-size string argument in ours (where this
    compiler writes zeros from the terminator on): an 8-byte text label (type 0x09), a 16-byte one (0x0f), or one of
    SAVE_STRING_TO_DEBUG_FILE's (command 0x05b6) four 128-byte strings."""
    if ours[at] != 0:
        return False
    end = at  # the terminator: ours is zero from here to at
    while end > 0 and ours[end - 1] == 0:
        end -= 1
    start = end  # the string's text
    while start > 0 and 0x20 <= ours[start - 1] < 0x7F and end - start < 128:
        start -= 1
    if ours[start - 1] == 0x09 and at < start + 8:
        return True
    if ours[start - 1] == 0x0F and at < start + 16:
        return True
    for command in range(max(0, at - 2 - 4 * 128), at - 1):
        if ours[command:command + 2] == b"\xb6\x05":
            field = command + 2 + (at - command - 2) // 128 * 128
            # the 128-byte field holding at: text from its start to the terminator, zeros from there to at
            if field <= end and all(0x20 <= c < 0x7F for c in ours[field:end]):
                return True
    return False


def zeroed(ours_path, theirs_path):
    """The original with its string padding zeroed, after checking every byte that differs from ours is such
    padding; (bytes, number of differing bytes), or exits listing what else differs."""
    ours, theirs = open(ours_path, "rb").read(), bytearray(open(theirs_path, "rb").read())
    if len(ours) != len(theirs):
        sys.exit(f"{ours_path}: {len(ours)} bytes, the original {len(theirs)}")
    bad, count = [], 0
    for at in range(len(ours)):
        if ours[at] != theirs[at]:
            count += 1
            if string_padding(ours, at):
                theirs[at] = 0
            else:
                bad.append(at)
    if bad:
        for at in bad[:20]:
            print(f"  0x{at:x}: ours {ours[at - 8:at + 8].hex(' ')}  1.0 {bytes(theirs[at - 8:at + 8]).hex(' ')}")
        sys.exit(f"{ours_path}: {len(bad)} bytes differ from the 1.0 file outside string padding")
    return bytes(theirs), count


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--base", action="store_true", help="compile the base (scm/base-commit) into build/scm/base")
    parser.add_argument("--check", action="store_true", help="check the base against scm/originals.sha256")
    parser.add_argument("--originals", help="the 1.0 install's data/script, to compare the base with")
    parser.add_argument("--rev", help="the scm/sources commit to compile (default: its checked-out commit)")
    parser.add_argument("--out", help="the output folder (default build/scm, build/scm/base for the base)")
    args = parser.parse_args()
    base = args.base or args.check or args.originals
    if base and args.rev:
        parser.error("--rev compiles another commit than the base")
    rev = base_commit() if base else (args.rev or "HEAD")
    out = args.out or (os.path.join(ROOT, "build", "scm", "base") if base else os.path.join(ROOT, "build", "scm"))
    os.makedirs(out, exist_ok=True)
    compiler = build_compiler()
    compile_scripts(compiler, rev, out)

    if not base:
        return 0
    want = expected()
    failed = False
    for name in ("main.scm", "script.img"):
        ours = os.path.join(out, name)
        if args.originals:
            theirs = os.path.join(args.originals, name)
            if sha256(theirs) != want[(name, "original")]:
                sys.exit(f"{theirs} isn't the 1.0 file (sha256 {sha256(theirs)})")
            data, count = zeroed(ours, theirs)
            digest = hashlib.sha256(data).hexdigest()
            print(f"{name}: {count} bytes differ from the 1.0 file, all of them string padding; zeroed sha256 {digest}")
        digest = sha256(ours)
        if (name, "zeroed") not in want:
            print(f"{name}: scm/originals.sha256 has no zeroed sha256")
            failed = True
        elif digest == want[(name, "zeroed")]:
            print(f"{name}: matches the 1.0 file with its string padding zeroed ({digest})")
        else:
            print(f"{name}: sha256 {digest}, the 1.0 file's with its string padding zeroed is {want[(name, 'zeroed')]}")
            failed = True
    if failed:
        print("the base doesn't compile to the 1.0 files")
        return 1
    print("matches")
    return 0


if __name__ == "__main__":
    sys.exit(main())
