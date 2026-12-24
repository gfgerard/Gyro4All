# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md
"""Read-only look at a running Naughty Dog game's cameras (never writes game memory).

    python -I tools/naughtyDog/ndlive.py u4.exe cameras --manager 0x68AF530
    python -I tools/naughtyDog/ndlive.py u4.exe record out.npz --manager 0x68AF530 --seconds 60

The manager handle slot and the list layout come from ndscan.py (defaults: UNCHARTED 4, u4.exe build 11603225).
`cameras` lists the manager's camera list: class (from RTTI), state, which one is current. `record` samples the current
camera object's first --size bytes and the manager's first 0x400 bytes at ~60 Hz, phases marked by the user with F8, and saves
them (numpy .npz) for offline analysis: keep the output outside the repository.
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import struct
import sys
import time

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi", use_last_error=True)
PROCESS_QUERY_INFORMATION, PROCESS_VM_READ = 0x400, 0x10


class Process:
    def __init__(self, exe):
        pids = (wt.DWORD * 4096)()
        needed = wt.DWORD()
        psapi.EnumProcesses(pids, ctypes.sizeof(pids), ctypes.byref(needed))
        for pid in pids[:needed.value // 4]:
            h = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
            if not h: continue
            mod = wt.HMODULE()
            name = ctypes.create_unicode_buffer(260)
            if psapi.EnumProcessModulesEx(h, ctypes.byref(mod), 8, ctypes.byref(needed), 3) and \
                    psapi.GetModuleBaseNameW(h, mod, name, 260) and name.value.lower() == exe.lower():
                self.handle, self.base, self.pid = h, mod.value, pid
                return
            k32.CloseHandle(h)
        raise SystemExit(f"{exe} is not running")

    def read(self, address, size):
        buf = ctypes.create_string_buffer(size)
        got = ctypes.c_size_t()
        if not k32.ReadProcessMemory(self.handle, ctypes.c_void_p(address), buf, size, ctypes.byref(got)) or got.value != size:
            return None
        return buf.raw

    def q(self, a):
        b = self.read(a, 8)
        return struct.unpack("<Q", b)[0] if b else 0

    def d(self, a):
        b = self.read(a, 4)
        return struct.unpack("<I", b)[0] if b else 0

    def class_name(self, obj):
        vt = self.q(obj)
        col = self.q(vt - 8) if vt else 0
        if not col: return "?"
        name = self.read(self.base + self.d(col + 12) + 0x10, 80) or b""
        name = name.split(b"\0")[0].decode(errors="replace")
        return name[4:-2] if name.startswith(".?AV") else name


class Layout:
    def __init__(self, a):
        self.manager, self.head, self.generation, self.state = a.manager, a.head, a.generation, a.state


def resolve(p, slot, lay):
    handle, gen = p.q(slot), p.d(slot + 8)
    obj = p.q(handle + 8) if handle and gen else 0
    return obj if obj and p.d(obj + lay.generation) == gen else 0


def cameras(p, lay):
    """[(object, class, state)] in list order, and the current one (first not in state 1 or 4)."""
    mgr = resolve(p, p.base + lay.manager, lay)
    if not mgr: return 0, [], 0
    head = p.q(mgr + lay.head)
    node, out, current = p.q(head + 8), [], 0
    while node and node != head and len(out) < 64:
        obj = resolve(p, node + 0x10, lay)
        if obj:
            state = p.d(obj + lay.state)
            out.append((obj, p.class_name(obj), state))
            if not current and state not in (1, 4): current = obj
        node = p.q(node + 8)
    return mgr, out, current


def watch(a, lay):
    """Prints the camera list (class and state, the current one marked) each time it changes, for --seconds; F8 in the
    game prints a mark. Read-only."""
    p = Process(a.exe)
    user32 = ctypes.WinDLL("user32")
    start, last, marks = time.perf_counter(), None, 0
    while time.perf_counter() - start < a.seconds:
        _, cams, cur = cameras(p, lay)
        now = [(("*" if o == cur else "") + c.replace("CameraControl", ""), s) for o, c, s in cams]
        if now != last:
            print(f"[{time.perf_counter() - start:6.1f}s] " + "  ".join(f"{c}:{s}" for c, s in now), flush=True)
            last = now
        if user32.GetAsyncKeyState(0x77) & 1:
            marks += 1
            print(f"[{time.perf_counter() - start:6.1f}s] F8 mark {marks}", flush=True)
        time.sleep(1 / 60)


def write_test(a, lay):
    """Turns the strafe camera's yaw vector (+0x2F0/+0x2F8, copy +0x300) then its pitch accumulator (+0x854), a little each
    frame for 1.5 s each, and prints where the view direction (+0x1BA0) went. Writes game memory."""
    import math
    p = Process(a.exe)
    h = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | 0x20 | 0x8, False, p.pid)
    def write(addr, data):
        n = ctypes.c_size_t()
        return k32.WriteProcessMemory(h, ctypes.c_void_p(addr), data, len(data), ctypes.byref(n)) and n.value == len(data)
    def view(cam):
        x, y, z = struct.unpack("<3f", p.read(cam + 0x1BA0, 12))
        return math.degrees(math.atan2(x, z)), math.degrees(math.asin(max(-1, min(1, y))))
    user32 = ctypes.WinDLL("user32")
    print("On foot, not aiming, hands off the stick. Press F8 in the game to start.")
    while not user32.GetAsyncKeyState(0x77) & 0x8000: time.sleep(0.02)
    time.sleep(0.5)
    def strafe():
        _, cams, cur = cameras(p, lay)
        return cur if cur and p.class_name(cur) == a.cls else 0
    tests = [("yaw +", ()), ("yaw -", ())] + [(f"pitch {d}", offs) for offs in a.pitch for d in "+-"]
    for test, offs in tests:
        cam = strafe()
        if not cam: print(f"{test}: the current camera isn't {a.cls}"); continue
        before = view(cam)
        end = time.perf_counter() + 1.5
        while time.perf_counter() < end:
            if test.startswith("yaw"):
                x, z = struct.unpack("<f4xf", p.read(cam + 0x2F0, 12))
                r = math.radians(1.0 if test.endswith("+") else -1.0)
                nx, nz = x * math.cos(r) + z * math.sin(r), -x * math.sin(r) + z * math.cos(r)
                for off in (0x2F0, 0x300): write(cam + off, struct.pack("<f", nx)); write(cam + off + 8, struct.pack("<f", nz))
            else:
                v = struct.unpack("<f", p.read(cam + offs[0], 4))[0]
                v = min(0.85, max(0.0, v + (0.004 if test.endswith("+") else -0.004)))
                for off in offs: write(cam + off, struct.pack("<f", v))
            time.sleep(1 / 120)
        time.sleep(0.3)
        after = view(cam)
        print(f"{test} {[hex(o) for o in offs]}: view heading {before[0]:7.1f} -> {after[0]:7.1f}, pitch {before[1]:6.1f} -> {after[1]:6.1f}")
    k32.CloseHandle(h)


def float_test(a, lay):
    """Adds --step to each --floats offset of the current camera every write (~120 writes/s) for 1.5 s up, then 1.5 s
    down, one offset at a time, and prints its value before, at the turn and after: watch whether the view follows.
    Writes game memory."""
    p = Process(a.exe)
    h = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | 0x20 | 0x8, False, p.pid)
    def write(addr, v):
        n = ctypes.c_size_t()
        data = struct.pack("<f", v)
        return k32.WriteProcessMemory(h, ctypes.c_void_p(addr), data, 4, ctypes.byref(n)) and n.value == 4
    user32 = ctypes.WinDLL("user32")
    offsets = [o for group in a.floats for o in group]
    print(f"Hands off the stick. Each F8 in the game runs the next test: {[hex(o) for o in offsets]}")
    for off in offsets:
        while not user32.GetAsyncKeyState(0x77) & 0x8000: time.sleep(0.02)
        time.sleep(0.4)
        _, _, cam = cameras(p, lay)
        if not cam: print(f"{off:#x}: no current camera"); continue
        values = [struct.unpack("<f", p.read(cam + off, 4))[0]]
        for sign in (1, -1):
            end = time.perf_counter() + 1.5
            while time.perf_counter() < end:
                v = struct.unpack("<f", p.read(cam + off, 4))[0]
                write(cam + off, v + sign * a.step)
                time.sleep(1 / 120)
            values.append(struct.unpack("<f", p.read(cam + off, 4))[0])
        print(f"{p.class_name(cam)} {off:#x}: {values[0]:.3f} -> up {values[1]:.3f} -> down {values[2]:.3f}", flush=True)
    k32.CloseHandle(h)


def zoom_test(a, lay):
    """While aiming: turns the zoom camera's direction vectors (--vectors, each test's set together) 1 degree of heading per
    write for 1.5 s each way, and prints every candidate's heading after. Writes game memory."""
    import math
    p = Process(a.exe)
    h = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | 0x20 | 0x8, False, p.pid)
    def write(addr, data):
        n = ctypes.c_size_t()
        return k32.WriteProcessMemory(h, ctypes.c_void_p(addr), data, len(data), ctypes.byref(n)) and n.value == len(data)
    every = sorted({o for v in a.vectors for o in v})
    def headings(cam):
        out = []
        for o in every:
            x, y, z = struct.unpack("<3f", p.read(cam + o, 12))
            out.append(f"{o:#x} {math.degrees(math.atan2(x, z)):7.1f}/{math.degrees(math.asin(max(-1, min(1, y)))):5.1f}")
        return ", ".join(out)
    user32 = ctypes.WinDLL("user32")
    print("Hold L2 (aim) the whole test, hands off the stick. Press F8 in the game to start.")
    while not user32.GetAsyncKeyState(0x77) & 0x8000: time.sleep(0.02)
    time.sleep(0.5)
    for offs in a.vectors:
        for sign in (1, -1):
            _, _, cam = cameras(p, lay)
            if not cam or p.class_name(cam) != "CameraControlZoom":
                print(f"{[hex(o) for o in offs]}: not aiming (current camera {p.class_name(cam) if cam else 'none'})"); continue
            before = headings(cam)
            end = time.perf_counter() + 1.5
            r = math.radians(sign)
            while time.perf_counter() < end:
                for o in offs:
                    x, y, z = struct.unpack("<3f", p.read(cam + o, 12))
                    if a.axis == "pitch":  # rotate up (sign > 0) about the horizontal axis, keeping the heading
                        flat = math.hypot(x, z)
                        pitch = max(-0.7, min(0.7, math.atan2(y, flat) + r))
                        hx, hz = (x / flat, z / flat) if flat > 1e-6 else (0.0, 1.0)
                        x, y, z = hx * math.cos(pitch), math.sin(pitch), hz * math.cos(pitch)
                    else:
                        x, z = x * math.cos(r) + z * math.sin(r), -x * math.sin(r) + z * math.cos(r)
                    write(cam + o, struct.pack("<3f", x, y, z))
                time.sleep(1 / 120)
            time.sleep(0.3)
            _, _, now = cameras(p, lay)
            moved = "" if now == cam else f" (current camera now {now:#x} {p.class_name(now) if now else 'none'})"
            print(f"{[hex(o) for o in offs]} {'+' if sign > 0 else '-'}: before [{before}] after [{headings(cam)}]{moved}")
    k32.CloseHandle(h)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe")
    ap.add_argument("command", choices=["cameras", "record", "write-test", "zoom-test", "float-test", "watch"])
    ap.add_argument("out", nargs="?")
    ap.add_argument("--manager", type=lambda s: int(s, 16), default=0x68AF530)
    ap.add_argument("--head", type=lambda s: int(s, 16), default=0x100)
    ap.add_argument("--generation", type=lambda s: int(s, 16), default=0xBC)
    ap.add_argument("--state", type=lambda s: int(s, 16), default=0x1B0)
    ap.add_argument("--size", type=lambda s: int(s, 16), default=0x4000)
    ap.add_argument("--pitch", type=lambda s: [int(x, 16) for x in s.split(",")], action="append",
                    help="write-test: pitch offsets written together (repeat for several tests); default +0x854")
    ap.add_argument("--vectors", type=lambda s: [int(x, 16) for x in s.split(",")], action="append",
                    help="zoom-test: direction vectors written together (repeat for several tests)")
    ap.add_argument("--axis", choices=["yaw", "pitch"], default="yaw", help="zoom-test: which turn")
    ap.add_argument("--zoom", action="store_true", help="record: phases for the aiming camera")
    ap.add_argument("--floats", type=lambda s: [int(x, 16) for x in s.split(",")], action="append", default=[],
                    help="float-test: offsets to step, one test each")
    ap.add_argument("--step", type=float, default=0.25, help="float-test: added per write")
    ap.add_argument("--cls", default="CameraControlStrafe", help="write-test: the camera class to turn")
    ap.add_argument("--stick", action="store_true", help="record: the stick with the gyro on, then off")
    ap.add_argument("--seconds", type=float, default=60)
    a = ap.parse_args()
    p, lay = Process(a.exe), Layout(a)
    print(f"{a.exe} pid {p.pid} base {p.base:#x}")
    if a.command == "cameras":
        mgr, cams, current = cameras(p, lay)
        print(f"manager {mgr:#x}" if mgr else "manager not found")
        for obj, name, state in cams:
            print(f"  {'*' if obj == current else ' '} {obj:#x} state {state} {name} vtable exe+{p.q(obj) - p.base:#x}")
        return
    a.pitch = a.pitch or [[0x854]]
    if a.command == "write-test": return write_test(a, lay)
    if a.command == "zoom-test": return zoom_test(a, lay)
    if a.command == "float-test": return float_test(a, lay)
    if a.command == "watch": return watch(a, lay)
    import numpy as np
    import winsound
    phases = ["on foot, no aim, rest", "stick right", "stick left", "stick up", "stick down",
              "aim (hold L2) and move the right stick around", "release aim, rest"]
    if a.zoom:
        phases = ["aim (hold L2 all along), rest", "aim, stick right", "aim, stick left", "aim, stick up",
                  "aim, stick down", "aim, rest", "release aim"]
    if a.stick:
        phases = ["gyro ON, controller still on the table, rest", "gyro ON, stick right (full)", "gyro ON, stick up (full)",
                  "turn the gyro OFF (F10 panel or its button), rest", "gyro OFF, stick right (full)",
                  "gyro OFF, stick up (full)"]
    print("Self-paced: press F8 in the game to start each phase; F8 after the last one ends the recording.")
    for i, n in enumerate(phases): print(f"  {i + 1}. {n}")
    user32 = ctypes.WinDLL("user32")
    times, objs, classes, phase_ids, cam, mgr_bytes = [], [], [], [], [], []
    start, i, held = time.perf_counter(), -1, False
    while i < len(phases):
        down = bool(user32.GetAsyncKeyState(0x77) & 0x8000)  # F8
        if down and not held:
            i += 1
            winsound.Beep(600 + 80 * i, 120)
            print(f"[{time.perf_counter() - start:6.1f}s] " + (phases[i] if i < len(phases) else "done"))
        held = down
        if 0 <= i < len(phases):
            mgr, cams, current = cameras(p, lay)
            data = p.read(current, a.size) if current else None
            m = p.read(mgr, 0x400) if mgr else None
            if data and m:
                times.append(time.perf_counter() - start)
                objs.append(current)
                classes.append(p.class_name(current))
                phase_ids.append(i)
                cam.append(np.frombuffer(data, np.uint8))
                mgr_bytes.append(np.frombuffer(m, np.uint8))
        time.sleep(1 / 60)
    winsound.Beep(400, 400)
    np.savez_compressed(a.out, t=np.array(times), obj=np.array(objs, np.uint64), cls=np.array(classes),
                        phase=np.array(phase_ids), phases=np.array(phases), cam=np.array(cam),
                        mgr=np.array(mgr_bytes), base=p.base)
    print(f"{len(times)} samples saved to {a.out}; classes seen: {sorted(set(classes))}")


if __name__ == "__main__":
    sys.exit(main())
