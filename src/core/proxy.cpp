// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// System DLL proxy. Gyro4All ships as winmm.dll (imported by more games than version.dll), but some
// games or tools load the system winmm.dll first (RivaTuner's hooks in Gears of War: E-Day), or another
// mod already owns that name, so the same DLL also exports all of version.dll and can be renamed to
// version.dll. Every export forwards to the system copy of this DLL's own file name (System32; SysWOW64 for the
// x86 build, through WOW64's redirection of GetSystemDirectoryW); an export the real DLL doesn't have fails with
// ERROR_PROC_NOT_FOUND (nobody imports it under that name anyway).
// x64: all version.dll and winmm.dll functions take at most 8 integer/pointer arguments (no floats), so one
// generic forwarder signature covers them (extra slots read harmlessly from the caller's frame).
// x86: a function signature can't be generic there (__stdcall: the callee pops its own arguments, a different count
// per function), so each export is a naked thunk that jumps to the real function with the caller's stack untouched.
#include <windows.h>

// Every forwarded export, for both builds and for proxy.def.
#define GYRO4ALL_EXPORTS(X) \
    /* version.dll */ \
    X(GetFileVersionInfoA) \
    X(GetFileVersionInfoByHandle) \
    X(GetFileVersionInfoExA) \
    X(GetFileVersionInfoExW) \
    X(GetFileVersionInfoSizeA) \
    X(GetFileVersionInfoSizeExA) \
    X(GetFileVersionInfoSizeExW) \
    X(GetFileVersionInfoSizeW) \
    X(GetFileVersionInfoW) \
    X(VerFindFileA) \
    X(VerFindFileW) \
    X(VerInstallFileA) \
    X(VerInstallFileW) \
    X(VerLanguageNameA) \
    X(VerLanguageNameW) \
    X(VerQueryValueA) \
    X(VerQueryValueW) \
    /* winmm.dll */ \
    X(CloseDriver) \
    X(DefDriverProc) \
    X(DriverCallback) \
    X(DrvGetModuleHandle) \
    X(GetDriverModuleHandle) \
    X(OpenDriver) \
    X(PlaySound) \
    X(PlaySoundA) \
    X(PlaySoundW) \
    X(SendDriverMessage) \
    X(WOWAppExit) \
    X(auxGetDevCapsA) \
    X(auxGetDevCapsW) \
    X(auxGetNumDevs) \
    X(auxGetVolume) \
    X(auxOutMessage) \
    X(auxSetVolume) \
    X(joyConfigChanged) \
    X(joyGetDevCapsA) \
    X(joyGetDevCapsW) \
    X(joyGetNumDevs) \
    X(joyGetPos) \
    X(joyGetPosEx) \
    X(joyGetThreshold) \
    X(joyReleaseCapture) \
    X(joySetCapture) \
    X(joySetThreshold) \
    X(mciDriverNotify) \
    X(mciDriverYield) \
    X(mciExecute) \
    X(mciFreeCommandResource) \
    X(mciGetCreatorTask) \
    X(mciGetDeviceIDA) \
    X(mciGetDeviceIDFromElementIDA) \
    X(mciGetDeviceIDFromElementIDW) \
    X(mciGetDeviceIDW) \
    X(mciGetDriverData) \
    X(mciGetErrorStringA) \
    X(mciGetErrorStringW) \
    X(mciGetYieldProc) \
    X(mciLoadCommandResource) \
    X(mciSendCommandA) \
    X(mciSendCommandW) \
    X(mciSendStringA) \
    X(mciSendStringW) \
    X(mciSetDriverData) \
    X(mciSetYieldProc) \
    X(midiConnect) \
    X(midiDisconnect) \
    X(midiInAddBuffer) \
    X(midiInClose) \
    X(midiInGetDevCapsA) \
    X(midiInGetDevCapsW) \
    X(midiInGetErrorTextA) \
    X(midiInGetErrorTextW) \
    X(midiInGetID) \
    X(midiInGetNumDevs) \
    X(midiInMessage) \
    X(midiInOpen) \
    X(midiInPrepareHeader) \
    X(midiInReset) \
    X(midiInStart) \
    X(midiInStop) \
    X(midiInUnprepareHeader) \
    X(midiOutCacheDrumPatches) \
    X(midiOutCachePatches) \
    X(midiOutClose) \
    X(midiOutGetDevCapsA) \
    X(midiOutGetDevCapsW) \
    X(midiOutGetErrorTextA) \
    X(midiOutGetErrorTextW) \
    X(midiOutGetID) \
    X(midiOutGetNumDevs) \
    X(midiOutGetVolume) \
    X(midiOutLongMsg) \
    X(midiOutMessage) \
    X(midiOutOpen) \
    X(midiOutPrepareHeader) \
    X(midiOutReset) \
    X(midiOutSetVolume) \
    X(midiOutShortMsg) \
    X(midiOutUnprepareHeader) \
    X(midiStreamClose) \
    X(midiStreamOpen) \
    X(midiStreamOut) \
    X(midiStreamPause) \
    X(midiStreamPosition) \
    X(midiStreamProperty) \
    X(midiStreamRestart) \
    X(midiStreamStop) \
    X(mixerClose) \
    X(mixerGetControlDetailsA) \
    X(mixerGetControlDetailsW) \
    X(mixerGetDevCapsA) \
    X(mixerGetDevCapsW) \
    X(mixerGetID) \
    X(mixerGetLineControlsA) \
    X(mixerGetLineControlsW) \
    X(mixerGetLineInfoA) \
    X(mixerGetLineInfoW) \
    X(mixerGetNumDevs) \
    X(mixerMessage) \
    X(mixerOpen) \
    X(mixerSetControlDetails) \
    X(mmDrvInstall) \
    X(mmGetCurrentTask) \
    X(mmTaskBlock) \
    X(mmTaskCreate) \
    X(mmTaskSignal) \
    X(mmTaskYield) \
    X(mmioAdvance) \
    X(mmioAscend) \
    X(mmioClose) \
    X(mmioCreateChunk) \
    X(mmioDescend) \
    X(mmioFlush) \
    X(mmioGetInfo) \
    X(mmioInstallIOProcA) \
    X(mmioInstallIOProcW) \
    X(mmioOpenA) \
    X(mmioOpenW) \
    X(mmioRead) \
    X(mmioRenameA) \
    X(mmioRenameW) \
    X(mmioSeek) \
    X(mmioSendMessage) \
    X(mmioSetBuffer) \
    X(mmioSetInfo) \
    X(mmioStringToFOURCCA) \
    X(mmioStringToFOURCCW) \
    X(mmioWrite) \
    X(mmsystemGetVersion) \
    X(sndPlaySoundA) \
    X(sndPlaySoundW) \
    X(timeBeginPeriod) \
    X(timeEndPeriod) \
    X(timeGetDevCaps) \
    X(timeGetSystemTime) \
    X(timeGetTime) \
    X(timeKillEvent) \
    X(timeSetEvent) \
    X(waveInAddBuffer) \
    X(waveInClose) \
    X(waveInGetDevCapsA) \
    X(waveInGetDevCapsW) \
    X(waveInGetErrorTextA) \
    X(waveInGetErrorTextW) \
    X(waveInGetID) \
    X(waveInGetNumDevs) \
    X(waveInGetPosition) \
    X(waveInMessage) \
    X(waveInOpen) \
    X(waveInPrepareHeader) \
    X(waveInReset) \
    X(waveInStart) \
    X(waveInStop) \
    X(waveInUnprepareHeader) \
    X(waveOutBreakLoop) \
    X(waveOutClose) \
    X(waveOutGetDevCapsA) \
    X(waveOutGetDevCapsW) \
    X(waveOutGetErrorTextA) \
    X(waveOutGetErrorTextW) \
    X(waveOutGetID) \
    X(waveOutGetNumDevs) \
    X(waveOutGetPitch) \
    X(waveOutGetPlaybackRate) \
    X(waveOutGetPosition) \
    X(waveOutGetVolume) \
    X(waveOutMessage) \
    X(waveOutOpen) \
    X(waveOutPause) \
    X(waveOutPrepareHeader) \
    X(waveOutReset) \
    X(waveOutRestart) \
    X(waveOutSetPitch) \
    X(waveOutSetPlaybackRate) \
    X(waveOutSetVolume) \
    X(waveOutUnprepareHeader) \
    X(waveOutWrite)

namespace {

using Fn = INT_PTR(WINAPI*)(INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR);

HMODULE real_module() {
    static HMODULE module = [] {
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&real_module), &self);
        wchar_t own[MAX_PATH];
        GetModuleFileNameW(self, own, MAX_PATH);
        const wchar_t* name = own;
        for (const wchar_t* c = own; *c; ++c)
            if (*c == L'\\' || *c == L'/') name = c + 1;
        wchar_t path[MAX_PATH];
        const UINT n = GetSystemDirectoryW(path, MAX_PATH);
        path[n] = L'\\';
        lstrcpynW(path + n + 1, name, MAX_PATH - int(n) - 1);
        return LoadLibraryW(path);  // full path: the system copy, not this proxy
    }();
    return module;
}

Fn resolve(const char* name) { return reinterpret_cast<Fn>(GetProcAddress(real_module(), name)); }

}  // namespace

#if defined(_M_X64)

#define GYRO4ALL_FORWARD(name)                                                                          \
    extern "C" INT_PTR WINAPI proxy_##name(INT_PTR a, INT_PTR b, INT_PTR c, INT_PTR d, INT_PTR e, INT_PTR f, \
                                           INT_PTR g, INT_PTR h) {                                        \
        static const Fn real = resolve(#name);                                                            \
        if (!real) {                                                                                      \
            SetLastError(ERROR_PROC_NOT_FOUND);                                                           \
            return 0;                                                                                     \
        }                                                                                                 \
        return real(a, b, c, d, e, f, g, h);                                                              \
    }
GYRO4ALL_EXPORTS(GYRO4ALL_FORWARD)

#elif defined(_M_IX86)

namespace {

#define GYRO4ALL_INDEX(name) kIndex_##name,
enum : int { GYRO4ALL_EXPORTS(GYRO4ALL_INDEX) kExportCount };
#define GYRO4ALL_NAME(name) #name,
const char* const kExportNames[] = {GYRO4ALL_EXPORTS(GYRO4ALL_NAME)};

void* g_real[kExportCount];  // resolved on first call; an aligned 32-bit store, so racing first calls are harmless

// Only reached for an export the real DLL lacks (a winmm function in a proxy named version.dll, or the reverse), which
// nobody imports under that name: its argument count is unknown here, so it returns without popping any.
void __cdecl set_not_found() { SetLastError(ERROR_PROC_NOT_FOUND); }

__declspec(naked) void missing_export() {
    __asm {
        call set_not_found
        xor eax, eax
        ret
    }
}

void* __cdecl resolve_index(int index) {
    void* real = reinterpret_cast<void*>(resolve(kExportNames[index]));
    if (!real) real = reinterpret_cast<void*>(&missing_export);
    g_real[index] = real;
    return real;
}

// eax = the export's index. Only eax, ecx and edx change before the jump: all three are scratch in every calling
// convention these exports use, and the stack is the caller's, as if it had called the real function itself.
__declspec(naked) void forward_index() {
    __asm {
        mov ecx, dword ptr [g_real + eax * 4]
        test ecx, ecx
        jz resolve_first
        jmp ecx
    resolve_first:
        push eax
        call resolve_index
        add esp, 4
        jmp eax
    }
}

}  // namespace

#define GYRO4ALL_THUNK(name) \
    extern "C" __declspec(naked) void proxy_##name() { __asm mov eax, kIndex_##name __asm jmp forward_index }
GYRO4ALL_EXPORTS(GYRO4ALL_THUNK)

#else
#error "Gyro4All builds for x64 or x86"
#endif
