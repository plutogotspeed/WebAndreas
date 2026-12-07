#!/usr/bin/env python3
"""Plays a build under wine with scripted keys on a display of its own, to see it work past what comparing can tell.

usage: playtest.py [--script SCRIPT] [--name NAME] [--with-intro] EXE

Needs the game's data in deps/game. Screenshots, a contact sheet of them and wine's log end up in build/playtest/NAME.
Whether the game got anywhere is for whoever reads the sheet, as all this can tell on its own is that it kept running.
Runs with different names can go at once, as each has a prefix and a display of its own.

The copy of the game that's run skips the logos and movies, which is a dword in a jump table: --with-intro leaves it as
it is.

A script is a list of commands, one per line:
    wait SECONDS
    focus           makes the game active, as it pauses otherwise
    key NAME        a press
    hold NAME       two seconds of a press
    shot NAME       a screenshot
    backtrace       every thread of the game into debugger.log, for when it hangs. Ends the run, as attaching a
                    debugger under wow64 takes the game down
    quit            ends the run with the game still running, which is a pass
Reaching the end of a script does the same as quit.
"""
import argparse
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import time

import pefile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.join(ROOT, "deps", "game")
PREFIX = os.path.join(ROOT, "deps", "wine-game")
OUTPUT = os.path.join(ROOT, "build", "playtest")
CONFIG = os.path.join(ROOT, "tools", "playtest")
DEFAULT_SCRIPT = os.path.join(CONFIG, "new-game.txt")
RUN_PREFIX = "prefix"
# the states of the loop in WinMain: 0 to 4 are the logos and the movies, and 5 starts loading
STATE_SWITCH = re.compile(rb"\x39\x1d....\x0f\x84....\xa1....\x83\xf8\x09\x0f\x87....\xff\x24\x85(....)", re.S)
FIRST_STATE = 5
# wine links these to the real home by default, and the game would write its settings there
HOME_LINKS = ["Documents", "Desktop", "Downloads", "Music", "Pictures", "Videos"]
USER_FILES = "GTA San Andreas User Files"
WINDOW = "GTA: San Andreas|Wine Desktop"
DESKTOP_SIZE = "800x600"
SCREEN = "1024x768x24"
HOLD_SECONDS = 2
KEY_SECONDS = 0.3
BACKTRACE_SECONDS = 40
# winedbg's own injected thread faults here when attaching
DEBUGGER_FAULT = "FFF40D6C"


def environment(prefix):
    e = dict(os.environ)
    # never the desktop's display: wineboot and the game only see the private Xvfb start_display sets
    e.pop("WAYLAND_DISPLAY", None)
    e.pop("DISPLAY", None)
    e["WINEPREFIX"] = prefix
    e["WINEDEBUG"] = "-all,+seh,err+all"
    e["WINEDLLOVERRIDES"] = "winemenubuilder.exe=d;mscoree=d;mshtml=d"
    e["LIBGL_ALWAYS_SOFTWARE"] = "1"
    e["ALSA_CONFIG_PATH"] = os.path.join(CONFIG, "asound.conf")
    return e


def user_folder(prefix):
    return os.path.join(prefix, "drive_c", "users", os.environ["USER"])


def set_registry(env, key, name, value, kind="REG_SZ"):
    subprocess.run(["wine", "reg", "add", key, "/v", name, "/t", kind, "/d", value, "/f"], env=env, capture_output=True)


def wine_identity():
    return os.path.realpath(shutil.which("wine"))


def prepare_prefix(prefix=PREFIX):
    """The prefix runs are copied from. It's tied to the wine creating it, which registers the decoders for the movies."""
    env = environment(prefix)
    owner = os.path.join(prefix, "created-by")
    if os.path.exists(owner):
        with open(owner) as f:
            if f.read() == wine_identity():
                return
    print("creating the prefix")
    shutil.rmtree(prefix, ignore_errors=True)
    subprocess.run(["wineboot", "-i"], env=env, capture_output=True)
    subprocess.run(["wineserver", "-w"], env=env)
    for name in HOME_LINKS:
        path = os.path.join(user_folder(prefix), name)
        if os.path.islink(path):
            os.remove(path)
            os.mkdir(path)
    set_registry(env, r"HKCU\Software\Wine\Explorer", "Desktop", "Default")
    set_registry(env, r"HKCU\Software\Wine\Explorer\Desktops", "Default", DESKTOP_SIZE)
    # pulse hangs the game while it looks for MIDI devices, and with no driver it refuses to start
    set_registry(env, r"HKCU\Software\Wine\Drivers", "Audio", "alsa")
    set_registry(env, r"HKCU\Software\Wine\WineDbg", "ShowCrashDialog", "0", "REG_DWORD")
    subprocess.run(["wineserver", "-w"], env=env)
    with open(owner, "w") as f:
        f.write(wine_identity())


FIRST_DISPLAY = 200  # never lower: a desktop's displays and other tools' Xvfbs are below (#4668)


def free_display(start=FIRST_DISPLAY):
    """The first display from START (at least FIRST_DISPLAY) with no lock file, socket file or abstract socket, as
    port/linux/tools/xvfb-check.py picks one: never -displayfd, which starts at :0."""
    try:
        with open("/proc/net/unix") as f:
            abstract = f.read()
    except OSError:
        abstract = ""
    for n in range(max(start, FIRST_DISPLAY), FIRST_DISPLAY + 200):
        if os.path.exists(f"/tmp/.X11-unix/X{n}") or os.path.exists(f"/tmp/.X{n}-lock"):
            continue
        if re.search(rf" @/tmp/\.X11-unix/X{n}$", abstract, re.M):
            continue
        return n
    sys.exit("no free X display number")


def owns_display(process, n):
    """Whether PROCESS is the Xvfb that holds display N: the lock file /tmp/.X<n>-lock has its pid. Another run's Xvfb
    may have taken N in between, and the socket then exists while ours is still on its way out ("Server is already
    active for display"), which a load can stretch past any fixed wait: two runs then shared one display (x64a)."""
    for _ in range(50):
        if process.poll() is not None:
            return False
        try:
            with open("/tmp/.X%d-lock" % n) as f:
                pid = int(f.read().strip() or 0)
        except (OSError, ValueError):
            pid = 0
        if pid == process.pid:
            return True
        if pid:
            process.terminate()
            process.wait()
            return False
        time.sleep(0.1)
    return False


def start_xvfb(output, screen=SCREEN):
    """Xvfb on an explicit free display from :200 up, in the machine's own namespaces. If another run took the number
    in between, Xvfb ends at once and the next one is tried. Returns the process and the display."""
    n = FIRST_DISPLAY
    with open(os.path.join(output, "xvfb.log"), "w") as log:
        for _ in range(10):
            n = free_display(n)
            xvfb = subprocess.Popen(["Xvfb", f":{n}", "-screen", "0", screen, "+extension", "GLX", "+render",
                                     "-noreset", "-nolisten", "tcp"], stdout=log, stderr=log)
            for _ in range(100):
                if os.path.exists(f"/tmp/.X11-unix/X{n}") or xvfb.poll() is not None:
                    break
                time.sleep(0.1)
            if owns_display(xvfb, n):
                return xvfb, f":{n}"
            n += 1
    sys.exit("Xvfb didn't start")


def stop_xvfb(xvfb):
    """By SIGTERM, so Xvfb removes its own lock file and socket."""
    if xvfb.poll() is None:
        xvfb.terminate()
        try:
            xvfb.wait(10)
        except subprocess.TimeoutExpired:
            xvfb.kill()
            xvfb.wait()


def start_display(env, output, screen=SCREEN):
    """Starts a display on a free number and a window manager on it, which focus needs."""
    xvfb, env["DISPLAY"] = start_xvfb(output, screen)
    openbox = subprocess.Popen(["openbox"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return [openbox, xvfb]


def focus(env):
    found = subprocess.run(["xdotool", "search", "--name", WINDOW], env=env, capture_output=True, text=True)
    for window in found.stdout.split():
        subprocess.run(["xdotool", "windowactivate", window], env=env, capture_output=True)


def game_threads(env, exe):
    """The game's process and thread ids, from the list winedbg shows with a process followed by its threads."""
    out = subprocess.run(["wine", "winedbg", "--command", "info threads"], env=env, capture_output=True, text=True)
    process = None
    threads = []
    for line in out.stdout.splitlines():
        m = re.match(r"\s*([0-9a-f]{8}) (?:\d+ )?\s*'?(\S+?)'?\s*$", line)
        if line[:1].strip() and m:
            if process:
                break
            process = m[1] if exe in m[2] else None
        elif process and m:
            threads.append(m[1])
        elif process and line.split():
            threads.append(line.split()[0])
    return process, threads


def backtrace(env, log, exe):
    process, threads = game_threads(env, exe)
    if not process:
        log.write("no process to get backtraces from\n")
        return
    commands = [f"attach 0x{process}"] + [f"backtrace 0x{t}" for t in threads] + ["detach", "quit"]
    out = subprocess.run(
        ["wine", "winedbg"], env=env, input="\n".join(commands) + "\n", capture_output=True, text=True,
        errors="replace", timeout=BACKTRACE_SECONDS,
    )
    log.write(out.stdout)


def run_script(script, game, exe, env, output, debug_log):
    """Plays the script until it ends or the game does, returning the command the game was gone at."""
    with open(script) as f:
        commands = [line.split() for line in f if line.strip()]
    shots = []
    for command, *argument in commands:
        if command == "wait":
            time.sleep(float(argument[0]))
        elif command == "focus":
            focus(env)
        elif command == "key":
            subprocess.run(["xdotool", "key", "--clearmodifiers", argument[0]], env=env)
            time.sleep(KEY_SECONDS)
        elif command == "hold":
            subprocess.run(["xdotool", "keydown", argument[0]], env=env)
            time.sleep(HOLD_SECONDS)
            subprocess.run(["xdotool", "keyup", argument[0]], env=env)
        elif command == "shot":
            shots.append(os.path.join(output, argument[0] + ".png"))
            subprocess.run(["import", "-window", "root", shots[-1]], env=env)
        elif command == "backtrace":
            backtrace(env, debug_log, exe)
            break
        elif command == "quit":
            break
        else:
            sys.exit(f"unknown command {command}")
        if game.poll() is not None:
            return " ".join([command, *argument]), shots
    return None, shots


def skip_intro(path):
    """Points the first state of the loop at the one after the movies."""
    with open(path, "r+b") as f:
        image = f.read()
        switches = list(STATE_SWITCH.finditer(image))
        if len(switches) != 1:
            sys.exit(f"{len(switches)} places look like the game's main loop, use --with-intro")
        pe = pefile.PE(data=image, fast_load=True)
        table = pe.get_offset_from_rva(struct.unpack("<I", switches[0][1])[0] - pe.OPTIONAL_HEADER.ImageBase)
        f.seek(table)
        f.write(image[table + 4 * FIRST_STATE : table + 4 * FIRST_STATE + 4])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("exe")
    parser.add_argument("--script", default=DEFAULT_SCRIPT)
    parser.add_argument("--name")
    parser.add_argument("--with-intro", action="store_true")
    options = parser.parse_args()
    if os.name == "nt":
        sys.exit("this drives wine, on Windows the game can just be run")
    name = options.name or os.path.basename(options.exe)[:-4]
    output = os.path.join(OUTPUT, name)
    shutil.rmtree(output, ignore_errors=True)
    os.makedirs(output)
    if not os.path.exists(os.path.join(GAME, "models", "gta3.img")):
        sys.exit("the game's data has to be in deps/game")

    # so the game doesn't outlive a timeout
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))
    prepare_prefix()
    # settings carried over from another build would make runs depend on their order
    prefix = os.path.join(output, RUN_PREFIX)
    subprocess.run(["cp", "-a", "--reflink=auto", PREFIX, prefix], check=True)
    shutil.rmtree(os.path.join(user_folder(prefix), "Documents", USER_FILES), ignore_errors=True)
    env = environment(prefix)
    exe = f"playtest-{name}.exe"
    exe_path = os.path.join(GAME, exe)
    shutil.copyfile(options.exe, exe_path)
    if not options.with_intro:
        skip_intro(exe_path)
    log_path = os.path.join(output, "wine.log")
    helpers = start_display(env, output)
    try:
        with open(log_path, "w") as log, open(os.path.join(output, "debugger.log"), "w") as debug_log:
            game = subprocess.Popen(["wine", exe], cwd=GAME, env=env, stdout=log, stderr=log)
            gone_at, shots = run_script(options.script, game, exe, env, output, debug_log)
    finally:
        subprocess.run(["wineserver", "-k"], env=env)
        subprocess.run(["wineserver", "-w"], env=env)
        helpers[0].kill()
        stop_xvfb(helpers[1])
        os.remove(exe_path)
        shutil.rmtree(prefix, ignore_errors=True)

    with open(log_path, errors="replace") as f:
        faults = [l for l in f if ("page fault" in l or "Unhandled" in l) and DEBUGGER_FAULT not in l]
    if shots:
        sheet = os.path.join(output, "sheet.png")
        subprocess.run(["montage", *shots, "-tile", "7x", "-geometry", "280x210+1+1", sheet])
        print(f"see {sheet}")
    print(f"{len(faults)} faults")
    for fault in faults[:4]:
        print(f"  {fault.strip()[:120]}")
    if gone_at:
        print(f"the game ended at: {gone_at}")
    if gone_at or faults:
        sys.exit(1)
    print("still running at the end")


if __name__ == "__main__":
    main()
