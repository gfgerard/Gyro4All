# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md
"""Static triage of a Naughty Dog engine exe for Gyro4All's NaughtyDog module (game closed, read-only).

Finds from the exe alone what src/engines/naughtyDog/naughty_dog_camera.hpp's Layout needs first: the camera classes'
vtables (RTTI), the Prepare slot and functions (the profiler/assert strings "CameraControlStrafe::Prepare" and
"CameraControlZoom::Prepare"), the CameraManager's handle slot (CameraManager::Get) and its camera list layout
(CameraManager::GetCurrentCameraIncludingOverride). Builds without RTTI or those strings (The Last of Us Part II) get
"not found": compare their code with a build that has them instead.

    uv run --with pefile --with capstone python -I tools/naughtyDog/ndscan.py "<game>/u4.exe"
"""
import argparse
import bisect
import math
import re
import struct
import sys

import pefile
from capstone import CS_ARCH_X86, CS_MODE_64, Cs

CLASSES = ["CameraManager", "CameraControl", "CameraControlStrafe", "CameraControlStrafeSurfaceSwim",
           "CameraControlStrafeSwimUnderwater", "CameraControlStrafeSwimBase", "CameraControlZoom",
           "CameraControlAnimatedStick", "CameraControlVehicle", "CameraControlBalance", "CameraControlFreeRope",
           "CameraControlOffBalance", "CameraControlKnockedDown"]


class Image:
    def __init__(self, path):
        self.pe = pefile.PE(path, fast_load=True)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.map = self.pe.get_memory_mapped_image()
        self.sections = {s.Name.rstrip(b"\0").decode(errors="replace"): s for s in self.pe.sections}
        lo, hi = self.range(".text")
        self.text = bytes(self.map[lo:hi])
        self.md = Cs(CS_ARCH_X86, CS_MODE_64)
        self.md.skipdata = True
        self._pdata = None

    def range(self, name):
        s = self.sections[name]
        return s.VirtualAddress, s.VirtualAddress + s.Misc_VirtualSize

    def u32(self, rva): return struct.unpack_from("<I", self.map, rva)[0]
    def u64(self, rva): return struct.unpack_from("<Q", self.map, rva)[0]

    def in_text(self, rva):
        lo, hi = self.range(".text")
        return lo <= rva < hi

    def function_of(self, rva):
        """The function containing rva (chained unwind entries resolved to their parent), from .pdata."""
        if self._pdata is None:
            lo, hi = self.range(".pdata")
            self._pdata = sorted(struct.unpack_from("<III", self.map, o) for o in range(lo, hi - 11, 12))
            self._starts = [e[0] for e in self._pdata]
        i = bisect.bisect_right(self._starts, rva) - 1
        if i < 0 or not self._pdata[i][0] <= rva < self._pdata[i][1]: return None
        begin, _, unwind = self._pdata[i]
        for _ in range(16):
            if not (self.map[unwind] >> 3) & 4: return begin  # no UNW_FLAG_CHAININFO
            count = self.map[unwind + 2]
            begin, _, unwind = struct.unpack_from("<III", self.map, unwind + 4 + ((count + 1) & ~1) * 2)
        return begin

    def vtable(self, cls):
        """The vtable of cls's complete object (RTTI locator offset 0), or None."""
        lo, hi = self.range(".rdata")
        for m in re.finditer(re.escape(b".?AV" + cls.encode() + b"@@\0"), self.map):
            descriptor = struct.pack("<I", m.start() - 0x10)
            for c in re.finditer(re.escape(descriptor), self.map[lo:hi]):
                col = lo + c.start() - 12
                if self.u32(col) != 1 or self.u32(col + 20) != col or self.u32(col + 4) != 0: continue
                for v in re.finditer(re.escape(struct.pack("<Q", self.base + col)), self.map[lo:hi]):
                    return lo + v.start() + 8
        return None

    def slot(self, vtable, index): return self.u64(vtable + index * 8) - self.base

    def slots(self, vtable):
        out = []
        while self.in_text(self.slot(vtable, len(out))): out.append(self.slot(vtable, len(out)))
        return out

    def string(self, text):
        m = re.search(b"\0" + re.escape(text.encode()) + b"\0", self.map)
        return m.start() + 1 if m else None

    def refs(self, target):
        """Code addresses that take target's address (rip-relative lea/mov)."""
        lo, _ = self.range(".text")
        out = []
        for m in re.finditer(rb"[\x48\x4c][\x8d\x8b][\x05\x0d\x15\x1d\x25\x2d\x35\x3d]", self.text):
            if lo + m.start() + 7 + struct.unpack_from("<i", self.text, m.start() + 3)[0] == target:
                out.append(lo + m.start())
        return out

    def functions_naming(self, text):
        at = self.string(text)
        return sorted({self.function_of(r) for r in self.refs(at)} - {None}) if at else []

    def disasm(self, rva, size):
        for ins in self.md.disasm(bytes(self.map[rva:rva + size]), rva):
            text = f"{ins.mnemonic} {ins.op_str}"
            r = re.search(r"\[rip ([+-]) (0x[0-9a-f]+)\]", ins.op_str)
            target = ins.address + ins.size + int(r.group(2), 16) * (1 if r.group(1) == "+" else -1) if r else None
            yield ins.address, text, target


def entropy(data):
    counts = [0] * 256
    for b in data: counts[b] += 1
    return -sum(c / len(data) * math.log2(c / len(data)) for c in counts if c)


def manager_list(img):
    """GetCurrentCameraIncludingOverride: list head, the camera's generation and state, the states it skips."""
    funcs = img.functions_naming(
        "class CameraControl *__cdecl CameraManager::GetCurrentCameraIncludingOverride(void) const")
    if not funcs: return None
    lines = [t for _, t, _ in img.disasm(funcs[0], 0x200)]
    out = {"function": funcs[0]}
    for i, t in enumerate(lines):
        m = re.match(r"mov rdx, qword ptr \[r\w+ \+ (0x[0-9a-f]+)\]", t)
        if m and "head" not in out and i + 1 < len(lines) and re.match(r"mov rax, qword ptr \[rdx \+ 8\]", lines[i + 1]):
            out["head"] = int(m.group(1), 16)
        m = re.match(r"cmp dword ptr \[rbx \+ (0x[0-9a-f]+)\], ecx", t)
        if m and "generation" not in out: out["generation"] = int(m.group(1), 16)
        m = re.match(r"mov ecx, dword ptr \[rbx \+ (0x[0-9a-f]+)\]", t)
        if m and "state" not in out:
            out["state"] = int(m.group(1), 16)
            out["skipped"] = [int(x, 16) for x in re.findall(r"cmp ecx, (0x[0-9a-f]+|\d+)",
                                                              " ".join(lines[i + 1:i + 6]))]
    return out


def manager_slot(img):
    """CameraManager::Get(index): the table of generation-checked handles, one per screen (16 bytes each)."""
    for f in img.functions_naming("CameraManager::Get"):
        lines = list(img.disasm(f, 0x100))
        for (a, t, target), (_, nxt, _) in zip(lines, lines[1:] + [(0, "", None)]):
            if target and t.startswith("lea rcx") and "add rax, rax" in nxt: return f, target
        for a, t, target in lines:
            if target and t.startswith("lea rcx") and img.sections[".data"].VirtualAddress <= target: return f, target
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe")
    args = ap.parse_args()
    img = Image(args.exe)
    fh, oh = img.pe.FILE_HEADER, img.pe.OPTIONAL_HEADER
    print(f"{args.exe}\n  PE timestamp {fh.TimeDateStamp:#x}, image size {oh.SizeOfImage:#x}")
    dates = sorted(set(m.group(0).decode() for m in
                       re.finditer(rb"\0([A-Z][a-z]{2} [ 0-3]\d 20\d\d \d\d:\d\d:\d\d)\0", img.map)))
    if dates: print(f"  build date strings: {', '.join(dates[:4])}")
    bind = ".bind" in img.sections
    print(f"  .text entropy {entropy(img.text[:0x400000]):.2f}{' (encrypted?)' if entropy(img.text[:0x400000]) > 7.5 else ''}"
          f"; SteamStub .bind section: {'yes' if bind else 'no'}")

    vt = {c: img.vtable(c) for c in CLASSES}
    print("\nRTTI vtables (exe+):")
    for c, v in vt.items(): print(f"  {c:36} {f'{v:#x}' if v else 'not found'}")

    print("\nPrepare:")
    prepare = {}
    for cls in ("CameraControlStrafe", "CameraControlZoom"):
        funcs = img.functions_naming(f"{cls}::Prepare")
        table = img.slots(vt[cls]) if vt[cls] else []
        for f in funcs:
            if f in table:
                prepare[cls] = (table.index(f) * 8, f)
                print(f"  {cls}::Prepare exe+{f:#x}, vtable slot +{table.index(f) * 8:#x}, first bytes "
                      f"{bytes(img.map[f:f + 24]).hex(' ')}")
                break
        else:
            print(f"  {cls}::Prepare not found (functions naming it: {[hex(f) for f in funcs]})")
    if "CameraControlStrafe" in prepare:
        offset, f = prepare["CameraControlStrafe"]
        for cls in CLASSES[3:]:
            if vt[cls] and cls != "CameraControlZoom":
                g = img.slot(vt[cls], offset // 8)
                shared = " (the strafe camera's)" if g == f else ""
                print(f"  {cls:36} slot +{offset:#x} = exe+{g:#x}{shared}")

    print("\nCameraManager:")
    m = manager_slot(img)
    print(f"  handle table (CameraManager::Get exe+{m[0]:#x}): exe+{m[1]:#x}" if m else "  CameraManager::Get not found")
    lst = manager_list(img)
    if lst and all(k in lst for k in ("head", "generation", "state")):
        print(f"  GetCurrentCameraIncludingOverride exe+{lst['function']:#x}: list head +{lst['head']:#x}, "
              f"camera generation +{lst['generation']:#x}, state +{lst['state']:#x}, states skipped {lst.get('skipped')}")
    elif lst:
        print(f"  GetCurrentCameraIncludingOverride exe+{lst['function']:#x}: not a list walk this tool reads")
    else:
        print("  GetCurrentCameraIncludingOverride not found")


if __name__ == "__main__":
    sys.exit(main())
