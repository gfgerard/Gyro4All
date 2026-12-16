// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Guarded access to the game's memory, for engine modules that read engine data structures at runtime: a bad
// pointer returns false (or 0) instead of crashing the game. Plus the game modules' writable sections, where
// engine globals live.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct _EXCEPTION_POINTERS;

namespace gyro4all::mem {

// __except filter for engine memory reads: handles access violations (and restores a hit PAGE_GUARD), lets
// anything else crash normally. Use as __except (mem::guard_filter(GetExceptionInformation())).
int guard_filter(const _EXCEPTION_POINTERS* info);
bool guarded_copy(void* dst, uintptr_t src, size_t n);
bool guarded_store(uintptr_t dst, const void* src, size_t n);

// The end of user-mode addresses: x64's 128 TB; x86 under WOW64, 4 GB for a large-address-aware exe (2 GB otherwise).
#if defined(_M_X64)
inline constexpr uintptr_t kUserEnd = 0x7FFFFFFF0000ull;
#else
inline constexpr uintptr_t kUserEnd = 0xFFFF0000u;
#endif

// A user-mode, aligned address (not a proof it is mapped: reads still go through guarded_copy). Default alignment: a
// pointer's (8 on x64, 4 on x86).
inline bool plausible(uintptr_t p, uintptr_t align = alignof(void*)) {
    return p >= 0x10000 && p < kUserEnd && (p & (align - 1)) == 0;
}

template <class T>
bool rd(uintptr_t address, T& out) {
    return guarded_copy(&out, address, sizeof(T));
}

// A pointer read from address, 0 if unreadable or implausible.
inline uintptr_t rdp(uintptr_t address, uintptr_t align = alignof(void*)) {
    uintptr_t p = 0;
    return rd(address, p) && plausible(p, align) ? p : 0;
}

struct Range {
    uintptr_t begin, end;
};

// Writable sections of every game module (hooks::game_modules: the exe plus a modular build's own DLLs).
// Protected exes may merge data into writable+executable sections; those are only included with include_exec
// (slower to scan: they can be hundreds of MB).
std::vector<Range> writable_sections(bool include_exec = false);
// A module's executable sections (skip_writable: not the writable+executable ones), from its loaded headers.
std::vector<Range> code_sections(uintptr_t module, bool skip_writable = false);
// A module's read-only data sections (neither writable nor executable: vtables, constants), from its loaded headers.
std::vector<Range> readonly_sections(uintptr_t module);
// "48 8B ?? ..." as bytes and a mask (0x00 = any byte).
void parse_pattern(const char* text, std::vector<uint8_t>& bytes, std::vector<uint8_t>& mask);
// Every address in `sections` where bytes match under mask (mask[0] must be 0xFF), in order; each once. Guarded reads,
// 1 MB at a time, the first byte found with memchr.
std::vector<uintptr_t> find_pattern(const std::vector<Range>& sections, const uint8_t* bytes, const uint8_t* mask, size_t n);
bool in_module(uintptr_t address);        // address lies in a loaded module (e.g. a vtable)
std::string module_offset(uintptr_t address);  // "Game.exe+0x1234", or "heap 0x..." outside modules

}  // namespace gyro4all::mem
