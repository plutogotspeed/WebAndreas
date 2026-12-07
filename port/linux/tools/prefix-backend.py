#!/usr/bin/env python3
"""One render queue backend's units, with every global symbol they define renamed with the backend's prefix
(rq/RQBackend.h, #4685), so that backends written under the same names (RQ_Command_*, RQTexture::Create ...) link into
one executable side by side.

  prefix-backend.py --prefix gles2_ --out-dir rq/gles2 --nm nm --objcopy objcopy
                    --dispatchers RQBackend.cpp.o <the set's objects...>

The symbols the set's objects define globally (functions, data, and the weak copies of inline functions, vtables and
type info, whose COMDAT groups are renamed with them) are renamed in each object with objcopy --redefine-syms, in its
definitions and in the other objects' references to it; what the set refers to and doesn't define stays as it is: the
common code's. Each object is written to the output folder under its own file name. The set's RQBackendTable.cpp gives
<prefix>RQBackendFill, which RQBackend.cpp calls.

The objects are renamed one by one, not linked into one relocatable object first (the compiler's -r): LLVM 21's lld,
the aarch64 cross build's linker, writes some of the local section symbols of a -r link as undefined, and the
executable's link then fails on symbols with no name (#4764).

It fails if the set refers to one of the dispatchers' functions (RQBackend.cpp's), which would be a backend missing
an entry: its table would point at the dispatcher, which would call itself.
"""
import argparse
import os
import subprocess
import sys


def symbols(nm, path, defined, types="TDBRWVuiGSC"):
    """The global symbols an object defines (defined, of those nm types) or refers to (not defined)."""
    flags = ["--defined-only", "--extern-only"] if defined else ["--undefined-only"]
    out = subprocess.run([nm, *flags, "--format=posix", path], capture_output=True, text=True, check=True).stdout
    names = set()
    for line in out.splitlines():
        fields = line.split()
        if len(fields) >= 2 and (not defined or fields[1] in types):
            names.add(fields[0])
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--prefix", required=True)
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--nm", default="nm")
    parser.add_argument("--objcopy", default="objcopy")
    parser.add_argument("--dispatchers", action="append", default=[])
    parser.add_argument("objects", nargs="+")
    args = parser.parse_args()

    names = [os.path.basename(path) for path in args.objects]
    if len(set(names)) != len(names):
        sys.exit("prefix-backend.py: two of the set's objects have the same file name: " + " ".join(args.objects))

    defined = set()
    undefined = set()
    for path in args.objects:
        defined |= symbols(args.nm, path, True)
        undefined |= symbols(args.nm, path, False)
    undefined -= defined
    dispatched = set()
    for path in args.dispatchers:
        dispatched |= symbols(args.nm, path, True, "T")  # its functions: the shared data is the backends' to use
    missing = sorted(undefined & dispatched)
    if missing:
        sys.exit(f"prefix-backend.py: the {args.prefix} backend lacks entries rq/RQBackend.h needs: "
                 + " ".join(missing))
    if "RQBackendFill" not in defined:
        sys.exit(f"prefix-backend.py: the {args.prefix} backend's set has no RQBackendFill (rq/RQBackendTable.cpp)")

    os.makedirs(args.out_dir, exist_ok=True)
    renames = os.path.join(args.out_dir, "renames.syms")
    with open(renames, "w") as f:
        for name in sorted(defined):
            f.write(f"{name} {args.prefix}{name}\n")
    for path, name in zip(args.objects, names):
        result = subprocess.run([args.objcopy, f"--redefine-syms={renames}", path, os.path.join(args.out_dir, name)],
                                capture_output=True, text=True)
        if result.returncode:
            sys.exit(f"prefix-backend.py: objcopy failed on {path}:\n{result.stderr}")


if __name__ == "__main__":
    main()
