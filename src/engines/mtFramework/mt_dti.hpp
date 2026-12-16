// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// MT Framework's own reflection (MtDTI), shared by the module's games: an object's vtable slot 4 is getDTI
// (`mov eax, <MtDTI>; ret`), and an MtDTI holds its name at +4 and its parent's MtDTI at +0x10 (Resident Evil 5 and 6).
#include "mem.hpp"

#include <cstdint>
#include <cstring>
#include <string>

namespace gyro4all::mt {

// The MtDTI of an object (vtable slot 4 = `mov eax, imm32; ret`), 0 if not one.
inline uintptr_t dti_of(uintptr_t object) {
    const uintptr_t vtable = mem::rdp(object);
    const uintptr_t get = vtable ? mem::rdp(vtable + 4 * sizeof(void*), 1) : 0;
    uint8_t code[6] = {};
    if (!get || !mem::in_module(get) || !mem::guarded_copy(code, get, sizeof(code))) return 0;
    if (code[0] != 0xB8 || code[5] != 0xC3) return 0;
    uint32_t dti = 0;
    std::memcpy(&dti, code + 1, 4);
    return dti;
}

inline std::string dti_name(uintptr_t dti) {
    const uintptr_t name = dti ? mem::rdp(dti + 4, 1) : 0;
    char text[48] = {};
    if (!name || !mem::guarded_copy(text, name, sizeof(text) - 1)) return {};
    return std::string(text, strnlen(text, sizeof(text) - 1));
}

// The object's class or one of its parents is `wanted`; `leaf` gets the object's own class name.
inline bool is_a(uintptr_t object, const char* wanted, std::string& leaf) {
    uintptr_t dti = dti_of(object);
    leaf = dti_name(dti);
    for (int depth = 0; dti && depth < 16; ++depth) {
        if (dti_name(dti) == wanted) return true;
        dti = mem::rdp(dti + 0x10, 1);
    }
    return false;
}

}  // namespace gyro4all::mt
