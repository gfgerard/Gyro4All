// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// RAGE, 32-bit: Grand Theft Auto IV: The Complete Edition (MODLOG 2026-12-06). GTAIV.exe sits next to the game's `pc`
// and `common` folders. Single player only.
//
// The camera (found with WriteWatch and write tests, no debugger): the view's matrix is copied down a chain of camera
// objects (CCamFinal <- CCamGame <- the active camera, each a 0x500-byte object with its matrix at +0x10), and on foot
// the active one is CCamFollowPed. Its update (vtable +0x10) keeps the view's angles in radians: heading at +0x308
// (growing to the left) and pitch at +0x304 (growing up). Each frame it first derives where the view should look from
// the camera's last position (the heading it follows, and a pitch target, a local of the update at [esp+0x1C]), then
// adds the stick's turn rates (+0x30C, +0x310) times the frame's time: the heading's to the heading, the pitch's to the
// target, which the pitch (+0x304) then chases. It clamps the pitch (its only call of that function), and compares each
// angle with the one it kept from the last frame (+0x318, +0x314): a change under 1e-4 rad is undone (the old value put
// back), a larger one is kept as the new old value. Then it builds the matrix from both angles, and the camera's new
// position from the heading and the pitch target.
// A turn written before the update is pulled back (the targets come from the old position), and a pitch written without
// its target too. So the gyro's turn goes in at the pitch clamp, after the stick's step: into both angles of each pair
// (no small change to undo) and the pitch target (from the clamp's caller's frame), and the update builds the view and
// the position from it this same frame.
// Found by RTTI (the vtable), and the code from the pitch target's store to the clamp's call in that update.
//
// Aiming (CCamAimWeapon, vtable +0x10 too): its update calls one step (thiscall, six arguments, ret 0x18) that turns the
// stick into the view. Without a lock-on (its fifth argument 0) it adds the turn to the heading +0x21C and the pitch
// +0x218 (radians, the same senses as on foot); locked on, to offsets from the target, +0x264 (heading) and +0x260
// (pitch), within limits. The update then wraps the heading and builds the view from both. The gyro's turn goes in just
// before that step, where the stick's does. The step also eases the camera's FOV (+0x60, degrees) to 45 minus the
// weapon's zoom (none, or a per-weapon table): the unzoomed and the current FOV for zoom compensation.
// Scopes (CCamFpsWeapon, vtable +0x10): pitch +0x144 and heading +0x148 (radians, the same senses), copied from the
// on-foot camera's while its first-frame flag (+0x16C) is set; then each update adds the stick's rates times the frame's
// time, wraps the heading and clamps both: nothing pulls a turn back, so the gyro's goes in before the update. Its FOV
// is at +0x60 too (eased to the scope's zoom, +0x164).
// Vehicles (CCamFollowVehicle, vtable +0x10; driving and aiming from the vehicle alike): heading +0x194 and pitch +0x190
// (radians, the same senses), with last frame's +0x1AC and +0x1A8 and the same small-change filter as on foot (a function
// of its own, called once, just before the view is built from both angles). The heading's rate follows the vehicle, and
// the pitch chases a target derived each frame, so a turn is pulled back over time, as the stick's is. The gyro's turn
// goes in at that filter, into both angles of each pair. The interior (first-person) view is the same camera in another
// mode: its update skips that filter and keeps the stick's turn in the angles and in a second pair (+0x1B4, +0x1B0),
// so there the gyro's goes into both at the start of the next update. The vehicle camera also aims a drive-by (the weapon out, L1),
// and the gyro turns it only then: while the player's ped runs the drive-by task (CTaskSimpleNewGangDriveBy, its
// per-frame process at vtable +0x44, thiscall with the ped; the player's ped from the game's own lookup). Driving
// otherwise there is no gameplay view: the gyro is off (no right-stick input either, whatever StickFallback says).
// Other cameras (cutscenes, scripted) don't turn: there the gyro stays right-stick input.
#include "rage.hpp"
#include "rage_scan.hpp"

#include "engine.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <string>

namespace gyro4all::rage {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// CCamFollowPed: its update's vtable slot, and the angles (radians) with the ones kept from the last frame.
constexpr uintptr_t kVtUpdate = 0x10;
constexpr uintptr_t kPitch = 0x304, kHeading = 0x308, kLastPitch = 0x314, kLastHeading = 0x318;
// In that update, the pad's pitch step and the clamp's call: `movss [esp+0x1C], xmm2` (the target, plus the stick's
// step); `addss xmm0, xmm3; jmp` (the pitch, plus its pull to the target); the mouse's step; `movss [esi+0x304], xmm0;
// movss xmm0, [esp+?]; sub esp, 8; mov ecx, esi; ...; call <clamp>; mov ecx, esi; call <keep or undo>`. Looked for in
// the update's first 0x1400 bytes; the call at +73. In the clamp, the caller's frame is 4 (return address) + 8 (its two
// float arguments) bytes up, and the target 0x1C above that.
// The `movss xmm0, [esp+?]` between the pitch's store and the `sub esp, 8` isn't compared: Fusion Fix's guided ladder
// camera (its development builds) puts a jump there, which leaves the stack as it was.
constexpr const char* kPitchClamp =
    "F3 0F 11 54 24 1C F3 0F 58 C3 EB ?? F3 0F 10 86 10 03 00 00 F3 0F 59 44 24 ?? F3 0F 58 86 04 03 00 00 "
    "F3 0F 11 86 04 03 00 00 ?? ?? ?? ?? ?? ?? 83 EC 08 8B CE F3 0F 11 44 24 04 F3 0F 10 84 24 ?? ?? ?? ?? "
    "F3 0F 11 04 24 E8 ?? ?? ?? ?? 8B CE E8";
constexpr size_t kClampCall = 73;
constexpr uintptr_t kTargetInClamp = 4 + 8 + 0x1C;
constexpr size_t kUpdateSize = 0x1400;
// The clamp starts by reading the pitch: `movss xmm1, [ecx+0x304]`.
constexpr uint8_t kClampStart[] = {0xF3, 0x0F, 0x10, 0x89, 0x04, 0x03, 0x00, 0x00};
// CCamAimWeapon: its update calls the stick's step (`call <step>; movss xmm0, [edi+0x21C]; and byte [edi+0x1A8], 0xF3`),
// which starts `push ebp; mov ebp, esp; and esp, -16; sub esp, 0x28; push esi; push edi; mov edi, [ebp+8]; mov esi,
// ecx`. Its angles, the lock-on offsets, and the FOV.
constexpr const char* kAimStep = "E8 ?? ?? ?? ?? F3 0F 10 87 1C 02 00 00 80 A7 A8 01 00 00";
constexpr uint8_t kAimStepStart[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x28, 0x56, 0x57, 0x8B, 0x7D, 0x08,
                                     0x8B, 0xF1};
constexpr uintptr_t kAimPitch = 0x218, kAimHeading = 0x21C, kLockPitch = 0x260, kLockHeading = 0x264, kFov = 0x60;
constexpr float kAimFovUnzoomed = 45.0f;
// CCamFollowVehicle: its update calls the small-change filter (`mov ecx, edi; call <filter>; movss xmm0, [edi+0x194];
// sub esp, 8`), which starts by reading the last pitch and the pitch (`movss xmm1, [ecx+0x1A8]; movss xmm2,
// [ecx+0x190]`). Its angles and their last-frame copies.
constexpr const char* kVehicleFilter = "8B CF E8 ?? ?? ?? ?? F3 0F 10 87 94 01 00 00 83 EC 08";
constexpr uint8_t kVehicleFilterStart[] = {0xF3, 0x0F, 0x10, 0x89, 0xA8, 0x01, 0x00, 0x00,
                                           0xF3, 0x0F, 0x10, 0x91, 0x90, 0x01, 0x00, 0x00};
constexpr uintptr_t kVehiclePitch = 0x190, kVehicleHeading = 0x194, kVehicleLastPitch = 0x1A8,
                    kVehicleLastHeading = 0x1AC;
// The interior view's other pair, which follows the stick's turn as the angles do: the update rebuilds the angles from
// it (a turn in the angles alone is lost), so the gyro's turn goes into both.
constexpr uintptr_t kInteriorPitch = 0x1B0, kInteriorHeading = 0x1B4;
constexpr size_t kVehicleUpdateSize = 0x2000;
// The drive-by task's per-frame process (vtable slot), and the player's ped lookup (cdecl, no arguments; the game's
// FindPlayerPed: `call; test al, al; je; cmp byte [..], 0; je; mov eax, [..]; test eax, eax; jle; mov ecx, [..]; push
// eax; call; test eax, eax; jne; push 0; call; add esp, 4; ret`).
constexpr uintptr_t kVtTaskProcess = 0x44;
constexpr const char* kFindPlayerPed =
    "E8 ?? ?? ?? ?? 84 C0 74 ?? 80 3D ?? ?? ?? ?? 00 74 ?? A1 ?? ?? ?? ?? 85 C0 7E ?? 8B 0D ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? "
    "85 C0 75 ?? 6A 00 E8 ?? ?? ?? ?? 83 C4 04 C3";
// CCamFpsWeapon: its angles and first-frame flag.
constexpr uintptr_t kScopePitch = 0x144, kScopeHeading = 0x148, kScopeFirstFrame = 0x16C;
// The drive-by's view (GyroLib settings context).
constexpr uint32_t kDriveByView = 2;
// No update for this long: not on foot (or no gameplay camera at all).
constexpr ULONGLONG kIdleMs = 100;
// A camera not updated for this long (seconds) takes no turn made meanwhile.
constexpr double kStaleCamera = 0.1;
constexpr double kRadians = std::numbers::pi / 180.0;

using Update_t = uint8_t(__fastcall*)(void* camera, void* edx);
using Clamp_t = void(__fastcall*)(void* camera, void* edx, float up, float down);
using AimStep_t = void(__fastcall*)(void* camera, void* edx, void* pad, void* a2, void* a3, float scale, uint32_t locked,
                                    uint32_t a6);

enum class Stage { Waiting, Ready, Failed };
Stage g_stage = Stage::Waiting;
std::string g_why = "not looked for yet";
Update_t g_update = nullptr;
Clamp_t g_clamp = nullptr;
Update_t g_aim_update = nullptr;
AimStep_t g_aim_step = nullptr;
Update_t g_scope_update = nullptr;
Update_t g_vehicle_update = nullptr;
using Filter_t = void(__fastcall*)(void* camera, void* edx);
Filter_t g_vehicle_filter = nullptr;
using TaskProcess_t = int(__fastcall*)(void* task, void* edx, void* ped);
TaskProcess_t g_driveby_process = nullptr;
using FindPlayerPed_t = void*(__cdecl*)();
FindPlayerPed_t g_find_player_ped = nullptr;
std::atomic<ULONGLONG> g_last_driveby{0};
std::atomic<bool> g_driveby_seen{false};
Engine::FrameFn g_frame = nullptr;  // the core's gyro frame (Engine::extra_frames; game thread only)

// The gyro's turn so far (radians, the camera's senses), from apply(); the camera's update takes what it hasn't yet.
std::atomic<double> g_heading{0}, g_pitch{0};
// How much of the gyro's turn a camera has taken, one record per camera class: while the game blends two cameras (into
// aiming and out of it) both update each frame, and both take the turn. The camera's update thread only.
struct Taken {
    uintptr_t camera = 0;  // the camera that took the last turn
    double heading = 0, pitch = 0;
    LONGLONG counter = 0;
};
Taken g_follow_taken, g_aim_taken, g_scope_taken, g_vehicle_taken;
uintptr_t g_updating = 0;  // the camera whose update runs now, until its clamp (or aim step) takes the turn
LONGLONG g_frequency = 1;

std::atomic<ULONGLONG> g_last_update{0}, g_last_aim{0}, g_last_scope{0}, g_last_vehicle{0};
std::atomic<uint32_t> g_updates{0}, g_turns{0}, g_aim_updates{0}, g_aim_turns{0}, g_scope_updates{0}, g_scope_turns{0},
    g_vehicle_updates{0}, g_vehicle_turns{0};
std::atomic<float> g_aim_fov{0}, g_scope_fov{0};  // the aiming camera's and the scope's FOV after their last update

void add(uintptr_t camera, uintptr_t angle, uintptr_t last, double turn) {
    float a = 0, b = 0;
    if (!mem::rd(camera + angle, a) || !mem::rd(camera + last, b)) return;
    a = float(a + turn);
    b = float(b + turn);
    if (!std::isfinite(a) || !std::isfinite(b)) return;
    mem::guarded_store(camera + angle, &a, sizeof a);
    mem::guarded_store(camera + last, &b, sizeof b);
}

// The gyro's turn since the camera last took one (radians): none for another camera, or one not updated for a while.
void take_turn(Taken& taken, uintptr_t camera, double& turn_heading, double& turn_pitch) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    const double heading = g_heading.load(), pitch = g_pitch.load();
    if (camera != taken.camera || double(now.QuadPart - taken.counter) / double(g_frequency) > kStaleCamera) {
        taken.camera = camera;
        taken.heading = heading;
        taken.pitch = pitch;
    }
    taken.counter = now.QuadPart;
    turn_heading = heading - taken.heading;
    turn_pitch = pitch - taken.pitch;
    taken.heading = heading;
    taken.pitch = pitch;
}

void add(uintptr_t address, double turn) {
    float a = 0;
    if (!mem::rd(address, a)) return;
    a = float(a + turn);
    if (std::isfinite(a)) mem::guarded_store(address, &a, sizeof a);
}

// After the stick's step, before the clamp: the gyro's turn since the last update.
void __fastcall hk_clamp(void* camera_ptr, void* edx, float up, float down) {
    const auto camera = reinterpret_cast<uintptr_t>(camera_ptr);
    const auto target = reinterpret_cast<uintptr_t>(_AddressOfReturnAddress()) + kTargetInClamp;
    if (camera == g_updating) {
        g_updating = 0;
        double turn_heading = 0, turn_pitch = 0;
        take_turn(g_follow_taken, camera, turn_heading, turn_pitch);
        if (turn_heading != 0 || turn_pitch != 0) {
            add(camera, kHeading, kLastHeading, turn_heading);
            add(camera, kPitch, kLastPitch, turn_pitch);
            // The target within the clamp's limits (up, -down), as the update keeps it.
            float t = 0;
            if (turn_pitch != 0 && mem::rd(target, t)) {
                t = std::clamp(float(t + turn_pitch), -down, up);
                if (std::isfinite(t)) mem::guarded_store(target, &t, sizeof t);
            }
            ++g_turns;
        }
    }
    g_clamp(camera_ptr, edx, up, down);
}

uint8_t __fastcall hk_update(void* camera_ptr, void* edx) {
    if (g_frame) g_frame();  // the gyro's turn up to now (on the game thread)
    const uintptr_t outer = g_updating;  // a camera updated from inside another's update (a blend)
    g_updating = reinterpret_cast<uintptr_t>(camera_ptr);
    ++g_updates;
    g_last_update = GetTickCount64();
    const uint8_t result = g_update(camera_ptr, edx);
    g_updating = outer;
    return result;
}

// Aiming: the gyro's turn goes in where the stick's step adds its own, free (heading, pitch) or locked on (the offsets).
void __fastcall hk_aim_step(void* camera_ptr, void* edx, void* pad, void* a2, void* a3, float scale, uint32_t locked,
                            uint32_t a6) {
    const auto camera = reinterpret_cast<uintptr_t>(camera_ptr);
    if (camera == g_updating) {
        g_updating = 0;
        double turn_heading = 0, turn_pitch = 0;
        take_turn(g_aim_taken, camera, turn_heading, turn_pitch);
        if (turn_heading != 0 || turn_pitch != 0) {
            add(camera + ((locked & 0xFF) ? kLockHeading : kAimHeading), turn_heading);
            add(camera + ((locked & 0xFF) ? kLockPitch : kAimPitch), turn_pitch);
            ++g_aim_turns;
        }
    }
    g_aim_step(camera_ptr, edx, pad, a2, a3, scale, locked, a6);
    float fov = 0;
    if (mem::rd(camera + kFov, fov) && std::isfinite(fov)) g_aim_fov = fov;
}

uint8_t __fastcall hk_aim_update(void* camera_ptr, void* edx) {
    if (g_frame) g_frame();
    const uintptr_t outer = g_updating;  // a camera updated from inside another's update (a blend)
    g_updating = reinterpret_cast<uintptr_t>(camera_ptr);
    ++g_aim_updates;
    g_last_aim = GetTickCount64();
    const uint8_t result = g_aim_update(camera_ptr, edx);
    g_updating = outer;
    return result;
}

uint8_t __fastcall hk_scope_update(void* camera_ptr, void* edx) {
    if (g_frame) g_frame();
    const auto camera = reinterpret_cast<uintptr_t>(camera_ptr);
    ++g_scope_updates;
    g_last_scope = GetTickCount64();
    double turn_heading = 0, turn_pitch = 0;
    take_turn(g_scope_taken, camera, turn_heading, turn_pitch);
    uint8_t first = 1;
    if ((turn_heading != 0 || turn_pitch != 0) && mem::rd(camera + kScopeFirstFrame, first) && !first) {
        add(camera + kScopeHeading, turn_heading);
        add(camera + kScopePitch, turn_pitch);
        ++g_scope_turns;
    }
    const uint8_t result = g_scope_update(camera_ptr, edx);
    float fov = 0;
    if (mem::rd(camera + kFov, fov) && std::isfinite(fov)) g_scope_fov = fov;
    return result;
}

// Vehicles: the gyro's turn goes in before the small-change filter, into each angle and its last-frame copy. The
// interior (first-person) view's update doesn't call that filter: there the stick's turn stays in the angles alone (its
// last-frame copies don't follow), so the gyro's goes into them at the start of the next update.
std::atomic<uint32_t> g_interior_turns{0};
bool g_vehicle_filtered = false;      // the filter ran during the current update
uintptr_t g_vehicle_unfiltered = 0;   // the camera whose last update didn't run it (game thread only)

// The gyro's turn for the vehicle camera, kept only during the player's drive-by: driving, it is taken (nothing piles
// up) and dropped.
bool take_vehicle_turn(uintptr_t camera, double& heading, double& pitch) {
    take_turn(g_vehicle_taken, camera, heading, pitch);
    return GetTickCount64() - g_last_driveby.load() <= kIdleMs && (heading != 0 || pitch != 0);
}

void __fastcall hk_vehicle_filter(void* camera_ptr, void* edx) {
    const auto camera = reinterpret_cast<uintptr_t>(camera_ptr);
    if (camera == g_updating) {
        g_updating = 0;
        g_vehicle_filtered = true;
        double turn_heading = 0, turn_pitch = 0;
        if (take_vehicle_turn(camera, turn_heading, turn_pitch)) {
            add(camera, kVehicleHeading, kVehicleLastHeading, turn_heading);
            add(camera, kVehiclePitch, kVehicleLastPitch, turn_pitch);
            ++g_vehicle_turns;
        }
    }
    g_vehicle_filter(camera_ptr, edx);
}

uint8_t __fastcall hk_vehicle_update(void* camera_ptr, void* edx) {
    if (g_frame) g_frame();
    const uintptr_t outer = g_updating;
    g_updating = reinterpret_cast<uintptr_t>(camera_ptr);
    ++g_vehicle_updates;
    g_last_vehicle = GetTickCount64();
    const auto camera = reinterpret_cast<uintptr_t>(camera_ptr);
    if (camera == g_vehicle_unfiltered) {
        double turn_heading = 0, turn_pitch = 0;
        if (take_vehicle_turn(camera, turn_heading, turn_pitch)) {
            add(camera + kVehicleHeading, turn_heading);
            add(camera + kVehiclePitch, turn_pitch);
            add(camera + kInteriorHeading, turn_heading);
            add(camera + kInteriorPitch, turn_pitch);
            ++g_vehicle_turns;
            ++g_interior_turns;
        }
    }
    const bool outer_filtered = g_vehicle_filtered;
    g_vehicle_filtered = false;
    const uint8_t result = g_vehicle_update(camera_ptr, edx);
    g_vehicle_unfiltered = g_vehicle_filtered ? 0 : camera;
    g_vehicle_filtered = outer_filtered;
    g_updating = outer;
    return result;
}

// The player's drive-by: the weapon is out in a vehicle.
int __fastcall hk_driveby_process(void* task, void* edx, void* ped) {
    if (ped && ped == g_find_player_ped()) {
        g_last_driveby = GetTickCount64();
        if (!g_driveby_seen.exchange(true)) log("gta4: the player's drive-by task runs: the gyro turns the vehicle camera");
    }
    return g_driveby_process(task, edx, ped);
}

// The drive-by task's process and the player's ped lookup; "" when hooked, else why not.
std::string hook_driveby() {
    const uintptr_t vtable = find_vtable(".?AVCTaskSimpleNewGangDriveBy@@");
    const uintptr_t process = vtable ? mem::rdp(vtable + kVtTaskProcess, 1) : 0;
    if (!process) return "CTaskSimpleNewGangDriveBy's vtable not found (RTTI)";
    g_find_player_ped = reinterpret_cast<FindPlayerPed_t>(find_one("FindPlayerPed", kFindPlayerPed));
    if (!g_find_player_ped) return "the player's ped lookup not found";
    if (!hooks::hook_function(reinterpret_cast<void*>(process), reinterpret_cast<void*>(&hk_driveby_process),
                              reinterpret_cast<void**>(&g_driveby_process)))
        return "can't hook the drive-by task";
    log("gta4: CTaskSimpleNewGangDriveBy's process %s and FindPlayerPed %s found: the gyro turns the vehicle camera only "
        "during the player's drive-by",
        mem::module_offset(process).c_str(),
        mem::module_offset(reinterpret_cast<uintptr_t>(g_find_player_ped)).c_str());
    return {};
}

// CCamFollowVehicle's update and small-change filter; "" when hooked, else why not.
std::string hook_vehicle() {
    const uintptr_t vtable = find_vtable(".?AVCCamFollowVehicle@@");
    const uintptr_t update = vtable ? mem::rdp(vtable + kVtUpdate, 1) : 0;
    if (!update) return "CCamFollowVehicle's vtable not found (RTTI)";
    std::vector<uint8_t> code, mask;
    mem::parse_pattern(kVehicleFilter, code, mask);
    const std::vector<mem::Range> body{mem::Range{update, update + kVehicleUpdateSize}};
    const std::vector<uintptr_t> hits = mem::find_pattern(body, code.data(), mask.data(), code.size());
    const uintptr_t filter = hits.size() == 1 ? call_target(hits.front() + 2) : 0;
    uint8_t start[sizeof kVehicleFilterStart] = {};
    if (!filter || !mem::rd(filter, start) || std::memcmp(start, kVehicleFilterStart, sizeof start) != 0)
        return std::format("CCamFollowVehicle's update ({}) doesn't call its angle filter as known",
                           mem::module_offset(update));
    if (!hooks::hook_function(reinterpret_cast<void*>(filter), reinterpret_cast<void*>(&hk_vehicle_filter),
                              reinterpret_cast<void**>(&g_vehicle_filter)))
        return "can't hook CCamFollowVehicle's angle filter";
    if (!hooks::hook_function(reinterpret_cast<void*>(update), reinterpret_cast<void*>(&hk_vehicle_update),
                              reinterpret_cast<void**>(&g_vehicle_update)))
        return "can't hook CCamFollowVehicle's update";
    log("gta4: CCamFollowVehicle's vtable %s, its update %s and angle filter %s hooked: the gyro turns the vehicle "
        "camera (heading +0x194, pitch +0x190)",
        mem::module_offset(vtable).c_str(), mem::module_offset(update).c_str(), mem::module_offset(filter).c_str());
    return {};
}

// CCamFpsWeapon's update; "" when hooked, else why not.
std::string hook_scope() {
    const uintptr_t vtable = find_vtable(".?AVCCamFpsWeapon@@");
    const uintptr_t update = vtable ? mem::rdp(vtable + kVtUpdate, 1) : 0;
    if (!update) return "CCamFpsWeapon's vtable not found (RTTI)";
    if (!hooks::hook_function(reinterpret_cast<void*>(update), reinterpret_cast<void*>(&hk_scope_update),
                              reinterpret_cast<void**>(&g_scope_update)))
        return "can't hook CCamFpsWeapon's update";
    log("gta4: CCamFpsWeapon's vtable %s and update %s hooked: the gyro turns scopes (heading +0x148, pitch +0x144), FOV "
        "+0x60 for zoom compensation",
        mem::module_offset(vtable).c_str(), mem::module_offset(update).c_str());
    return {};
}

// CCamAimWeapon's update and stick step; "" when hooked, else why not (the on-foot camera works without it).
std::string hook_aim() {
    const uintptr_t vtable = find_vtable(".?AVCCamAimWeapon@@");
    const uintptr_t update = vtable ? mem::rdp(vtable + kVtUpdate, 1) : 0;
    if (!update) return "CCamAimWeapon's vtable not found (RTTI)";
    std::vector<uint8_t> code, mask;
    mem::parse_pattern(kAimStep, code, mask);
    const std::vector<mem::Range> body{mem::Range{update, update + kUpdateSize}};
    const std::vector<uintptr_t> hits = mem::find_pattern(body, code.data(), mask.data(), code.size());
    const uintptr_t step = hits.size() == 1 ? call_target(hits.front()) : 0;
    uint8_t start[sizeof kAimStepStart] = {};
    if (!step || !mem::rd(step, start) || std::memcmp(start, kAimStepStart, sizeof start) != 0)
        return std::format("CCamAimWeapon's update ({}) doesn't call its stick step as known", mem::module_offset(update));
    if (!hooks::hook_function(reinterpret_cast<void*>(step), reinterpret_cast<void*>(&hk_aim_step),
                              reinterpret_cast<void**>(&g_aim_step)))
        return "can't hook CCamAimWeapon's stick step";
    if (!hooks::hook_function(reinterpret_cast<void*>(update), reinterpret_cast<void*>(&hk_aim_update),
                              reinterpret_cast<void**>(&g_aim_update)))
        return "can't hook CCamAimWeapon's update";
    log("gta4: CCamAimWeapon's vtable %s, its update %s and stick step %s hooked: the gyro turns the aiming camera "
        "(heading +0x21C, pitch +0x218; locked on +0x264, +0x260), FOV +0x60 for zoom compensation",
        mem::module_offset(vtable).c_str(), mem::module_offset(update).c_str(), mem::module_offset(step).c_str());
    return {};
}

void fail(std::string why) {
    g_stage = Stage::Failed;
    g_why = std::move(why);
    log("gta4: %s; the gyro goes to the game as right-stick input", g_why.c_str());
}

void resolve() {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    g_frequency = frequency.QuadPart;
    const uintptr_t vtable = find_vtable(".?AVCCamFollowPed@@");
    const uintptr_t update = vtable ? mem::rdp(vtable + kVtUpdate, 1) : 0;
    if (!update) return fail("CCamFollowPed's vtable not found (RTTI)");
    std::vector<uint8_t> code, mask;
    mem::parse_pattern(kPitchClamp, code, mask);
    const std::vector<mem::Range> body{mem::Range{update, update + kUpdateSize}};
    const std::vector<uintptr_t> hits = mem::find_pattern(body, code.data(), mask.data(), code.size());
    const uintptr_t clamp = hits.size() == 1 ? call_target(hits.front() + kClampCall) : 0;
    uint8_t start[sizeof kClampStart] = {};
    if (!clamp || !mem::rd(clamp, start) || std::memcmp(start, kClampStart, sizeof start) != 0)
        return fail(std::format("CCamFollowPed's update ({}) doesn't clamp its pitch at +0x304 as known (another build?)",
                                mem::module_offset(update)));
    if (!hooks::hook_function(reinterpret_cast<void*>(clamp), reinterpret_cast<void*>(&hk_clamp),
                              reinterpret_cast<void**>(&g_clamp)))
        return fail("can't hook CCamFollowPed's pitch clamp");
    if (!hooks::hook_function(reinterpret_cast<void*>(update), reinterpret_cast<void*>(&hk_update),
                              reinterpret_cast<void**>(&g_update)))
        return fail("can't hook CCamFollowPed's update");
    g_stage = Stage::Ready;
    g_why.clear();
    if (const std::string why = hook_aim(); !why.empty()) log("gta4: %s; aiming gets the gyro as right-stick input", why.c_str());
    if (const std::string why = hook_scope(); !why.empty()) log("gta4: %s; scopes get the gyro as right-stick input", why.c_str());
    if (std::string why = hook_driveby(); !why.empty()) {
        log("gta4: %s; the vehicle camera isn't hooked (the gyro as right-stick input there)", why.c_str());
    } else if (why = hook_vehicle(); !why.empty()) {
        log("gta4: %s; vehicles get the gyro as right-stick input", why.c_str());
    }
    log("gta4: CCamFollowPed's vtable %s, its update %s and pitch clamp %s hooked: the gyro turns the on-foot camera "
        "(heading +0x308, pitch +0x304); other cameras get it as right-stick input",
        mem::module_offset(vtable).c_str(), mem::module_offset(update).c_str(), mem::module_offset(clamp).c_str());
}

class Gta4Engine final : public Engine {
public:
    const char* name() const override { return "RAGE"; }

    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        const std::wstring dir = exe_path.substr(0, slash), exe = exe_path.substr(slash + 1);
        return _wcsicmp(exe.c_str(), L"GTAIV.exe") == 0 && exists(dir + L"\\pc") && exists(dir + L"\\common");
    }

    void configure() override {}

    void extra_frames(FrameFn frame) override { g_frame = frame; }

    // The drive-by has a view of its own, with no parent (none of the default's settings): in a vehicle the triggers
    // drive, so its activation (an L2 hold on foot is the brake there) is set apart: by default a hold of L1, the
    // drive-by's own aim button (GL_HOLD, activation.button = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER 9 + 1).
    std::vector<ViewInfo> views() const override {
        return {{1, "Default", 0, true},
                {kDriveByView, "Drive-by", 0, false, {{"gyro.activation", 3}, {"activation.button", 10}}}};
    }

    // On foot (CCamFollowPed updating) or aiming (CCamAimWeapon): the default view, turned in memory, with the aiming
    // camera's FOV for zoom compensation. Otherwise the gyro as right stick, as before this module (vehicles, scopes and
    // menus aren't told apart yet).
    EngineFrame read_frame() override {
        if (g_stage == Stage::Waiting) resolve();
        EngineFrame f;
        f.in_game = true;
        f.view_id = 1;
        const ULONGLONG now = GetTickCount64();
        const bool ready = g_stage == Stage::Ready;
        const bool scope = ready && g_scope_update && now - g_last_scope.load() <= kIdleMs;
        const bool aiming = ready && !scope && g_aim_update && now - g_last_aim.load() <= kIdleMs;
        const bool on_foot = ready && !scope && !aiming && now - g_last_update.load() <= kIdleMs;
        const bool in_vehicle = ready && !scope && !aiming && !on_foot && g_vehicle_update &&
                                now - g_last_vehicle.load() <= kIdleMs;
        const bool vehicle = in_vehicle && now - g_last_driveby.load() <= kIdleMs;
        // Driving without a drive-by: no gameplay view, so the gyro is off (not right-stick input either: it would
        // swing the camera around the vehicle).
        const bool driving = in_vehicle && !vehicle;
        f.no_camera = !scope && !aiming && !on_foot && !vehicle && !driving;
        if (vehicle) f.view_id = kDriveByView;
        if (driving) f.view_id = 0;
        f.target = scope     ? "CCamFpsWeapon"
                   : aiming  ? "CCamAimWeapon"
                   : on_foot ? "CCamFollowPed"
                   : vehicle ? "CCamFollowVehicle"
                   : ready   ? "another camera (gyro as right stick)"
                             : "no camera hook (gyro as right stick)";
        const float fov = scope ? g_scope_fov.load() : aiming ? g_aim_fov.load() : 0.0f;
        if (!vehicle) f.zoom_fov = ZoomFov{kAimFovUnzoomed, kAimFovUnzoomed};
        if (fov > 1.0f && fov <= kAimFovUnzoomed) f.zoom_fov = ZoomFov{fov, kAimFovUnzoomed};
        const int state = scope ? 3 : aiming ? 2 : on_foot ? 1 : vehicle ? 4 : driving ? 5 : 0;
        if (state != state_) {
            state_ = state;
            log("gta4: %s", scope     ? "CCamFpsWeapon updates: the gyro turns it"
                            : aiming  ? "CCamAimWeapon updates: the gyro turns it"
                            : on_foot ? "CCamFollowPed updates: the gyro turns it"
                            : vehicle ? "drive-by: the gyro turns CCamFollowVehicle"
                            : driving ? "driving (no drive-by): the gyro is off"
                                      : "no hooked camera updates (cutscene, script): the gyro goes to the game as "
                                        "right-stick input");
        }
        return f;
    }

    // Degrees, the gyro's senses (pitch up, yaw right), to the camera's (radians, heading left, pitch up).
    bool apply(double pitch, double yaw) override {
        if (g_stage != Stage::Ready) return false;
        g_heading.fetch_add(-yaw * kRadians);
        g_pitch.fetch_add(pitch * kRadians);
        return true;
    }

    std::string status_scene() const override {
        if (g_stage != Stage::Ready) return "view=default (gta4: " + g_why + ")";
        return std::format("view=default gta4: CCamFollowPed updates {}, {} turned by the gyro; CCamAimWeapon updates {}, "
                           "{} turned, fov {:.1f}; CCamFpsWeapon updates {}, {} turned, fov {:.1f}; CCamFollowVehicle "
                           "updates {}, {} turned ({} in the interior view)",
                           g_updates.load(), g_turns.load(), g_aim_updates.load(), g_aim_turns.load(), g_aim_fov.load(),
                           g_scope_updates.load(), g_scope_turns.load(), g_scope_fov.load(), g_vehicle_updates.load(),
                           g_vehicle_turns.load(), g_interior_turns.load());
    }

    void status_details() override {
        g_updates = g_turns = g_aim_updates = g_aim_turns = g_scope_updates = g_scope_turns = g_vehicle_updates =
            g_vehicle_turns = g_interior_turns = 0;
    }

private:
    int state_ = 0;
};

}  // namespace

Engine& gta4_engine() {
    static Gta4Engine e;
    return e;
}

}  // namespace gyro4all::rage
