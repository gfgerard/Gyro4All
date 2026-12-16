// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// The system-DLL proxy's forwarding (src/core/proxy.cpp), on a DLL built from proxy.cpp and proxy.def alone (no
// Gyro4All start-up): each export must return what the system DLL's own function returns, and on x86 leave the
// caller's stack where the real function would (__stdcall: the callee pops its arguments, a different count per
// function). Built and run by tools/test-gyro4all.sh for x64 and x86. Never shipped.
#include <windows.h>
#include <mmsystem.h>

#include <cstdint>
#include <cstdio>

namespace {

int g_failed = 0, g_checks = 0;

void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAILED: %s\n", what);
    }
}

#if defined(_M_IX86)
// Calls fn(args[0..n-1]) as __stdcall; false when esp didn't come back where it was before the arguments were pushed.
bool call_stdcall(void* fn, const uintptr_t* args, int n, uintptr_t& result) {
    uintptr_t r = 0, before = 0, after = 0;
    __asm {
        mov before, esp
        mov ecx, n
        mov edx, args
    push_next:
        test ecx, ecx
        jz call_it
        dec ecx
        push dword ptr [edx + ecx * 4]
        jmp push_next
    call_it:
        call fn
        mov r, eax
        mov after, esp
        mov esp, before
    }
    result = r;
    return before == after;
}
#else
// x64: the callee never pops arguments; up to 4 go in registers, which a generic 4-argument call covers.
bool call_stdcall(void* fn, const uintptr_t* args, int n, uintptr_t& result) {
    using Fn = uintptr_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
    uintptr_t a[4] = {};
    for (int i = 0; i < n && i < 4; ++i) a[i] = args[i];
    result = reinterpret_cast<Fn>(fn)(a[0], a[1], a[2], a[3]);
    return true;
}
#endif

// The same call through the proxy and through the system DLL: same result, and the proxy keeps the stack balanced.
void compare(HMODULE proxy, HMODULE real, const char* name, const uintptr_t* args, int n) {
    void* p = reinterpret_cast<void*>(GetProcAddress(proxy, name));
    void* r = reinterpret_cast<void*>(GetProcAddress(real, name));
    char what[160];
    std::snprintf(what, sizeof what, "%s: exported by the proxy and the system DLL", name);
    check(p && r, what);
    if (!p || !r) return;
    uintptr_t via_proxy = 0, direct = 0;
    std::snprintf(what, sizeof what, "%s(%d arguments): stack balanced through the proxy", name, n);
    check(call_stdcall(p, args, n, via_proxy), what);
    call_stdcall(r, args, n, direct);
    std::snprintf(what, sizeof what, "%s: proxy returned %llu, system DLL %llu", name, (unsigned long long)via_proxy,
                  (unsigned long long)direct);
    check(via_proxy == direct, what);
}

}  // namespace

int main() {
    // The test DLL as winmm.dll, and its copy as version.dll (the proxy under its other name).
    wchar_t dll[MAX_PATH];
    lstrcpynW(dll, L"" PROXY_TEST_DIR L"\\winmm.dll", MAX_PATH);
    HMODULE proxy = LoadLibraryW(dll);
    lstrcpynW(dll, L"" PROXY_TEST_DIR L"\\version.dll", MAX_PATH);
    HMODULE proxy_version = LoadLibraryW(dll);
    wchar_t path[MAX_PATH];
    const UINT n = GetSystemDirectoryW(path, MAX_PATH);  // SysWOW64 for the x86 build
    lstrcpynW(path + n, L"\\winmm.dll", MAX_PATH - int(n));
    HMODULE winmm = LoadLibraryW(path);
    lstrcpynW(path + n, L"\\version.dll", MAX_PATH - int(n));
    HMODULE version = LoadLibraryW(path);
    check(proxy && proxy_version && winmm && version, "the proxy test DLLs and the system DLLs load");
    if (!proxy || !proxy_version || !winmm || !version) return 1;
    check(proxy != winmm && proxy_version != version, "the proxies are not the system DLLs");

    // winmm.dll functions with 0, 1, 2 and 3 arguments.
    compare(proxy, winmm, "waveOutGetNumDevs", nullptr, 0);
    const uintptr_t period[] = {1};
    compare(proxy, winmm, "timeEndPeriod", period, 1);  // no timer period set: both fail the same way
    const uintptr_t fourcc[] = {reinterpret_cast<uintptr_t>(L"WAVE"), 0};
    compare(proxy, winmm, "mmioStringToFOURCCW", fourcc, 2);
    TIMECAPS caps{};
    const uintptr_t devcaps[] = {reinterpret_cast<uintptr_t>(&caps), sizeof caps};
    compare(proxy, winmm, "timeGetDevCaps", devcaps, 2);
    char text[64];
    const uintptr_t error_text[] = {MMSYSERR_NODRIVER, reinterpret_cast<uintptr_t>(text), sizeof text};
    compare(proxy, winmm, "waveOutGetErrorTextA", error_text, 3);

    // version.dll functions (the proxy forwards those to winmm.dll's system copy under the winmm name, which lacks
    // them): exported, and the call returns without touching the stack's balance.
    void* size_w = reinterpret_cast<void*>(GetProcAddress(proxy, "GetFileVersionInfoSizeW"));
    check(size_w != nullptr, "GetFileVersionInfoSizeW: exported by the proxy");
    if (size_w) {
        DWORD handle = 0;
        const uintptr_t args[] = {reinterpret_cast<uintptr_t>(path), reinterpret_cast<uintptr_t>(&handle)};
        uintptr_t result = 0;
        SetLastError(0);
        const bool balanced = call_stdcall(size_w, args, 2, result);
#if defined(_M_X64)
        check(balanced, "GetFileVersionInfoSizeW (missing in winmm.dll): stack balanced");
#else
        // x86: an export the system DLL lacks can't know its argument count; it returns without popping any
        // (proxy.cpp, missing_export). Nobody imports a version.dll function from winmm.dll.
        check(!balanced, "GetFileVersionInfoSizeW (missing in winmm.dll): returns without popping its arguments");
#endif
        check(result == 0 && GetLastError() == ERROR_PROC_NOT_FOUND,
              "GetFileVersionInfoSizeW (missing in winmm.dll): 0 and ERROR_PROC_NOT_FOUND");
    }

    // Under the name version.dll: version.dll functions with 2 to 4 arguments, on version.dll's own file.
    DWORD handle = 0;
    const uintptr_t size_args[] = {reinterpret_cast<uintptr_t>(path), reinterpret_cast<uintptr_t>(&handle)};
    compare(proxy_version, version, "GetFileVersionInfoSizeW", size_args, 2);
    static BYTE info[64 * 1024];
    const uintptr_t info_args[] = {reinterpret_cast<uintptr_t>(path), 0, sizeof info, reinterpret_cast<uintptr_t>(info)};
    compare(proxy_version, version, "GetFileVersionInfoW", info_args, 4);
    void* block = nullptr;
    UINT block_size = 0;
    const uintptr_t query_args[] = {reinterpret_cast<uintptr_t>(info), reinterpret_cast<uintptr_t>(L"\\"),
                                    reinterpret_cast<uintptr_t>(&block), reinterpret_cast<uintptr_t>(&block_size)};
    compare(proxy_version, version, "VerQueryValueW", query_args, 4);
    wchar_t language[64];
    const uintptr_t language_args[] = {0x409, reinterpret_cast<uintptr_t>(language), 64};
    compare(proxy_version, version, "VerLanguageNameW", language_args, 3);

    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
