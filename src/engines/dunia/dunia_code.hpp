// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Far Cry 3 (x86): finding a virtual function in the game DLL's code from an address inside it.
#include <cstdint>

namespace gyro4all::dunia {

// The bytes of arguments a __thiscall function pops, from its first return (decoded linearly); -1 if not found.
int popped_bytes(uintptr_t function);

// The virtual function that contains the instruction at `at` and pops `pops` bytes: the nearest address before it that
// the module's read-only data holds (a vtable slot), if its code runs up to `at` without padding in between; 0 if none.
uintptr_t virtual_function_at(uintptr_t module, uintptr_t at, int pops);

}  // namespace gyro4all::dunia
