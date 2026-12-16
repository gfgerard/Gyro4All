// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// The x86 build's Unreal code shapes (UpdateRotation, ProcessEvent) on hand-assembled 32-bit code. Its own file because
// hde32.h and hde64.h (profile_tests.cpp's x64 shapes) define the same flag names with different values. Run by
// profile_tests.cpp's main, on both builds.
#include "ue_process_event_match.hpp"
#include "ue_update_rotation_match_x86.hpp"

#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace {

int g_checks = 0, g_failed = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        ++g_checks;                                                                \
        if (!(cond)) {                                                             \
            ++g_failed;                                                            \
            std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
        }                                                                          \
    } while (0)

// Padded with int3 so the decoder never reads past the end.
std::vector<uint8_t> code(std::initializer_list<uint8_t> bytes) {
    std::vector<uint8_t> v(bytes);
    v.resize(v.size() + 32, 0xCC);
    return v;
}

void test_update_rotation_shape_x86() {
    std::puts("update rotation (x86): a function that reads RotationInput first is recognized by its shape");
    using gyro4all::unreal::reads_this_field_first_x86;
    // push ebp; mov ebp, esp; sub esp, 0x40; push esi; mov esi, ecx; movq xmm0, [esi+0x3A8]; mov eax, [esi+0x3B0]: this
    // moved to esi first, then pitch and yaw, then roll.
    const auto copied = code({0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x40, 0x56, 0x8B, 0xF1, 0xF3, 0x0F, 0x7E, 0x86, 0xA8, 0x03, 0x00,
                              0x00, 0x8B, 0x86, 0xB0, 0x03, 0x00, 0x00});
    CHECK(reads_this_field_first_x86(copied.data(), copied.size(), 0x3A8, 12));
    CHECK(!reads_this_field_first_x86(copied.data(), copied.size(), 0x2C0, 12));  // another field
    // movss xmm0, [ecx+0x3A8]; movss xmm1, [ecx+0x3AC]: straight from ecx.
    const auto direct = code({0xF3, 0x0F, 0x10, 0x81, 0xA8, 0x03, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x89, 0xAC, 0x03, 0x00, 0x00});
    CHECK(reads_this_field_first_x86(direct.data(), direct.size(), 0x3A8, 12));
    // mov esi, ecx; mov ecx, [ecx+4]; then reads through esi: the copy still holds this.
    const auto kept = code({0x8B, 0xF1, 0x8B, 0x49, 0x04, 0xF3, 0x0F, 0x10, 0x86, 0xA8, 0x03, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x8E,
                            0xAC, 0x03, 0x00, 0x00});
    CHECK(reads_this_field_first_x86(kept.data(), kept.size(), 0x3A8, 12));
    // One component, then a call (AddYawInput's shape).
    const auto one = code({0x56, 0x8B, 0xF1, 0xF3, 0x0F, 0x10, 0x86, 0xAC, 0x03, 0x00, 0x00, 0xE8, 0, 0, 0, 0, 0xF3, 0x0F, 0x10,
                           0x86, 0xA8, 0x03, 0x00, 0x00});
    CHECK(!reads_this_field_first_x86(one.data(), one.size(), 0x3A8, 12));
    // Stores aren't reads: mov [ecx+0x3A8], eax; mov [ecx+0x3AC], eax.
    const auto store = code({0x89, 0x81, 0xA8, 0x03, 0x00, 0x00, 0x89, 0x81, 0xAC, 0x03, 0x00, 0x00});
    CHECK(!reads_this_field_first_x86(store.data(), store.size(), 0x3A8, 12));
    // mov ecx, [ecx+4] first: the reads are on another object.
    const auto other_object = code({0x8B, 0x49, 0x04, 0xF3, 0x0F, 0x10, 0x81, 0xA8, 0x03, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x89, 0xAC,
                                    0x03, 0x00, 0x00});
    CHECK(!reads_this_field_first_x86(other_object.data(), other_object.size(), 0x3A8, 12));
    // mov esi, ecx; mov esi, [esi+8]: the copy is overwritten too.
    const auto lost = code({0x8B, 0xF1, 0x8B, 0x76, 0x08, 0x8B, 0x49, 0x04, 0xF3, 0x0F, 0x10, 0x86, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                            0x0F, 0x10, 0x8E, 0xAC, 0x03, 0x00, 0x00});
    CHECK(!reads_this_field_first_x86(lost.data(), lost.size(), 0x3A8, 12));
    // Another base register (edx, never this).
    const auto edx = code({0x8B, 0x82, 0xA8, 0x03, 0x00, 0x00, 0x8B, 0x82, 0xAC, 0x03, 0x00, 0x00});
    CHECK(!reads_this_field_first_x86(edx.data(), edx.size(), 0x3A8, 12));
}

void test_process_event_shape_x86() {
    std::puts("profile (x86): ProcessEvent's FunctionFlags tests read the same in 32-bit code");
    using gyro4all::unreal::looks_like_process_event;
    // mov eax, [ebp+8]; test dword [eax+0x58], 0x400; jz; test byte [eax+0x5A], 0x40 (FUNC_HasOutParms's byte).
    const auto shape = code({0x8B, 0x45, 0x08, 0xF7, 0x80, 0x58, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x74, 0x10, 0xF6, 0x80,
                             0x5A, 0x00, 0x00, 0x00, 0x40, 0xC3});
    CHECK(looks_like_process_event(shape.data(), shape.size(), 0x58));
    CHECK(!looks_like_process_event(shape.data(), shape.size(), 0x5C));
}

}  // namespace

// Runs the x86 shape tests; adds their counts to the caller's.
void run_update_rotation_x86_tests(int& checks, int& failed) {
    test_update_rotation_shape_x86();
    test_process_event_shape_x86();
    checks += g_checks;
    failed += g_failed;
}
