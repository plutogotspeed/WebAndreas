"""The renderers the Windows exes add to PC's D3D9 one (#4688, #4682): RWMBR's (port/linux/renderer, the Linux port's
RenderWare driver), chosen in the device selection dialog. tools/windows.py builds and links what this gives, with
MSVC's cl, ml or ml64 and link.

PC's D3D9 driver and RWMBR's are both RenderWare drivers, so they define the same names (_rwDeviceGetHandle, the
D3D9 entry points the game calls, the skin and matfx pipelines' setup, the game's custom pipelines...). The exe links
both as two sets of objects, as the Linux port links its render queue's backends (port/linux/tools/prefix-backend.py):

- **The D3D9 set**: the objects of the units the Linux port leaves out for its renderer (D3D9_UNITS, the D3D9 part
  of port/linux/platform-units.cmake): RenderWare's D3D9 driver, its plugins' D3D9 pipelines, the game's D3D9
  pipelines, rasters, texture dictionaries and texture pool.
- **The RWMBR set**: RWMBR's driver, its pipelines, its glue and render_null.cpp's D3D9 entry points, compiled here as
  the Linux port's CMakeLists.txt compiles them, with port/windows/renderer's Win32 layer (the WGL context on PC's
  window, threads, the D3D9 device osw.cpp asks for its gamma ramp) and gl_win32.cpp (written here from GLES2/gl2.h:
  each GL ES 2 function looked up in the WGL context). Its render queue backend, GL ES 2's (rq/es2 and
  glue/rwmbr_gl.cpp), is a set of its own inside it with the prefix gles2_, as on Linux (rq/RQBackend.h).

Every name both sets define (not the duplicable COMDAT copies of inline functions, which are the same in both) is
renamed in each set's objects, with the prefix d3d9_ or mbr_, by rewriting the objects' own COFF symbol tables (Coff,
below): what a set calls of its own goes to its own. Everything else still calls the shared name, which the dispatcher
(render_sets.asm, MASM, written here) defines: a jump through a table the selection fills with one set's functions,
the D3D9 set's until then. The dispatcher's PortRenderSetLinked and PortRenderSetSelect are what osw.cpp's device
selection calls (#4686): it selects the saved renderer before RenderWare starts, as a driver's plugins are registered
in RwEngineInit.

Data both sets define and other units use can't be dispatched: RWMBR's units leave it to the D3D9 set's copy, under
GTASA_RENDER_SET (_rpSkinGlobals, the custom pipelines' two parameters the game sets: each the same type in both),
and anything more is an error. The data only each set uses (the custom pipelines' ObjPipeline...) is its own.

The GL ES and Khronos headers (GLES2/gl2.h, EGL/egl.h, KHR/khrplatform.h) are the Khronos registry's, committed in
thirdparty/khronos (#4713); GTASA_RENDER_INCLUDE (folders separated by os.pathsep) is looked in first, then them, the
devenv's profile and pkg-config's glesv2. Without any, the exe is linked with D3D9 only.

Vulkan (#4724) is a second render queue backend in RWMBR's set, rq/vulkan with the prefix vk_ (as on Linux), when the
Vulkan headers (vulkan/vulkan.h: the same places, Vulkan-Headers' committed in thirdparty/vulkan-headers-1.4.357) and
tools/vkspirv.py's SPIR-V table are there (a Windows host without glslc takes the table another host made,
$GTASA_VULKAN_SPIRV_TABLE). Its shaders' SPIR-V is the table's: there's no shaderc for Windows. Nothing of
vulkan-1.dll is imported: vk_win32.cpp (written here, in RWMBR's set) gives each Vulkan function the backend and the
window layer call, looked up in the loader (window_win32.cpp's PortVulkanProcAddress) on its first call, so a start
on D3D9 or OpenGL never loads it and a machine without Vulkan only loses that choice. The surface is
VK_KHR_win32_surface's on PC's window.
"""
import os
import re
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vkspirv  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# the render headers committed in thirdparty/ (#4713): the Khronos registry's GL ES 2, EGL and KHR ones, Vulkan-Headers'
KHRONOS_INCLUDE = os.path.join(ROOT, "thirdparty", "khronos")
VULKAN_INCLUDE = os.path.join(ROOT, "thirdparty", "vulkan-headers-1.4.357")
RENDERER = "port/linux/renderer"
WINDOWS = "port/windows/renderer"
RQ = RENDERER + "/RWMBR/SDK/rq"
# the D3D9 units of port/linux/platform-units.cmake's GTASA_PLATFORM_UNITS: what RWMBR's driver stands for
D3D9_UNITS = [
    "src/Game/Pipes/MBR/CustomBuildingDNPipeline.cpp",
    "src/Game/Pipes/MBR/CustomBuildingPipeline.cpp",
    "src/Game/Pipes/MBR/CustomCarEnvMapPipeline.cpp",
    "src/Game/Pipes/MBR/CustomPipelinesCommon.cpp",
    "src/Game/RwStuff/d3d9raster.c",
    "src/Game/RwStuff/d3d9texdic.c",
    "src/Game/RwStuff/TexturePool.cpp",
    "src/RenderWare/driver/d3d9/D3D9lights.c",
    "src/RenderWare/driver/d3d9/D3D9pipe.c",
    "src/RenderWare/driver/d3d9/d3d92drend.c",
    "src/RenderWare/driver/d3d9/d3d9convrt.c",
    "src/RenderWare/driver/d3d9/d3d9device.c",
    "src/RenderWare/driver/d3d9/d3d9dxttex.c",
    "src/RenderWare/driver/d3d9/d3d9rendst.c",
    "src/RenderWare/driver/d3d9/d3d9vertexbuffer.c",
    "src/RenderWare/driver/d3d9/d3d9vertexdeclaration.c",
    "src/RenderWare/driver/d3d9/d3d9vertexshader.c",
    "src/RenderWare/driver/d3d9/d3d9vertexshaderutils.c",
    "src/RenderWare/driver/d3d9/nodeD3D9AtomicAllInOne.c",
    "src/RenderWare/driver/d3d9/nodeD3D9SubmitNoLight.c",
    "src/RenderWare/driver/d3d9/nodeD3D9WorldSectorAllInOne.c",
    "src/RenderWare/plugin/anisot/rpanisot.c",
    "src/RenderWare/plugin/matfx/d3d9/effectPipesD3D9.c",
    "src/RenderWare/plugin/skin2/d3d9/skind3d9.c",
    "src/RenderWare/plugin/skin2/d3d9/skind3d9generic.c",
    "src/RenderWare/plugin/skin2/d3d9/skind3d9instance.c",
    "src/RenderWare/plugin/skin2/d3d9/skind3d9pipesshared.c",
    "src/RenderWare/plugin/skin2/d3d9/ssematbl.c",
    "src/RenderWare/plugin/skin2/d3d9/x86matbl.c",
    "src/RenderWare/world/pipe/p2/mbr/native.c",
]
# the renderers as osw.cpp's dialog names them (its rendererOptions), and the render queue backend each selects (Vulkan
# when it's built)
RENDERERS = {"opengl": "gles2"}
VULKAN_RENDERER = {"vulkan": "vulkan"}
SETS = (("d3d9", "d3d9_"), ("mbr", "mbr_"))
# x86-64 objects, whose C names have no underscore, and a dispatcher of 8-byte slots (set by tools/windows.py --arch)
X64 = False


def c_symbol(name):
    """A C name as its COFF symbol: _name on x86, name on x86-64."""
    return name if X64 else "_" + name


def rwmbr_sources():
    """(common, the GL ES 2 backend's, the game's): RWMBR's units as port/linux/CMakeLists.txt sorts them, and the Win32
    layer's. The game's get the game's flags (its precompiled header's text, char unsigned)."""
    def glob(folder, suffix=".cpp"):
        path = os.path.join(ROOT, *folder.split("/"))
        return sorted(f"{folder}/{name}" for name in os.listdir(path) if name.endswith(suffix))

    gles2 = [path for path in glob(RQ + "/es2") if not path.endswith("RQES2ShaderBuilder.cpp")]
    gles2 += [RENDERER + "/glue/rwmbr_gl.cpp", RQ + "/RQBackendTable.cpp"]
    common = (glob(RENDERER + "/RWMBR/SDK/driver/mbr") + glob(RQ) + [RQ + "/es2/RQES2ShaderBuilder.cpp"] +
              glob(RENDERER + "/RWMBR/SDK/gl2toes2") + glob(RENDERER + "/RWMBR/SDK/world/pipe/p2/mbr") +
              glob(RENDERER + "/RWMBR/SDK/src/pipe/p2/mbr") + glob(RENDERER + "/RWMBR/SDK/plugin/skin2/mbr") +
              glob(RENDERER + "/RWMBR/SDK/plugin/matfx/mbr") + glob(RENDERER + "/glue") + glob(WINDOWS))
    common = [path for path in common if path not in gles2]
    game = ["port/linux/stubs/render_null.cpp"] + glob(RENDERER + "/pipes") + [
        RENDERER + "/RWMBR/SDK/gl2toes2/ImplShaderCache.cpp"]
    common = [path for path in common if path not in game]
    return common, gles2, game


def header_folders():
    """Where the render headers are looked for: GTASA_RENDER_INCLUDE's folders (an override), thirdparty/'s (the
    default), the devenv's profile, and on Windows the Vulkan SDK's Include (its installer sets VULKAN_SDK); then
    pkg-config's (gl_headers, vulkan_headers)."""
    folders = [path for path in os.environ.get("GTASA_RENDER_INCLUDE", "").split(os.pathsep) if path]
    folders += [KHRONOS_INCLUDE, VULKAN_INCLUDE]
    folders.append(os.path.join(ROOT, ".devenv", "profile", "include"))
    if os.environ.get("VULKAN_SDK"):
        folders.append(os.path.join(os.environ["VULKAN_SDK"], "Include"))
    return folders


def pkg_config_folders(*packages):
    """pkg-config's include folders for packages, or none. Run by the path shutil.which gives: Windows runners have
    Strawberry Perl's pkg-config.bat on the PATH, which CreateProcess doesn't find by its bare name (release.yml's
    windows-x64 job: FileNotFoundError); one that doesn't run gives none."""
    tool = shutil.which("pkg-config")
    if not tool:
        return []
    try:
        result = subprocess.run([tool, "--cflags-only-I", *packages], capture_output=True, text=True)
    except OSError:
        return []
    return [flag[2:] for flag in result.stdout.split() if flag.startswith("-I")]


def gl_headers():
    """The folder with GLES2/gl2.h, EGL/egl.h and KHR/khrplatform.h, or None."""
    for folder in header_folders() + pkg_config_folders("glesv2", "egl"):
        if all(os.path.isfile(os.path.join(folder, *name.split("/")))
               for name in ("GLES2/gl2.h", "EGL/egl.h", "KHR/khrplatform.h")):
            return folder
    return None


def vulkan_headers():
    """The folder with vulkan/vulkan.h and vulkan/vulkan_core.h, or None."""
    for folder in header_folders() + pkg_config_folders("vulkan"):
        if all(os.path.isfile(os.path.join(folder, "vulkan", name)) for name in ("vulkan.h", "vulkan_core.h")):
            return folder
    return None



# ---- COFF objects: their symbols, read and renamed (the objects' own symbol table, no other tool) ----

IMAGE_SCN_LNK_COMDAT = 0x1000
IMAGE_COMDAT_SELECT_NODUPLICATES = 1
CLASS_EXTERNAL = 2
CLASS_STATIC = 3
# a weak external: a name that's another's unless something defines it (clang's vector deleting destructors; kept
# as a set's own copy, never dispatched)
CLASS_WEAK_EXTERNAL = 105
BIGOBJ_CLASS = bytes.fromhex("c7a1bad1eebaa94baf20faf66aa4dcb8")


class Coff:
    """An object's header and symbol table: a plain one or a /bigobj one (20-byte symbols, 32-bit section numbers)."""

    def __init__(self, path):
        with open(path, "rb") as f:
            self.data = bytearray(f.read())
        d = self.data
        machine, sections = struct.unpack_from("<HH", d, 0)
        if machine == 0 and sections == 0xFFFF and d[12:28] == BIGOBJ_CLASS:
            self.machine = struct.unpack_from("<H", d, 6)[0]
            self.sections, self.table, self.count = struct.unpack_from("<III", d, 44)
            self.section_headers, self.entry, self.section_format = 56, 20, "<i"
        else:
            self.machine = machine
            self.sections = sections
            self.table, self.count, optional = struct.unpack_from("<IIH", d, 8)
            self.section_headers, self.entry, self.section_format = 20 + optional, 18, "<h"
        self.strings = self.table + self.entry * self.count

    def name(self, raw):
        if raw[:4] == b"\0\0\0\0":
            offset = struct.unpack_from("<I", raw, 4)[0]
            end = self.data.index(b"\0", self.strings + offset)
            return self.data[self.strings + offset:end].decode("latin-1")
        return bytes(raw).rstrip(b"\0").decode("latin-1")

    def symbols(self):
        """(index, name, value, section, type, storage, aux count) of each symbol."""
        i = 0
        while i < self.count:
            at = self.table + self.entry * i
            raw = self.data[at:at + 8]
            value = struct.unpack_from("<I", self.data, at + 8)[0]
            section = struct.unpack_from(self.section_format, self.data, at + 12)[0]
            rest = at + 12 + (4 if self.entry == 20 else 2)
            kind, storage, aux = struct.unpack_from("<HBB", self.data, rest)
            yield i, self.name(raw), value, section, kind, storage, aux
            i += 1 + aux

    def comdat_selections(self):
        """{section number: its COMDAT selection} from the sections' definition symbols."""
        comdat = set()
        for n in range(self.sections):
            characteristics = struct.unpack_from("<I", self.data, self.section_headers + 40 * n + 36)[0]
            if characteristics & IMAGE_SCN_LNK_COMDAT:
                comdat.add(n + 1)
        selections = {}
        for i, name, value, section, kind, storage, aux in self.symbols():
            if storage == CLASS_STATIC and value == 0 and aux and section in comdat and section not in selections:
                selections[section] = self.data[self.table + self.entry * (i + 1) + 14]
        return selections

    def rename(self, names, path):
        """Writes the object to path with each symbol of names (old: new) renamed."""
        if self.strings + struct.unpack_from("<I", self.data, self.strings)[0] != len(self.data):
            sys.exit(f"{path}: its string table isn't the object's end")
        extra = bytearray()
        size = struct.unpack_from("<I", self.data, self.strings)[0]
        for i, name, value, section, kind, storage, aux in self.symbols():
            new = names.get(name)
            if new is None or storage not in (CLASS_EXTERNAL, CLASS_WEAK_EXTERNAL):
                continue
            at = self.table + self.entry * i
            encoded = new.encode("latin-1")
            if len(encoded) <= 8:
                self.data[at:at + 8] = encoded.ljust(8, b"\0")
            else:
                self.data[at:at + 8] = b"\0\0\0\0" + struct.pack("<I", size + len(extra))
                extra += encoded + b"\0"
        out = self.data + extra
        struct.pack_into("<I", out, self.strings, size + len(extra))
        with open(path, "wb") as f:
            f.write(out)


def coff_symbols(path):
    """{name: (defined, comdat, function)} of an object's external symbols: defined in a section of its own (a
    common symbol counts as defined data), in a COMDAT section that may be duplicated (an inline function's copy:
    cl's /Gy puts every function in a COMDAT of its own, but a plain one may not be duplicated), of a function's
    type."""
    coff = Coff(path)
    if coff.machine != (0x8664 if X64 else 0x14C):
        return {}  # not an object of the target's: the resources' .res
    selections = coff.comdat_selections()
    found = {}
    for i, name, value, section, kind, storage, aux in coff.symbols():
        if storage == CLASS_EXTERNAL:
            defined = section > 0 or (section == 0 and value != 0)
            duplicable = section in selections and selections[section] != IMAGE_COMDAT_SELECT_NODUPLICATES
            found[name] = (defined, duplicable, (kind >> 4) == 2)
        elif storage == CLASS_WEAK_EXTERNAL:
            found[name] = (True, True, (kind >> 4) == 2)
    return found


def renamed(name, prefix):
    """A symbol's name with a prefix, as a C name's would be: after a C name's underscore (so the set's
    RQBackendFill is gles2_RQBackendFill to C), ahead of a C++ name's question mark. On x86-64 a C name has no
    underscore, so the prefix goes ahead of every name."""
    if X64:
        return prefix + name
    if name.startswith("_"):
        return "_" + prefix + name[1:]
    if name.startswith("@"):
        return "@" + prefix + name[1:]
    return prefix + name


def rename(objects, names, prefix, folder):
    """Copies of the objects into folder with every one of names renamed with prefix."""
    os.makedirs(folder, exist_ok=True)
    table = {name: renamed(name, prefix) for name in names}
    with open(os.path.join(folder, "renames.txt"), "w", newline="\n") as f:
        f.write("".join(f"{old} {new}\n" for old, new in sorted(table.items())))
    out = []
    for path in objects:
        target = os.path.join(folder, os.path.basename(path))
        if target in out:
            sys.exit(f"two objects named {os.path.basename(path)} in one set")
        Coff(path).rename(table, target)
        out.append(target)
    return out


def defined_names(objects, comdat=False):
    """The external names a set of objects defines: strong ones only, or the duplicable COMDAT ones too."""
    names = {}
    for path in objects:
        for name, (defined, in_comdat, function) in coff_symbols(path).items():
            if defined and (comdat or not in_comdat):
                names[name] = function
    return names


def referenced_names(objects):
    names = set()
    for path in objects:
        names |= {name for name, (defined, _, _) in coff_symbols(path).items() if not defined}
    return names

GL_PROTOTYPE = re.compile(r"^GL_APICALL\s+(.+?)\s*GL_APIENTRY\s+(gl\w+)\s*\((.*?)\);", re.M | re.S)


def gl_stubs(header):
    """gl_win32.cpp: each function of GLES2/gl2.h, looked up in the current WGL context on its first call
    (window_win32.cpp's PortWindowGLGetProcAddress). glShaderSource gives a GL ES shader without #version a
    "#version 100" line, which a desktop GL context needs to read GLSL ES 1.00 (GL 4.1's ES2_compatibility)."""
    with open(header, encoding="utf-8", errors="replace") as f:
        text = f.read()
    lines = ["// written by tools/windowsrender.py from GLES2/gl2.h (#4688): GL ES 2's functions on a desktop GL context",
             "#include <GLES2/gl2.h>", "#include <stdlib.h>", "#include <string.h>", "",
             "void *PortWindowGLGetProcAddress(const char *name);", "",
             "namespace {", "template <typename Function> Function Look(Function &cached, const char *name)", "{",
             "    if (!cached)", "        cached = (Function)PortWindowGLGetProcAddress(name);", "    return cached;",
             "}", "}  // namespace", "", 'extern "C" {']
    for returns, name, params in GL_PROTOTYPE.findall(text):
        params = " ".join(params.split())
        args = [] if params in ("", "void") else [re.split(r"[\s*]+", p.strip())[-1] for p in params.split(",")]
        call = f"Look(function, \"{name}\")({', '.join(args)})"
        body = f"return {call};" if returns.strip() != "void" else f"{call};"
        if name == "glShaderSource":
            body = ("if (count == 1 && string[0] && strncmp(string[0], \"#version\", 8) != 0) {\n"
                    "        int size = length && length[0] >= 0 ? length[0] : (int)strlen(string[0]);\n"
                    "        char *source = (char *)malloc(size + 14);\n"
                    "        memcpy(source, \"#version 100\\n\", 13);\n"
                    "        memcpy(source + 13, string[0], size);\n"
                    "        source[13 + size] = '\\0';\n"
                    "        const GLchar *sources[1] = {source};\n"
                    "        Look(function, \"glShaderSource\")(shader, 1, sources, NULL);\n"
                    "        free(source);\n"
                    "        return;\n"
                    "    }\n    " + body)
        lines += [f"{returns} GL_APIENTRY {name}({params})", "{",
                  f"    static {returns}(GL_APIENTRY * function)({params});", f"    {body}", "}"]
    lines += ["}", ""]
    return "\n".join(lines)


VK_PROTOTYPE = re.compile(r"^VKAPI_ATTR\s+(.+?)\s+VKAPI_CALL\s+(vk\w+)\s*\((.*?)\);", re.M | re.S)


def vk_stubs(folder, wanted):
    """vk_win32.cpp: each Vulkan function of wanted (their names: the ones RWMBR's set calls), looked up in vulkan-1.dll
    on its first call (window_win32.cpp's PortVulkanProcAddress), with vulkan_core.h's and vulkan_win32.h's
    prototypes."""
    text = ""
    for name in ("vulkan_core.h", "vulkan_win32.h"):
        with open(os.path.join(folder, "vulkan", name), encoding="utf-8", errors="replace") as f:
            text += f.read()
    lines = ["// written by tools/windowsrender.py from vulkan_core.h (#4724): the Vulkan functions RWMBR's set",
             "// calls, looked up in the Vulkan loader on their first call: nothing of vulkan-1.dll is imported",
             "#include <windows.h>", "#define VK_USE_PLATFORM_WIN32_KHR", "#include <vulkan/vulkan.h>", "",
             "void *PortVulkanProcAddress(const char *name);", "", 'extern "C" {']
    found = set()
    for returns, name, params in VK_PROTOTYPE.findall(text):
        if name not in wanted or name in found:
            continue
        found.add(name)
        params = " ".join(params.split())
        args = [] if params in ("", "void") else [re.split(r"[\s*]+", p.split("[")[0].strip())[-1]
                                                  for p in params.split(",")]
        call = f"function({', '.join(args)})"
        lines += [f"{returns} VKAPI_CALL {name}({params})", "{", f"    static PFN_{name} function;",
                  "    if (!function)", f'        function = (PFN_{name})PortVulkanProcAddress("{name}");',
                  f"    {'return ' if returns.strip() != 'void' else ''}{call};", "}"]
    lines += ["}", ""]
    missing = sorted(set(wanted) - found)
    if missing:
        sys.exit("Vulkan functions with no prototype in vulkan_core.h or vulkan_win32.h: " + " ".join(missing))
    return "\n".join(lines)


def dispatcher(functions, sets, renderers):
    """render_sets.asm: for each function both sets define, a jump through its slot of the table, which holds the D3D9
    set's until PortRenderSetSelect copies another set's row in; and the table of each set. Then
    render_sets.cpp's PortRenderSetLinked and PortRenderSetSelect."""
    names = sorted(functions)
    # MASM (ml for x86, ml64 for x86-64): the names are the objects' own (decorated), so no language type is given
    asm = ["; written by tools/windowsrender.py (#4688): the functions both renderer sets define, dispatched"]
    if not X64:
        asm += [".686", ".model flat"]
    asm += ["option casemap:none", ""]
    slots = c_symbol("PortRenderSetSlots")
    size, word, ptr = (8, "dq", "qword") if X64 else (4, "dd", "dword")
    for set_name, prefix in sets:
        asm += [f"EXTERN {renamed(name, prefix)}:PROC" for name in names]
    asm += [f"PUBLIC {name}" for name in names]
    asm += [f"PUBLIC {slots}"] + [f"PUBLIC {c_symbol(f'PortRenderSet_{set_name}')}" for set_name, _ in sets]
    asm += ["", ".data", "ALIGN 16", f"{slots} LABEL {ptr}"]
    asm += [f"\t{word} {renamed(name, sets[0][1])}" for name in names] or [f"\t{word} 0"]
    asm += ["", ".const"]
    for set_name, prefix in sets:
        asm += ["ALIGN 16", f"{c_symbol(f'PortRenderSet_{set_name}')} LABEL {ptr}"]
        asm += [f"\t{word} {renamed(name, prefix)}" for name in names] or [f"\t{word} 0"]
    asm += ["", ".code"]
    for i, name in enumerate(names):
        asm += ["ALIGN 16", f"{name} PROC", f"\tjmp {ptr} ptr [{slots} + {size * i}]", f"{name} ENDP"]
    asm += ["", "END", ""]
    cpp = ["// written by tools/windowsrender.py (#4688): the renderer sets linked in, and their selection",
           "#include <stdio.h>", "#include <stdlib.h>", "#include <string.h>", "",
           f"enum {{ SLOTS = {max(len(names), 1)} }};",
           'extern "C" void *PortRenderSetSlots[SLOTS];']
    cpp += [f'extern "C" void *const PortRenderSet_{set_name}[SLOTS];' for set_name, _ in sets]
    cpp += ["bool RQSelectBackend(const char *name);\nbool RQBackendWantsVulkanWindow();\n"
            "void PortWindowUseVulkan(bool vulkan);" if renderers else ""]
    cpp += ["", "namespace {", "struct Renderer", "{",
            "    const char *name;  // osw.cpp's (its rendererOptions)", "    void *const *row;",
            "    const char *backend;  // the render queue's, for RWMBR's", "};", "const Renderer renderers[] = {",
            '    {"d3d9", PortRenderSet_d3d9, NULL},']
    cpp += [f'    {{"{name}", PortRenderSet_mbr, "{backend}"}},' for name, backend in renderers.items()]
    cpp += ["};", "const Renderer *selected;", "", "const Renderer *Find(const char *name)", "{",
            "    for (unsigned i = 0; i < sizeof(renderers) / sizeof(renderers[0]); i++)",
            "        if (name && strcmp(renderers[i].name, name) == 0)", "            return &renderers[i];",
            "    return NULL;", "}", "}  // namespace", "",
            "// whether this exe has the renderer osw.cpp names (d3d9, opengl, vulkan)",
            'extern "C" int PortRenderSetLinked(const char *name) { return Find(name) != NULL; }', "",
            "// before RwEngineInit: the renderer's set is the one RenderWare's device and the game's D3D9 calls go to",
            'extern "C" int PortRenderSetSelect(const char *name)', "{",
            "    // a window program's stderr goes nowhere: $GTASA_PORT_LOG names a file for the renderers' traces",
            '    static bool logOpened;', '    if (!logOpened && getenv("GTASA_PORT_LOG")) {', "        logOpened = true;",
            '        freopen(getenv("GTASA_PORT_LOG"), "a", stderr);', "        setvbuf(stderr, NULL, _IONBF, 0);",
            "    }",
            "    const Renderer *renderer = Find(name);", "    if (!renderer)", "        return 0;",
            ("    if (renderer->backend && !RQSelectBackend(renderer->backend))\n        return 0;\n"
             "    // the window layer's full-screen window is Vulkan's or GL's (window_win32.cpp's CoverMonitor, #4766)\n"
             "    if (renderer->backend)\n        PortWindowUseVulkan(RQBackendWantsVulkanWindow());"
             if renderers else ""),
            "    memcpy(PortRenderSetSlots, renderer->row, sizeof(PortRenderSetSlots));",
            "    selected = renderer;", '    if (getenv("GTASA_PORT_TRACE"))',
            f'        fprintf(stderr, "renderer: %s ({len(names)} functions dispatched)\\n", name);',
            "    return 1;", "}", "",
            'extern "C" const char *PortRenderSetSelected() { return selected ? selected->name : "d3d9"; }', "",
            "// why RWMBR's renderer didn't start (glue/rwmbr_os.cpp's, #4745), for osw.cpp's note in the dialog; D3D9 "
            "says nothing",
            ("const char *PortRendererFailure();\n" if renderers else "") +
            'extern "C" const char *PortRenderSetFailure()\n{',
            ('    return selected && selected->backend ? PortRendererFailure() : "";' if renderers else
             '    return "";'), "}", ""]
    return "\n".join(asm), "\n".join(cpp)



# ---- the build ----

def objects(toolchain, objects_folder, output, d3d9_objects, others):
    """Compiles RWMBR's set, renames both sets and writes the dispatcher. Gives the objects to link: d3d9_objects'
    renamed copies (in their order, for their places in the link), then RWMBR's set and the dispatcher; or, when
    there are no GL ES headers, d3d9_objects as they are and a dispatcher with D3D9 only. others are the rest of the
    link's objects, whose references say which data both sets define is shared. toolchain is tools/windows.py's: its
    compile(jobs) takes (source, object, Options) jobs and assemble(source, object) runs ml or ml64."""
    folder = os.path.join(output, "render")
    obj = os.path.join(folder, "obj")
    os.makedirs(obj, exist_ok=True)
    headers = gl_headers()
    if not headers:
        print("no GL ES headers (GLES2/gl2.h, EGL/egl.h, KHR/khrplatform.h: GTASA_RENDER_INCLUDE, thirdparty/khronos, "
              "the devenv's profile, pkg-config's glesv2): the exe has D3D9 only")
        return d3d9_objects + write_dispatcher(toolchain, folder, obj, [], SETS[:1], {})
    # Vulkan (#4724): its headers, and the SPIR-V table tools/vkspirv.py compiles on this host (or
    # $GTASA_VULKAN_SPIRV_TABLE's)
    vulkan = vulkan_headers()
    spirv = None
    if not vulkan:
        print("no Vulkan headers (vulkan/vulkan.h: GTASA_RENDER_INCLUDE, thirdparty/vulkan-headers-1.4.357, the "
              "devenv's profile, pkg-config's vulkan): the exe has no Vulkan")
    else:
        spirv, summary = vkspirv.table(os.path.join(folder, "vk_spirv_table.cpp"), headers, quiet=True)
        if not spirv:
            print(f"{summary}: the exe has no Vulkan")
            vulkan = None
    backends = 'RQ_BACKEND("gles2", gles2_)' + (' RQ_BACKEND("vulkan", vk_)' if vulkan else "")
    with open(os.path.join(folder, "rq_backends.h"), "w") as f:
        f.write("// written by tools/windowsrender.py: the render queue backends linked in (rq/RQBackend.h)\n"
                f"#define GTASA_RQ_BACKENDS {backends}\n")
    generated = os.path.join(folder, "gl_win32.cpp")
    with open(generated, "w") as f:
        f.write(gl_stubs(os.path.join(headers, "GLES2", "gl2.h")))

    common, gles2, game = rwmbr_sources()
    vk = (sorted(f"{RQ}/vulkan/{name}" for name in os.listdir(os.path.join(ROOT, *RQ.split("/"), "vulkan"))
                 if name.endswith(".cpp")) + [RQ + "/RQBackendTable.cpp", spirv]) if vulkan else []
    includes = [os.path.join(ROOT, *RENDERER.split("/")), os.path.join(ROOT, "src", "Game"),
                os.path.join(ROOT, "src", "RenderWare"), os.path.join(ROOT, "src"), folder]
    precompiled = os.path.join(ROOT, "src", "Game", "precompiled.h")
    compat = os.path.join(ROOT, *WINDOWS.split("/"), "win32_compat.h")

    def job(source, defines=(), suffix=""):
        path = source if os.path.isabs(source) else os.path.join(ROOT, *source.split("/"))
        options = toolchain.options(cpp=True)
        options.defines += ["KHRONOS_STATIC", "GTASA_RENDER_SET"] + list(defines)
        options.forced = [compat]
        options.warnings = False
        if source in game:
            options.unsigned_char = True
            options.forced.append(precompiled)
        if source.endswith("render_null.cpp"):
            options.defines.append("GTASA_PORT_GLES2")  # its device's entry points for RWMBR's driver
        if vulkan:
            options.defines.append("GTASA_WINDOWS_VULKAN")  # window_win32.cpp's Vulkan surface
        options.includes = includes + options.includes + [headers] + ([vulkan] if vulkan else [])
        stem = os.path.relpath(path, ROOT).replace(os.sep, "_").replace("/", "_").rsplit(".", 1)[0]
        return path, os.path.join(obj, stem + suffix + ".obj"), options

    gles2_defines = ['RQ_BACKEND_DESCRIPTION="OpenGL (rq/es2 on WGL)"', "RQ_BACKEND_VULKAN_WINDOW=0"]
    vk_defines = ['RQ_BACKEND_DESCRIPTION="Vulkan (rq/vulkan on Win32)"', "RQ_BACKEND_VULKAN_WINDOW=1",
                  "GTASA_VULKAN_SPIRV_TABLE"]
    jobs = [job(path) for path in common + game + [generated]] + [job(path, gles2_defines) for path in gles2]
    # RQBackendTable.cpp is in both backends' sets: the Vulkan set's object gets a name of its own
    vk_jobs = [job(path, vk_defines, "_vk" if path.endswith("RQBackendTable.cpp") else "") for path in vk]
    toolchain.compile(jobs + vk_jobs)
    built = [j[1] for j in jobs]
    gles2_objects = built[len(common) + len(game) + 1:]
    mbr_objects = built[:len(common) + len(game) + 1]
    vk_objects = [j[1] for j in vk_jobs]

    # the render queue's backend sets: everything each defines, prefixed (port/linux/tools/prefix-backend.py's rule)
    gles2_defined = defined_names(gles2_objects, comdat=True)
    if c_symbol("RQBackendFill") not in gles2_defined:
        sys.exit("the GL ES 2 backend's set has no RQBackendFill (rq/RQBackendTable.cpp)")
    if vulkan:
        # the Vulkan functions RWMBR's set calls (stdcall: _vkName@bytes; on x86-64 vkName), looked up in vulkan-1.dll
        # by vk_win32.cpp
        wanted = {match.group(1) for match in (re.match(r"^(vk[A-Z]\w*)$" if X64 else r"^_(vk\w+)@\d+$", name)
                                               for name in referenced_names(vk_objects + mbr_objects)) if match}
        loader = os.path.join(folder, "vk_win32.cpp")
        with open(loader, "w") as f:
            f.write(vk_stubs(vulkan, wanted))
        loader_job = job(loader)
        toolchain.compile([loader_job])
        mbr_objects.append(loader_job[1])
        vk_defined = defined_names(vk_objects, comdat=True)
        if c_symbol("RQBackendFill") not in vk_defined:
            sys.exit("the Vulkan backend's set has no RQBackendFill (rq/RQBackendTable.cpp)")
        mbr_objects += rename(vk_objects, vk_defined, "vk_", os.path.join(folder, "vk"))
    mbr_objects += rename(gles2_objects, gles2_defined, "gles2_", os.path.join(folder, "gles2"))

    # the two renderer sets: what both define (but duplicable COMDAT copies) is each set's own
    d3d9_strong = defined_names(d3d9_objects)
    mbr_strong = defined_names(mbr_objects)
    both = set(d3d9_strong) & set(mbr_strong)
    used = referenced_names(others)
    shared = sorted(name for name in both if not (d3d9_strong[name] and mbr_strong[name]) and name in used)
    if shared:
        sys.exit("data both renderer sets define and other units use, which can't be dispatched (leave it to the "
                 "D3D9 set's under GTASA_RENDER_SET): " + " ".join(shared))
    functions = sorted(name for name in both if d3d9_strong[name] and mbr_strong[name])
    d3d9_renamed = rename(d3d9_objects, both, "d3d9_", os.path.join(folder, "d3d9"))
    mbr_renamed = rename(mbr_objects, both, "mbr_", os.path.join(folder, "mbr"))

    renderers = dict(RENDERERS, **VULKAN_RENDERER) if vulkan else RENDERERS
    extra = write_dispatcher(toolchain, folder, obj, functions, SETS, renderers)
    print(f"renderers: D3D9 and RWMBR's OpenGL{' and Vulkan' if vulkan else ''}, {len(functions)} functions "
          f"dispatched ({os.path.relpath(os.path.join(folder, 'render_sets.asm'), ROOT)})")
    if vulkan:
        print(f"Vulkan's SPIR-V (tools/vkspirv.py): {summary}")
    return d3d9_renamed + mbr_renamed + extra


def write_dispatcher(toolchain, folder, obj, functions, sets, renderers):
    """render_sets.asm and render_sets.cpp (the dispatcher's), built into obj: their objects."""
    asm, cpp = dispatcher(functions, sets, renderers)
    with open(os.path.join(folder, "render_sets.asm"), "w") as f:
        f.write(asm)
    with open(os.path.join(folder, "render_sets.cpp"), "w") as f:
        f.write(cpp)
    asm_object = os.path.join(obj, "render_sets_asm.obj")
    cpp_object = os.path.join(obj, "render_sets_cpp.obj")
    toolchain.assemble(os.path.join(folder, "render_sets.asm"), asm_object)
    toolchain.compile([(os.path.join(folder, "render_sets.cpp"), cpp_object, toolchain.options(cpp=True))])
    return [asm_object, cpp_object]
