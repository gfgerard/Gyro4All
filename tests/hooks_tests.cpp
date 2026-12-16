// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// hooks::add_after_startup on this exe's own import table: next to a loader that takes an import first by looking for the
// system function's address (what Unity Doorstop does with GetProcAddress), and with no such loader. Its own file: it
// patches the test exe's imports, and puts them back. Run by profile_tests.cpp's main.
#include "hooks.hpp"

#include <windows.h>

#include <cstdio>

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

}  // namespace

// Runs the import hook tests; adds their counts to the caller's.
void run_hooks_tests(int& checks, int& failed) {
    test_add_after_startup();
    checks += g_checks;
    failed += g_failed;
}
