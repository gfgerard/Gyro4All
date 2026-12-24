// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// PlatinumGames' engine, 32-bit: Vanquish (2017 PC port, Vanquish.exe, D3D9, data in data\*.cpk; MODLOG 2026-11-28,
// found with camtrace in the build whose PE timestamp is 0x591EF281). The exe has a fixed image base and plain code.
// The addresses below are that build's; none is used as is: each is read from the game's code by signature at start
// (resolve(), MODLOG 2026-12-05), so another build with the same code matches, and one without it gets the stick.
//
// The camera: a static C++ object at exe+0xbd93f0 (the render camera: view matrix +0x130, eye +0x230, look-at +0x240,
// FOV +0x114). Its update builds the goal eye and look-at from the followed node and offsets rotated by the view angles,
// and eases the eye and look-at toward them. The angles (float radians; x pitch, growing looking up; y yaw, growing
// turning left; z 0) live at +0x2bd0: the source, a write there is kept and the view follows. +0x2be0 eases toward them
// within a few frames; the gyro turns both, so its turn isn't delayed by that easing. Zoom compensation reads the
// render camera's vertical FOV (+0x114, float radians, 45 degrees unzoomed) against 45 degrees or ZoomReferenceFOV=. It
// follows the camera's own FOV (+0x2af4) except in the sniper rifle's second zoom step: that one stays at 10 degrees
// while the render camera goes on to 2 (MODLOG 2026-12-13).
//
// The camera's mode (+0x2c20, int; the camera's update copies it to +0x2c24): 0 = the orbit camera above (also when
// aiming), 2 = a camera that follows a node of the scene (the mounted machine gun turret: the character turns the
// turret, the view follows its bone, the angles above don't move it); the code also tests 4. The gyro turns the angles
// in mode 0; in other modes it goes to the game as right-stick input (the core's stick fallback), except on the turret.
//
// The turret: its object (heap, no static pointer to it) keeps its own angles, float radians: +0x6d84 pitch (clamped by
// the game) and +0x6d88 yaw (grows turning left, clamped at 70 degrees each side). The player's turret input (exe+0x152f65
// on, the right stick of the game's pad object exe+0xbd8078 +0x18/+0x1c) adds the stick to them through two thiscall
// methods with one float argument (ret 4): exe+0x4a1580 (pitch, called from exe+0x1530f4) and exe+0x4a1650 (yaw, from
// exe+0x153107). Both are hooked: called from those two places, the gyro's pending turn goes into the angle right before
// the method adds the stick and applies the game's own limits. The input chain to there: XInput pad 0 -> pad array
// exe+0xd334b0 (0x30 per pad, sticks scaled to +-1000, right stick +0x18) -> its copy exe+0xd33570 -> exe+0xbd8078.
//
// Aiming (L2): during the aim-in transition (under half a second) a player state method (exe+0x13c980, thiscall, four
// stack arguments, ret 0x10) sets the angles itself, from a point it aims at: the direction to [this+0x110] (one branch,
// stores at exe+0x13daea/0x13db12) or [this+0x15b0] (the other, exe+0x13dd75/0x13dd9d). That point eases toward a target
// which follows the camera, so a turn written into the angles is lost (the point pulls them back), and one added after
// each of the method's writes is counted again through the target. The method is hooked: while it sets the angles, the
// gyro's turn is turned into both points instead (about the view's origin, found from the angles and the player's
// position [[this+0x40]+0x50]), right before the method runs, once each turn. In cover (L2 and R2) a second method does
// the same (exe+0x13ddc0, same signature, points and branches; its [this+0x15b0] branch runs on a timer, 1 to 3 s): it
// gets the same hook.
//
// Scripted cameras with a free look (the first-person shooting of the last scene; MODLOG 2026-12-13): the mode stays 0, but
// a camera method (exe+0x1b8400, thiscall, no arguments) sets the view from the scene's own eye and look-at every frame, and
// the angles follow it, so a turn written there is lost. While +0x2968 is set, it adds the right stick to a look offset
// (+0x2940 pitch, +0x2944 yaw, float radians, growing looking down and turning right) and clamps it to the scene's limits
// (+0x2950/+0x2954). The method is hooked: the gyro's pending turn goes into that offset right before it runs.
#include "platinum.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>
#include <intrin.h>

#include <cmath>
#include <cstdint>
#include <atomic>
#include <cstring>
#include <format>
#include <mutex>
#include <string>
#include <vector>

namespace gyro4all::platinum {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

constexpr double kPi = 3.14159265358979323846;
// In the camera object, from its angles (found by signature): their eased copy (+0x2be0), the render camera's FOV
// (+0x114), the camera's own FOV (+0x2af4) and the camera's mode (+0x2c20), as offsets from the angles (+0x2bd0).
constexpr intptr_t kEasedFromAngles = 0x10, kRenderFovFromAngles = -0x2ABC, kFovFromAngles = -0xDC,
                   kModeFromAngles = 0x50;
// The gyro keeps the pitch within this (radians, 74 degrees); the game's own limit is not known yet.
constexpr float kMaxPitch = 1.3f;
constexpr double kDefaultFov = 45;  // vertical degrees, the unzoomed reference without ZoomReferenceFOV=
constexpr ULONGLONG kOverrideMs = 100;
// A yaw no game writes (a quiet NaN with a payload): left in place by the method when it didn't set the angles.
constexpr uint32_t kYawSentinel = 0x7FC0A5A5;
constexpr int32_t kTurretMode = 2;

// Signatures (MODLOG 2026-12-05).
// The aim methods' angle stores: movss [pitch],xmm0; movss xmm0,[esp+d8]; cvtps2pd; addsd xmm0,[pi]; push ecx;
// cvtpd2ps; movss [esp],xmm0; call (wrap); fstp [yaw]. Four in the build above, two in each method.
constexpr char kAngleStore[] = "F3 0F 11 05 ?? ?? ?? ?? F3 0F 10 44 24 ?? 0F 5A C0 F2 0F 58 05 ?? ?? ?? ?? 51 66 0F 5A C0 "
                               "F3 0F 11 04 24 E8 ?? ?? ?? ?? D9 1D";
constexpr size_t kAngleStorePitch = 4, kAngleStoreYaw = 42;  // where the stores' addresses are
// A method's start (int3 padding; push ebp; mov ebp,esp; and esp,-16; sub esp,imm32; mov eax,[cookie]), searched back
// from a store within kMethodReach.
constexpr char kMethodStart[] = "CC 55 8B EC 83 E4 F0 81 EC ?? ?? 00 00 A1";
constexpr size_t kMethodReach = 0x2000;
// In each aim method: the copy of the aim point A to B (fld [esi+A]; fstp [esi+B]; lea edi,[esi+A], or with the lea
// second) and the player's position (mov eax,[esi+player]; movss xmm0,[edi]; movss xmm1,[eax+pos]; movss xmm2,...).
constexpr char kPointCopy1[] = "D9 86 ?? ?? 00 00 D9 9E ?? ?? 00 00 8D BE ?? ?? 00 00";  // A at +2, B at +8
constexpr char kPointCopy2[] = "D9 86 ?? ?? 00 00 8D BE ?? ?? 00 00 D9 9E ?? ?? 00 00";  // A at +2, B at +14
constexpr char kPlayerPos[] = "8B 46 ?? F3 0F 10 07 F3 0F 10 48 ?? F3 0F 10 50";         // player at +2, pos at +11
constexpr size_t kMethodSpan = 0x1800;
// The player's turret input: invert-axis flag, then the pitch and yaw calls (exe+0x1530d7 in the build above).
constexpr char kTurretSite[] = "80 3D ?? ?? ?? ?? 00 74 0C F3 0F 5A C9 F2 0F 59 C8 66 0F 5A C9 51 8B CE F3 0F 11 0C 24 "
                               "E8 ?? ?? ?? ?? F3 0F 10 44 24 ?? 51 8B CE F3 0F 11 04 24 E8 ?? ?? ?? ??";
constexpr size_t kTurretSitePitchCall = 29, kTurretSiteYawCall = 48;
// The turret's methods (one float, ret 4), each adding to its angle at +field (read from the code).
constexpr char kTurretPitchCode[] = "F3 0F 10 0D ?? ?? ?? ?? 56 8B F1 F3 0F 10 86 ?? ?? 00 00 0F 5A C0 0F 5A C9 F2 0F 59 C1 "
                                    "F3 0F 10 4C 24 08 66 0F 5A C0 F3 0F 5A C0 0F 5A C9 F2 0F 59 C1 F3 0F 10 8E ?? ?? 00 00";
constexpr size_t kTurretPitchField = 54;
constexpr char kTurretYawCode[] = "51 F3 0F 10 15 ?? ?? ?? ?? 56 8B F1 F3 0F 10 86 ?? ?? 00 00 F3 0F 10 8E ?? ?? 00 00";
constexpr size_t kTurretYawField = 16;
// The scripted camera's method, and in it: the free look's flag (cmp [esi+flag],0; je; movq xmm0,[pad]) and the stick added
// to the look's pitch and yaw (movss xmm1,[esi+field]; cvtss2sd; cvtps2pd; je).
constexpr char kLookMethod[] = "55 8B EC 83 E4 F0 81 EC ?? ?? 00 00 A1 ?? ?? ?? ?? 33 C4 89 84 24 ?? ?? 00 00 53 56 8B F1 "
                               "83 BE ?? ?? 00 00 00 57 0F 84 ?? ?? ?? ?? F3 0F 10 86 ?? ?? 00 00 F3 0F 10 8E";
constexpr char kLookFlag[] = "83 BE ?? ?? 00 00 00 0F 84 ?? ?? ?? ?? F3 0F 7E 05";
constexpr char kLookPitch[] = "F3 0F 10 8E ?? ?? 00 00 F3 0F 5A DB 0F 5A C9 74";
constexpr char kLookYaw[] = "F3 0F 10 8E ?? ?? 00 00 F3 0F 5A C0 0F 5A C9 74";
constexpr size_t kLookSpan = 0x940;
// A field offset read from code is believed only below this (the turret's are about 0x6d80, the aim points 0x15b0).
constexpr uint32_t kMaxField = 0x10000;

uintptr_t exe_base() { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)); }

DWORD exe_timestamp() {
    const uintptr_t base = exe_base();
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return nt->FileHeader.TimeDateStamp;
}

std::vector<uintptr_t> find_in(uintptr_t from, size_t len, const char* pattern) {
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(pattern, bytes, mask);
    const std::vector<mem::Range> where =
        len ? std::vector<mem::Range>{mem::Range{from, from + len}} : mem::code_sections(exe_base());
    return mem::find_pattern(where, bytes.data(), mask.data(), bytes.size());
}
std::vector<uintptr_t> find_code(const char* pattern) { return find_in(0, 0, pattern); }

template <typename T> T rd_or(uintptr_t at, T fallback = {}) {
    T v = fallback;
    return mem::rd(at, v) ? v : fallback;
}
uintptr_t call_target(uintptr_t call) { return call + 5 + rd_or<int32_t>(call + 1); }

// What resolve() read from the game's code; set before any hook is installed, read-only afterwards.
uintptr_t g_angles = 0, g_eased = 0, g_render_fov = 0, g_fov = 0, g_mode = 0;
uintptr_t g_turret_pitch_ret = 0, g_turret_yaw_ret = 0, g_turret_pitch_field = 0, g_turret_yaw_field = 0;
struct AimMethod {
    uintptr_t at = 0, point_a = 0, point_b = 0, player = 0, pos = 0;  // object offsets read from its code
};

bool sane_angles(const float a[2]) {
    return std::isfinite(a[0]) && std::isfinite(a[1]) && std::fabs(a[0]) < 3.2f && std::fabs(a[1]) < 1.0e4f;
}

// The gyro's turn not yet given to the aim transition (radians, the game's senses), and when the method last set the
// angles.
std::mutex g_lock;
float g_offset_pitch = 0, g_offset_yaw = 0;
std::atomic<ULONGLONG> g_override_tick{0};
std::atomic<uint32_t> g_overrides{0};

// The gyro's turn not yet given to the turret (radians, the game's senses), and when the player's turret input last ran.
float g_turret_pitch = 0, g_turret_yaw = 0;
std::atomic<ULONGLONG> g_turret_tick{0};

using TurretAngle_t = void(__fastcall*)(void* self, void* edx, float delta);
TurretAngle_t g_turret_pitch_fn = nullptr, g_turret_yaw_fn = nullptr;

// Adds a pending turn to the turret's angle at +field when the player's input calls, before the method adds the stick
// and applies the game's limits.
void turret_add(void* self, uintptr_t field, uintptr_t caller, uintptr_t expected, float& pending) {
    if (caller != expected) return;
    g_turret_tick = GetTickCount64();
    float turn = 0;
    {
        std::lock_guard<std::mutex> l(g_lock);
        turn = pending, pending = 0;
    }
    float angle = 0;
    const uintptr_t at = reinterpret_cast<uintptr_t>(self) + field;
    if (turn != 0 && mem::rd(at, angle) && std::isfinite(angle)) {
        angle += turn;
        mem::guarded_store(at, &angle, sizeof angle);
    }
}

void __fastcall hk_turret_pitch(void* self, void* edx, float delta) {
    turret_add(self, g_turret_pitch_field, reinterpret_cast<uintptr_t>(_ReturnAddress()), g_turret_pitch_ret, g_turret_pitch);
    g_turret_pitch_fn(self, edx, delta);
}

void __fastcall hk_turret_yaw(void* self, void* edx, float delta) {
    turret_add(self, g_turret_yaw_field, reinterpret_cast<uintptr_t>(_ReturnAddress()), g_turret_yaw_ret, g_turret_yaw);
    g_turret_yaw_fn(self, edx, delta);
}

// The gyro's turn not yet given to a scripted camera's free look (radians, the look offset's senses), and when the game
// last ran one.
float g_look_pitch = 0, g_look_yaw = 0;
std::atomic<ULONGLONG> g_look_tick{0};
uintptr_t g_look_flag_field = 0, g_look_pitch_field = 0, g_look_yaw_field = 0;
using LookCamera_t = void(__fastcall*)(void* self, void* edx);
LookCamera_t g_look_fn = nullptr;

// The game clamps the offset to the scene's limits itself, after adding the stick.
void __fastcall hk_look(void* self, void* edx) {
    const uintptr_t me = reinterpret_cast<uintptr_t>(self);
    if (rd_or<int32_t>(me + g_look_flag_field) != 0) {
        g_look_tick = GetTickCount64();
        float dpitch = 0, dyaw = 0;
        {
            std::lock_guard<std::mutex> l(g_lock);
            dpitch = g_look_pitch, dyaw = g_look_yaw;
            g_look_pitch = g_look_yaw = 0;
        }
        float pitch = 0, yaw = 0;
        if ((dpitch != 0 || dyaw != 0) && mem::rd(me + g_look_pitch_field, pitch) && mem::rd(me + g_look_yaw_field, yaw) &&
            std::isfinite(pitch) && std::isfinite(yaw)) {
            pitch += dpitch, yaw += dyaw;
            mem::guarded_store(me + g_look_pitch_field, &pitch, sizeof pitch);
            mem::guarded_store(me + g_look_yaw_field, &yaw, sizeof yaw);
        }
    }
    g_look_fn(self, edx);
}

using AimState_t = void(__fastcall*)(void* self, void* edx, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
constexpr int kAimSlots = 4;  // two in the build above (free and cover)
AimMethod g_aim[kAimSlots];
AimState_t g_aim_original[kAimSlots] = {};

// The game's view direction for its angles (pitch up, yaw growing turning left; x, y up, z).
void view_dir(float pitch, float yaw, float d[3]) {
    d[0] = -std::sin(yaw) * std::cos(pitch), d[1] = std::sin(pitch), d[2] = -std::cos(yaw) * std::cos(pitch);
}

// Turns point p about origin o by the turn (radians, the game's senses), pitch kept within kMaxPitch.
void turn_point(float p[3], const float o[3], float dpitch, float dyaw) {
    const float v[3] = {p[0] - o[0], p[1] - o[1], p[2] - o[2]};
    const float flat = std::sqrt(v[0] * v[0] + v[2] * v[2]), r = std::sqrt(flat * flat + v[1] * v[1]);
    if (!(r > 1e-3f)) return;
    const float yaw = std::atan2(-v[0], -v[2]) + dyaw;
    const float pitch = std::fmax(-kMaxPitch, std::fmin(kMaxPitch, std::atan2(v[1], flat) + dpitch));
    float d[3];
    view_dir(pitch, yaw, d);
    for (int i = 0; i < 3; ++i) p[i] = o[i] + r * d[i];
}

// Runs on the game's update thread, as the camera update does. A pending turn during a transition goes into the aim
// points first. The yaw gets a sentinel: still there afterwards, the method didn't set the angles (the saved yaw goes
// back, the points too, and a pending turn goes straight into the angles); otherwise it did.
void aim_state(const AimMethod& m, AimState_t original, void* self, void* edx, uint32_t a, uint32_t b, uint32_t c,
               uint32_t d) {
    const uintptr_t me = reinterpret_cast<uintptr_t>(self), angles = g_angles;
    float dpitch = 0, dyaw = 0;
    {
        std::lock_guard<std::mutex> l(g_lock);
        dpitch = g_offset_pitch, dyaw = g_offset_yaw;
        g_offset_pitch = g_offset_yaw = 0;
    }
    float view[2] = {}, pos[3] = {}, pa[3] = {}, pb[3] = {}, saved_a[3] = {}, saved_b[3] = {};
    bool turned = false;
    if ((dpitch != 0 || dyaw != 0) && mem::guarded_copy(view, angles, sizeof view) && sane_angles(view) &&
        mem::guarded_copy(pos, mem::rdp(me + m.player) + m.pos, sizeof pos) &&
        mem::guarded_copy(pa, me + m.point_a, sizeof pa) && mem::guarded_copy(pb, me + m.point_b, sizeof pb) &&
        std::isfinite(pa[0] + pa[1] + pa[2] + pb[0] + pb[1] + pb[2])) {
        // The view's origin: back from the point along the view, as far as the point is from the player (flat).
        float dir[3];
        view_dir(view[0], view[1], dir);
        const float flat = std::hypot(pa[0] - pos[0], pa[2] - pos[2]) / std::fmax(0.2f, std::cos(view[0]));
        const float o[3] = {pa[0] - flat * dir[0], pa[1] - flat * dir[1], pa[2] - flat * dir[2]};
        std::memcpy(saved_a, pa, sizeof pa), std::memcpy(saved_b, pb, sizeof pb);
        turn_point(pa, o, dpitch, dyaw);
        turn_point(pb, o, dpitch, dyaw);
        turned = mem::guarded_store(me + m.point_a, pa, sizeof pa) && mem::guarded_store(me + m.point_b, pb, sizeof pb);
    }
    float saved = 0;
    const bool armed = mem::rd(angles + 4, saved) && mem::guarded_store(angles + 4, &kYawSentinel, sizeof kYawSentinel);
    original(self, edx, a, b, c, d);
    if (!armed) return;
    uint32_t now_bits = 0;
    mem::rd(angles + 4, now_bits);
    if (now_bits != kYawSentinel) {  // the method set the angles (from the turned points)
        g_override_tick = GetTickCount64();
        ++g_overrides;
        return;
    }
    mem::guarded_store(angles + 4, &saved, sizeof saved);
    if (dpitch == 0 && dyaw == 0) return;
    if (turned)
        mem::guarded_store(me + m.point_a, saved_a, sizeof saved_a), mem::guarded_store(me + m.point_b, saved_b, sizeof saved_b);
    float v[2], e[2];  // the transition is over: the turn goes into the angles, as apply() does
    if (mem::guarded_copy(v, angles, sizeof v) && sane_angles(v) && mem::guarded_copy(e, g_eased, sizeof e) && sane_angles(e)) {
        const float p = std::fmax(-kMaxPitch, std::fmin(kMaxPitch, v[0] + dpitch)), applied = p - v[0];
        v[0] = p, v[1] += dyaw, e[0] += applied, e[1] += dyaw;
        mem::guarded_store(angles, v, sizeof v), mem::guarded_store(g_eased, e, sizeof e);
    }
}

bool install_hook(const char* what, uintptr_t fn, void* detour, void** original) {
    if (!hooks::hook_function(reinterpret_cast<void*>(fn), detour, original)) {
        log("platinum: %s at %s could not be hooked", what, mem::module_offset(fn).c_str());
        return false;
    }
    log("platinum: %s hooked at %s", what, mem::module_offset(fn).c_str());
    return true;
}

template <int I> void __fastcall hk_aim(void* self, void* edx, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    aim_state(g_aim[I], g_aim_original[I], self, edx, a, b, c, d);
}
void* const kAimDetours[kAimSlots] = {reinterpret_cast<void*>(&hk_aim<0>), reinterpret_cast<void*>(&hk_aim<1>),
                                          reinterpret_cast<void*>(&hk_aim<2>), reinterpret_cast<void*>(&hk_aim<3>)};

// The camera angles, from the aim methods' stores (all must name the same pitch, and the yaw right after it).
bool resolve_angles(const std::vector<uintptr_t>& stores) {
    uintptr_t pitch = 0;
    for (const uintptr_t at : stores) {
        const uintptr_t p = rd_or<uint32_t>(at + kAngleStorePitch), y = rd_or<uint32_t>(at + kAngleStoreYaw);
        if (y != p + 4 || (pitch && p != pitch) || !mem::in_module(p)) return false;
        pitch = p;
    }
    if (!pitch) return false;
    g_angles = pitch;
    g_eased = pitch + kEasedFromAngles, g_mode = pitch + kModeFromAngles;
    g_render_fov = pitch + kRenderFovFromAngles, g_fov = pitch + kFovFromAngles;
    return true;
}

// The aim methods: the functions holding the angle stores, each with its object offsets read from its code.
// The aim methods: the functions holding the angle stores, each with its object offsets read from its code. All are
// found before any is hooked (a hook overwrites the start the search looks for).
void install_aim_hooks(const std::vector<uintptr_t>& stores) {
    std::vector<AimMethod> methods;
    for (const uintptr_t store : stores) {
        const auto starts = find_in(store - kMethodReach, kMethodReach, kMethodStart);
        if (starts.empty()) {
            log("platinum: no method start before the angle store at %s", mem::module_offset(store).c_str());
            continue;
        }
        AimMethod m;
        m.at = starts.back() + 1;
        bool seen = false;
        for (const AimMethod& o : methods) seen |= o.at == m.at;
        if (seen) continue;
        if (const auto c = find_in(m.at, kMethodSpan, kPointCopy1); !c.empty())
            m.point_a = rd_or<uint32_t>(c[0] + 2), m.point_b = rd_or<uint32_t>(c[0] + 8);
        else if (const auto c2 = find_in(m.at, kMethodSpan, kPointCopy2); !c2.empty())
            m.point_a = rd_or<uint32_t>(c2[0] + 2), m.point_b = rd_or<uint32_t>(c2[0] + 14);
        if (const auto c = find_in(m.at, kMethodSpan, kPlayerPos); !c.empty())
            m.player = rd_or<uint8_t>(c[0] + 2), m.pos = rd_or<uint8_t>(c[0] + 11);
        if (!m.point_a || !m.point_b || !m.player || !m.pos || m.point_a >= kMaxField || m.point_b >= kMaxField) {
            log("platinum: aim method at %s: its aim points or the player's position not found in its code: not hooked",
                mem::module_offset(m.at).c_str());
            continue;
        }
        methods.push_back(m);
    }
    int n = 0;
    for (const AimMethod& m : methods) {
        if (n == kAimSlots) {
            log("platinum: more than %d aim methods: %s not hooked", kAimSlots, mem::module_offset(m.at).c_str());
            break;
        }
        g_aim[n] = m;
        const std::string what = std::format("aim state method (points +0x{:x}/+0x{:x})", m.point_a, m.point_b);
        if (install_hook(what.c_str(), m.at, kAimDetours[n], reinterpret_cast<void**>(&g_aim_original[n]))) ++n;
    }
}

// The player's turret input and the turret's two methods it calls. Both or neither in use: a turret the gyro turns
// only one way is worse than the stick fallback.
bool install_turret_hooks() {
    const auto sites = find_code(kTurretSite);
    if (sites.size() != 1) {
        log("platinum: the player's turret input found %zu times (1 expected): turret gyro as right stick", sites.size());
        return false;
    }
    const uintptr_t pitch_call = sites[0] + kTurretSitePitchCall, yaw_call = sites[0] + kTurretSiteYawCall;
    const uintptr_t pitch_fn = call_target(pitch_call), yaw_fn = call_target(yaw_call);
    const auto pitch_ok = find_in(pitch_fn, 64, kTurretPitchCode), yaw_ok = find_in(yaw_fn, 64, kTurretYawCode);
    if (pitch_ok.empty() || pitch_ok[0] != pitch_fn || yaw_ok.empty() || yaw_ok[0] != yaw_fn) {
        log("platinum: the turret's methods (%s, %s) have unknown code: turret gyro as right stick",
            mem::module_offset(pitch_fn).c_str(), mem::module_offset(yaw_fn).c_str());
        return false;
    }
    g_turret_pitch_field = rd_or<uint32_t>(pitch_fn + kTurretPitchField);
    g_turret_yaw_field = rd_or<uint32_t>(yaw_fn + kTurretYawField);
    g_turret_pitch_ret = pitch_call + 5, g_turret_yaw_ret = yaw_call + 5;
    if (!g_turret_pitch_field || !g_turret_yaw_field || g_turret_pitch_field >= kMaxField || g_turret_yaw_field >= kMaxField) {
        log("platinum: the turret's angle offsets read from its code (+0x%x, +0x%x) are not plausible: turret gyro as "
            "right stick", unsigned(g_turret_pitch_field), unsigned(g_turret_yaw_field));
        return false;
    }
    log("platinum: the player's turret input at %s; turret angles +0x%x pitch, +0x%x yaw",
        mem::module_offset(sites[0]).c_str(), unsigned(g_turret_pitch_field), unsigned(g_turret_yaw_field));
    return install_hook("turret pitch method", pitch_fn, reinterpret_cast<void*>(&hk_turret_pitch),
                        reinterpret_cast<void**>(&g_turret_pitch_fn)) &&
           install_hook("turret yaw method", yaw_fn, reinterpret_cast<void*>(&hk_turret_yaw),
                        reinterpret_cast<void**>(&g_turret_yaw_fn));
}

// The scripted cameras' free look: the method and its fields, read from its code.
bool install_look_hook() {
    const auto at = find_code(kLookMethod);
    if (at.size() != 1) {
        log("platinum: the scripted cameras' method found %zu times (1 expected): no gyro in their free look", at.size());
        return false;
    }
    const auto field = [&](const char* pattern, size_t offset) -> uintptr_t {
        const auto hits = find_in(at[0], kLookSpan, pattern);
        const uint32_t v = hits.size() == 1 ? rd_or<uint32_t>(hits[0] + offset) : 0;
        return v < kMaxField ? v : 0;
    };
    g_look_flag_field = field(kLookFlag, 2), g_look_pitch_field = field(kLookPitch, 4), g_look_yaw_field = field(kLookYaw, 4);
    if (!g_look_flag_field || !g_look_pitch_field || !g_look_yaw_field) {
        log("platinum: the scripted cameras' free look not found in the code at %s: no gyro there",
            mem::module_offset(at[0]).c_str());
        return false;
    }
    const std::string what = std::format("scripted camera method (free look +0x{:x}/+0x{:x}, flag +0x{:x})",
                                         g_look_pitch_field, g_look_yaw_field, g_look_flag_field);
    return install_hook(what.c_str(), at[0], reinterpret_cast<void*>(&hk_look), reinterpret_cast<void**>(&g_look_fn));
}

class VanquishEngine final : public Engine {
public:
    const char* name() const override { return "Platinum"; }

    // Vanquish: <root>\Vanquish*.exe with <root>\data\data000.cpk.
    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        const std::wstring dir = exe_path.substr(0, slash), exe = exe_path.substr(slash + 1);
        return _wcsnicmp(exe.c_str(), L"Vanquish", 8) == 0 && exists(dir + L"\\data\\data000.cpk");
    }

    void configure() override {
        const auto stores = find_code(kAngleStore);
        known_ = resolve_angles(stores);
        if (known_) {
            log("platinum: Vanquish (exe timestamp 0x%08lX) camera angles at %s, from %zu stores", exe_timestamp(),
                mem::module_offset(g_angles).c_str(), stores.size());
            install_aim_hooks(stores);
            turret_hooked_ = install_turret_hooks();
            look_hooked_ = install_look_hook();
        }
        else log("platinum: Vanquish (exe timestamp 0x%08lX): the camera angles' code not found (%zu stores): gyro as "
                 "right stick", exe_timestamp(), stores.size());
        load_zoom_reference();
    }

    void settings_changed() override { load_zoom_reference(); }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, known_}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        f.in_game = true;
        f.view_id = 1;
        float a[2];
        if (!known_ || !mem::guarded_copy(a, g_angles, sizeof a) || !sane_angles(a)) {
            f.no_camera = true;
            f.target = known_ ? "no camera angles (gyro as right stick)" : "camera code not found (gyro as right stick)";
            return f;
        }
        int32_t mode = -1;
        mem::rd(g_mode, mode);
        if (mode != mode_) {
            if (mode_logs_ < 100) {
                ++mode_logs_;
                log("platinum: camera mode %d%s", mode,
                    mode == 0             ? " (orbit camera: the gyro turns its angles)"
                    : mode == kTurretMode ? " (turret: the gyro turns its angles while the player's turret input runs)"
                                          : " (gyro as right stick)");
            }
            mode_ = mode;
            std::lock_guard<std::mutex> l(g_lock);  // a turn not given to the turret doesn't wait for the next one
            g_turret_pitch = g_turret_yaw = 0;
        }
        if (mode == kTurretMode && on_turret()) {
            f.target = "turret";
            f.zoom_fov = zoom_fov();
            return f;
        }
        if (mode != 0) {
            f.no_camera = true;
            f.target = std::format("camera mode {} (gyro as right stick)", mode);
            return f;
        }
        f.target = "camera";
        f.zoom_fov = zoom_fov();
        return f;
    }

    // Degrees from GyroLib (pitch up, yaw right); the game's yaw grows turning left. Both the angles and their eased copy.
    bool apply(double pitch, double yaw) override {
        if (!known_) return false;
        const float dpitch = float(pitch * kPi / 180), dyaw = float(-yaw * kPi / 180);
        if (mode_ == kTurretMode) {  // given to the turret by its hooks, on the game's update thread
            if (!on_turret()) return false;
            std::lock_guard<std::mutex> l(g_lock);
            g_turret_pitch += dpitch, g_turret_yaw += dyaw;
            return true;
        }
        if (mode_ != 0) return false;
        const bool look = look_hooked_ && GetTickCount64() - g_look_tick.load() <= kOverrideMs;
        if (look != look_) {
            look_ = look;
            if (look_logs_ < 50) {
                ++look_logs_;
                log("platinum: scripted camera's free look %s", look ? "on: the gyro turns it" : "over");
            }
            std::lock_guard<std::mutex> l(g_lock);  // a turn not given to one free look doesn't wait for the next
            g_look_pitch = g_look_yaw = 0;
        }
        if (look) {  // given to it by its hook, on the game's update thread
            std::lock_guard<std::mutex> l(g_lock);
            g_look_pitch -= dpitch, g_look_yaw -= dyaw;
            return true;
        }
        if (GetTickCount64() - g_override_tick.load() <= kOverrideMs) {  // the aim transition sets the angles
            std::lock_guard<std::mutex> l(g_lock);
            g_offset_pitch += dpitch, g_offset_yaw += dyaw;
            return true;
        }
        if (const uint32_t n = g_overrides.load(); n != logged_overrides_) {
            if (transition_logs_ < 50) {
                ++transition_logs_;
                log("platinum: aim transition over (%u angle writes of the game's so far)", n);
            }
            logged_overrides_ = n;
            // A turn the hook didn't take (it runs only in some player states) must not wait for the next transition.
            std::lock_guard<std::mutex> l(g_lock);
            g_offset_pitch = g_offset_yaw = 0;
        }
        float a[2], e[2];
        if (!mem::guarded_copy(a, g_angles, sizeof a) || !sane_angles(a) || !mem::guarded_copy(e, g_eased, sizeof e) ||
            !sane_angles(e))
            return false;
        const float pa = std::fmax(-kMaxPitch, std::fmin(kMaxPitch, a[0] + dpitch)), applied = pa - a[0];
        a[0] = pa, a[1] += dyaw;
        e[0] += applied, e[1] += dyaw;
        return mem::guarded_store(g_angles, a, sizeof a) && mem::guarded_store(g_eased, e, sizeof e);
    }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (!known_) return "view=default (Vanquish: camera code not found, gyro as right stick)";
        float a[2] = {};
        mem::guarded_copy(a, g_angles, sizeof a);
        return std::format("view=default (Vanquish) mode={} yaw={:.1f} pitch={:.1f}", mode_, -a[1] * 180 / kPi,
                           a[0] * 180 / kPi);
    }

private:
    // The player's turret input ran lately (both turret hooks installed).
    bool on_turret() const { return turret_hooked_ && GetTickCount64() - g_turret_tick.load() <= kOverrideMs; }

    // [Gyro4All] ZoomReferenceFOV= (horizontal degrees, profile or Gyro4All.ini); 0 uses the game's default. At start and
    // on save.
    void load_zoom_reference() {
        const double fov = fov::reference_setting();
        if (fov != zoom_reference_fov_)
            log("platinum: zoom reference FOV %.1f degrees%s", fov > 0 ? fov : kDefaultFov,
                fov > 0 ? " horizontal ([Gyro4All] ZoomReferenceFOV)" : " vertical (the game's default)");
        zoom_reference_fov_ = fov;
    }

    // The current and unzoomed FOV, both vertical degrees, for GyroLib's zoom compensation. Changes are logged (a few).
    std::optional<ZoomFov> zoom_fov() {
        ZoomFov z;
        z.current_vertical = rd_or<float>(g_render_fov) * 180 / kPi;
        if (!fov::is_valid(z.current_vertical)) z.current_vertical = rd_or<float>(g_fov) * 180 / kPi;
        z.reference_vertical = zoom_reference_fov_ > 0
                                   ? fov::vertical_from_horizontal(zoom_reference_fov_, fov::game_window_aspect())
                                   : kDefaultFov;
        if (!fov::is_valid(z.current_vertical) || !fov::is_valid(z.reference_vertical)) return std::nullopt;
        if (std::fabs(z.current_vertical - logged_fov_) > 1 && fov_logs_ < 200) {
            ++fov_logs_;
            log("platinum: FOV %.1f degrees vertical (unzoomed %.1f)", z.current_vertical, z.reference_vertical);
            logged_fov_ = z.current_vertical;
        }
        return z;
    }

    bool known_ = false;
    bool turret_hooked_ = false;
    bool look_hooked_ = false, look_ = false;  // a scripted camera's free look ran lately
    int look_logs_ = 0;
    int32_t mode_ = -1;  // the camera's mode last frame (g_mode)
    int mode_logs_ = 0;
    uint32_t logged_overrides_ = 0;
    int transition_logs_ = 0;
    double zoom_reference_fov_ = -1;  // [Gyro4All] ZoomReferenceFOV=, horizontal degrees; 0 = the game's default, -1 unread
    double logged_fov_ = 0;
    int fov_logs_ = 0;
};

}  // namespace

Engine& vanquish_engine() {
    static VanquishEngine e;
    return e;
}

}  // namespace gyro4all::platinum
