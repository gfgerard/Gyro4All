// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

/* MinHook's x64 instruction decoder (hde64) doesn't know VEX instructions (AVX, BMI), so MinHook refuses a function with one
 * in its first bytes, even right after the bytes it moves. MinHook's trampoline.c is built with
 * hde64_disasm=gyro_hde64_disasm (src/CMakeLists.txt): VEX instructions are decoded here, the rest by hde64. */
#include "hde64.h"

#include <string.h>

unsigned int gyro_hde64_disasm(const void* code, hde64s* hs) {
    const uint8_t* const start = (const uint8_t*)code;
    const uint8_t* p = start;
    uint8_t map, op;
    if (*p != 0xC4 && *p != 0xC5) return hde64_disasm(code, hs);
    memset(hs, 0, sizeof *hs);
    hs->opcode = *p; /* the prefix: none of the calls, jumps and returns MinHook looks for */
    map = *p == 0xC5 ? 1 : p[1] & 0x1F;
    p += *p == 0xC5 ? 2 : 3;
    op = *p++;
    if (map < 1 || map > 3) {
        hs->flags = F_ERROR | F_ERROR_OPCODE;
        hs->len = 1;
        return hs->len;
    }
    if (map != 1 || op != 0x77) { /* 0F 77: vzeroupper, vzeroall */
        unsigned disp = 0;
        hs->flags |= F_MODRM;
        hs->modrm = *p++;
        hs->modrm_mod = hs->modrm >> 6;
        hs->modrm_reg = (hs->modrm >> 3) & 7;
        hs->modrm_rm = hs->modrm & 7;
        if (hs->modrm_mod == 1) disp = 1;
        if (hs->modrm_mod == 2 || (hs->modrm_mod == 0 && hs->modrm_rm == 5)) disp = 4;
        if (hs->modrm_mod != 3 && hs->modrm_rm == 4) {
            hs->flags |= F_SIB;
            hs->sib = *p++;
            hs->sib_scale = hs->sib >> 6;
            hs->sib_index = (hs->sib >> 3) & 7;
            hs->sib_base = hs->sib & 7;
            if (hs->modrm_mod == 0 && hs->sib_base == 5) disp = 4;
        }
        if (disp) {
            hs->flags |= disp == 1 ? F_DISP8 : F_DISP32;
            memcpy(&hs->disp, p, disp);
            p += disp;
        }
        if (map == 3 || (map == 1 && ((op >= 0x70 && op <= 0x73) || op == 0xC2 || (op >= 0xC4 && op <= 0xC6)))) {
            hs->flags |= F_IMM8;
            hs->imm.imm8 = *p++;
        }
    }
    hs->len = (uint8_t)(p - start);
    return hs->len;
}
