#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 gfgerard and the Gyro4All contributors
# Additional permissions under GNU GPL version 3 section 7: see COPYING.md

"""Inspect a RUNNING Unreal Engine 2 / 2.5 game (32-bit) for Gyro4All's Unreal2 module (src/engines/unrealEngine2/): its
reflection (objects, names, properties), the player's scene and camera rotation, and which fields change with a menu.
Made for BioShock Remastered (Irrational's Vengeance, UE2.5). Nothing is fixed per game: GObjects, the UObject layout, the
name table (FName::Names, wide or ANSI text), the property offset field and the bool bitmask field are found in memory,
then cached per process in %TEMP%.

Read-only (PROCESS_VM_READ) except `write-test`, which writes the controller's Rotation. Standard library only.

  ue2tool.py <exe> find                              find and print the reflection layout
  ue2tool.py <exe> objects [--class RE] [--name RE]  list live objects (class, full name, address)
  ue2tool.py <exe> props <Class>                     a class's own properties: type, offset, size, bool mask
  ue2tool.py <exe> scene                             Viewport -> controller, pawn, LevelInfo, rotations, FOV
  ue2tool.py <exe> snap <out.pkl>                    snapshot: every object, plus the scene objects' bytes
  ue2tool.py <exe> diff <a.pkl> <b.pkl>              what differs: object counts, new objects, named fields and bools
  ue2tool.py <exe> write-test [--wait 15] [--hold 3] [--pitch 20] [--yaw 30]   WRITES the controller's Rotation

<exe> is the process name, e.g. BioshockHD.exe. See README.md in this folder for the workflow.
"""
import argparse
import collections
import ctypes
import ctypes.wintypes as wt
import json
import os
import pickle
import re
import struct
import subprocess
import tempfile
import time

PROCESS_VM_READ, PROCESS_VM_WRITE, PROCESS_VM_OPERATION, PROCESS_QUERY_INFORMATION = 0x10, 0x20, 0x08, 0x400
IMAGE_SCN_MEM_WRITE, IMAGE_SCN_MEM_EXECUTE = 0x80000000, 0x20000000
LIST_MODULES_32BIT = 1
IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_\-]*")


def plausible(v):
    return v is not None and 0x10000 <= v < 0xFFFF0000 and not v & 3


# ------------------------------------------------------------------ process

class Process:
    def __init__(self, exe_name, write=False):
        self.k32 = ctypes.WinDLL("kernel32", use_last_error=True)
        psapi = ctypes.WinDLL("psapi", use_last_error=True)
        self.k32.OpenProcess.restype = wt.HANDLE
        self.k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
                                               ctypes.POINTER(ctypes.c_size_t)]
        self.k32.WriteProcessMemory.argtypes = self.k32.ReadProcessMemory.argtypes
        out = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {exe_name}", "/FO", "CSV", "/NH"],
                             capture_output=True, text=True).stdout
        pids = [int(p.split('","')[1]) for p in out.splitlines() if p.lower().startswith(f'"{exe_name.lower()}"')]
        if not pids:
            raise SystemExit(f"{exe_name} is not running")
        self.pid = pids[0]
        access = PROCESS_VM_READ | PROCESS_QUERY_INFORMATION | (PROCESS_VM_WRITE | PROCESS_VM_OPERATION if write else 0)
        self.h = self.k32.OpenProcess(access, False, self.pid)
        if not self.h:
            raise SystemExit(f"can't open {exe_name} (error {ctypes.get_last_error()})")
        mods = (ctypes.c_void_p * 1024)()
        need = wt.DWORD()
        psapi.EnumProcessModulesEx(self.h, mods, ctypes.sizeof(mods), ctypes.byref(need), LIST_MODULES_32BIT)
        self.base = mods[0] or 0
        if not self.base:
            raise SystemExit(f"can't list {exe_name}'s modules (error {ctypes.get_last_error()})")
        # Core.dll of modular builds (Postal 2: a small launcher exe, the engine in Core.dll, Engine.dll, ...) holds
        # GObjects and FName::Names; monolithic builds (BioShock) have none.
        self.core = 0
        name = ctypes.create_unicode_buffer(260)
        for m in mods[1:min(need.value // ctypes.sizeof(ctypes.c_void_p), len(mods))]:
            if m and psapi.GetModuleBaseNameW(self.h, ctypes.c_void_p(m), name, 260) and name.value.lower() == "core.dll":
                self.core = m

    def read(self, address, size):
        if not address:
            return None
        buf = ctypes.create_string_buffer(size)
        got = ctypes.c_size_t()
        ok = self.k32.ReadProcessMemory(self.h, ctypes.c_void_p(address), buf, size, ctypes.byref(got))
        return buf.raw[:got.value] if ok else None

    def write(self, address, data):
        n = ctypes.c_size_t()
        return bool(self.k32.WriteProcessMemory(self.h, ctypes.c_void_p(address), data, len(data), ctypes.byref(n)))

    def _unpack(self, fmt, a):
        b = self.read(a, struct.calcsize(fmt))
        return struct.unpack(fmt, b)[0] if b and len(b) == struct.calcsize(fmt) else None

    def i32(self, a): return self._unpack("<i", a)
    def u32(self, a): return self._unpack("<I", a)
    def f32(self, a): return self._unpack("<f", a)

    def ptr(self, a):
        v = self.u32(a)
        return v if plausible(v) else 0

    def sections(self, base=None):
        """(name, address, size, characteristics) of a module's sections (default the exe), from its headers in memory."""
        base = base or self.base
        lfanew = self.i32(base + 0x3C)
        count = struct.unpack("<H", self.read(base + lfanew + 6, 2))[0]
        opt_size = struct.unpack("<H", self.read(base + lfanew + 20, 2))[0]
        first = base + lfanew + 24 + opt_size
        out = []
        for i in range(count):
            h = self.read(first + i * 40, 40)
            name = h[:8].rstrip(b"\0").decode("latin-1")
            vsize, rva = struct.unpack_from("<II", h, 8)
            out.append((name, base + rva, vsize, struct.unpack_from("<I", h, 36)[0]))
        return out

    def writable(self):
        """(address, bytes) of the writable, non-executable sections of Core.dll (if loaded) and the exe (where engine
        globals live)."""
        for name, addr, size, ch in (self.sections(self.core) if self.core else []) + self.sections():
            if ch & IMAGE_SCN_MEM_WRITE and not ch & IMAGE_SCN_MEM_EXECUTE:
                data = self.read(addr, size)
                if data:
                    yield addr, data

    def where(self, a):
        if self.core and self.core <= a < self.core + 0x1000000:
            return f"Core.dll+0x{a - self.core:X}"
        return f"exe+0x{a - self.base:X}" if self.base <= a < self.base + 0x4000000 else f"0x{a:X}"


# ------------------------------------------------------------------ reflection

class UE2:
    """The layout, found once per process (cached), and readers on top of it."""

    def __init__(self, proc, refresh=False):
        self.p = proc
        self._names, self._class_names = {}, {}
        cache = os.path.join(tempfile.gettempdir(), f"ue2tool-{proc.pid}.json")
        if not refresh and os.path.exists(cache):
            self.layout = json.load(open(cache))
        else:
            self.layout = {}
            self._find()
            json.dump(self.layout, open(cache, "w"), indent=1)
        self.refresh_objects()

    # -- objects
    def refresh_objects(self):
        L = self.layout
        data, num = self.p.ptr(L["gobjects"]), self.p.i32(L["gobjects"] + 4)
        raw = self.p.read(data, 4 * num) if data and num else b""
        self.objs = list(struct.unpack(f"<{len(raw) // 4}I", raw))

    def outer(self, o): return self.p.ptr(o + self.layout["outer"]) if o and self.layout.get("outer") else 0
    def cls(self, o): return self.p.ptr(o + self.layout["class"]) if o else 0

    # -- names
    def _entry_text(self, names, text_at, wide, value):
        data, num = self.p.ptr(names), self.p.i32(names + 4)
        if not data or num is None or not 0 <= value < num:
            return None
        entry = self.p.ptr(data + value * 4)
        b = self.p.read(entry + text_at, 128 if wide else 64) if entry else None
        if not b:
            return None
        if wide:
            n = next((i for i in range(0, len(b) - 1, 2) if b[i] == 0 and b[i + 1] == 0), len(b))
            return b[:n].decode("utf-16-le", "replace")
        return b.split(b"\0")[0].decode("latin-1")

    def fname(self, value):
        if value not in self._names:
            L = self.layout
            text = self._entry_text(L["names"], L["name_text"], L["name_wide"], value)
            self._names[value] = text or f"?{value:x}"
        return self._names[value]

    def name(self, o):
        v = self.p.i32(o + self.layout["name"]) if o else None
        return self.fname(v) if v is not None else "?"

    def class_name(self, o):
        c = self.cls(o)
        if c not in self._class_names:
            self._class_names[c] = self.name(c) if c else "?"
        return self._class_names[c]

    def full(self, o):
        parts, x = [], o
        while x and len(parts) < 10:
            parts.append(self.name(x))
            x = self.outer(x)
        return ".".join(reversed(parts))

    def class_chain(self, o):
        """Names of an object's class and its super classes (needs UStruct.SuperField)."""
        out, c = [], self.cls(o)
        while c and len(out) < 32:
            out.append(self.name(c))
            c = self.p.ptr(c + self.layout["super"]) if self.layout.get("super") else 0
        return out

    def find_object(self, class_name, skip=lambda o: False):
        """The first object of that class or a subclass, not a class's default object."""
        for o in self.objs:
            if o and class_name in self.class_chain(o) and not skip(o):
                return o
        return 0

    # -- properties
    def properties(self, owner_class=None):
        """(object, class, name, owner name, offset, element size, array dim, bool mask) of every property."""
        L = self.layout
        for o in self.objs:
            if not o:
                continue
            c = self.class_name(o)
            if not c.endswith("Property"):
                continue
            outer = self.outer(o)
            if self.class_name(outer) in ("Function", "State"):  # parameters and locals, not fields
                continue
            owner = self.name(outer)
            if owner_class and owner != owner_class:
                continue
            mask = self.p.u32(o + L["bool_mask"]) if c == "BoolProperty" and L.get("bool_mask") else None
            size = self.p.i32(o + L["elem_size"]) if L.get("elem_size") else None
            dim = self.p.i32(o + L["array_dim"]) if L.get("array_dim") else None
            yield o, c, self.name(o), owner, self.p.i32(o + L["prop_offset"]), size, dim, mask

    def prop_index(self):
        """{(owner, name): property row}, built once (one pass over every object)."""
        if not hasattr(self, "_prop_index"):
            self._prop_index = {}
            for row in self.properties():
                self._prop_index.setdefault((row[3], row[2]), row)
        return self._prop_index

    def offset_of(self, owner, name):
        row = self.prop_index().get((owner, name))
        return row[4] if row else None

    # -- the search
    def _find(self):
        p, L = self.p, self.layout
        # GObjects: a TArray<UObject*> (data, num, max) whose first objects hold their own index at a small offset.
        for addr, data in p.writable():
            for off in range(0, len(data) - 12, 4):
                ptr, num, mx = struct.unpack_from("<Iii", data, off)
                if not (plausible(ptr) and 5000 <= num <= 5000000 and num <= mx <= num * 4):
                    continue
                first = p.read(ptr, 4 * 17)
                if not first or len(first) < 68:
                    continue
                objs = struct.unpack("<17I", first)
                hits = collections.Counter()
                for i in range(1, 17):
                    b = p.read(objs[i], 0x40) if plausible(objs[i]) else None
                    if b and len(b) == 0x40:
                        for f in range(4, 0x40, 4):
                            if struct.unpack_from("<i", b, f)[0] == i:
                                hits[f] += 1
                if hits and hits.most_common(1)[0][1] >= 14:
                    L["gobjects"], L["index"] = addr + off, hits.most_common(1)[0][0]
                    break
            if "gobjects" in L:
                break
        else:
            raise SystemExit("GObjects not found")
        count = p.i32(L["gobjects"] + 4)
        data = p.ptr(L["gobjects"])
        objs = list(struct.unpack(f"<{count}I", p.read(data, 4 * count) or bytes(4 * count)))
        head = objs[:4096]
        objset = set(o for o in head if o)
        # Class: the field where one object points to itself (the class Class) and most objects point to an object.
        for f in range(4, 0x80, 4):
            if f == L["index"]:
                continue
            if any(o and p.u32(o + f) == o for o in head[:2048]) and sum(1 for o in head[:512] if p.u32(o + f) in objset) > 400:
                L["class"] = f
                break
        else:
            raise SystemExit("UObject.Class not found")
        class_class = next(o for o in objs if o and p.u32(o + L["class"]) == o)
        samples = [o for o in objs[::max(1, count // 600)] if o][:600]
        # Names: FName::Names, a TArray<FNameEntry*> indexed by the FName (UE2: a 4-byte index). The Name field and the
        # text offset are found together: the class Class's name reads "Class" and most sampled names are identifiers.
        name_fields = [f for f in range(4, 0x60, 4) if f not in (L["index"], L["class"])]
        found = False
        for addr, blob in p.writable():
            for off in range(0, len(blob) - 12, 4):
                d, num, mx = struct.unpack_from("<Iii", blob, off)
                if not (plausible(d) and 1000 <= num <= 4000000 and num <= mx <= num * 4):
                    continue
                for nf in name_fields:
                    v = p.i32(class_class + nf)
                    if v is None or not 0 <= v < num:
                        continue
                    for text_at in (0x0C, 0x10, 0x08, 0x14, 0x04, 0x18):
                        for wide in (True, False):
                            if self._entry_text(addr + off, text_at, wide, v) != "Class":
                                continue
                            good = sum(bool(IDENT.fullmatch(self._entry_text(addr + off, text_at, wide, p.i32(o + nf) or -1) or ""))
                                       for o in samples)
                            if good * 4 >= len(samples) * 3:
                                L.update(names=addr + off, name=nf, name_text=text_at, name_wide=wide)
                                found = True
                                break
                        if found:
                            break
                    if found:
                        break
                if found:
                    break
            if found:
                break
        if not found:
            raise SystemExit("name table not found")
        self._names, self._class_names = {}, {}
        self.refresh_objects()
        # Outer: the field through which Core.Object.Matrix's planes reach the struct Matrix.
        planes_any = [o for o in self.objs if o and self.name(o) in ("XPlane", "YPlane", "ZPlane", "WPlane")]
        L["outer"] = next((f for f in range(4, 0x60, 4) if f not in (L["index"], L["class"], L["name"])
                           and planes_any and sum(self.name(p.ptr(o + f)) == "Matrix" for o in planes_any) >= 4), None)
        if L["outer"] is None:
            raise SystemExit("UObject.Outer not found (no Matrix planes)")
        planes = {}
        for o in planes_any:
            if self.name(self.outer(o)) == "Matrix" and self.class_name(o) == "StructProperty":
                planes["XYZW".index(self.name(o)[0])] = o
        if len(planes) < 4:
            raise SystemExit("Core.Object.Matrix's planes not found")
        # UProperty's offset field: FMatrix's planes are at 0, 0x10, 0x20, 0x30.
        L["prop_offset"] = next((f for f in range(0x20, 0x100, 4)
                                 if all(p.i32(planes[k] + f) == k * 0x10 for k in range(4))), None)
        if L["prop_offset"] is None:
            raise SystemExit("UProperty offset field not found")
        # ElementSize (0x10 for an FPlane) and ArrayDim (1), searched both sides of the offset field.
        L["elem_size"] = next((f for f in range(0x20, 0x100, 4)
                               if f != L["prop_offset"] and all(p.i32(planes[k] + f) == 0x10 for k in range(4))), None)
        L["array_dim"] = next((f for f in range(0x20, 0x100, 4) if f not in (L["prop_offset"], L["elem_size"])
                               and all(p.i32(planes[k] + f) == 1 for k in range(4))), None)
        # UStruct.SuperField: the field through which the class PlayerController reaches Controller.
        pcc = next((o for o in self.objs if o and self.class_name(o) == "Class" and self.name(o) == "PlayerController"), 0)
        L["super"] = next((f for f in range(4, 0x100, 4) if pcc and self.name(p.ptr(pcc + f)) == "Controller"), None)
        # UBoolProperty's bitmask: distinct powers of two among the bools sharing one offset in Actor.
        bools = [o for o in self.objs if o and self.class_name(o) == "BoolProperty" and self.name(self.outer(o)) == "Actor"]
        by_off = collections.defaultdict(list)
        for o in bools:
            by_off[p.i32(o + L["prop_offset"])].append(o)
        group = max(by_off.values(), key=len) if by_off else []
        L["bool_mask"] = next((f for f in range(L["prop_offset"] + 4, 0x140, 4)
                               if len(group) > 2 and len({p.u32(o + f) for o in group}) == len(group)
                               and all((m := p.u32(o + f)) and not m & (m - 1) for o in group)), None)


# ------------------------------------------------------------------ scene

SCENE_FIELDS = ("Player.Actor", "Controller.Pawn", "Actor.Level", "LevelInfo.Pauser", "PlayerController.ViewTarget",
                "PlayerController.FovAngle", "PlayerController.DesiredFOV", "PlayerController.DefaultFOV",
                "PlayerController.myHUD", "PlayerController.PlayerInput", "Actor.Rotation")


def scene(u):
    """The scene objects by name and reflected offsets: the first live Viewport (a Player) -> its controller."""
    p = u.p
    off = {k: u.offset_of(*k.split(".")) for k in SCENE_FIELDS}
    actor = off["Player.Actor"]
    s = {"GameEngine": u.find_object("GameEngine")}
    viewport = 0
    for o in u.objs:
        if o and "Player" in u.class_chain(o) and u.class_name(o) != "Class" and actor is not None and p.ptr(o + actor):
            viewport = o
            break
    s["Viewport"] = viewport
    pc = s["Controller"] = p.ptr(viewport + actor) if viewport else 0
    for key, field, base in (("Pawn", "Controller.Pawn", pc), ("LevelInfo", "Actor.Level", pc),
                             ("ViewTarget", "PlayerController.ViewTarget", pc), ("HUD", "PlayerController.myHUD", pc),
                             ("PlayerInput", "PlayerController.PlayerInput", pc)):
        s[key] = p.ptr(base + off[field]) if base and off[field] is not None else 0
    s["Pauser"] = p.ptr(s["LevelInfo"] + off["LevelInfo.Pauser"]) if s["LevelInfo"] and off["LevelInfo.Pauser"] else 0
    return {k: v for k, v in s.items() if v}, off


def rotation_text(p, a):
    b = p.read(a, 12)
    if not b or len(b) < 12:
        return "?"
    pitch, yaw, roll = struct.unpack("<iii", b)
    return f"pitch {((pitch + 32768) % 65536 - 32768) * 360 / 65536:.1f} yaw {yaw * 360 / 65536:.1f} (raw {pitch}, {yaw}, {roll})"


# ------------------------------------------------------------------ commands

def cmd_find(u, args):
    L, p = u.layout, u.p
    print(f"GObjects       {p.where(L['gobjects'])}  ({len(u.objs)} objects)")
    print(f"UObject        index +0x{L['index']:X}, Outer +0x{L['outer']:X}, Name +0x{L['name']:X}, Class +0x{L['class']:X}")
    print(f"names          {p.where(L['names'])}, text at entry +0x{L['name_text']:X} ({'wide' if L['name_wide'] else 'ANSI'})")
    opt = lambda k: f"+0x{L[k]:X}" if L.get(k) else "not found"
    print(f"UProperty      Offset +0x{L['prop_offset']:X}, ElementSize {opt('elem_size')}, ArrayDim {opt('array_dim')}; "
          f"UBoolProperty mask {opt('bool_mask')}; UStruct.SuperField {opt('super')}")
    for k in SCENE_FIELDS:
        o = u.offset_of(*k.split("."))
        print(f"  {k:<28} " + (f"+0x{o:X}" if o is not None else "not found"))


def cmd_objects(u, args):
    cre, nre = (re.compile(r, re.I) if r else None for r in (args.cls, args.name))
    for o in u.objs:
        if not o:
            continue
        c = u.class_name(o)
        if cre and not cre.search(c):
            continue
        f = u.full(o)
        if nre and not nre.search(f):
            continue
        print(f"{o:08x}  {c:<32} {f}")


def cmd_props(u, args):
    rows = sorted(u.properties(args.cls), key=lambda r: (r[4] or 0, r[7] or 0))
    for o, c, n, ow, off, size, dim, mask in rows:
        extra = f" mask 0x{mask:X}" if mask else ""
        print(f"+0x{off or 0:04X}  size 0x{size or 0:X}{f' x{dim}' if dim and dim > 1 else ''}  {c:<16} {n}{extra}")


def cmd_scene(u, args):
    p = u.p
    s, off = scene(u)
    for k, v in s.items():
        print(f"{k:<12} {v:08x}  {u.class_name(v):<28} {u.full(v)}")
    rot = off["Actor.Rotation"]
    for k in ("Controller", "Pawn", "ViewTarget"):
        if k in s and rot is not None:
            print(f"{k}.Rotation  {rotation_text(p, s[k] + rot)}")
    if "Controller" in s:
        fovs = {k: p.f32(s["Controller"] + off[f"PlayerController.{k}"]) for k in ("FovAngle", "DesiredFOV", "DefaultFOV")
                if off[f"PlayerController.{k}"] is not None}
        print("FOV          " + " ".join(f"{k}={v:.2f}" for k, v in fovs.items()))
    print(f"paused       Pauser={'set' if 'Pauser' in s else 'none'}")


def cmd_snap(u, args):
    s, _ = scene(u)
    objs = {o: (u.class_name(o), u.full(o)) for o in u.objs if o}
    data = {k: u.p.read(v, 0x1800) for k, v in s.items()}
    fields = {}  # class -> [(offset, size, type, name, mask)], to name the differences
    for o, c, n, ow, off, size, dim, mask in u.prop_index().values():
        fields.setdefault(ow, []).append((off, (size or 0) * max(1, dim or 1), c, n, mask))
    chains = {k: u.class_chain(v) for k, v in s.items()}
    pickle.dump({"objs": objs, "scene": s, "data": data, "fields": fields, "chains": chains}, open(args.out, "wb"))
    print(f"snapshot {args.out}: {len(objs)} objects, scene {', '.join(s)}")


def cmd_diff(u_unused, args):
    a, b = pickle.load(open(args.a, "rb")), pickle.load(open(args.b, "rb"))
    ca = collections.Counter(c for c, n in a["objs"].values())
    cb = collections.Counter(c for c, n in b["objs"].values())
    print("object count changes:")
    for c in sorted(set(ca) | set(cb), key=lambda c: -abs(cb[c] - ca[c]))[:25]:
        if cb[c] != ca[c]:
            print(f"  {cb[c] - ca[c]:+5d} {c}")
    names_a = set(n for c, n in a["objs"].values())
    new = sorted(n for c, n in b["objs"].values() if n not in names_a)
    print(f"new objects ({len(new)}):")
    for n in new[:40]:
        print(f"  {n}")
    fields = b["fields"]
    for k in a["data"]:
        if k not in b["data"] or a["scene"].get(k) != b["scene"].get(k):
            print(f"{k}: a different object in b")
            continue
        x, y = a["data"][k] or b"", b["data"][k] or b""
        named = []
        chain = b["chains"].get(k) or list(fields)
        for owner, props in ((ow, fields.get(ow, [])) for ow in chain):
            for off, size, c, n, mask in props:
                if off is None or off + 4 > min(len(x), len(y)):
                    continue
                if c == "BoolProperty" and mask:
                    va, vb = struct.unpack_from("<I", x, off)[0] & mask, struct.unpack_from("<I", y, off)[0] & mask
                    if bool(va) != bool(vb):
                        named.append(f"{owner}.{n} {int(bool(va))}->{int(bool(vb))}")
                elif c in ("IntProperty", "FloatProperty", "ObjectProperty", "ByteProperty") and size:
                    if x[off:off + size] != y[off:off + size]:
                        named.append(f"{owner}.{n} (+0x{off:X})")
        print(f"{k} ({' < '.join(chain[:4])}):")
        for line in named[:40]:
            print(f"  {line}")


def cmd_write_test(u, args):
    p = u.p
    s, off = scene(u)
    pc, rot = s.get("Controller"), off["Actor.Rotation"]
    if not pc or rot is None:
        raise SystemExit("no controller or Actor.Rotation")
    print(f"controller {u.full(pc)}; waiting {args.wait} s: put the game in front", flush=True)
    time.sleep(args.wait)
    pitch0 = p.i32(pc + rot)

    def show(tag):
        print(f"{time.strftime('%H:%M:%S')} {tag:<10} controller {rotation_text(p, pc + rot)}", flush=True)

    show("start")
    for tag, deg in (("pitch+", args.pitch), ("pitch-", -args.pitch)):
        value = int(round(deg * 65536 / 360)) & 0xFFFF
        end = time.time() + args.hold
        while time.time() < end:
            p.write(pc + rot, struct.pack("<i", value))
            time.sleep(0.016)
        show(tag)
    p.write(pc + rot, struct.pack("<i", pitch0))
    time.sleep(0.5)
    show("pitch back")
    p.write(pc + rot + 4, struct.pack("<i", p.i32(pc + rot + 4) + int(round(args.yaw * 65536 / 360))))
    time.sleep(args.hold)
    show("yaw")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("exe", help="process name, e.g. BioshockHD.exe")
    ap.add_argument("--refresh", action="store_true", help="search the layout again instead of using the cache")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("find")
    o = sub.add_parser("objects")
    o.add_argument("--class", dest="cls")
    o.add_argument("--name")
    pr = sub.add_parser("props")
    pr.add_argument("cls", metavar="Class")
    sub.add_parser("scene")
    sn = sub.add_parser("snap")
    sn.add_argument("out")
    df = sub.add_parser("diff")
    df.add_argument("a")
    df.add_argument("b")
    wt_ = sub.add_parser("write-test")
    wt_.add_argument("--wait", type=float, default=15)
    wt_.add_argument("--hold", type=float, default=3)
    wt_.add_argument("--pitch", type=float, default=20)
    wt_.add_argument("--yaw", type=float, default=30)
    args = ap.parse_args()
    if args.cmd == "diff":
        return cmd_diff(None, args)
    proc = Process(args.exe, write=args.cmd == "write-test")
    u = UE2(proc, refresh=args.refresh)
    {"find": cmd_find, "objects": cmd_objects, "props": cmd_props, "scene": cmd_scene, "snap": cmd_snap,
     "write-test": cmd_write_test}[args.cmd](u, args)


if __name__ == "__main__":
    main()
