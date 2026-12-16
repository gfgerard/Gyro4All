// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The RAGE modules' code search in the game's exe (32-bit and 64-bit alike): code patterns, call targets, and a class's
// vtable through its RTTI. Shared by Max Payne 3 and GTA IV.
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace gyro4all::rage {

// The target of a `call rel32` (or `jmp rel32`) at `call`, else 0.
inline uintptr_t call_target(uintptr_t call) {
    int32_t rel = 0;
    return mem::rd(call + 1, rel) ? call + 5 + rel : 0;
}

// The one match of a code pattern in the exe's code sections, else 0 (logged).
inline uintptr_t find_one(const char* what, const char* pattern) {
    std::vector<uint8_t> code, mask;
    mem::parse_pattern(pattern, code, mask);
    const std::vector<uintptr_t> hits = mem::find_pattern(
        mem::code_sections(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))), code.data(), mask.data(), code.size());
    if (hits.size() != 1) {
        log("rage: %s matched %zu times; not used", what, hits.size());
        return 0;
    }
    return hits.front();
}

// The exe's section of that name (its loaded headers).
inline mem::Range exe_section(const char* name) {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
        if (std::strncmp(reinterpret_cast<const char*>(section->Name), name, IMAGE_SIZEOF_SHORT_NAME) == 0)
            return {base + section->VirtualAddress, base + section->VirtualAddress + section->Misc.VirtualSize};
    return {0, 0};
}

// Every match of `n` exact bytes in the range.
inline std::vector<uintptr_t> find_bytes(const mem::Range& range, const void* bytes, size_t n) {
    if (!range.begin) return {};
    const std::vector<uint8_t> mask(n, 0xFF);
    return mem::find_pattern({range}, static_cast<const uint8_t*>(bytes), mask.data(), n);
}

// A class's vtable through its RTTI (MSVC, 32-bit: absolute addresses): the type descriptor's name, the complete object
// locator (signature and offset 0) that points to it, and the vtable right after the pointer to that locator. 0 unless
// each is unique.
inline uintptr_t find_vtable(const char* mangled) {
    const mem::Range rdata = exe_section(".rdata"), data = exe_section(".data");
    const size_t length = std::strlen(mangled) + 1;  // with its terminating 0: not a longer name's start
    std::vector<uintptr_t> names = find_bytes(data, mangled, length);
    if (names.empty()) names = find_bytes(rdata, mangled, length);
    if (names.size() != 1) return 0;
    const uint32_t descriptor = uint32_t(names.front() - 8);
    uint8_t locator[16] = {};
    std::memcpy(locator + 12, &descriptor, 4);
    std::vector<uint8_t> mask(16, 0xFF);
    std::fill(mask.begin() + 8, mask.begin() + 12, uint8_t(0));  // the constructor displacement: any
    const std::vector<uintptr_t> locators = mem::find_pattern({rdata}, locator, mask.data(), 16);
    if (locators.size() != 1) return 0;
    const uint32_t address = uint32_t(locators.front());
    const std::vector<uintptr_t> slots = find_bytes(rdata, &address, 4);
    return slots.size() == 1 ? slots.front() + 4 : 0;
}

}  // namespace gyro4all::rage
