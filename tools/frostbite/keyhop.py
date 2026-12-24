# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

"""One WriteWatch hop started by the player: F6 arms it, F8 ends the wait early.

Usage: python -I keyhop.py <WriteWatch value, e.g. r:state+52c> <Gyro4All folder of the game> [seconds]

Waits for F6 (one beep), sets WriteWatch=<value> in Gyro4All.ini (through "on" so the same value re-arms), waits for the
watch (default 10 s, or until F8), two short beeps, then prints the new writewatch: log lines. WriteWatch=on must be set
when the game starts. Self-paced: the player gets into the state first (e.g. turning on foot) and then presses F6.
"""
import ctypes
import pathlib
import re
import sys
import time
import winsound

VK_F6, VK_F8 = 0x75, 0x77
user32 = ctypes.windll.user32


def pressed(vk):
    return user32.GetAsyncKeyState(vk) & 1


def set_watch(ini, value):
    # Only the WriteWatch= line changes; the file's own line endings are kept (bytes in, bytes out).
    text = ini.read_bytes().decode("utf-8", errors="replace")
    line = f"WriteWatch={value}"
    new, n = re.subn(r"(?m)^WriteWatch=[^\r\n]*", line, text)
    if not n:
        new = text + ("" if text.endswith("\n") else "\n") + line + "\n"
    ini.write_bytes(new.encode("utf-8"))


def main():
    value, folder = sys.argv[1], pathlib.Path(sys.argv[2])
    seconds = float(sys.argv[3]) if len(sys.argv) > 3 else 10
    ini, log = folder / "Gyro4All.ini", folder / "Gyro4All.log"
    start = len(log.read_text(encoding="utf-8", errors="replace").splitlines())
    pressed(VK_F6), pressed(VK_F8)  # clear old presses
    print(f"Press F6 in game to watch {value}", flush=True)
    while not pressed(VK_F6):
        time.sleep(0.02)
    winsound.Beep(880, 200)
    set_watch(ini, "on")
    time.sleep(0.6)
    set_watch(ini, value)
    end = time.time() + seconds + 1
    while time.time() < end and not pressed(VK_F8):
        time.sleep(0.05)
    winsound.Beep(600, 120), time.sleep(0.08), winsound.Beep(600, 120)
    time.sleep(1)
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines()[start:]
    for line in lines:
        if "writewatch" in line:
            print(line[:600])


if __name__ == "__main__":
    main()
