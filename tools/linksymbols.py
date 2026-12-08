#!/usr/bin/env python3
"""Writes a build's own symbols file, next to its exe: one `address name` line for each function and datum the
link placed, read from that link's own output, so that every build (and every later version of one) says where
its own code and data are, for a modding framework, a debugger or a disassembler (#4750).

usage: linksymbols.py <exe> [--map <map>] [--no-demangle] [-o <file>]

The output is <exe without .exe>.symbols.txt (build/gta_sa.symbols.txt, build/linux/gta_sa.symbols.txt...), in
a plain format: one line a symbol, sorted by address, `address name`, then, after a tab, the
readable form where the name is decorated (llvm-undname for cl's and clang's MSVC names, llvm-cxxfilt for Itanium
ones; left out with a note when neither is on the PATH or in the devenv, or with --no-demangle). Its first line is a
comment that says which build it is:

    # gta_sa.exe i386 PE, base 0x400000, relocatable, sha256 ...

`relocatable` means the image can be loaded at another base (the clang exes, /DYNAMICBASE) and `PIE` that it's
position-independent (the Linux port, its base 0): each is listed at the base its link placed it at, so at run time each
address moves by (actual base - that base): a mod adds the module's real base (GetModuleHandle(NULL),
dl_iterate_phdr / getauxval(AT_PHDR)) to (address - base).

Where the addresses come from, the exe's kind deciding:

- **a PE exe with an MSVC-style map**, link's (tools/windows.py, build/windows-*/gta_sa.map): its public and static
  symbols, Rva+Base;
- **an ELF executable** (the Linux and macOS port's builds): its own symbol table, every FUNC and OBJECT symbol
  defined in a section. No map needed.

The map given is the exe's own: --map defaults to <exe without .exe>.map.

Names are the linker's: cl's and clang's decorated C++ names as they are, a C name
without the underscore its COFF symbol has (`_RwEngineInit` is `RwEngineInit`, `_Foo@8` is `Foo@8`), the asm's
Itanium names with their leading underscore (`_ZN6CGangs14SetGangWeaponsEsiii`), and the Linux port's Itanium and C
names as its ELF has them. Left out, as export-symbols.py leaves them out: IDA's placeholders (`sub_`, `unk_`...),
names with a `$`, cl's string and float constants (`??_C@`, `__real@`), and the linker's own: the import tables
(`__imp_`, `_IMPORT_DESCRIPTOR_`, `_NULL_THUNK_DATA`) and absolute or linker-defined symbols.

Anything wrong (no map, an exe or map it can't read, nothing found) ends it with an error, and the build that ran
it says the symbols file wasn't written.
"""
import hashlib
import shutil
import subprocess
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# IDA's placeholders, cl's constants and the asm's Itanium names (export-symbols.py's, in the matching repository)
PLACEHOLDER = re.compile(r"^(sub|nullsub|j_sub|loc|locret|unk|byte|word|dword|qword|off|flt|dbl|stru|asc|algn|"
                         r"eh_unwind|eh_handler|dummy)_[0-9a-fA-F]+(_\d+)?$|^[0-9a-fA-F]{6,8}$")
# cl's constants, named from their bytes
LITERAL = re.compile(r"^(\?\?_C@|__real@|__xmm@)")
# libGTASA's Itanium names, as the asm has them without their first underscore (some cut short by IDA)
ITANIUM = re.compile(r"^Z[NL]?\d|^ZN")

# the linker's own names, not the game's
LINKER = re.compile(r"^(_?_imp_|_?__IMPORT_DESCRIPTOR_|_?__NULL_IMPORT_DESCRIPTOR|\x7f)|_NULL_THUNK_DATA$")
# LINK's and lld-link's: section:offset, name, Rva+Base, flags, object
MSVC_LINE = re.compile(r"^ ([0-9a-f]{4}):([0-9a-f]{8})\s+(\S+)\s+([0-9a-f]{8,16})(?: f)?(?: i)?\s+(\S.*)$")


class Failure(Exception):
    pass


def wanted(name):
    return (name and not LINKER.search(name) and "$" not in name and not PLACEHOLDER.match(name)
            and not LITERAL.match(name))


def linker_name(symbol):
    """A COFF symbol as the source says it: C's underscore off, C++'s decoration kept, and cl's constants as cl names
    them."""
    return symbol[1:] if symbol.startswith("_") and not LITERAL.match(symbol) else symbol


def coff_name(symbol):
    """A COFF symbol as export-symbols.py names it, or None when it's left out."""
    if not wanted(symbol):
        return None
    name = linker_name(symbol)
    # the asm's Itanium names, C names to the assembler, get back the underscore their own name has
    if not wanted(name):
        return None
    return "_" + name if ITANIUM.match(name) else name


def add(found, address, name):
    """One more name at an address (an alias: a constructor's C1 and C2, a folded function), each once."""
    names = found.setdefault(address, [])
    if name not in names:
        names.append(name)


def pe_identity(data):
    """(machine, preferred base, whether it can be moved) from a PE image's headers."""
    if data[:2] != b"MZ":
        raise Failure("not a PE image")
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise Failure("not a PE image")
    machine, characteristics = struct.unpack_from("<H", data, pe + 4)[0], struct.unpack_from("<H", data, pe + 22)[0]
    magic = struct.unpack_from("<H", data, pe + 24)[0]
    if magic == 0x20b:
        base = struct.unpack_from("<Q", data, pe + 24 + 24)[0]
        dll = struct.unpack_from("<H", data, pe + 24 + 70)[0]
    else:
        base = struct.unpack_from("<I", data, pe + 24 + 28)[0]
        dll = struct.unpack_from("<H", data, pe + 24 + 70)[0]
    arch = {0x14c: "i386", 0x8664: "x86-64", 0xaa64: "arm64"}.get(machine, f"machine {machine:#x}")
    # relocations stripped, or no DYNAMIC_BASE: Windows loads it at its base or not at all
    moves = not characteristics & 1 and bool(dll & 0x40)
    return arch, base, moves


def msvc_map_symbols(path):
    """{address: [names]} from LINK's or lld-link's map: its publics and statics, at Rva+Base."""
    found = {}
    with open(path, errors="replace") as f:
        for line in f:
            m = MSVC_LINE.match(line.rstrip())
            if not m or m[1] == "0000" or m[5].startswith("<"):
                continue
            name = coff_name(m[3])
            if name:
                add(found, int(m[4], 16), name)
    return found


def elf_symbols(data):
    """(arch, base, is PIE, {address: [names]}) from an ELF executable's own symbol table."""
    bits = {1: 32, 2: 64}.get(data[4])
    if data[:4] != b"\x7fELF" or not bits or data[5] != 1:
        raise Failure("not a little-endian ELF file")
    wide = bits == 64
    header = "<HHIQQQIHHHHHH" if wide else "<HHIIIIIHHHHHH"
    (kind, machine, _, _, phoff, shoff, _, _, phentsize, phnum, shentsize, shnum, _) = \
        struct.unpack_from(header, data, 16)
    arch = {3: "i386", 62: "x86-64", 183: "arm64"}.get(machine, f"machine {machine}")
    loads = []
    for i in range(phnum):
        at = phoff + i * phentsize
        if wide:
            p_type, _, _, vaddr = struct.unpack_from("<IIQQ", data, at)
        else:
            p_type, _, vaddr = struct.unpack_from("<III", data, at)
        if p_type == 1:
            loads.append(vaddr)
    base = min(loads) if loads else 0
    sections = []
    for i in range(shnum):
        at = shoff + i * shentsize
        if wide:
            _, sh_type, _, _, offset, size, link, _, _, entsize = struct.unpack_from("<IIQQQQIIQQ", data, at)
        else:
            _, sh_type, _, _, offset, size, link, _, _, entsize = struct.unpack_from("<IIIIIIIIII", data, at)
        sections.append((sh_type, offset, size, link, entsize))
    found = {}
    tables = [s for s in sections if s[0] == 2]
    if not tables:
        raise Failure("the ELF has no symbol table (stripped?)")
    for _, offset, size, link, entsize in tables:
        strings = sections[link][1]
        for at in range(offset + entsize, offset + size, entsize):
            if wide:
                name, info, _, shndx, value, _ = struct.unpack_from("<IBBHQQ", data, at)
            else:
                name, value, _, info, _, shndx = struct.unpack_from("<IIIBBH", data, at)
            # a FUNC, OBJECT or IFUNC defined in a section of its own (not undefined, absolute or common)
            if info & 0xf not in (1, 2, 10) or shndx == 0 or shndx >= 0xff00:
                continue
            end = data.index(b"\0", strings + name)
            symbol = data[strings + name:end].decode("latin-1")
            if wanted(symbol):
                add(found, value, symbol)
    return arch, base, kind == 3, found


def write(exe, map_path=None, output=None, demangle=True, quiet=False):
    """Writes exe's symbols file; returns its path. Raises Failure with the reason when it can't."""
    if not os.path.exists(exe):
        raise Failure(f"no {exe}")
    with open(exe, "rb") as f:
        data = f.read()
    digest = hashlib.sha256(data).hexdigest()
    stem = exe[:-4] if exe.lower().endswith(".exe") else exe
    output = output or stem + ".symbols.txt"
    if data[:4] == b"\x7fELF":
        arch, base, pie, found = elf_symbols(data)
        kind, placement = "ELF", "PIE" if pie else "fixed"
    else:
        arch, base, moves = pe_identity(data)
        kind, placement = "PE", "relocatable" if moves else "fixed"
        map_path = map_path or stem + ".map"
        if not os.path.exists(map_path):
            raise Failure(f"no {map_path}, the link's map, to read the symbols from")
        with open(map_path, errors="replace") as f:
            head = f.read(4096)
        if "Preferred load address" not in head:
            raise Failure(f"{map_path} isn't a map of LINK's or lld-link's")
        found = msvc_map_symbols(map_path)
    if not found:
        raise Failure(f"no symbols found for {exe}")
    readable = {}
    if demangle:
        try:
            readable = demangled({name for names in found.values() for name in names})
        except SystemExit as e:
            print(f"{os.path.basename(output)}: no readable third column ({e})")
    width = 16 if base + max(found) > 0xffffffff else 8
    with open(output, "w", newline="\n") as f:
        f.write(f"# {os.path.basename(exe)} {arch} {kind}, base {base:#x}, {placement}, sha256 {digest}\n")
        for address, names in sorted(found.items()):
            for name in names:
                f.write(f"{address:0{width}x} {name}" + (f"\t{readable[name]}" if name in readable else "") + "\n")
    if not quiet:
        shown = os.path.relpath(output, ROOT) if os.path.abspath(output).startswith(ROOT + os.sep) else output
        print(f"{shown}: {sum(map(len, found.values()))} symbols of {os.path.basename(exe)} ({arch} {kind}, "
              f"base {base:#x}, {placement})")
    return output


def demangled(names):
    """{name: its readable form} for the decorated ones, by llvm-undname (MSVC) and llvm-cxxfilt (Itanium)."""
    readable = {}
    for tool, kind in (("llvm-undname", "?"), ("llvm-cxxfilt", "_Z")):
        exe = shutil.which(tool) or os.path.join(ROOT, ".devenv", "profile", "bin", tool)
        if not os.path.exists(exe) and os.name == "nt":
            # LLVM's Windows installer's (GitHub's Windows runners have it)
            exe = os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "LLVM", "bin", tool + ".exe")
        if not os.path.exists(exe):
            sys.exit(f"--demangle needs {tool} (it's in the devenv)")
        todo = sorted(n for n in names if n.startswith(kind))
        out = subprocess.run([exe], input="\n".join(todo) + "\n", capture_output=True, text=True).stdout
        if tool == "llvm-undname":
            # each name echoed, then its result, then a blank line; a name it can't read has only the echo (the error
            # goes to stderr, and it exits 1)
            blocks = [block.split("\n") for block in out.split("\n\n")]
            readable.update((b[0], b[1]) for b in blocks if len(b) > 1 and b[1])
        else:
            # one result a line, a name it can't read as it is
            readable.update((n, r) for n, r in zip(todo, out.split("\n")) if r != n)
    return readable


def run(exe, map_path=None):
    """write, for a build: whether it worked, having said why not."""
    try:
        write(exe, map_path)
        return True
    except (Failure, OSError, struct.error, ValueError) as e:
        print(f"the symbols file of {exe} wasn't written: {e}")
        return False


def main():
    args = sys.argv[1:]
    options = {}
    for flag in ("--map", "-o"):
        if flag in args:
            at = args.index(flag)
            options[flag] = args[at + 1]
            del args[at:at + 2]
    demangle = "--no-demangle" not in args
    args = [a for a in args if a != "--no-demangle"]
    if len(args) != 1 or args[0].startswith("-"):
        sys.exit(__doc__)
    try:
        write(args[0], options.get("--map"), options.get("-o"), demangle)
    except (Failure, OSError, struct.error, ValueError) as e:
        sys.exit(f"the symbols file of {args[0]} wasn't written: {e}")


if __name__ == "__main__":
    main()
