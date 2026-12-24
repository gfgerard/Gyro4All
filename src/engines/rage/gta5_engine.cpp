// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// RAGE: Grand Theft Auto V Enhanced (games/GTA5Enhanced/, MODLOG 2026-12-06). Story Mode only, with BattlEye turned off
// in the Rockstar Games Launcher: never GTA Online. The exe's code is encrypted at rest (anti-tamper): no debugger.
//
// No RTTI and no camera director global the gyro could use: the cameras are found by their vtables, read from the exe's
// .rdata (not encrypted, unlike .text), and turned in three ways (radians, heading growing to the left, pitch up):
// - Third person (on foot exe+0x249faa0, aiming exe+0x249e5e0, vehicles exe+0x249fd30, vehicle aim exe+0x249f060 and
//   cover exe+0x249e880, for looking and aiming, and untested relatives): no stored angle, the view is rebuilt each
//   frame. Their base class's slot +0x178 computes the frame's heading and pitch into two floats its caller passes (rdx,
//   r8) from the camera's state and the stick, and the caller (exe+0x1C5918) builds the view from them. The slot is
//   replaced in each vtable: the original runs, then the gyro's turn since the last update is added to both floats.
// - First person on foot (exe+0x249e210, one camera for looking and aiming): its update (slot +0x118, called for every
//   camera by exe+0x1d5620) starts from the camera's own last frame, so it is replaced to turn that frame first.
// - Sniper scope and phone camera (exe+0x249e0d0, one camera for both): the same as first person on foot, with its own
//   update (slot +0x118).
// - First person in vehicles (exe+0x249a950): heading and pitch are stored (+0x43c/+0x44c). It isn't updated through
//   slot +0x118; stubs in its vtable find the live camera, and the turn is added to the stored angles.
// Each camera takes its own share of the turn: while the game blends two, both update and both turn, and in vehicles the
// hidden third-person camera keeps updating while the first-person one is shown. While no hooked camera updates, the
// gyro goes to the game as right-stick input (the core's blind stick fallback).
// In vehicles, as in GTA IV, the gyro only turns the view of a drive-by (the vehicle aim camera updates then, also hidden
// behind the first-person view), with a settings view of its own, and a passenger's (aiming or not), with the default
// view's settings; driving it is off.
//
// A slot is patched only when it holds its known function; if the on-foot camera's doesn't (another build), nothing is.
#include "rage.hpp"

#include "engine.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"

#include <windows.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>

namespace gyro4all::rage {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

constexpr double kPi = 3.14159265358979323846, kRadians = kPi / 180;
// The third-person camera family's heading/pitch update: slot +0x178 of a base class every vtable below shares (the
// shortest has 71 slots), so the same virtual with the same signature in all of them. GTA5_Enhanced.exe as installed on
// 2026-12-06 (Epic); the vtables are read from the exe's unencrypted .rdata (MODLOG 2026-12-06).
constexpr uintptr_t kUpdateAnglesSlot = 0x178;
uintptr_t g_base = 0;
// Every camera's FOV, in its frame (vertical degrees): 50 on foot, 45 down to 7.5 in a sniper scope.
constexpr uintptr_t kFov = 0x90;
constexpr float kUnzoomedFov = 50.0f;
constexpr ULONGLONG kIdleMs = 150;  // no update for this long: no hooked camera (other camera, menus, loading)

using UpdateAnglesFn = void (*)(void* camera, float* heading, float* pitch);

// The distinct functions found in the slot; each gets its own hook (template below) calling its original.
// exe+0x203cc0 (cover) runs exe+0x1fe7b0 (aim) by a direct call, then may ease the angles toward the cover's.
constexpr uintptr_t kFunctions[] = {0x20a970, 0x1fe7b0, 0x1cb0c0, 0x219b50, 0x203cc0};
constexpr int kFunctionCount = int(std::size(kFunctions));
UpdateAnglesFn g_originals[kFunctionCount] = {};

struct Camera {
    uintptr_t vtable;
    int function;  // index into kFunctions
    const char* label;
    std::atomic<ULONGLONG> last_update{0};  // GetTickCount64
    std::atomic<float> fov{0};              // at its last update (kFov)
};
// The on-foot camera (write tests), the on-foot aim camera (the camera object that appears while aiming), the vehicle
// camera and vehicle aim (seen in the log in vehicles), the cover camera (the object that appears in cover, looking or
// aiming), MODLOG 2026-12-06. The other vtables with the slot's functions
// are untested relatives (other aim modes?).
Camera g_cameras[] = {
    {0x249faa0, 0, "on-foot"},
    {0x249e5e0, 1, "aim"},
    {0x249fd30, 0, "vehicle"},
    {0x249f060, 1, "vehicle aim"},
    {0x249e880, 4, "cover"},
    {0x249f2f0, 0, "follow 2f0"},
    {0x249f580, 0, "follow 580"},
    {0x249f810, 0, "follow 810"},
    {0x249e350, 1, "aim e350"},
    {0x249daf0, 2, "third-person daf0"},
    {0x249ffc0, 3, "third-person ffc0"},
    {0x249e210, -1, "first person"},
    {0x249e0d0, -1, "scope or phone"},
    {0x249a950, -1, "vehicle first person"},
};
// Indices into g_cameras.
enum { kOnFoot = 0, kVehicle = 2, kVehicleAim = 3, kFirstPerson = 11, kScope = 12, kVehicleFirstPerson = 13 };
// The time scale the game's scripts set (float, 1 = normal; the special abilities seem to have one of their own,
// +0x286ba5c). The character-switch overlay (D-pad down held) sets it to 0.1 (MODLOG 2026-12-08).
constexpr uintptr_t kScriptTimeScale = 0x286ba54;
// The weapon wheel (L1 held) sets the next one, +0x286ba58, to 0.1 instead (the scripts' stays 1).
constexpr uintptr_t kWheelTimeScale = 0x286ba58;
constexpr float kOverlayTimeScale = 0.1f;
// The ped factory (pointer) -> the player's ped -> its player info -> what has taken the player's control away (bits; 0
// in play). Bit 0: the camera's, e.g. 0x21 in the shooting range's menu, drawn over the updating on-foot camera.
constexpr uintptr_t kPedFactory = 0x434a958, kLocalPed = 8, kPlayerInfo = 0x10a8, kControlsOff = 0x274;
constexpr uint32_t kCameraOff = 1;

uintptr_t player_ped() {
    uintptr_t factory = 0, ped = 0;
    return mem::rd(g_base + kPedFactory, factory) && factory && mem::rd(factory + kLocalPed, ped) ? ped : 0;
}

// The ped's vehicle (its last one, on foot) and that vehicle's driver: somebody else's is driving the player.
constexpr uintptr_t kPedVehicle = 0xd10, kVehicleDriver = 0xca8;

bool passenger() {
    const uintptr_t ped = player_ped();
    uintptr_t vehicle = 0, driver = 0;
    return ped && mem::rd(ped + kPedVehicle, vehicle) && vehicle && mem::rd(vehicle + kVehicleDriver, driver) && driver &&
           driver != ped;
}

bool camera_control_off() {
    const uintptr_t ped = player_ped();
    uintptr_t info = 0;
    uint32_t off = 0;
    return ped && mem::rd(ped + kPlayerInfo, info) && info && mem::rd(info + kControlsOff, off) && (off & kCameraOff);
}
constexpr uint32_t kDriveByView = 2;  // GyroLib settings context
// The gyro's whole turn so far (radians, the game's senses), added by apply on the game thread; each hooked camera object
// (on the game's camera thread) takes what it hasn't taken yet.
std::atomic<double> g_total_heading{0}, g_total_pitch{0};
struct Taken {
    uintptr_t camera = 0;
    double heading = 0, pitch = 0;
    ULONGLONG last = 0;
};
Taken g_taken[8];  // hook thread only; the least recently updated one is reused
std::atomic<DWORD> g_hook_thread{0};
Engine::FrameFn g_frame = nullptr;  // the core's gyro frame (Engine::extra_frames)
std::atomic<uint64_t> g_updates{0}, g_turns{0};

// A hooked camera updates: records it and returns the gyro's turn it hasn't been given yet (radians, the game's
// senses). Called on the game's camera thread only.
bool take_turn(void* camera, double& dh, double& dp) {
    if (g_frame) g_frame();  // the gyro's turn up to now, when the game thread updates the cameras (else nothing)
    const ULONGLONG now = GetTickCount64();
    const auto at = reinterpret_cast<uintptr_t>(camera);
    uintptr_t vtable = 0;
    if (mem::rd(at, vtable))
        for (Camera& c : g_cameras)
            if (g_base + c.vtable == vtable) {
                c.last_update = now;
                float fov = 0;
                c.fov = mem::rd(at + kFov, fov) && std::isfinite(fov) ? fov : 0.0f;
            }
    g_hook_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
    g_updates.fetch_add(1, std::memory_order_relaxed);
    Taken* taken = &g_taken[0];
    for (Taken& t : g_taken) {
        if (t.camera == at) {
            taken = &t;
            break;
        }
        if (t.last < taken->last) taken = &t;
    }
    const double total_h = g_total_heading.load(), total_p = g_total_pitch.load();
    // A turn made while this camera wasn't updating (or before it existed) isn't given all at once.
    const bool fresh = taken->camera == at && now - taken->last <= kIdleMs;
    dh = total_h - taken->heading;
    dp = total_p - taken->pitch;
    *taken = {at, total_h, total_p, now};
    if (!fresh || (dh == 0 && dp == 0)) return false;
    g_turns.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// The third-person cameras' pitch limits (radians, beside the heading's at +0x440): the gyro's turn stops there, or the
// game would pull each frame's excess back (a shake at the limit).
constexpr uintptr_t kPitchMin = 0x448, kPitchMax = 0x44c;

// The third-person cameras' turn to a heading and pitch of the game's own (+0x490/+0x494; e.g. on taking cover): each
// update until the view gets there (kEasing's bits 2 and 4, heading and pitch) or the player looks around with the stick,
// unless bits 0x10 and 0x20 say to ignore that (exe+0x1cb460). The gyro's motion kept it from ever getting there, so the
// view bounced back until the stick moved: the gyro ends it as the stick does, past a turn larger than a hand's tremor.
constexpr uintptr_t kEasing = 0x4c0;
constexpr double kTremor = 2 * kRadians;

void end_easing(uintptr_t camera, double turn) {
    static uintptr_t eased = 0;  // hook thread only
    static double turned = 0;
    uint8_t bits = 0;
    if (!mem::rd(camera + kEasing, bits)) return;
    uint8_t ends = bits & 6;
    if (bits & 0x10) ends &= ~2;
    if (bits & 0x20) ends &= ~4;
    if (camera != eased || !ends) turned = 0;
    eased = camera;
    if (!ends || (turned += turn) < kTremor) return;
    bits &= ~ends;
    mem::guarded_store(camera + kEasing, &bits, sizeof bits);
}

// Returns the size of the gyro's turn (radians).
double after_update(void* camera, float* heading, float* pitch) {
    double dh = 0, dp = 0;
    if (!take_turn(camera, dh, dp) || !heading || !pitch) return 0;
    end_easing(reinterpret_cast<uintptr_t>(camera), std::hypot(dh, dp));
    *heading = float(std::remainder(double(*heading) + dh, 2 * kPi));
    const auto at = reinterpret_cast<uintptr_t>(camera);
    float low = 0, high = 0;
    if (!mem::rd(at + kPitchMin, low) || !mem::rd(at + kPitchMax, high) || !(low > -1.5f && low < high && high < 1.5f)) {
        low = -1.5f;
        high = 1.5f;
    }
    // A pitch the game already put past a limit stays there: the gyro only turns it back.
    low = std::fmin(low, *pitch);
    high = std::fmax(high, *pitch);
    *pitch = std::fmax(low, std::fmin(high, float(*pitch + dp)));
    return std::hypot(dh, dp);
}

// First person (vtable exe+0x249e210): its update (slot +0x118, exe+0x1e24a0) starts from the heading and pitch of the
// camera's own frame of the last update (atan2(-x, y) and asin(z) of the forward row, MODLOG 2026-12-06), so the gyro
// turns that frame just before the update runs: right/forward/up rows at +0x30/+0x40/+0x50, or the copy at
// +0x110/+0x120/+0x130 the update reads instead when (+0x7a4 & 0x20) and +0x18 != 0. No roll is kept: the update rebuilds
// the frame from heading and pitch alone.
constexpr uintptr_t kFirstPersonVtable = 0x249e210, kFirstPersonUpdateSlot = 0x118, kFirstPersonUpdate = 0x1e24a0;
using FirstPersonUpdateFn = uintptr_t (*)(void* camera, void* a2, void* a3, void* a4);
FirstPersonUpdateFn g_first_person_original = nullptr;

void turn_frame(uintptr_t rows, double dh, double dp) {
    float f[9];
    if (!mem::guarded_copy(f, rows, 12) || !mem::guarded_copy(f + 3, rows + 0x10, 12) ||
        !mem::guarded_copy(f + 6, rows + 0x20, 12))
        return;
    const double fx = f[3], fy = f[4], fz = f[5];
    const double len = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (!(len > 0.9 && len < 1.1)) return;  // not a unit forward row: leave it
    const double h = std::atan2(-fx, fy) + dh;
    const double p = std::fmax(-1.5, std::fmin(1.5, std::asin(std::fmax(-1.0, std::fmin(1.0, fz / len))) + dp));
    const double ch = std::cos(h), sh = std::sin(h), cp = std::cos(p), sp = std::sin(p);
    const float right[3] = {float(ch), float(sh), 0.f};
    const float forward[3] = {float(-sh * cp), float(ch * cp), float(sp)};
    const float up[3] = {float(sh * sp), float(-ch * sp), float(cp)};  // right x forward
    mem::guarded_store(rows, right, sizeof right);
    mem::guarded_store(rows + 0x10, forward, sizeof forward);
    mem::guarded_store(rows + 0x20, up, sizeof up);
}

uintptr_t hooked_first_person_update(void* camera, void* a2, void* a3, void* a4) {
    double dh = 0, dp = 0;
    if (take_turn(camera, dh, dp)) {
        const auto cam = reinterpret_cast<uintptr_t>(camera);
        uint8_t flags = 0;
        int32_t mode = 0;
        const bool copy = mem::rd(cam + 0x7a4, flags) && mem::rd(cam + 0x18, mode) && (flags & 0x20) && mode != 0;
        turn_frame(cam + (copy ? 0x110 : 0x30), dh, dp);
    }
    return g_first_person_original(camera, a2, a3, a4);
}

// Sniper scope and phone camera (vtable exe+0x249e0d0, the object that appears in both): its update (slot +0x118,
// exe+0x1d7850) reads heading and pitch from the camera's own frame (+0x30/+0x40/+0x50, exe+0x1d6a60), turns them with
// the stick (exe+0x1d5840), clamps them and rebuilds the frame, like first person on foot (MODLOG 2026-12-06).
constexpr uintptr_t kScopeVtable = 0x249e0d0, kScopeUpdate = 0x1d7850;
FirstPersonUpdateFn g_scope_original = nullptr;

uintptr_t hooked_scope_update(void* camera, void* a2, void* a3, void* a4) {
    double dh = 0, dp = 0;
    if (take_turn(camera, dh, dp)) turn_frame(reinterpret_cast<uintptr_t>(camera) + 0x30, dh, dp);
    return g_scope_original(camera, a2, a3, a4);
}

// First person in vehicles (vtable exe+0x249a950): heading and pitch stored at +0x43c/+0x44c (radians, relative to the
// vehicle, the game clamps them: about +-150 degrees, pitch -8..+15); written +0.3 rad, both kept and the view followed
// (MODLOG 2026-12-06). It isn't updated through slot +0x118 like the others (a hook there never ran), and the turn
// doesn't need its update: every slot but the destructor gets a stub that records the camera (rcx) and counts the call,
// then jumps to the original (any signature). While the count grows the camera is shown, and apply adds the turn to
// +0x43c/+0x44c from the game thread, after checking the object still has this vtable.
constexpr uintptr_t kVehicleFirstPersonVtable = 0x249a950;
constexpr uintptr_t kVehicleHeading = 0x43c, kVehiclePitch = 0x44c;
constexpr int kVehicleSlots = 231;  // code pointers in the vtable (exe .rdata, 2026-12-06)

struct alignas(16) Seen {
    void* camera;     // written by the stubs (rcx)
    uint64_t calls;   // lock inc by the stubs
};
Seen g_vehicle_seen{};

void add_float(uintptr_t at, double delta) {
    float v = 0;
    if (!mem::rd(at, v) || !std::isfinite(v) || std::fabs(v) > 10) return;
    v = float(v + delta);
    mem::guarded_store(at, &v, sizeof v);
}

// A stub per slot in one executable block: mov rax, &seen; mov [rax], rcx; lock inc qword [rax+8]; mov rax, original;
// jmp rax (rax is volatile in the x64 calling convention; the arguments are untouched).
int install_seen_stubs(uintptr_t vtable, int slots, Seen& seen) {
    constexpr size_t kStub = 32;
    auto* block = static_cast<uint8_t*>(VirtualAlloc(nullptr, kStub * slots, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!block) return 0;
    void* originals[256] = {};
    int count = 0;
    for (int i = 1; i < slots && i < 256; ++i) {
        uintptr_t original = 0;
        if (!mem::rd(vtable + uintptr_t(i) * sizeof(void*), original) || !mem::in_module(original)) continue;
        uint8_t* s = block + kStub * i;
        const uint64_t seen_at = reinterpret_cast<uint64_t>(&seen);
        size_t n = 0;
        s[n++] = 0x48; s[n++] = 0xB8; memcpy(s + n, &seen_at, 8); n += 8;            // mov rax, &seen
        s[n++] = 0x48; s[n++] = 0x89; s[n++] = 0x08;                                // mov [rax], rcx
        s[n++] = 0xF0; s[n++] = 0x48; s[n++] = 0xFF; s[n++] = 0x40; s[n++] = 0x08;  // lock inc qword [rax+8]
        s[n++] = 0x48; s[n++] = 0xB8; memcpy(s + n, &original, 8); n += 8;          // mov rax, original
        s[n++] = 0xFF; s[n++] = 0xE0;                                               // jmp rax
        originals[i] = s;
    }
    DWORD old = 0;
    if (!VirtualProtect(block, kStub * slots, PAGE_EXECUTE_READ, &old)) return 0;
    FlushInstructionCache(GetCurrentProcess(), block, kStub * slots);
    for (int i = 1; i < slots && i < 256; ++i)
        if (originals[i] && rtti::patch_slot(vtable, i, originals[i])) ++count;
    return count;
}

// The cover camera's update (kFunctions[kCoverFunction]): the aim one's, then springs easing the view to the cover's
// direction (+0x600, zeroed while they don't). At an edge the player can look around (cover state +0x4a7) they always
// run, until the stick moves: once the gyro has turned this camera past a hand's tremor only the aim one's runs, except
// while the player goes round a corner (+0x49c), where the game doesn't let the stick stop them either.
constexpr int kAimFunction = 1, kCoverFunction = 4;
constexpr uintptr_t kCoverState = 0x2e97778, kRoundingCorner = 0x49c, kCoverSprings = 0x600;

void hooked_cover_angles(void* camera, float* heading, float* pitch) {
    static void* turned_camera = nullptr;  // hook thread only
    static double turned = 0;
    static ULONGLONG last = 0;
    const ULONGLONG now = GetTickCount64();
    if (camera != turned_camera || now - last > kIdleMs) turned = 0;
    turned_camera = camera;
    last = now;
    uintptr_t cover = 0;
    uint8_t rounding = 1;
    if (turned >= kTremor && g_originals[kAimFunction] && mem::rd(g_base + kCoverState, cover) && cover &&
        mem::rd(cover + kRoundingCorner, rounding) && !rounding) {
        g_originals[kAimFunction](camera, heading, pitch);
        const float springs[4] = {};
        mem::guarded_store(reinterpret_cast<uintptr_t>(camera) + kCoverSprings, springs, sizeof springs);
    } else {
        g_originals[kCoverFunction](camera, heading, pitch);
    }
    turned += after_update(camera, heading, pitch);
}

template <int N>
void hooked_update_angles(void* camera, float* heading, float* pitch) {
    g_originals[N](camera, heading, pitch);
    after_update(camera, heading, pitch);
}

template <int... N>
constexpr std::array<UpdateAnglesFn, sizeof...(N)> make_hooks(std::integer_sequence<int, N...>) {
    return {&hooked_update_angles<N>...};
}
constexpr auto kHooks = make_hooks(std::make_integer_sequence<int, kFunctionCount>{});

bool cursor_shown() {
    CURSORINFO ci{sizeof ci};
    return GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor;
}

uint64_t file_size(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)
               ? (uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow)
               : 0;
}

class Gta5Engine final : public Engine {
public:
    const char* name() const override { return "GTA5"; }

    // GTA V Enhanced: <root>\GTA5_Enhanced.exe next to common.rpf and x64a.rpf (PlayGTAV.exe is its launcher).
    bool detect(const std::wstring& exe_path) const override {
        const std::wstring dir = exe_path.substr(0, exe_path.find_last_of(L"\\/"));
        return exists(dir + L"\\common.rpf") && exists(dir + L"\\x64a.rpf") && exists(dir + L"\\GTA5_Enhanced.exe");
    }

    // GTA5_Enhanced_BE.exe is BattlEye's launcher, unless it is a copy of the game's own exe (some installs start the game
    // that way, without BattlEye).
    bool is_launcher(const std::wstring& exe_path) const override {
        const size_t at = exe_path.find_last_of(L"\\/");
        const std::wstring dir = exe_path.substr(0, at), exe = exe_path.substr(at + 1);
        if (_wcsicmp(exe.c_str(), L"PlayGTAV.exe") == 0) return true;
        return _wcsicmp(exe.c_str(), L"GTA5_Enhanced_BE.exe") == 0 &&
               file_size(exe_path) != file_size(dir + L"\\GTA5_Enhanced.exe");
    }

    bool locks_install_folder() const override { return true; }

    void extra_frames(FrameFn frame) override { g_frame = frame; }

    // The DllMain thread never pumps window messages: another thread pumps the game window (~70 empty pumps a second in
    // play, MODLOG 2026-12-06). Without this no gyro frame ever ran (no GyroLib, no F10 panel).
    bool adopt_pump_thread() const override { return true; }

    void configure() override {}

    // The drive-by has a view of its own, with no parent, as in GTA IV: in a vehicle L2 brakes, so its activation is by
    // default a hold of L1, the drive-by's aim button (GL_HOLD, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER 9 + 1).
    std::vector<ViewInfo> views() const override {
        return {{1, "Default", 0, true},
                {kDriveByView, "Drive-by", 0, true, {{"gyro.activation", 3}, {"activation.button", 10}}}};
    }

    // The default view while a hooked camera updates on foot or the player is a passenger (aiming too: L2 aims there, it
    // doesn't brake), the drive-by's while a driver's vehicle aim camera does, none
    // while driving (the gyro off); otherwise the gyro as right stick (other cameras), or none while a mouse cursor is
    // shown (menus).
    EngineFrame read_frame() override {
        if (state_ == 0) install();
        ++frames_;
        EngineFrame f;
        const bool was = cursor_;
        cursor_ = cursor_shown();
        if (cursor_ != was) log("gta5: mouse cursor %s", cursor_ ? "shown (menu)" : "hidden");
        const ULONGLONG now = GetTickCount64();
        // The vehicle first-person camera updates while its methods keep being called (stubs) and it's still alive.
        const uint64_t calls = reinterpret_cast<volatile uint64_t&>(g_vehicle_seen.calls);
        const auto vehicle = reinterpret_cast<uintptr_t>(reinterpret_cast<void* volatile&>(g_vehicle_seen.camera));
        uintptr_t vt = 0;
        const bool alive = vehicle && mem::rd(vehicle, vt) && vt == g_base + kVehicleFirstPersonVtable;
        if (calls != vehicle_calls_) {
            vehicle_calls_ = calls;
            if (alive) g_cameras[kVehicleFirstPerson].last_update = now;
        }
        const auto updating = [&](const Camera& c) { return state_ > 0 && now - c.last_update.load() <= kIdleMs; };
        const bool vehicle_first_person = alive && updating(g_cameras[kVehicleFirstPerson]);
        vehicle_camera_ = vehicle_first_person ? vehicle : 0;
        const bool drive_by = updating(g_cameras[kVehicleAim]);
        // On foot: a camera other than the vehicles' updates. The first-person ones first: a third-person one may update
        // hidden behind them. The plain on-foot one last: while the game blends into aiming both update.
        const Camera* on_foot = nullptr;
        for (int i : {int(kScope), int(kFirstPerson)})
            if (!on_foot && updating(g_cameras[i])) on_foot = &g_cameras[i];
        for (int i = kFirstPerson - 1; i >= 0; --i)
            if (!on_foot && i != kVehicle && i != kVehicleAim && updating(g_cameras[i])) on_foot = &g_cameras[i];
        const bool in_vehicle = vehicle_first_person || updating(g_cameras[kVehicle]);
        const Camera* shown = drive_by     ? &g_cameras[kVehicleAim]
                              : on_foot    ? on_foot
                              : in_vehicle ? &g_cameras[vehicle_first_person ? kVehicleFirstPerson : kVehicle]
                                           : nullptr;
        const bool riding = shown && !drive_by && !on_foot;  // in a vehicle, not aiming
        const bool passenger_now = (riding || drive_by) && passenger();
        const bool driving = riding && !passenger_now;
        if (shown != shown_ || passenger_now != passenger_) {
            shown_ = shown;
            passenger_ = passenger_now;
            if (!shown)
                log("gta5: no hooked camera updating (other camera, menu or loading: gyro as right stick)");
            else
                log("gta5: camera %s (vtable exe+%#llx) updating on thread %lu (gyro frames on %lu): %s", shown->label,
                    static_cast<unsigned long long>(shown->vtable), g_hook_thread.load(), GetCurrentThreadId(),
                    driving                     ? "driving, the gyro is off"
                    : drive_by && passenger_now ? "a passenger aiming, the gyro turns it"
                    : drive_by                  ? "drive-by, the gyro turns it"
                    : passenger_now             ? "a passenger, the gyro turns it"
                                                : "the gyro turns it");
        }
        float time_scale = 1;
        const bool overlay = state_ > 0 && mem::rd(g_base + kScriptTimeScale, time_scale) &&
                             std::fabs(time_scale - kOverlayTimeScale) < 0.01f;
        if (overlay != overlay_) {
            overlay_ = overlay;
            log("gta5: character-switch overlay %s", overlay ? "shown: the gyro is off" : "hidden");
        }
        float wheel_scale = 1;
        const bool wheel = state_ > 0 && mem::rd(g_base + kWheelTimeScale, wheel_scale) &&
                           std::fabs(wheel_scale - kOverlayTimeScale) < 0.01f;
        if (wheel != wheel_) {
            wheel_ = wheel;
            log("gta5: weapon wheel %s", wheel ? "shown: the gyro is off" : "hidden");
        }
        const bool control_off = state_ > 0 && camera_control_off();
        if (control_off != control_off_) {
            control_off_ = control_off;
            log("gta5: the game %s", control_off ? "takes the camera's control away (menu, cutscene): the gyro is off"
                                                 : "gives the camera's control back");
        }
        const bool no_view = driving || overlay || wheel || control_off;
        f.in_game = true;
        f.cursor = cursor_;
        f.view_id = no_view ? 0 : drive_by && !passenger_now ? kDriveByView : 1;
        f.no_camera = !shown && !no_view;
        f.no_camera_for_now = f.no_camera && state_ > 0;
        // Zoom compensation: against the on-foot camera's FOV; first person's has a setting of its own, so against the
        // widest seen. In a vehicle's first-person view the shown camera's FOV isn't known: none.
        fov_ = shown && !riding && !(drive_by && vehicle_first_person) ? shown->fov.load() : 0.0f;
        if (fov_ > 1.0f && fov_ < 130.0f) {
            const bool first_person = shown == &g_cameras[kFirstPerson];
            if (first_person) widest_first_person_ = std::fmax(widest_first_person_, fov_);
            const float reference = first_person ? widest_first_person_ : kUnzoomedFov;
            f.zoom_fov = ZoomFov{std::fmin(fov_, reference), reference};
        }
        f.target = shown ? std::string("gta5 camera ") + shown->label : "no hooked camera (gyro as right stick)";
        return f;
    }

    // Degrees, the gyro's senses (pitch up, yaw right), to the game's (radians, heading left, pitch up).
    bool apply(double pitch, double yaw) override {
        if (state_ <= 0) return false;
        g_total_heading.store(g_total_heading.load() - yaw * kRadians);
        g_total_pitch.store(g_total_pitch.load() + pitch * kRadians);
        if (vehicle_camera_) {  // seen this frame (read_frame): its stored angles, the game clamps them
            add_float(vehicle_camera_ + kVehicleHeading, -yaw * kRadians);
            add_float(vehicle_camera_ + kVehiclePitch, pitch * kRadians);
            g_turns.fetch_add(1, std::memory_order_relaxed);
        }
        return true;
    }

    // Only the mouse cursor tells menus apart: GyroLib's "menus only" automatic calibration would never run.
    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (state_ <= 0) return "view=default (gta5: no hook, gyro as right stick)";
        return "view=default gta5: " + std::to_string(g_updates.load()) + " camera updates, " +
               std::to_string(g_turns.load()) + " turned by the gyro, " + std::to_string(frames_) +
               " gyro frames, fov " + std::to_string(fov_) + (cursor_ ? ", cursor shown" : "");
    }

    void status_details() override {
        g_updates = g_turns = 0;
        frames_ = 0;
    }

private:
    // Replaces the angle update in every known camera vtable, once. Each slot is patched only if it holds its known
    // function (the build check); the on-foot camera's must, or nothing is hooked.
    void install() {
        g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (GetModuleHandleW(L"BEClient_x64.dll")) {
            log("gta5: BattlEye is running: no camera hook (Story Mode without BattlEye only)");
            state_ = -1;
            return;
        }
        const int slot_index = int(kUpdateAnglesSlot / sizeof(void*));
        int hooked = 0;
        for (const Camera& c : g_cameras) {
            if (c.function < 0) continue;  // hooked another way (below)
            const uintptr_t expected = g_base + kFunctions[c.function];
            uintptr_t slot = 0;
            if (!mem::rd(g_base + c.vtable + kUpdateAnglesSlot, slot) || slot != expected) {
                log("gta5: camera %s: vtable exe+%#llx slot +%#llx holds exe+%#llx, not the known exe+%#llx (another "
                    "game build?): not hooked",
                    c.label, static_cast<unsigned long long>(c.vtable),
                    static_cast<unsigned long long>(kUpdateAnglesSlot), static_cast<unsigned long long>(slot - g_base),
                    static_cast<unsigned long long>(kFunctions[c.function]));
                if (&c == &g_cameras[kOnFoot]) break;  // not the known build: hook nothing
                continue;
            }
            g_originals[c.function] = reinterpret_cast<UpdateAnglesFn>(expected);
            if (!rtti::patch_slot(g_base + c.vtable, slot_index, reinterpret_cast<void*>(c.function == kCoverFunction ? &hooked_cover_angles : kHooks[c.function]))) {
                log("gta5: camera %s: can't patch vtable exe+%#llx", c.label,
                    static_cast<unsigned long long>(c.vtable));
                if (&c == &g_cameras[kOnFoot]) break;
                continue;
            }
            ++hooked;
        }
        state_ = hooked > 0 ? 1 : -1;
        if (hooked > 0)
            log("gta5: angle update (slot +%#llx) hooked in %d of %d camera vtables",
                static_cast<unsigned long long>(kUpdateAnglesSlot), hooked, int(kFirstPerson));
        else
            log("gta5: no camera hooked (gyro as right stick)");
        if (hooked > 0) {
            install_update(kFirstPersonVtable, kFirstPersonUpdate, &hooked_first_person_update,
                           g_first_person_original, "first-person camera");
            install_update(kScopeVtable, kScopeUpdate, &hooked_scope_update, g_scope_original,
                           "scope and phone camera");
            const int stubs = install_seen_stubs(g_base + kVehicleFirstPersonVtable, kVehicleSlots, g_vehicle_seen);
            log("gta5: vehicle first-person camera (vtable exe+%#llx): %d of %d slots watched",
                static_cast<unsigned long long>(kVehicleFirstPersonVtable), stubs, kVehicleSlots - 1);
        }
    }

    // A first-person camera (on foot, scope and phone): its update (slot +0x118) is replaced if the slot holds the
    // known function.
    static void install_update(uintptr_t vtable, uintptr_t function, FirstPersonUpdateFn hook,
                               FirstPersonUpdateFn& original, const char* label) {
        uintptr_t slot = 0;
        if (!mem::rd(g_base + vtable + kFirstPersonUpdateSlot, slot) || slot != g_base + function) {
            log("gta5: %s: vtable exe+%#llx slot +%#llx holds exe+%#llx, not the known exe+%#llx: not hooked (gyro as "
                "right stick there)",
                label, static_cast<unsigned long long>(vtable), static_cast<unsigned long long>(kFirstPersonUpdateSlot),
                static_cast<unsigned long long>(slot - g_base), static_cast<unsigned long long>(function));
            return;
        }
        original = reinterpret_cast<FirstPersonUpdateFn>(slot);
        if (!rtti::patch_slot(g_base + vtable, int(kFirstPersonUpdateSlot / sizeof(void*)),
                              reinterpret_cast<void*>(hook))) {
            log("gta5: %s: can't patch its vtable (gyro as right stick there)", label);
            return;
        }
        log("gta5: %s update hooked (vtable exe+%#llx slot +%#llx)", label, static_cast<unsigned long long>(vtable),
            static_cast<unsigned long long>(kFirstPersonUpdateSlot));
    }

    int state_ = 0;  // 0 = not tried, 1 = hooked, -1 = no hook
    bool cursor_ = false;
    bool passenger_ = false;  // riding in a vehicle somebody else drives
    bool overlay_ = false;  // the character-switch overlay is shown
    bool wheel_ = false;    // the weapon wheel is shown
    bool control_off_ = false;  // the game has taken the camera's control away
    const Camera* shown_ = nullptr;
    uint64_t frames_ = 0;
    float fov_ = 0, widest_first_person_ = 0;
    uint64_t vehicle_calls_ = 0;
    uintptr_t vehicle_camera_ = 0;  // the vehicle first-person camera while its stubs keep running (kIdleMs)
};

}  // namespace

Engine& gta5_engine() {
    static Gta5Engine e;
    return e;
}

}  // namespace gyro4all::rage
