// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The x86 build's APlayerController::UpdateRotation shape (ue_update_rotation_match.hpp has the x64 one): the same rule,
// two reads of RotationInput before any call, jump or return, on 32-bit code. `this` comes in ecx (__thiscall), and 32-bit
// MSVC code often moves it to a callee-saved register first (mov esi, ecx), so every register that holds a copy of it
// counts. No game memory access, unit-tested (tests/update_rotation_x86_tests.cpp).
#include <hde32.h>

#include <cstddef>
#include <cstdint>

namespace gyro4all::unreal {

// code: the start of a function (x86, this in ecx). True when it reads at two or more different addresses in
// [offset, offset + size) of this (ecx, or a register it was copied to) within its first instructions, before any call,
// jump or return and while some register still holds this.
inline bool reads_this_field_first_x86(const uint8_t* code, size_t n, int32_t offset, int32_t size, int max_instructions = 48) {
    constexpr int kEsp = 4;
    unsigned holds_this = 1u << 1;  // a bit per register (eax 0 .. edi 7): ecx
    size_t at = 0;
    int32_t first = -1;  // the first address read in the field
    for (int i = 0; i < max_instructions && at + 16 <= n && holds_this; ++i) {
        hde32s hs{};
        const unsigned len = hde32_disasm(code + at, &hs);
        if (!len || (hs.flags & F_ERROR)) return false;
        at += len;
        const uint8_t op = hs.opcode, op2 = hs.opcode2;
        const bool modrm = (hs.flags & F_MODRM) != 0;
        const unsigned reg = 1u << hs.modrm_reg, rm = 1u << hs.modrm_rm;
        // Control flow ends the search: the copy comes first in UpdateRotation.
        if (op == 0xC3 || op == 0xC2 || op == 0xCC || op == 0xE8 || op == 0xE9 || op == 0xEB || (op >= 0x70 && op <= 0x7F))
            return false;
        if (op == 0x0F && op2 >= 0x80 && op2 <= 0x8F) return false;
        if (op == 0xFF && modrm && hs.modrm_reg >= 2 && hs.modrm_reg <= 5) return false;
        // A memory operand at [this + disp32] (no SIB).
        if (modrm && hs.modrm_mod == 2 && hs.modrm_rm != kEsp && (holds_this & rm)) {
            const int32_t disp = int32_t(hs.disp.disp32);
            const bool store = op == 0x88 || op == 0x89 || op == 0xC6 || op == 0xC7 ||
                               (op == 0x0F && (op2 == 0x11 || op2 == 0x13 || op2 == 0x17 || op2 == 0x29 ||
                                               op2 == 0x2B || op2 == 0x7F || op2 == 0xD6 || op2 == 0xE7));
            if (!store && disp >= offset && disp < offset + size) {
                if (first >= 0 && disp != first) return true;
                first = disp;
            }
        }
        // Copies of this (mov r32, r32 both ways) and the registers that stop holding it.
        if (modrm && hs.modrm_mod == 3 && (op == 0x8B || op == 0x89)) {
            const unsigned to = op == 0x8B ? reg : rm, from = op == 0x8B ? rm : reg;
            holds_this = (holds_this & from) ? holds_this | to : holds_this & ~to;
            continue;
        }
        if (op >= 0xB8 && op <= 0xBF) holds_this &= ~(1u << (op - 0xB8));  // mov r32, imm
        if (op >= 0x58 && op <= 0x5F) holds_this &= ~(1u << (op - 0x58));  // pop r32
        if (modrm && (op == 0x8B || op == 0x8D || op == 0x03 || op == 0x2B || op == 0x33 || op == 0x0B || op == 0x23))
            holds_this &= ~reg;
        if (modrm && hs.modrm_mod == 3 && (op == 0x31 || op == 0x87 || op == 0x01 || op == 0x29 || op == 0x09 || op == 0x21))
            holds_this &= ~rm;
    }
    return false;
}

}  // namespace gyro4all::unreal
