// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "crashlog.hpp"

#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <string>

namespace gyro4all::crashlog {

namespace {

constexpr int kMaxLogs = 30;
constexpr int kStackFrames = 10;           // module addresses listed from the stack
constexpr size_t kStackScan = 0x800;       // bytes of stack read for them
constexpr DWORD kHeapCorruption = 0xC0000374;
constexpr DWORD kStackBufferOverrun = 0xC0000409;

const char* name_of(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_IN_PAGE_ERROR: return "in-page error";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer division by zero";
    case kHeapCorruption: return "heap corruption";
    case kStackBufferOverrun: return "stack buffer overrun";
    default: return nullptr;
    }
}

LONG CALLBACK on_exception(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD& r = *info->ExceptionRecord;
    const char* what = name_of(r.ExceptionCode);
    static std::atomic<int> logs{0};
    if (!what || logs.fetch_add(1, std::memory_order_relaxed) >= kMaxLogs) return EXCEPTION_CONTINUE_SEARCH;
    const CONTEXT& c = *info->ContextRecord;
#if defined(_M_IX86)
    const uintptr_t sp = c.Esp;
#else
    const uintptr_t sp = c.Rsp;
#endif
    char access[64] = "";
    if ((r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || r.ExceptionCode == EXCEPTION_IN_PAGE_ERROR) &&
        r.NumberParameters >= 2)
        std::snprintf(access, sizeof access, " (%s 0x%llX)",
                      r.ExceptionInformation[0] == 0 ? "reading" : r.ExceptionInformation[0] == 8 ? "executing" : "writing",
                      (unsigned long long)r.ExceptionInformation[1]);
    // The stack overflow's handler runs on what is left of the stack: no scan there.
    std::string stack;
    if (r.ExceptionCode != EXCEPTION_STACK_OVERFLOW) {
        int frames = 0;
        for (size_t o = 0; o < kStackScan && frames < kStackFrames; o += sizeof(uintptr_t)) {
            uintptr_t v = 0;
            if (!mem::rd(sp + o, v) || !v || !mem::in_module(v)) continue;
            stack += (frames++ ? ", " : " ") + mem::module_offset(v);
        }
    }
    log("crashlog: %s 0x%08lX at %s%s on thread %lu; module addresses on the stack:%s", what, r.ExceptionCode,
        mem::module_offset(reinterpret_cast<uintptr_t>(r.ExceptionAddress)).c_str(), access, GetCurrentThreadId(),
        stack.empty() ? " (none read)" : stack.c_str());
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void start() {
    if (AddVectoredExceptionHandler(1, &on_exception))
        log("crashlog: on (CrashLog=1): exceptions that can end the game are logged when raised");
}

}  // namespace gyro4all::crashlog
