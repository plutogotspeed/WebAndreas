#!/usr/bin/env python3
"""Runs the Linux port's SDL2 build on a virtual X display (Xvfb) and reports what its window did.

usage: xvfb-check.py GTA_SA DATA_DIR [--seconds N] [--keys "Return Return"] [--after N] [--wm openbox]
                     [--windowed] [--close sigterm|wm] [--env NAME=VALUE ...] [--no-sandbox]

It starts Xvfb on a free display (and a window manager if --wm names one: full screen needs one), runs GTA_SA with
--data DATA_DIR and GTASA_PORT_TRACE, waits --seconds, sends --keys through XTEST (xdotool) and waits --after more,
reports the window (title, size, map state, _NET_WM_STATE), then closes the game: SIGTERM, which SDL turns into its
quit event as for the window's close button, or Alt+F4 through the window manager (--close wm). It prints the game
states the trace passed, how the game ended and the trace's SDL2 lines, and exits 0 if the window was viewable and
the game exited 0 by itself after the close, with no crash printed.

The user folder is a fresh temporary one unless $GTASA_USER_DIR is set. The game never sees the desktop's display:
WAYLAND_DISPLAY is dropped and SDL_VIDEODRIVER is x11. Nor its sound: ALSOFT_DRIVERS is null unless --env sets it.
Nor its input devices: the game runs in a bubblewrap sandbox with a /dev of its own (no /dev/input, no hidraw) and an
empty /run/udev, so SDL can't see or open a real keyboard, mouse or pad (#4644); --no-sandbox runs it as it is, for a
test that needs a real device. The sandbox has a network namespace of its own too (the game needs none, and it
reaches Xvfb through the socket file in /tmp/.X11-unix, which libxcb tries after the abstract one). Xvfb itself runs
outside it, on the first display from :200 (never lower) with no lock file, socket file or abstract socket (#4668).
"""
import argparse
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time


FIRST_DISPLAY = 200  # never lower: a desktop's displays and other tools' Xvfbs are below (maintainer, #4668)


def free_display(start=FIRST_DISPLAY):
    """The first display from START (at least FIRST_DISPLAY) with no lock file, socket file or abstract socket. The
    abstract socket is checked too: it is per network namespace, not per /tmp, so a run in a caller's sandbox with a
    /tmp of its own (where the other runs' lock files can't be seen) would otherwise take a display another run's Xvfb
    has (#4668)."""
    try:
        with open("/proc/net/unix") as f:
            abstract = f.read()
    except OSError:
        abstract = ""
    for n in range(max(start, FIRST_DISPLAY), FIRST_DISPLAY + 200):
        if os.path.exists("/tmp/.X11-unix/X%d" % n) or os.path.exists("/tmp/.X%d-lock" % n):
            continue
        if re.search(r" @/tmp/\.X11-unix/X%d$" % n, abstract, re.M):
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


def start_xvfb(screen):
    """Xvfb on a free display, in the machine's own namespaces (inside a user namespace Xvfb can't tell a live lock
    file's owner from a dead one, and would take a desktop's display). If another run took the number in between,
    Xvfb ends at once and the next number is tried. Always an explicit number, never -displayfd (which starts at
    :0)."""
    n = FIRST_DISPLAY
    for _ in range(10):
        n = free_display(n)
        display = ":%d" % n
        assert n >= FIRST_DISPLAY
        process = subprocess.Popen(["Xvfb", display, "-screen", "0", screen, "-nolisten", "tcp"],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        socket = "/tmp/.X11-unix/X%d" % n
        for _ in range(100):
            if os.path.exists(socket) or process.poll() is not None:
                break
            time.sleep(0.1)
        if owns_display(process, n):
            return process, display
        n += 1
    sys.exit("Xvfb didn't start")


def x(display, *args):
    env = dict(os.environ, DISPLAY=display)
    return subprocess.run(args, env=env, capture_output=True, text=True).stdout


def window_report(display):
    ids = x(display, "xdotool", "search", "--name", "San Andreas").split()
    if not ids:
        return None
    wid = ids[0]
    info = x(display, "xwininfo", "-id", wid)
    field = lambda name: (re.search(r"%s:\s*(.*)" % name, info) or [None, "?"])[1].strip()
    state = x(display, "xprop", "-id", wid, "_NET_WM_STATE")
    return {
        "title": x(display, "xdotool", "getwindowname", wid).strip(),
        "size": "%sx%s" % (field("Width"), field("Height")),
        "map state": field("Map State"),
        "_NET_WM_STATE": state.split("=", 1)[1].strip() if "=" in state else "none",
    }


def game_pid(process, game):
    """The game's own process: the bwrap sandbox's child (bwrap stays as its parent, and a signal to bwrap would end
    the sandbox rather than reach the game), else the process itself."""
    pending = [process.pid]
    while pending:
        pid = pending.pop()
        try:
            with open("/proc/%d/cmdline" % pid, "rb") as f:
                if f.read().split(b"\0")[0].decode(errors="replace") == game:
                    return pid
            with open("/proc/%d/task/%d/children" % (pid, pid)) as f:
                pending += [int(child) for child in f.read().split()]
        except OSError:
            pass
    return process.pid


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("game")
    parser.add_argument("data")
    parser.add_argument("--seconds", type=float, default=30)
    parser.add_argument("--keys", help="xdotool key names, sent one every 2 s")
    parser.add_argument("--after", type=float, default=20)
    parser.add_argument("--wm", help="a window manager to run on the display (full screen needs one)")
    parser.add_argument("--windowed", action="store_true", help="GTASA_PORT_WINDOWED: a window of the mode's size")
    parser.add_argument("--close", choices=["sigterm", "wm"], default="sigterm")
    parser.add_argument("--screen", default="1280x1024x24")
    parser.add_argument("--env", action="append", default=[])
    parser.add_argument("--log", help="keep the game's output here")
    parser.add_argument("--no-sandbox", action="store_true",
                        help="run the game without bwrap, so it can open the machine's real input devices")
    args = parser.parse_args()

    tools = ["Xvfb", "xdotool", "xwininfo", "xprop"] + ([args.wm] if args.wm else [])
    if not args.no_sandbox:
        tools.append("bwrap")
    for tool in tools:
        if not shutil.which(tool):
            sys.exit("%s isn't on PATH (nix-shell nix/linux-port-shell.nix --arg withXvfb true)" % tool)

    work = tempfile.mkdtemp(prefix="gtasa-xvfb-")
    xvfb, display = start_xvfb(args.screen)
    wm = None
    game = None
    try:
        if args.wm:
            wm = subprocess.Popen([args.wm], env=dict(os.environ, DISPLAY=display),
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            time.sleep(1)

        env = dict(os.environ, DISPLAY=display, SDL_VIDEODRIVER="x11", GTASA_PORT_TRACE="1", ALSOFT_DRIVERS="null")
        env.pop("WAYLAND_DISPLAY", None)
        env.setdefault("GTASA_USER_DIR", os.path.join(work, "user"))
        if args.windowed:
            env["GTASA_PORT_WINDOWED"] = "1"
        for item in args.env:
            name, _, value = item.partition("=")
            env[name] = value
        log_path = args.log or os.path.join(work, "game.log")
        with open(log_path, "w") as log:
            command = [os.path.abspath(args.game), "--data", args.data]
            if not args.no_sandbox:
                # the whole tree as it is, but a /dev of bwrap's own (null, zero, random, tty, shm, pts) and no udev
                # database; the X socket in /tmp stays reachable
                command = ["bwrap", "--unshare-net", "--dev-bind", "/", "/", "--dev", "/dev", "--tmpfs", "/run/udev",
                           "--die-with-parent", "--"] + command
            game = subprocess.Popen(command, env=env, stdout=log, stderr=subprocess.STDOUT)
            time.sleep(args.seconds)
            if args.keys and game.poll() is None:
                x(display, "xdotool", "key", "--delay", "2000", *args.keys.split())
                time.sleep(args.after)

            window = window_report(display)
            ended_early = game.poll()
            if ended_early is None:
                if args.close == "wm":
                    x(display, "xdotool", "key", "alt+F4")
                else:
                    os.kill(game_pid(game, command[-3]), signal.SIGTERM)
                try:
                    code = game.wait(30)
                except subprocess.TimeoutExpired:
                    os.kill(game_pid(game, command[-3]), signal.SIGABRT)  # the crash handler prints a backtrace
                    time.sleep(3)
                    game.kill()
                    code = "hung after the close (SIGABRT for a backtrace)"
            else:
                code = "ended before the close: %s" % ended_early

        with open(log_path, errors="replace") as log:
            text = log.read()
        states = re.findall(r"^game state (\d+)", text, re.M)
        print("display:", display)
        print("window:", window if window else "none")
        print("game states:", " ".join(states))
        for line in text.splitlines():
            if line.startswith(("SDL2:", "SDL_", "signal ", "error:", "pads:")):
                print(line)
        print("exit:", code)
        if args.log:
            print("log:", log_path)
        # a crash on another thread while the game exits can print its "signal" line and still end in exit 0 (#4601)
        crashed = re.search(r"^signal \d+", text, re.M) is not None
        ok = window is not None and window["map state"] == "IsViewable" and code == 0 and not crashed
        return 0 if ok else 1
    finally:
        for process in (game, wm):
            if process and process.poll() is None:
                process.kill()
                process.wait()
        # Xvfb by SIGTERM, so it removes its lock file and socket
        if xvfb.poll() is None:
            xvfb.terminate()
            try:
                xvfb.wait(10)
            except subprocess.TimeoutExpired:
                xvfb.kill()
                xvfb.wait()
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
