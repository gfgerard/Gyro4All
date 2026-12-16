// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// MSVC RTTI in the game's exe: a class's vtable from its decorated name, an object's class name, and vtable slot
// patches. For engine modules whose games keep RTTI (Dawn, Foundation). DllMain or game thread; reads the exe image
// directly (it is mapped), objects through guarded reads.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace gyro4all::rtti {

struct Image {
    uintptr_t base = 0;
    std::vector<std::pair<uintptr_t, uintptr_t>> data;  // non-code sections [begin, end)
};

Image exe_image();
// A loaded DLL's, for games whose code is in DLLs; `module` is its HMODULE. x86 only (x64 type addresses are the exe's).
Image module_image(const void* module);

// The vtable of the class with this RTTI name, e.g. ".?AVZFoo@@", for its subobject at `offset` (the complete object
// locator's; 0 = the primary vtable); 0 if the exe has none.
uintptr_t vtable(const Image& im, const char* rtti_name, uint32_t offset);
inline uintptr_t primary_vtable(const Image& im, const char* rtti_name) { return vtable(im, rtti_name, 0); }

// The RTTI name of an object's class (from its vtable's complete object locator), for the log; "?" if unreadable.
std::string class_name(uintptr_t obj);

// Points slot `slot` of the vtable at `hook` and returns the function it held; nullptr (nothing changed) when the slot
// can't be read or doesn't point into a loaded module.
void* patch_slot(uintptr_t vtable, int slot, void* hook);

}  // namespace gyro4all::rtti
