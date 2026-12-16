// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Dunia engine module (Ubisoft): Far Cry 3 (32-bit, 2012; Steam 1.03, MODLOG 2026-11-29) in the x86 build, Far Cry 4
// (64-bit, 2014; MODLOG 2026-12-05) in the x64 build. Far Cry 3's exe (farcry3_d3d11.exe,
// farcry3.exe for DX9) is a stub: the game is FC3_d3d11.dll / FC3.dll, loaded later, which pumps messages with
// PeekMessageA on a thread of its own, imports XINPUT1_3 by ordinal and DirectInput8Create. So this module names "fc3"
// as the game modules' prefix and adopts the pumping thread as the game thread.
//
// The view (found with camtrace's write breakpoints, MODLOG 2026-11-29): each frame the camera's angle integrator
// (thiscall, ecx = the camera input object, one float argument: the frame time) copies the angles of object A, adds the
// input (input+0x28 yaw, input+0x2C pitch, times the frame time), wraps them to +-pi and writes them to object B. Both
// hang off C = [[input+0xA4]+0x24]: A = C+0x4E0, B = C+0x2D0; the angles are 3 floats at +0xA4 (Euler radians, Z up:
// pitch, roll, yaw). B is rebuilt from A every frame; A keeps a write and the view follows (yaw + turns left). Nothing in
// the game DLL's data points to C or to the input object (heap only, two levels searched), so the integrator is hooked:
// it gives the input object, and the turn is added to A's angles right before the game integrates them, on the game's
// thread, so the game's own pitch limit still applies.
//
// On a mounted weapon the integrator doesn't run: the weapon's input listener reads B's angles, adds the stick and writes
// them back (MODLOG 2026-12-15), so that update is hooked too and the turn goes into B's angles right before it.
//
// Far Cry 4 (FarCry4.exe, the game in FC64.dll): the same integrator in 64-bit code (FC64.dll+0xC88410, MODLOG
// 2026-12-05), a plain thiscall (rcx = the camera input object, xmm1 = the frame time): C = [input+0x190], A =
// [C+0x70]+0x600, angles at A+0x8C (pitch, roll, yaw radians). FC64.dll is packed: it resolves its imports itself, so
// the system DLLs' exports are hooked inline (the import tables show one function per DLL), and its code can't be
// patched, so the integrator's caller is hooked in its vtable instead.
//
// Far Cry 5 (FarCry5.exe, the game in FC_m64.dll, MODLOG 2026-12-10): the DllMain thread stops pumping; FC_m64.dll
// pumps the window on a thread of its own. Its camera object holds the angles itself, at +0x10 (pitch, roll, yaw
// radians, Z up; yaw + left, pitch + up), and its virtual update (slot 5, rcx = the camera, xmm1 = the frame time) adds
// the look input to them each frame. FC_m64.dll is protected like FC64.dll, so that update is hooked in its vtable too.
#include "dunia.hpp"

#include "dinputpad.hpp"
#include "engine.hpp"
#include "fov.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"
#if defined(_M_IX86)
#include "dunia_code.hpp"
#endif
#if defined(GYRO4ALL_FC3_DIAG)
#include "dunia_diag.hpp"
#endif

#include <windows.h>

#include <atomic>
#include <algorithm>
#include <cmath>
#include <intrin.h>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace gyro4all::dunia {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr ULONGLONG kLiveMs = 250;  // the integrator ran this recently: the on-foot camera is in use

// Where the integrator's input object leads to the angles it integrates: [[input+link]+link_camera]+angles holds pitch,
// roll and yaw (radians; yaw + left, pitch + up); a cutscene: the input object's byte look_enabled is 0 and
// bit 0 of [[input+link]+link_camera]+free_look is set (look_enabled 0: none known, the gyro follows the integrator alone).
struct Layout {
    uintptr_t link, link_camera, angles, look_enabled, free_look;
};

// A game DLL and the prefix of its game modules.
struct GameDll {
    const wchar_t* name;
    const wchar_t* prefix;
};

#if defined(_M_IX86)

// The integrator's start (FC3_d3d11.dll+0x6C758B in Steam 1.03): push ebp; mov ebp, esp; sub esp, 38h;
// mov eax, [timer]; movsd xmm0, [eax+60h]; movss xmm2, [ebp+8]; push ebx; cvtpd2ps xmm0, xmm0; comiss xmm0, [k];
// push esi; push edi; mov ebx, ecx.
constexpr const char* kIntegratorPattern =
    "55 8B EC 83 EC 38 A1 ?? ?? ?? ?? F2 0F 10 40 60 F3 0F 10 55 08 53 66 0F 5A C0 0F 2F 05 ?? ?? ?? ?? 56 57 8B D9";
// Input object +0xA4 -> its camera link, whose +0x24 is C; A = C+0x4E0, angles at A+0xA4. Input object +0x1F8: a byte,
// 1 in gameplay, 0 in a cutscene (the integrator still runs there, but the game ignores the stick). +0x0C..0x0E looked
// like flags (01 01 01 in gameplay, 01 00 00 in a cutscene) but read 01 00 00 in gameplay too (MODLOG 2026-12-03).
// The +0x1F8 byte is 0 in scripted gameplay too (a drug trip, where the stick turns the view); there C+0x184 bit 0 (free
// look, the view held by something else) is clear, in cutscenes it is set (MODLOG 2026-12-15).
constexpr Layout kLayout{0xA4, 0x24, 0x4E0 + 0xA4, 0x1F8, 0x184};

// Zoom (MODLOG 2026-11-29/30): the render-view builder (thiscall, 9 stack arguments) takes the view's FOV object as its
// first argument; object+0x228 is the horizontal FOV in radians (1.345 unzoomed, 0.359 at the photo camera's full zoom).
// It is called for several views a frame; the main view's come from one call site, which also passes a 90-degree view
// whose FOV object is on the thread's stack (the main view's are heap objects): the heap objects of that site are kept,
// the smallest FOV of a frame wins (they all carried the same one in the log). The in-game FOV setting can exceed 90. Start: push ebx; mov ebx, esp; push ecx; push ecx;
// and esp, -16; add esp, 4; push ebp; mov ebp, [ebx+4]; mov [esp+4], ebp; mov ebp, esp; sub esp, 0F8h; xorps xmm0, xmm0;
// push esi; mov esi, [ebx+8]; push edi; push 10h; mov [ebp-4], ecx.
constexpr const char* kBuilderPattern =
    "53 8B DC 51 51 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 81 EC F8 00 00 00 0F 57 C0 56 8B 73 08 57 6A 10 89 4D FC";
// The main view's call site: push dword [esi+44h]; call builder; movss xmm0, [k] (the pattern's E8 is the call).
constexpr const char* kMainCallPattern = "8B 4D FC 50 FF 76 44 E8 ?? ?? ?? ?? F3 0F 10 05";
constexpr size_t kMainCallOffset = 7;
constexpr uintptr_t kViewFov = 0x228;

// The same integrator in the current Steam build (FC3.dll and FC3_d3d11.dll, MODLOG 2026-12-04; FC3.dll+0x12DA6D0): a
// whole-program-optimised convention, the input object in edi (its one caller does mov edi, esi), dt on the stack.
// push ebp; mov ebp, esp; and esp, -8; mov eax, [timer]; movsd xmm0, [eax+60h]; xorps xmm4, xmm4; movss xmm2, [ebp+8];
// sub esp, 38h; push ebx; cvtpd2ps xmm0, xmm0; comiss xmm0, xmm4; push esi.
constexpr const char* kIntegratorEdiPattern =
    "55 8B EC 83 E4 F8 A1 ?? ?? ?? ?? F2 0F 10 40 60 0F 57 E4 F3 0F 10 55 08 83 EC 38 53 66 0F 5A C0 0F 2F C4 56";

// The mounted weapon's per-frame update (CMountedWeaponInputListener's vtable slot 3; thiscall, two stack arguments, the
// second one set: a reset). 1.03 (FC3_d3d11.dll+0x6D1853), its start: push ebx; mov ebx, esp; push ecx; push ecx;
// and esp, -16; add esp, 4; push ebp; mov ebp, [ebx+4]; mov [esp+4], ebp; mov ebp, esp; sub esp, 118h;
// cmp byte [ebx+0Ch], 0; push esi; mov esi, ecx; push edi.
constexpr const char* kWeaponPattern =
    "53 8B DC 51 51 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 81 EC 18 01 00 00 80 7B 0C 00 56 8B F1 57";
// The current Steam build (FC3.dll+0x12A0985): where that update stores B's angles (ebx = C); its start is found from
// here. movss xmm1, [esp+18h]; movss xmm2, [esp+1Ch]; mov eax, [esp+34h]; mov ecx, [esp+2Ch]; mov edx, [ecx+24h];
// movss [ebx+374h], xmm0; movss [ebx+378h], xmm1; movss [ebx+37Ch], xmm2; movss [ebx+380h], xmm0;
// movss [ebx+384h], xmm1.
constexpr const char* kWeaponStorePattern =
    "F3 0F 10 4C 24 18 F3 0F 10 54 24 1C 8B 44 24 34 8B 4C 24 2C 8B 51 24 F3 0F 11 83 74 03 00 00 F3 0F 11 8B 78 03 00 "
    "00 F3 0F 11 93 7C 03 00 00 F3 0F 11 83 80 03 00 00 F3 0F 11 8B 84 03 00 00";
constexpr uintptr_t kWeaponAngles = 0x2D0 + 0xA4;  // from C: B's angles

void* g_builder_orig = nullptr;
uintptr_t g_main_return = 0;                     // the return address of the main view's builder call
std::atomic<float> g_frame_fov{0};               // smallest main-view FOV (radians) since read_frame took it
std::atomic<uintptr_t> g_frame_view{0};          // its FOV object (for the log)
std::atomic<uintptr_t> g_last_view{0};           // the last main view built (the diagnostic build's camera object)

void __cdecl record_view(uintptr_t ret, uintptr_t view) {
    if (ret != g_main_return) return;
    // The main view's FOV objects are on the heap; the site's 90-degree view's is on the calling thread's stack.
    const NT_TIB* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    if (view >= reinterpret_cast<uintptr_t>(tib->StackLimit) && view < reinterpret_cast<uintptr_t>(tib->StackBase)) return;
    float h = 0;
    if (!mem::rd(view + kViewFov, h) || !std::isfinite(h) || h < 0.01f || h > 3.0f) return;
    g_last_view.store(view, std::memory_order_relaxed);
    float cur = g_frame_fov.load(std::memory_order_relaxed);
    while (cur == 0 || h < cur) {
        if (g_frame_fov.compare_exchange_weak(cur, h, std::memory_order_relaxed)) {
            g_frame_view.store(view, std::memory_order_relaxed);
            break;
        }
    }
}

// Any thread: notes the view, then jumps to the builder with every register and the stack untouched.
__declspec(naked) void hooked_builder() {
    __asm {
        pushad
        push dword ptr [esp + 36]  // first stack argument: the view's FOV object
        push dword ptr [esp + 36]  // the return address (esp moved by 4)
        call record_view
        add esp, 8
        popad
        jmp dword ptr [g_builder_orig]
    }
}

// The current Steam build (MODLOG 2026-12-04) has no such builder: the camera's projection is computed by a cdecl
// function (FC3.dll+0x14F9B90) that takes the camera object (+0x228 its horizontal FOV in radians, +0x18 aspect,
// +0x220/+0x224 near/far) and has 34 callers. The player's camera comes from one site, which calls it only when the
// projection changes: its object is kept and its FOV read every frame. Start: push ebp; mov ebp, esp; and esp, -16;
// sub esp, 0B4h; push ebx; mov ebx, [ebp+8]; cmp byte [ebx+8], 0; push esi; push edi; je; lea eax, [ebx+0Ch];
// lea edi, [ebx+1F0h]; lea esi, [ebx+0B0h]; push eax; call.
constexpr const char* kProjectionPattern =
    "55 8B EC 83 E4 F0 81 EC B4 00 00 00 53 8B 5D 08 80 7B 08 00 56 57 74 1A 8D 43 0C 8D BB F0 01 00 00 8D B3 B0 00 00 "
    "00 50 E8";
// The player camera's site: movss xmm0, [k]; lea eax, [esi+20h]; push eax; movss [esi+244h], xmm0; call projection.
constexpr const char* kCameraCallPattern = "F3 0F 10 05 ?? ?? ?? ?? 8D 46 20 50 F3 0F 11 86 44 02 00 00 E8";
constexpr size_t kCameraCallOffset = 20;

void* g_projection_orig = nullptr;
uintptr_t g_camera_return = 0;          // the return address of the player camera's projection call
std::atomic<uintptr_t> g_camera{0};      // the player camera object it passed last

void __cdecl record_camera(uintptr_t ret, uintptr_t camera) {
    if (ret == g_camera_return) g_camera.store(camera, std::memory_order_relaxed);
}

// Any thread: notes the camera, then jumps to the projection function with every register and the stack untouched.
__declspec(naked) void hooked_projection() {
    __asm {
        pushad
        push dword ptr [esp + 36]  // the stack argument: the camera object
        push dword ptr [esp + 36]  // the return address (esp moved by 4)
        call record_camera
        add esp, 8
        popad
        jmp dword ptr [g_projection_orig]
    }
}

#else

// Far Cry 4's integrator (FC64.dll+0xC88410): mov rax, rsp; push rsi; sub rsp, 100h; movaps [rax-48h], xmm6;
// movaps [rax-58h], xmm7; movaps [rax-68h], xmm8; movaps [rax-78h], xmm9; movaps [rsp+60h], xmm12; movaps xmm6, xmm1;
// mov [rax-20h], rdi; mov rdi, rcx; mov rcx, [rcx+190h].
constexpr const char* kIntegratorPattern =
    "48 8B C4 56 48 81 EC 00 01 00 00 0F 29 70 B8 0F 29 78 A8 44 0F 29 40 98 44 0F 29 48 88 44 0F 29 64 24 60 0F 28 F1 "
    "48 89 78 E0 48 8B F9 48 8B 89 90 01 00 00";
// C = [input+0x190]; A = [C+0x70]+0x600 (the getter FC64.dll+0xC02A30; B, +0x400, is the integrator's output); the angles
// at A+0x8C. No cutscene flag known yet.
constexpr Layout kLayout{0x190, 0x70, 0x600 + 0x8C, 0, 0};

// Far Cry 5's camera update (FC_m64.dll+0x1A82050, vtable slot 5): mov [rsp+8], rbx; push rdi; sub rsp, 40h;
// mov rbx, rcx; movaps [rsp+30h], xmm6; mov rcx, [rcx+8]; movaps xmm6, xmm1; call; mov rdi, rax; test rax, rax; je;
// movaps xmm1, xmm6; mov rcx, rax; call; mov rax, [rdi+5A4h] (the look input, added to the angles at +0x10).
constexpr const char* kCameraUpdatePattern =
    "48 89 5C 24 08 57 48 83 EC 40 48 8B D9 0F 29 74 24 30 48 8B 49 08 0F 28 F1 E8 ?? ?? ?? ?? 48 8B F8 48 85 C0 74 ?? "
    "0F 28 CE 48 8B C8 E8 ?? ?? ?? ?? 48 8B 87 A4 05 00 00";
// The angles are in the camera object itself (link 0).
constexpr Layout kCameraLayout{0, 0, 0x10, 0, 0};
// Far Cry 5's main view (MODLOG 2026-12-10): [[FC_m64.dll+0x4F715E8]+0x398] is the view's camera data (no vtable):
// +0x3C near plane (0.1), +0x40 far plane (100000), +0x44 the horizontal FOV in radians at 16:9 (75 degrees unzoomed, 30
// aimed, 20 through a rifle's scope; +0x48 is 75/30/30 there, not the view's). No code reads the static pointer in a way
// a pattern could find, so its address is this build's; the shape is checked on every read, so another build gets no
// zoom compensation, never a wrong value.
constexpr uintptr_t kFc5ViewStatic = 0x4F715E8, kFc5ViewCamera = 0x398, kFc5Fov = 0x44;

// Zoom (MODLOG 2026-12-07): each frame the game fills a render camera per view (FC64.dll+0x853900) from data reached
// through three static pointers, which this part of it loads: [[views]+8] is the array of views; a view's virtual
// method +0x20 gives its viewport's handle; [[viewports]][handle] is the viewport (byte +0x68: in use; +0x10: its
// camera's handle); [[cameras]][handle] is the camera, whose +0x14 is the horizontal FOV in radians at 16:9 (75 degrees
// unzoomed, 35 and 50 aimed). A handle's low 24 bits are the index, all ones = none. From mov rax, [views];
// mov rcx, [rax+8]; mov rcx, [rcx+rdi*8]; mov rax, [rcx]; lea rdx, [handle]; call [rax+20h] to mov rax, [cameras].
constexpr const char* kViewLoopPattern =
    "48 8B 05 ?? ?? ?? ?? 48 8B 48 08 48 8B 0C F9 48 8B 01 48 8D 95 ?? ?? ?? ?? FF 50 20 44 8B 9D ?? ?? ?? ?? 41 8B C3 "
    "25 FF FF FF 00 3D FF FF FF 00 0F 84 ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 41 8B D3 48 8B 08 81 E2 FF FF FF 00 48 8B 1C "
    "D1 80 7B 68 00 0F 84 ?? ?? ?? ?? 8B 53 10 8B C2 25 FF FF FF 00 3D FF FF FF 00 0F 84 ?? ?? ?? ?? 48 8B 05";
constexpr size_t kViewsLoad = 0, kViewportsLoad = 0x36, kCamerasLoad = 0x6C;  // each a mov rax, [rip + disp32]
// The view's method +0x20 (FC64.dll+0x817FB0): mov rax, [rcx+8]; mov ecx, [rax+0DCh]; mov rax, rdx; mov [rdx], ecx; ret.
constexpr uint8_t kViewportGetter[] = {0x48, 0x8B, 0x41, 0x08, 0x8B, 0x88, 0xDC, 0x00,
                                       0x00, 0x00, 0x48, 0x8B, 0xC2, 0x89, 0x0A, 0xC3};
constexpr uint32_t kNoHandle = 0xFFFFFF;
constexpr uintptr_t kViewFov = 0x14;

#endif

const Layout* g_layout = &kLayout;  // Far Cry 5: kCameraLayout

std::atomic<ULONGLONG> g_last_run{0};
std::atomic<uintptr_t> g_input{0};
std::atomic<bool> g_look_enabled{false};
std::atomic<ULONGLONG> g_weapon_run{0};  // the mounted weapon's last update (x86)

std::mutex g_pending_mutex;
double g_pending_yaw = 0, g_pending_pitch = 0;  // radians, the game's signs

uintptr_t angles_of(uintptr_t input) {
    if (!g_layout->link) return input + g_layout->angles;
    const uintptr_t link = mem::rdp(input + g_layout->link);
    const uintptr_t c = link ? mem::rdp(link + g_layout->link_camera) : 0;
    return c ? c + g_layout->angles : 0;
}

// Game thread: the queued turn is taken and added to the angles at `at` (pitch, roll, yaw; 0: the turn is dropped).
void add_turn(uintptr_t at) {
    double yaw = 0, pitch = 0;
    {
        std::lock_guard lock(g_pending_mutex);
        yaw = g_pending_yaw;
        pitch = g_pending_pitch;
        g_pending_yaw = g_pending_pitch = 0;
    }
    float a[3] = {};
    if (!at || (yaw == 0 && pitch == 0) || !mem::guarded_copy(a, at, sizeof a) || !std::isfinite(a[0]) ||
        !std::isfinite(a[2]))
        return;
    a[0] = float(a[0] + pitch);
    a[2] = float(std::remainder(a[2] + yaw, 2 * kPi));
    mem::guarded_store(at, a, sizeof a);
}

// Game thread: the queued turn goes into A's angles, then the game integrates them as usual.
void __cdecl before_integrate(uintptr_t input) {
    g_input.store(input, std::memory_order_release);
    g_last_run.store(GetTickCount64(), std::memory_order_release);
    bool enabled = true;
    if (g_layout->look_enabled) {
        uint8_t look = 0, free_look = 1;
        const uintptr_t link = mem::rdp(input + g_layout->link), c = link ? mem::rdp(link + g_layout->link_camera) : 0;
        mem::guarded_copy(&look, input + g_layout->look_enabled, 1);
        if (c) mem::guarded_copy(&free_look, c + g_layout->free_look, 1);
        enabled = look || !(free_look & 1);
    }
    g_look_enabled.store(enabled, std::memory_order_release);
    add_turn(enabled ? angles_of(input) : 0);
}

#if defined(_M_IX86)
using Integrator = void(__fastcall*)(void* self, void* edx, float dt);  // thiscall: ecx = self, callee pops dt
Integrator g_integrator_orig = nullptr;
void __fastcall hooked_integrator(void* self, void* edx, float dt) {
    before_integrate(reinterpret_cast<uintptr_t>(self));
    g_integrator_orig(self, edx, dt);
}

// Game thread. C comes from the integrator's last input object, the player's own; after a load it may be gone: its link is
// an object with a vtable of the game's.
using WeaponUpdate = uintptr_t(__fastcall*)(void* self, void* edx, uintptr_t a, uintptr_t reset);
WeaponUpdate g_weapon_orig = nullptr;
uintptr_t __fastcall hooked_weapon(void* self, void* edx, uintptr_t a, uintptr_t reset) {
    const uintptr_t input = g_input.load(std::memory_order_acquire);
    const uintptr_t link = input && !uint8_t(reset) ? mem::rdp(input + kLayout.link) : 0;
    if (const uintptr_t vtable = link ? mem::rdp(link) : 0; vtable && mem::in_module(vtable))
        if (const uintptr_t c = mem::rdp(link + kLayout.link_camera)) {
            g_weapon_run.store(GetTickCount64(), std::memory_order_release);
            add_turn(c + kWeaponAngles);
        }
    return g_weapon_orig(self, edx, a, reset);
}

// The edi variant: every register and the stack as the game left them when the original runs.
void* g_integrator_edi_orig = nullptr;
__declspec(naked) void hooked_integrator_edi() {
    __asm {
        pushad
        push edi
        call before_integrate
        add esp, 4
        popad
        jmp dword ptr [g_integrator_edi_orig]
    }
}

constexpr GameDll kGameDlls[] = {{L"FC3_d3d11.dll", L"fc3"}, {L"FC3.dll", L"fc3"}};
#else
// FC64.dll's code can't be patched (MinHook: MH_ERROR_MEMORY_PROTECT; hardware breakpoints on it never fired, MODLOG
// 2026-12-05), but its vtables can. The integrator's one caller (FC64.dll+0xC8B750) is a virtual method, followed in
// .rdata by the string "CPawnInputListener": rcx = the input object; r8b set: a reset path that doesn't integrate. It
// reads no other argument (none in xmm registers). Start: push rbx; sub rsp, 30h; mov rbx, rcx; test r8b, r8b; je;
// mov rax, [rcx+190h].
constexpr const char* kUpdatePattern = "40 53 48 83 EC 30 48 8B D9 45 84 C0 74 45 48 8B 81 90 01 00 00";
constexpr uintptr_t kIntegratorCall = 0xC3;  // the update's E8 call to the integrator
using Update = void (*)(void* self, uintptr_t a2, uintptr_t a3, uintptr_t a4);
Update g_update_orig = nullptr;
void hooked_update(void* self, uintptr_t a2, uintptr_t a3, uintptr_t a4) {
    const uintptr_t input = reinterpret_cast<uintptr_t>(self);
    if (!uint8_t(a3) && mem::rdp(input + kLayout.link)) before_integrate(input);
    g_update_orig(self, a2, a3, a4);
}

// Far Cry 5: the turn goes into the camera's angles before its update adds the look input.
using CameraUpdate = void (*)(void* self, float dt);
CameraUpdate g_camera_update_orig = nullptr;
void hooked_camera_update(void* self, float dt) {
    before_integrate(reinterpret_cast<uintptr_t>(self));
    g_camera_update_orig(self, dt);
}

constexpr GameDll kGameDlls[] = {{L"FC64.dll", L"fc64"}, {L"FC_m64.dll", L"fc_m64"}};
#endif

std::wstring dir_of(const std::wstring& path) { return path.substr(0, path.find_last_of(L"\\/")); }
bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

class DuniaEngine final : public Engine {
public:
    const char* name() const override { return "Dunia"; }

    static const GameDll* game_dll(const std::wstring& exe_path) {
        const std::wstring dir = dir_of(exe_path);
        for (const GameDll& dll : kGameDlls)
            if (exists(dir + L"\\" + dll.name)) return &dll;
        return nullptr;
    }

    bool detect(const std::wstring& exe_path) const override { return game_dll(exe_path) != nullptr; }

    std::wstring module_prefix(const std::wstring& /*exe_stem*/) const override {
        wchar_t exe[MAX_PATH] = L"";
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const GameDll* dll = game_dll(exe);
        return dll ? dll->prefix : kGameDlls[0].prefix;
    }

#if !defined(_M_IX86)
    // FC64.dll resolves its imports itself (packed): hook the system DLLs' exports inline (MODLOG 2026-12-05).
    bool inline_hooks() const override { return true; }
#endif

    // The DllMain thread never pumps: FC3_d3d11.dll pumps the game window on a thread of its own (MODLOG 2026-11-29).
    bool adopt_pump_thread() const override { return true; }

    // The map editors (FC3Editor.exe; Far Cry 4's IGE_WPF64.exe; Far Cry 5's ArcadeEditor64.exe) load the game DLL
    // too: no gyro there.
    bool is_launcher(const std::wstring& exe_path) const override {
        const std::wstring file = exe_path.substr(exe_path.find_last_of(L"\\/") + 1);
        return _wcsnicmp(file.c_str(), L"FC3Editor", 9) == 0 || _wcsnicmp(file.c_str(), L"FC3Updater", 10) == 0 ||
               _wcsnicmp(file.c_str(), L"IGE_WPF", 7) == 0 || _wcsnicmp(file.c_str(), L"ArcadeEditor", 12) == 0;
    }

    void configure() override {
#if !defined(_M_IX86)
        // Far Cry 4 polls XInput only once its DirectInput list has a controller whose path is "...&ig_0..." (MODLOG
        // 2026-12-07); any other goes through its own DirectInput support, which doesn't know the DualSense.
        dinputpad::show_paths_as_xinput();
#endif
    }
    // Zoom-capable once the view's FOV is found (GyroLib shows Adapt to Zoom then).
    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, zoom_ready_}}; }

    EngineFrame read_frame() override {
        install();
        EngineFrame f;
        if (state_ == State::Failed) {
            f.in_game = true;
            f.view_id = 1;
            f.no_camera = true;
            f.target = "Dunia: camera integrator not found (gyro as right stick)";
            return f;
        }
        if (live()) {
            f.in_game = true;
            f.view_id = 1;
            f.target = on_foot() ? "on-foot camera" : "mounted weapon";
#if defined(GYRO4ALL_FC3_DIAG)
            if (!on_foot() && !on_weapon()) f.target = "free look";
#endif
            if (auto z = zoom_fov()) f.zoom_fov = *z;
        } else if (cutscene()) {
            f.target = "cutscene (game look input off)";
        } else {
            f.target = "no on-foot camera (menu, loading, vehicle or cutscene)";
        }
        return f;
    }

    // GyroLib's degrees: pitch + up, yaw + right. The game's radians: yaw + left, pitch + up (both checked in game).
    bool apply(double pitch, double yaw) override {
        if (!live()) return false;
        std::lock_guard lock(g_pending_mutex);
        g_pending_yaw -= yaw * kPi / 180;
        g_pending_pitch += pitch * kPi / 180;
        return true;
    }

    // Once, after install_zoom: the view becomes zoom-capable (views() is read before the game DLL is loaded).
    bool views_changed() override { return std::exchange(zoom_changed_, false); }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (state_ != State::Hooked) return "Dunia: no camera integrator hooked";
        return std::string("Dunia: ") +
               (on_foot()     ? "on-foot camera, input "
                : on_weapon() ? "mounted weapon, last input "
                              : "no on-foot camera, last input ") +
               mem::module_offset(g_input.load(std::memory_order_acquire));
    }

private:
    enum class State { Waiting, Hooked, Failed };
    State state_ = State::Waiting;
    bool zoom_ready_ = false;    // install_zoom found the view's FOV
    bool zoom_changed_ = false;  // it was just found: views_changed() reports it once
    double zoom_reference_ = 0;  // ZoomReferenceFOV= (horizontal degrees), else the widest main-view FOV held for 2 s
    double widest_ = 0, logged_fov_ = 0;
    double steady_fov_ = 0;      // the FOV of the last frames, and since when it holds
    ULONGLONG steady_since_ = 0;
    static constexpr ULONGLONG kSteadyMs = 2000;
    int fov_logs_ = 0;

#if defined(_M_IX86)
    float built_fov_ = 0;        // the last main view's FOV (radians) from the builder hook, and when it was built
    ULONGLONG built_since_ = 0;
    static constexpr ULONGLONG kViewGoneMs = 250;

    // The main view's horizontal FOV in radians (0: unknown) and the object it was read from (for the log).
    float view_fov(uintptr_t& object) {
        if (!g_projection_orig) {
            // The game pumps messages more often than it builds a view: between two views the last FOV still holds
            // (without one GyroLib leaves the gyro unscaled), until the main view stops being built.
            const ULONGLONG now = GetTickCount64();
            if (const float h = g_frame_fov.exchange(0, std::memory_order_relaxed); h > 0) {
                built_fov_ = h;
                built_since_ = now;
            } else if (now - built_since_ > kViewGoneMs) {
                built_fov_ = 0;
            }
            object = g_frame_view.load(std::memory_order_relaxed);
            return built_fov_;
        }
        object = g_camera.load(std::memory_order_relaxed);
        float h = 0;
        return object && mem::rd(object + kViewFov, h) ? h : 0;
    }
    static double fov_aspect() { return fov::game_window_aspect(); }
#else
    uintptr_t views_ = 0, viewports_ = 0, cameras_ = 0;  // addresses of the three static pointers (kViewLoopPattern)
    uintptr_t fc5_view_ = 0;                             // Far Cry 5: the address of kFc5ViewStatic

    // Far Cry 5: the view camera's horizontal FOV, if its data has the expected shape.
    float fc5_view_fov(uintptr_t& object) const {
        object = mem::rdp(mem::rdp(fc5_view_) + kFc5ViewCamera);
        float v[3] = {};  // near, far, FOV
        if (!object || !mem::guarded_copy(v, object + kFc5Fov - 8, sizeof v)) return 0;
        return std::abs(v[0] - 0.1f) < 1e-4f && v[1] > 1000 ? v[2] : 0;
    }

    // The first view's camera's horizontal FOV in radians (0: unknown) and the camera (for the log).
    float view_fov(uintptr_t& object) {
        if (fc5_view_) return fc5_view_fov(object);
        const uintptr_t views = mem::rdp(mem::rdp(views_) + 8);
        const uintptr_t view = views ? mem::rdp(views) : 0;
        const uintptr_t vtable = view ? mem::rdp(view) : 0;
        const uintptr_t getter = vtable ? mem::rdp(vtable + 0x20) : 0;
        uint8_t code[sizeof kViewportGetter] = {};
        if (!getter || !mem::guarded_copy(code, getter, sizeof code) || memcmp(code, kViewportGetter, sizeof code) != 0)
            return 0;
        const uintptr_t viewport = by_handle(viewports_, mem::rdp(view + 8) + 0xDC);
        uint8_t in_use = 0;
        if (!viewport || !mem::rd(viewport + 0x68, in_use) || !in_use) return 0;
        object = by_handle(cameras_, viewport + 0x10);
        float h = 0;
        return object && mem::rd(object + kViewFov, h) ? h : 0;
    }

    // [[table]][the handle at handle_at]; 0 for no object.
    static uintptr_t by_handle(uintptr_t table, uintptr_t handle_at) {
        uint32_t handle = 0;
        if (!mem::rd(handle_at, handle) || (handle & kNoHandle) == kNoHandle) return 0;
        const uintptr_t objects = mem::rdp(mem::rdp(table));
        return objects ? mem::rdp(objects + uintptr_t(handle & kNoHandle) * sizeof(uintptr_t)) : 0;
    }
    // The game widens the FOV from 16:9 to the window's aspect itself (FC64.dll+0x233320): the vertical one stays.
    static double fov_aspect() { return 16.0 / 9.0; }
#endif

    // The main view's FOV, both vertical; the unzoomed one ZoomReferenceFOV= or the widest held 2 s.
    std::optional<ZoomFov> zoom_fov() {
        if (!zoom_ready_) return std::nullopt;
        uintptr_t object = 0;
        const float h = view_fov(object);
        if (!std::isfinite(h) || h < 0.01f || h > 3.0f) return std::nullopt;
        const double deg = h * 180 / kPi;
        // The unzoomed FOV is learned from values that hold: a view seen for a moment (a 90-degree one while a level
        // loads, MODLOG 2026-12-04) must not become the reference.
        const ULONGLONG now = GetTickCount64();
        if (std::abs(deg - steady_fov_) > 0.05) {
            steady_fov_ = deg;
            steady_since_ = now;
        } else if (now - steady_since_ >= kSteadyMs) {
            widest_ = std::max(widest_, deg);
        }
        if (zoom_reference_ <= 0 && widest_ <= 0) return std::nullopt;
        const double aspect = fov_aspect();
        const double current = fov::vertical_from_horizontal(deg, aspect);
        const double reference = fov::vertical_from_horizontal(zoom_reference_ > 0 ? zoom_reference_ : widest_, aspect);
        if (!fov::is_valid(current) || !fov::is_valid(reference)) return std::nullopt;
        // Logged once a value holds for half a second (each zoom step, not every frame of a zoom's animation).
        if (now - steady_since_ >= 500 && std::abs(deg - logged_fov_) > 0.2 && fov_logs_ < 200 && ++fov_logs_) {
            log("dunia: view FOV %.2f degrees horizontal (unzoomed %.2f), vertical %.2f / %.2f, object %s", deg,
                zoom_reference_ > 0 ? zoom_reference_ : widest_, current, reference,
                mem::module_offset(object).c_str());
            logged_fov_ = deg;
        }
        return ZoomFov{current, reference};
    }

    void zoom_found() {
        zoom_reference_ = fov::reference_setting();
        zoom_ready_ = zoom_changed_ = true;
    }

#if defined(_M_IX86)
    // A function found by its pattern and the return address of its one call from a site found by another pattern
    // (the call's E8 at call_offset); 0 unless both are unique and the call goes to the function.
    struct Site {
        uintptr_t function = 0, ret = 0;
        size_t functions = 0, calls = 0;
    };
    static Site find_site(const std::vector<mem::Range>& code, const char* function, const char* call, size_t call_offset) {
        const auto find = [&](const char* pattern) {
            std::vector<uint8_t> bytes, mask;  // parse_pattern appends: a pattern of its own each
            mem::parse_pattern(pattern, bytes, mask);
            return mem::find_pattern(code, bytes.data(), mask.data(), bytes.size());
        };
        const auto functions = find(function);
        const auto calls = find(call);
        Site site{0, 0, functions.size(), calls.size()};
        if (functions.size() != 1) return site;
        for (const uintptr_t c : calls) {
            int32_t rel = 0;
            const uintptr_t at = c + call_offset;
            if (mem::rd(at + 1, rel) && at + 5 + rel == functions[0]) site.ret = site.ret ? ~uintptr_t(0) : at + 5;
        }
        if (site.ret == ~uintptr_t(0)) site.ret = 0;
        if (site.ret) site.function = functions[0];
        return site;
    }

    // The mounted weapon's update: 1.03's by its start, else the current build's from where it stores the angles; no gyro
    // on mounted weapons without it.
    void install_weapon(HMODULE game) {
        const auto code = mem::code_sections(reinterpret_cast<uintptr_t>(game));
        const auto find = [&](const char* pattern) {
            std::vector<uint8_t> bytes, mask;
            mem::parse_pattern(pattern, bytes, mask);
            return mem::find_pattern(code, bytes.data(), mask.data(), bytes.size());
        };
        const auto starts = find(kWeaponPattern);
        const auto stores = starts.empty() ? find(kWeaponStorePattern) : std::vector<uintptr_t>{};
        uintptr_t update = starts.size() == 1 ? starts[0] : 0;
        if (stores.size() == 1) update = virtual_function_at(reinterpret_cast<uintptr_t>(game), stores[0], 8);
#if defined(GYRO4ALL_FC3_DIAG)
        if (stores.size() == 1) diag::log_code(stores[0] - 0x600, stores[0] + 0x180);
#endif
        if (!update) {
            log("dunia: mounted weapon update not found (%zu starts, %zu stores%s%s): no gyro on mounted weapons",
                starts.size(), stores.size(), stores.size() == 1 ? ", no virtual function around " : "",
                stores.size() == 1 ? mem::module_offset(stores[0]).c_str() : "");
            return;
        }
        const bool hooked = hooks::hook_function(reinterpret_cast<void*>(update), reinterpret_cast<void*>(&hooked_weapon),
                                                 reinterpret_cast<void**>(&g_weapon_orig));
        log("dunia: mounted weapon update %s%s", mem::module_offset(update).c_str(),
            hooked ? " hooked" : ": hook failed: no gyro on mounted weapons");
    }

    // The main view's FOV: 1.03's builder and its main call site, else the current build's projection function and its
    // player camera call site; no zoom compensation without them (the turn still works).
    void install_zoom(HMODULE game) {
        const auto code = mem::code_sections(reinterpret_cast<uintptr_t>(game));
        const Site builder = find_site(code, kBuilderPattern, kMainCallPattern, kMainCallOffset);
        const Site projection =
            builder.function ? Site{} : find_site(code, kProjectionPattern, kCameraCallPattern, kCameraCallOffset);
        const bool old_build = builder.function != 0;
        const Site& site = old_build ? builder : projection;
        if (!site.function) {
            log("dunia: view FOV not found (render-view builder: %zu functions, %zu call sites; projection: %zu "
                "functions, %zu call sites): no zoom compensation",
                builder.functions, builder.calls, projection.functions, projection.calls);
            return;
        }
        const char* what = old_build ? "render-view builder" : "camera projection";
        (old_build ? g_main_return : g_camera_return) = site.ret;
        if (!hooks::hook_function(reinterpret_cast<void*>(site.function),
                                  old_build ? reinterpret_cast<void*>(&hooked_builder)
                                            : reinterpret_cast<void*>(&hooked_projection),
                                  old_build ? &g_builder_orig : &g_projection_orig)) {
            log("dunia: %s %s: hook failed: no zoom compensation", what, mem::module_offset(site.function).c_str());
            return;
        }
        zoom_found();
        log("dunia: %s %s hooked (main view call %s)", what, mem::module_offset(site.function).c_str(),
            mem::module_offset(site.ret - 5).c_str());
    }
#else
    // The static pointers the view's FOV is read through; no zoom compensation without them (the turn still works).
    void install_zoom(const std::vector<uintptr_t>& loops) {
        if (loops.size() != 1) {
            log("dunia: view FOV not found (%zu pattern matches): no zoom compensation", loops.size());
            return;
        }
        const auto target = [&](size_t load) {
            int32_t rel = 0;
            return mem::rd(loops[0] + load + 3, rel) ? loops[0] + load + 7 + rel : 0;
        };
        views_ = target(kViewsLoad);
        viewports_ = target(kViewportsLoad);
        cameras_ = target(kCamerasLoad);
        zoom_found();
        log("dunia: view FOV through the views %s, viewports %s and cameras %s", mem::module_offset(views_).c_str(),
            mem::module_offset(viewports_).c_str(), mem::module_offset(cameras_).c_str());
    }
#endif

    static bool ran() { return GetTickCount64() - g_last_run.load(std::memory_order_acquire) < kLiveMs; }
    static bool on_foot() { return ran() && g_look_enabled.load(std::memory_order_acquire); }
    static bool on_weapon() { return GetTickCount64() - g_weapon_run.load(std::memory_order_acquire) < kLiveMs; }
    static bool live() {
#if defined(GYRO4ALL_FC3_DIAG)
        if (!ran() && diag::free_look()) return true;
#endif
        return on_foot() || on_weapon();
    }
    static bool cutscene() { return ran() && !g_look_enabled.load(std::memory_order_acquire); }

    // Game thread, once the game DLL is loaded: find the integrator by its code and hook it.
    void install() {
        if (state_ != State::Waiting) return;
        HMODULE game = nullptr;
        for (const GameDll& dll : kGameDlls)
            if (!game) game = GetModuleHandleW(dll.name);
        if (!game) return;
        const auto code = mem::code_sections(reinterpret_cast<uintptr_t>(game));
        const auto find = [&](const char* pattern) {
            std::vector<uint8_t> bytes, mask;
            mem::parse_pattern(pattern, bytes, mask);
            return mem::find_pattern(code, bytes.data(), mask.data(), bytes.size());
        };
        // Far Cry 3: Steam 1.03 as first found (ecx = the input object), else the current Steam build (edi). Far Cry 4:
        // its one build (rcx).
        auto hits = find(kIntegratorPattern);
#if defined(_M_IX86)
        void* detour = reinterpret_cast<void*>(&hooked_integrator);
        void** original = reinterpret_cast<void**>(&g_integrator_orig);
        if (hits.empty()) {
            hits = find(kIntegratorEdiPattern);
            detour = reinterpret_cast<void*>(&hooked_integrator_edi);
            original = &g_integrator_edi_orig;
        }
#endif
#if !defined(_M_IX86)
        if (hits.empty()) {
            install_camera_update(game, find(kCameraUpdatePattern), find(kViewLoopPattern));
            return;
        }
#endif
        if (hits.size() != 1) {
            log("dunia: camera integrator not found (%zu pattern matches): gyro as right stick", hits.size());
            state_ = State::Failed;
            return;
        }
#if defined(_M_IX86)
        if (!hooks::hook_function(reinterpret_cast<void*>(hits[0]), detour, original)) {
            log("dunia: camera integrator %s: hook failed: gyro as right stick", mem::module_offset(hits[0]).c_str());
            state_ = State::Failed;
            return;
        }
        log("dunia: camera integrator %s hooked", mem::module_offset(hits[0]).c_str());
        state_ = State::Hooked;
        install_weapon(game);
        install_zoom(game);
#if defined(GYRO4ALL_FC3_DIAG)
        diag::start(reinterpret_cast<uintptr_t>(game),
                    {[] { return g_input.load(std::memory_order_acquire); },
                     [] { return (g_projection_orig ? g_camera : g_last_view).load(std::memory_order_relaxed); },
                     [] { return ran(); }, [] { return on_weapon(); }, &add_turn});
#endif
#else
        const uintptr_t slot = update_slot(game, find(kUpdatePattern), hits[0]);
        void* orig = slot ? rtti::patch_slot(slot, 0, reinterpret_cast<void*>(&hooked_update)) : nullptr;
        if (!orig) {
            log("dunia: camera integrator %s: its caller's vtable slot %s: gyro as right stick",
                mem::module_offset(hits[0]).c_str(), slot ? "can't be patched" : "not found");
            state_ = State::Failed;
            return;
        }
        g_update_orig = reinterpret_cast<Update>(orig);
        log("dunia: camera integrator %s: its caller %s hooked in its vtable slot %s", mem::module_offset(hits[0]).c_str(),
            mem::module_offset(reinterpret_cast<uintptr_t>(orig)).c_str(), mem::module_offset(slot).c_str());
        state_ = State::Hooked;
        install_zoom(find(kViewLoopPattern));
#endif
    }

#if !defined(_M_IX86)
    // The vtable slot of the integrator's caller: the one function matching kUpdatePattern whose call at
    // kIntegratorCall goes to the integrator, held by one pointer-aligned slot of the game DLL's read-only data; else 0.
    static uintptr_t update_slot(HMODULE game, const std::vector<uintptr_t>& updates, uintptr_t integrator) {
        if (updates.size() != 1) {
            log("dunia: the integrator's caller: %zu pattern matches", updates.size());
            return 0;
        }
        const uintptr_t update = updates[0], call = update + kIntegratorCall;
        uint8_t op = 0;
        int32_t rel = 0;
        if (!mem::rd(call, op) || op != 0xE8 || !mem::rd(call + 1, rel) || call + 5 + rel != integrator) {
            log("dunia: %s doesn't call the integrator at +0x%zX", mem::module_offset(update).c_str(),
                size_t(kIntegratorCall));
            return 0;
        }
        return slot_of(game, update);
    }

    // The one pointer-aligned slot of the game DLL's read-only data that holds function; else 0.
    static uintptr_t slot_of(HMODULE game, uintptr_t function) {
        const uintptr_t update = function;
        const uint8_t mask[sizeof update] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        uintptr_t slot = 0;
        int slots = 0;
        for (const uintptr_t at : mem::find_pattern(mem::readonly_sections(reinterpret_cast<uintptr_t>(game)),
                                                    reinterpret_cast<const uint8_t*>(&update), mask, sizeof update))
            if (at % sizeof update == 0) slot = at, ++slots;
        if (slots != 1) {
            log("dunia: %s: %d vtable slots hold it", mem::module_offset(update).c_str(), slots);
            return 0;
        }
        return slot;
    }

    // Far Cry 5: its camera update hooked in its vtable slot, the angles in the camera object itself.
    void install_camera_update(HMODULE game, const std::vector<uintptr_t>& updates,
                               const std::vector<uintptr_t>& view_loops) {
        const uintptr_t slot = updates.size() == 1 ? slot_of(game, updates[0]) : 0;
        void* orig = slot ? rtti::patch_slot(slot, 0, reinterpret_cast<void*>(&hooked_camera_update)) : nullptr;
        if (!orig) {
            log("dunia: camera not found (Far Cry 4 integrator: 0 pattern matches; Far Cry 5 camera update: %zu, vtable "
                "slot %s): gyro as right stick",
                updates.size(), slot ? "can't be patched" : "not found");
            state_ = State::Failed;
            return;
        }
        g_camera_update_orig = reinterpret_cast<CameraUpdate>(orig);
        g_layout = &kCameraLayout;
        log("dunia: camera update %s hooked in its vtable slot %s", mem::module_offset(updates[0]).c_str(),
            mem::module_offset(slot).c_str());
        state_ = State::Hooked;
        if (view_loops.empty()) {
            fc5_view_ = reinterpret_cast<uintptr_t>(game) + kFc5ViewStatic;
            zoom_found();
            log("dunia: view FOV through %s (checked on every read)", mem::module_offset(fc5_view_).c_str());
        } else {
            install_zoom(view_loops);
        }
    }
#endif
};

}  // namespace

Engine& engine() {
    static DuniaEngine e;
    return e;
}

}  // namespace gyro4all::dunia
