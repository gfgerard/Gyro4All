// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "dunia_code.hpp"

#include "mem.hpp"

#include <windows.h>

#include <hde32.h>

#include <algorithm>
#include <vector>

namespace gyro4all::dunia {

namespace {

// The instruction at `at`; false for unreadable or invalid code and for int3 (the padding between functions).
bool decode(uintptr_t at, hde32s& hs, unsigned& length) {
    uint8_t code[16] = {};
    if (!mem::guarded_copy(code, at, sizeof code)) return false;
    length = hde32_disasm(code, &hs);
    return length && !(hs.flags & F_ERROR) && hs.opcode != 0xCC;
}

}  // namespace

int popped_bytes(uintptr_t function) {
    int jumps = 0;
    for (uintptr_t at = function; at < function + 0x4000;) {
        hde32s hs;
        unsigned n = 0;
        if (!decode(at, hs, n)) return -1;
        if (hs.opcode == 0xC3) return 0;
        if (hs.opcode == 0xC2) return hs.imm.imm16;
        if (hs.opcode == 0xE9 && at == function && ++jumps < 3) {  // a jump thunk
            function = at = at + n + hs.imm.imm32;
            continue;
        }
        at += n;
    }
    return -1;
}

uintptr_t virtual_function_at(uintptr_t module, uintptr_t at, int pops) {
    constexpr uintptr_t kLongest = 0x1000;
    uintptr_t function = 0;
    std::vector<uint32_t> words;
    for (const mem::Range& r : mem::readonly_sections(module)) {
        constexpr uintptr_t kChunk = 0x10000;
        for (uintptr_t p = (r.begin + 3) & ~uintptr_t(3); p + 4 <= r.end; p += kChunk) {
            words.resize(std::min(kChunk, r.end - p) / 4);
            if (!mem::guarded_copy(words.data(), p, words.size() * 4)) continue;
            for (const uint32_t w : words)
                if (w <= at && at - w < kLongest && w > function) function = w;
        }
    }
    if (!function) return 0;
    for (uintptr_t p = function; p != at;) {
        hde32s hs;
        unsigned n = 0;
        if (p > at || !decode(p, hs, n)) return 0;
        p += n;
    }
    return popped_bytes(at) == pops ? function : 0;
}

}  // namespace gyro4all::dunia
