# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md
"""Pauses in a DualSense's motion readings, to compare connections (cable, wireless adapter, Bluetooth).

  python -I tools/padgaps.py "cable"               measure 40 s and keep the result under that name
  python -I tools/padgaps.py "cable" --seconds 90
  python -I tools/padgaps.py --table               the results kept so far (build/padgaps.csv)
  python -I tools/padgaps.py --list                the DualSense controllers connected
  python -I tools/padgaps.py "cable" --pad 1       that one of the list

Close the game first. It only listens, with one exception: over Bluetooth a DualSense sends no motion until it is asked for
its calibration, so it is asked for it if nothing else has. A pause is over 12 ms without a new reading: an adapter that
repeats the last report while its radio is quiet (the sensor's clock stands still) counts as paused. Over 16.7 ms, a frame
at 60 FPS can go without any reading. Windows only.
"""
import argparse
import csv
import ctypes as C
import struct
import sys
import time
from ctypes import wintypes as W
from pathlib import Path

RESULTS = Path(__file__).resolve().parent.parent / "build" / "padgaps.csv"
FIELDS = ["name", "link", "seconds", "readings_s", "typical_ms", "pauses_min", "over_frame_min", "longest_ms", "repeated_pct"]
PAUSE_MS, FRAME_MS = 12, 1000 / 60
INVALID = C.c_void_p(-1).value
ERROR_IO_PENDING = 997


class Guid(C.Structure):
    _fields_ = [("a", W.DWORD), ("b", W.WORD), ("c", W.WORD), ("d", C.c_ubyte * 8)]


class Interface(C.Structure):
    _fields_ = [("size", W.DWORD), ("guid", Guid), ("flags", W.DWORD), ("reserved", C.c_void_p)]


class Overlapped(C.Structure):
    _fields_ = [("internal", C.c_void_p), ("high", C.c_void_p), ("offset", C.c_uint64), ("event", W.HANDLE)]


kernel = C.WinDLL("kernel32", use_last_error=True)
setup = C.WinDLL("setupapi", use_last_error=True)
hid = C.WinDLL("hid", use_last_error=True)
kernel.CreateFileW.restype = W.HANDLE
kernel.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, C.c_void_p, W.DWORD, W.DWORD, W.HANDLE]
kernel.CreateEventW.restype = W.HANDLE
kernel.CreateEventW.argtypes = [C.c_void_p, W.BOOL, W.BOOL, W.LPCWSTR]
kernel.ReadFile.argtypes = [W.HANDLE, C.c_void_p, W.DWORD, C.c_void_p, C.POINTER(Overlapped)]
kernel.GetOverlappedResult.argtypes = [W.HANDLE, C.POINTER(Overlapped), C.POINTER(W.DWORD), W.BOOL]
kernel.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
kernel.CancelIoEx.argtypes = [W.HANDLE, C.POINTER(Overlapped)]
kernel.CloseHandle.argtypes = [W.HANDLE]
setup.SetupDiGetClassDevsW.restype = C.c_void_p
setup.SetupDiGetClassDevsW.argtypes = [C.POINTER(Guid), W.LPCWSTR, W.HWND, W.DWORD]
setup.SetupDiEnumDeviceInterfaces.argtypes = [C.c_void_p, C.c_void_p, C.POINTER(Guid), W.DWORD, C.POINTER(Interface)]
setup.SetupDiGetDeviceInterfaceDetailW.argtypes = [C.c_void_p, C.POINTER(Interface), C.c_void_p, W.DWORD,
                                                   C.POINTER(W.DWORD), C.c_void_p]
setup.SetupDiDestroyDeviceInfoList.argtypes = [C.c_void_p]
hid.HidD_SetNumInputBuffers.argtypes = [W.HANDLE, W.ULONG]
hid.HidD_GetFeature.argtypes = [W.HANDLE, C.c_void_p, W.ULONG]


def pads():
    """(link, path) of each connected DualSense's or DualSense Edge's own controller interface."""
    guid = Guid()
    hid.HidD_GetHidGuid(C.byref(guid))
    devices = setup.SetupDiGetClassDevsW(C.byref(guid), None, None, 0x12)  # present, device interfaces
    found, index = [], 0
    while True:
        item = Interface(size=C.sizeof(Interface))
        if not setup.SetupDiEnumDeviceInterfaces(devices, None, C.byref(guid), index, C.byref(item)):
            break
        index += 1
        size = W.DWORD()
        setup.SetupDiGetDeviceInterfaceDetailW(devices, C.byref(item), None, 0, C.byref(size), None)
        detail = C.create_string_buffer(size.value)
        struct.pack_into("I", detail, 0, 8)
        if not setup.SetupDiGetDeviceInterfaceDetailW(devices, C.byref(item), detail, size, None, None):
            continue
        path = C.wstring_at(C.addressof(detail) + 4)
        low = path.lower()
        for pid in ("0ce6", "0df2"):
            if f"vid_054c&pid_{pid}&mi_03" in low:
                found.append(("USB", path))
            elif f"vid&0002054c_pid&{pid}" in low:
                found.append(("Bluetooth", path))
    setup.SetupDiDestroyDeviceInfoList(devices)
    return found


def sensor_clock(link, report):
    """The sensor's clock in ms, or None when the report carries no motion: over Bluetooth report 1 is a short one without
    it, which Windows pads to the longest report's size."""
    if link == "USB" and report[0] == 0x01 and len(report) >= 64:
        return struct.unpack_from("<I", report, 28)[0] / 3000
    if link == "Bluetooth" and report[0] == 0x31 and len(report) >= 78:
        return struct.unpack_from("<I", report, 29)[0] / 3000
    return None


def read(link, path, seconds):
    """[(host time in s, sensor clock in ms)] of every report with motion."""
    handle = kernel.CreateFileW(path, 0x80000000, 3, None, 3, 0x40000000, None)
    if handle in (None, INVALID):
        sys.exit(f"The controller can't be opened (error {C.get_last_error()}). Is another program holding or hiding it?")
    event = kernel.CreateEventW(None, True, False, None)
    hid.HidD_SetNumInputBuffers(handle, 256)
    size = 78 if link == "Bluetooth" else 64
    buffer, reports, asked = C.create_string_buffer(size), [], False
    start = time.perf_counter()
    try:
        while (now := time.perf_counter() - start) < seconds:
            if not reports and now > 1 and not asked and link == "Bluetooth":
                asked = True
                calibration = C.create_string_buffer(41)
                calibration[0] = 5
                hid.HidD_GetFeature(handle, calibration, 41)
            if not reports and now > 5:
                sys.exit("The controller sends no motion. Wake it with a button and try again.")
            pending, count = Overlapped(event=event), W.DWORD()
            if not kernel.ReadFile(handle, buffer, size, None, C.byref(pending)):
                error = C.get_last_error()
                if error != ERROR_IO_PENDING:
                    sys.exit(f"The controller was disconnected (error {error}).")
                if kernel.WaitForSingleObject(event, 2000) != 0:
                    kernel.CancelIoEx(handle, C.byref(pending))
                    kernel.GetOverlappedResult(handle, C.byref(pending), C.byref(count), True)
                    sys.exit("No report for 2 s: the controller is asleep or disconnected.")
            if not kernel.GetOverlappedResult(handle, C.byref(pending), C.byref(count), True):
                sys.exit(f"The controller was disconnected (error {C.get_last_error()}).")
            clock = sensor_clock(link, buffer.raw[:count.value])
            if clock is not None:
                reports.append((time.perf_counter() - start, clock))
    finally:
        kernel.CloseHandle(handle)
        kernel.CloseHandle(event)
    return reports


def summary(name, link, reports):
    new = [reports[0]]
    for report in reports[1:]:
        if report[1] != new[-1][1]:
            new.append(report)
    if len(new) < 100:
        sys.exit("Too few new readings to judge this connection.")
    span = reports[-1][0] - reports[0][0]
    waits = sorted((b[0] - a[0]) * 1000 for a, b in zip(new, new[1:]))
    per_minute = 60 / span
    return dict(zip(FIELDS, [
        name, link, f"{span:.0f}", f"{len(new) / span:.0f}", f"{waits[len(waits) // 2]:.1f}",
        f"{sum(w > PAUSE_MS for w in waits) * per_minute:.0f}", f"{sum(w > FRAME_MS for w in waits) * per_minute:.0f}",
        f"{waits[-1]:.1f}", f"{100 * (1 - len(new) / len(reports)):.0f}"]))


def table(rows):
    heads = ["Name", "Link", "Seconds", "Readings/s", "Typical ms", "Pauses/min", ">16.7 ms/min", "Longest ms", "Repeated %"]
    lines = [heads] + [[row[f] for f in FIELDS] for row in rows]
    widths = [max(len(line[i]) for line in lines) for i in range(len(heads))]
    for line in lines:
        print("  ".join(cell.ljust(w) if i < 2 else cell.rjust(w) for i, (cell, w) in enumerate(zip(line, widths))))


def kept():
    if not RESULTS.exists():
        return []
    with RESULTS.open(newline="", encoding="utf-8") as file:
        return list(csv.DictReader(file))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("name", nargs="?", help="a name for this connection")
    parser.add_argument("--seconds", type=float, default=40)
    parser.add_argument("--pad", type=int)
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--table", action="store_true")
    args = parser.parse_args()
    if args.table:
        table(kept())
        return
    found = pads()
    if args.list or not found:
        print("\n".join(f"{i}: {link}" for i, (link, _) in enumerate(found)) or "No DualSense found.")
        return
    if not args.name:
        parser.error("give this connection a name")
    if args.seconds < 10:
        parser.error("at least 10 seconds")
    if len(found) > 1 and args.pad is None:
        sys.exit(f"{len(found)} DualSense connected: leave one, or choose with --pad (see --list).")
    if args.pad is not None and not 0 <= args.pad < len(found):
        parser.error("no such controller (see --list)")
    link, path = found[args.pad or 0]
    print(f"Measuring {link} for {args.seconds:.0f} s...", flush=True)
    row = summary(args.name, link, read(link, path, args.seconds))
    rows = [r for r in kept() if r["name"] != args.name] + [row]
    RESULTS.parent.mkdir(exist_ok=True)
    with RESULTS.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    table(rows)


if __name__ == "__main__":
    main()
