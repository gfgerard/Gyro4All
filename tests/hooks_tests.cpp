// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// hooks::add_after_startup on this exe's own import table: next to a loader that takes an import first by looking for the
// system function's address (what Unity Doorstop does with GetProcAddress), and with no such loader. Its own file: it
// patches the test exe's imports, and puts them back. Run by profile_tests.cpp's main. Also MinHook on functions with AVX
// instructions in the bytes it decodes (core/hde64_vex.c), and COM slots that something restores (com.hpp).
#include "com.hpp"
#include "hooks.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>

#if defined(_M_X64)
#include <hde64.h>
extern "C" unsigned int gyro_hde64_disasm(const void* code, hde64s* hs);
#endif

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

using GetProcAddress_t = FARPROC(WINAPI*)(HMODULE, LPCSTR);
using GetTickCount_t = DWORD(WINAPI*)();

GetProcAddress_t g_real_get_proc = nullptr;      // the system's, for the stand-in loader (its own import, in a real one)
GetProcAddress_t g_our_get_proc_next = nullptr;  // what our hook calls: the loader's hook
GetTickCount_t g_our_tick_next = nullptr;
int g_loader_calls = 0, g_our_calls = 0;

FARPROC WINAPI loader_get_proc(HMODULE module, LPCSTR name) {
    ++g_loader_calls;
    return g_real_get_proc(module, name);
}

FARPROC WINAPI our_get_proc(HMODULE module, LPCSTR name) {
    ++g_our_calls;
    return g_our_get_proc_next(module, name);
}

DWORD WINAPI our_tick() { return g_our_tick_next() | 1; }

// This exe's import slot that holds `function`, found by address as a loader does. Null if it has none.
void** import_slot(void* function) {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp)
        for (auto* slot = reinterpret_cast<void**>(base + imp->FirstThunk); *slot; ++slot)
            if (*slot == function) return slot;
    return nullptr;
}

void write_slot(void** slot, void* value) {
    DWORD old = 0;
    VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    *slot = value;
    VirtualProtect(slot, sizeof *slot, old, &old);
}

void test_add_after_startup() {
    const HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    void* const real_get_proc = reinterpret_cast<void*>(GetProcAddress(kernel32, "GetProcAddress"));
    void* const real_tick = reinterpret_cast<void*>(GetProcAddress(kernel32, "GetTickCount"));
    g_real_get_proc = reinterpret_cast<GetProcAddress_t>(real_get_proc);
    void** const get_proc_slot = import_slot(real_get_proc);
    void** const tick_slot = import_slot(real_tick);
    CHECK(get_proc_slot && tick_slot);
    if (!get_proc_slot || !tick_slot) return;

    gyro4all::hooks::init(L"");
    gyro4all::hooks::add_after_startup("kernel32.dll", "GetProcAddress", reinterpret_cast<void*>(&our_get_proc),
                                       reinterpret_cast<void**>(&g_our_get_proc_next));
    gyro4all::hooks::add_after_startup("kernel32.dll", "GetTickCount", reinterpret_cast<void*>(&our_tick),
                                       reinterpret_cast<void**>(&g_our_tick_next));
    // Not patched yet: the loader, whose DllMain runs after ours, still finds the system's function and takes the import.
    CHECK(*get_proc_slot == real_get_proc && *tick_slot == real_tick);
    write_slot(get_proc_slot, reinterpret_cast<void*>(&loader_get_proc));

    // The game's first LoadLibrary (through this exe's import, which init hooked): both hooks go in.
    CHECK(LoadLibraryW(L"kernel32.dll") == kernel32);
    CHECK(*get_proc_slot == reinterpret_cast<void*>(&our_get_proc));
    CHECK(g_our_get_proc_next == &loader_get_proc);  // ours in front of the loader's, which still runs
    g_loader_calls = g_our_calls = 0;
    CHECK(reinterpret_cast<void*>(GetProcAddress(kernel32, "GetTickCount")) == real_tick);
    CHECK(g_our_calls == 1 && g_loader_calls == 1);
    // No other hook on the import: as hooks::add, only later.
    CHECK(*tick_slot == reinterpret_cast<void*>(&our_tick));
    CHECK(reinterpret_cast<void*>(g_our_tick_next) == real_tick);
    CHECK(GetTickCount() & 1);

    write_slot(get_proc_slot, real_get_proc);
    write_slot(tick_slot, real_tick);
}

#if defined(_M_X64)
unsigned vex_length(std::initializer_list<unsigned char> bytes) {
    unsigned char code[16] = {};
    std::memcpy(code, bytes.begin(), bytes.size());
    hde64s hs;
    const unsigned len = gyro_hde64_disasm(code, &hs);
    return hs.flags & F_ERROR ? 0 : len;
}

using Stub = int (*)(int);
Stub g_stub_next = nullptr;
int stub_hook(int x) { return g_stub_next(x) + 1000; }

void test_vex_functions() {
    CHECK(vex_length({0xC5, 0xFA, 0x11, 0x58, 0x20}) == 5);                                // vmovss [rax+20h], xmm3
    CHECK(vex_length({0xC5, 0xF8, 0x29, 0x70, 0xB8}) == 5);                                // vmovaps [rax-48h], xmm6
    CHECK(vex_length({0xC5, 0x78, 0x29, 0xB0, 0x38, 0xFF, 0xFF, 0xFF}) == 8);              // vmovaps [rax-0C8h], xmm14
    CHECK(vex_length({0xC5, 0xFA, 0x10, 0x05, 1, 2, 3, 4}) == 8);                          // vmovss xmm0, [rip+..]
    CHECK(vex_length({0xC5, 0xFA, 0x11, 0x44, 0x24, 0x20}) == 6);                          // vmovss [rsp+20h], xmm0
    CHECK(vex_length({0xC5, 0xFA, 0x58, 0xB4, 0x1F, 0x94, 0, 0, 0}) == 9);                 // vaddss xmm6, xmm0, [rdi+rbx+94h]
    CHECK(vex_length({0xC5, 0xFA, 0xC2, 0xC1, 0x02}) == 5);                                // vcmpless xmm0, xmm0, xmm1
    CHECK(vex_length({0xC4, 0xE3, 0x69, 0x4A, 0xD9, 0x00}) == 6);                          // vblendvps xmm3, xmm2, xmm1, xmm0
    CHECK(vex_length({0xC4, 0xE2, 0x61, 0xB9, 0xCB}) == 5);                                // vfmadd231ss xmm1, xmm3, xmm3
    CHECK(vex_length({0xC5, 0xF8, 0x77}) == 3);                                            // vzeroupper
    CHECK(vex_length({0x48, 0x89, 0x58, 0x10}) == 4);                                      // not VEX: hde64's
    if (!IsProcessorFeaturePresent(PF_AVX_INSTRUCTIONS_AVAILABLE)) return;
    static const unsigned char after[] = {// VEX right after the bytes moved (Halo: Campaign Evolved's player-control update)
                                          0x48, 0x8B, 0xC4,              // mov rax, rsp
                                          0x48, 0x89, 0x48, 0x10,        // mov [rax+10h], rcx
                                          0xC5, 0xFA, 0x11, 0x58, 0x20,  // vmovss [rax+20h], xmm3
                                          0x8B, 0x40, 0x10, 0xC3};       // mov eax, [rax+10h]; ret
    static const unsigned char moved[] = {// a rip-relative VEX instruction among the bytes moved
                                          0xC5, 0xFA, 0x10, 0x05, 5, 0, 0, 0,  // vmovss xmm0, [rip+5] (the 41)
                                          0xC5, 0xF9, 0x7E, 0xC0, 0xC3,        // vmovd eax, xmm0; ret
                                          41, 0, 0, 0};
    auto* code = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    CHECK(code != nullptr);
    if (!code) return;
    std::memset(code, 0xCC, 0x1000);
    std::memcpy(code + 0x100, after, sizeof after);
    std::memcpy(code + 0x200, moved, sizeof moved);
    const Stub first = reinterpret_cast<Stub>(code + 0x100), second = reinterpret_cast<Stub>(code + 0x200);
    CHECK(first(7) == 7);
    const bool hooked = gyro4all::hooks::hook_function(code + 0x100, reinterpret_cast<void*>(&stub_hook), reinterpret_cast<void**>(&g_stub_next));
    CHECK(hooked);
    if (hooked) CHECK(first(7) == 1007);
    CHECK(second(0) == 41);
    const bool relocated = gyro4all::hooks::hook_function(code + 0x200, reinterpret_cast<void*>(&stub_hook), reinterpret_cast<void**>(&g_stub_next));
    CHECK(relocated);
    if (relocated) CHECK(second(0) == 1041);
}
#endif

// A vtable slot we patched: put back only when it holds the original again, never over another hooker's function.
void test_repatch_restored_slot() {
    static int original = 0, ours = 0, other = 0;
    static void* vtable[2] = {&other, &original};
    void* saved = nullptr;
    CHECK(!gyro4all::com::repatch_restored_slot(&vtable[1], &ours) && vtable[1] == &original);  // never patched
    CHECK(gyro4all::com::patch_slot(vtable, 1, &ours, &saved) && vtable[1] == &ours && saved == &original);
    CHECK(!gyro4all::com::repatch_restored_slot(&vtable[1], &ours));  // still ours
    vtable[1] = &original;
    CHECK(gyro4all::com::patch_slot(vtable, 1, &ours, &saved) && vtable[1] == &original);  // patch_slot patches once
    CHECK(gyro4all::com::repatch_restored_slot(&vtable[1], &ours) && vtable[1] == &ours);
    vtable[1] = &other;
    CHECK(!gyro4all::com::repatch_restored_slot(&vtable[1], &ours) && vtable[1] == &other);
}

}  // namespace

// Runs the import hook tests; adds their counts to the caller's.
void run_hooks_tests(int& checks, int& failed) {
    test_add_after_startup();
    test_repatch_restored_slot();
#if defined(_M_X64)
    test_vex_functions();
#endif
    checks += g_checks;
    failed += g_failed;
}
