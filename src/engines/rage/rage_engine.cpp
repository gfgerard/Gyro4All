// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// RAGE (Rockstar Advanced Game Engine): Red Dead Redemption 2 (games/RedDeadRedemption2/MODDING_PLAN.md). The exe sits
// in the game's root folder next to its .rpf archives (common_0.rpf, shaders_x64.rpf), which detect the game. The exe's
// code is encrypted at rest (anti-tamper): no debugger. The game imports XInput, so the controller reaches it through the
// core's XInput translation (XInput=1).
//
// The camera: the gyro turns the active gameplay camera's stored front vector from this module's frame thread (no
// script hook needed; MODLOG 2026-11-03). Without a camera (loading), the gyro goes to the game as right-stick input
// (the core's blind stick fallback).
//
// The game thread (the one that pumps the sgaWindow) pumps window messages only now and then in the front end and
// menus (a few calls a second, or none for many seconds), so a gyro frame run from PeekMessageW left the translated
// controller frozen there. This module's own thread runs the frame instead, right after each camera update.
#include "rage.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rdr2_diag.hpp"
#include "settings.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>

namespace gyro4all::rage {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

Engine::FrameFn g_frame = nullptr;

// What a camera update changes in the active camera's frame.
struct CameraPose {
    float forward[3], position[3];
};
bool camera_pose(CameraPose& pose);
void poll_diag();

// One gyro frame right after each game camera update, so every update takes exactly one turn: on a free-running 4 ms
// timer, 4 or 5 turns reached each 60 FPS update and the gyro's per-frame steps varied about 20% (the stick's 2%), seen
// as flicker on slow pans (MODLOG 2026-11-03). The update shows as a change of the active camera's frame forward row or
// position, polled every 1 ms: the first-person camera keeps the gyro's turn in that row, so an update can leave the row
// as it was and only move the position (MODLOG 2026-11-10). A second change within 6 ms is the same update; without one
// for 20 ms (still view, loading) the frame runs anyway.
DWORD WINAPI frame_thread(void*) {
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    log("rage: gyro frame thread %lu, after each camera update (%s timer)", GetCurrentThreadId(),
        timer ? "high-resolution" : "Sleep");
    LARGE_INTEGER freq, now, last_update{}, last_frame{};
    QueryPerformanceFrequency(&freq);
    const auto ms = [&](const LARGE_INTEGER& t) { return double(now.QuadPart - t.QuadPart) * 1000 / double(freq.QuadPart); };
    CameraPose seen{};
    for (;;) {
        LARGE_INTEGER due{};
        due.QuadPart = -10000;  // 1 ms, in 100 ns units
        if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE);
        else Sleep(1);
        QueryPerformanceCounter(&now);
        poll_diag();
        CameraPose pose;
        bool run = false;
        if (camera_pose(pose) && memcmp(&pose, &seen, sizeof pose) != 0) {
            seen = pose;
            if (ms(last_update) >= 6) run = true;
            last_update = now;
        }
        if (!run && ms(last_frame) < 20) continue;
        last_frame = now;
        g_frame();
        if (camera_pose(pose)) seen = pose;  // the gyro's own write to a frame (first person, binoculars) isn't an update
    }
}

// The gameplay camera director (a global), its active camera, and the camera's stored front: a unit world vector the
// camera's orientation update (exe+0x421584, from the camera's vtable +0x248 call at exe+0x45bae5) turns into heading
// and pitch at the start of each update and writes back (exe+0x45bcae) after adding its input and modifiers.
constexpr uintptr_t kDirector = 0x3ea05e8, kActiveCamera = 0x7a0, kFront = 0x7b0;
// The camera the director blends from after a switch (the aim camera for ~1.5 s after releasing the aim, the on-foot one
// while aiming in). It no longer updates: its frame (rows right, forward, up at +0x20/+0x30/+0x40, then the position)
// stays where it was, so the blended view barely follows the gyro unless it is turned too.
constexpr uintptr_t kBlendFromCamera = 0x7a8, kFrame = 0x20;
constexpr double kPi = 3.14159265358979323846, kMaxPitch = 1.5;  // radians (86 deg)
// The rendered view's projection y scale, 1/tan(vertical FOV / 2), in a global render viewport copied every frame
// (MODLOG 2026-11-03): 2.2024 (48.9 deg) on foot, easing to 3.1716 (35.0 deg) aiming a rifle without a scope.
constexpr uintptr_t kProjectionY = 0x3ec0aa4;
// The forward row of the rendered view, in the same viewport (its rows right, forward, up start at exe+0x3ec0a50).
constexpr uintptr_t kRenderedForward = 0x3ec0a60;
// A dword that is 0 in play and 2 while the weapon/item wheel, the satchel, the log (recent events) or the pause menu is open
// (MODLOG 2026-12-27): the gyro is off there. 1 for 3 s is another overlay (the HUD shown on demand), not gated.
constexpr uintptr_t kMenuState = 0x3ea3088;
// A dword that is 1 while L2 holds a character or horse for an interaction (the Greet / Antagonize prompts), else 0
// (MODLOG 2027-01-01): the game frames the target itself and the right stick turns nothing, so the gyro is off there.
constexpr uintptr_t kInteractState = 0x571892c;
// Another entry of the menu/weapon table (0x60 after the weapon's): state 0 in play, 2 with id 0x4d5f2643 while picking
// up an object (MODLOG 2027-01-02). The game plays the pickup with the camera held, undoing the gyro's writes, so the
// gyro is off there.
constexpr uintptr_t kPickupState = 0x3ea3178;
// The same kind of entry 0x90 later (entries of 12 bytes: index, state, the state's id): the weapon's. Holstered: state
// 2 with id 0xeeebd175. Drawn (R2): 3 / 0x457a6be5; 4 while firing; 1 from a hip-fire shot until about 2 s after it;
// reloading: 2 again, but with id 0x4d5f2643 (MODLOG 2026-12-27). 0: none read. A shot from the hip also switches to its
// own camera (exe+0x3399608) for about 0.75 s; aiming is the aim camera (exe+0x3399308).
constexpr uintptr_t kWeaponState = 0x3ea3118;
constexpr uint32_t kWeaponHolstered = 2, kHolsteredId = 0xeeebd175;
constexpr uint32_t kDefaultView = 1, kWeaponView = 2;

// The rendered vertical FOV in degrees, 0 if unreadable or implausible.
// The offsets above are one RDR2 build's (1.0.1491.50; the Steam and Rockstar Games Launcher copies are the same):
// used only in RDR2.exe and while both known zoom-camera vtables (exe+0x3399308, exe+0x3399c08) start with a pointer
// into the exe's image. Another RAGE game (GTA IV) or another build gets no camera (the stick fallback) instead of writes
// to unrelated memory. The exe's data is unpacked a few seconds after start (anti-tamper): a check right at start failed
// on the Steam copy (MODLOG 2026-11-05), so a failed check is retried twice a second for as long as the game runs
// (the stick fallback meanwhile, so nothing is written), logged once after 60 s. A match is final.
bool build_ok() {
    static std::atomic<int> state{0};  // 1 = known build, -1 = not (logged), 0 = not yet
    static ULONGLONG first = 0, next = 0;
    if (state != 0) return state > 0;
    const ULONGLONG now = GetTickCount64();
    if (now < next) return false;
    next = now + 500;
    if (!first) first = now;
    const HMODULE exe = GetModuleHandleW(nullptr);
    const uintptr_t base = reinterpret_cast<uintptr_t>(exe);
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(exe, path, MAX_PATH);
    const wchar_t* name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const uintptr_t end = base + nt->OptionalHeader.SizeOfImage;
    const auto code_ptr = [&](uintptr_t vtable) {
        // Any alignment: a function's address needn't be 8-aligned (the Steam copy's aim vtable starts with exe+0x41e88c).
        const uintptr_t fn = vtable < end ? mem::rdp(vtable, 1) : 0;
        return fn >= base && fn < end;
    };
    const bool rdr2 = _wcsicmp(name, L"RDR2.exe") == 0;
    if (rdr2 && code_ptr(base + 0x3399308) && code_ptr(base + 0x3399c08)) {
        log("rage: %ls matches the known RDR2 build after %.1f s: camera offsets used", name, double(now - first) / 1000);
        state = 1;
    } else if (!rdr2) {
        log("rage: %ls is not the known RDR2 build: no camera hook (gyro as right stick)", name);
        state = -1;
    } else if (static bool warned = false; !warned && now - first >= 60000) {
        log("rage: %ls doesn't match the known RDR2 build yet after 60 s: gyro as right stick, still checking", name);
        warned = true;
    }
    return state > 0;
}

double vertical_fov() {
    static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    float y = 0;
    if (!build_ok() || !mem::rd(base + kProjectionY, y) || !std::isfinite(y) || y <= 0) return 0;
    const double fov = 2 * atan(1.0 / y) * 180 / kPi;
    return fov >= 5 && fov <= 170 ? fov : 0;
}

uintptr_t director() {
    static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    return build_ok() ? mem::rdp(base + kDirector) : 0;
}

// The zoom cameras, by vtable (MODLOG 2026-11-03): aiming (exe+0x3399308) and the binoculars (exe+0x3399c08).
bool zoom_camera(uintptr_t cam) {
    static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const uintptr_t vtable = cam ? mem::rdp(cam) : 0;
    return vtable == base + 0x3399308 || vtable == base + 0x3399c08;
}

uintptr_t active_camera() {
    const uintptr_t d = director();
    return d ? mem::rdp(d + kActiveCamera) : 0;
}

// The log of the cameras that undo the gyro's writes. Frame thread only.
Rdr2Diag g_diag({kRenderedForward, kBlendFromCamera, kFront, kFrame + 0x10});

void poll_diag() {
    if (const uintptr_t d = director()) g_diag.poll(d, mem::rdp(d + kActiveCamera));
}

// The active camera's frame forward row and position, which the game writes once per camera update.
bool camera_pose(CameraPose& pose) {
    const uintptr_t cam = active_camera();
    return cam && mem::rd(cam + kFrame + 0x10, pose.forward) && mem::rd(cam + kFrame + 0x30, pose.position);
}

// The camera's front as heading (radians, grows to the left) and pitch (radians, up); false without a camera.
bool read_front(uintptr_t at, double& heading, double& pitch) {
    float f[3];
    if (!at || !mem::rd(at, f)) return false;
    const double len = sqrt(double(f[0]) * f[0] + double(f[1]) * f[1] + double(f[2]) * f[2]);
    if (!(fabs(len - 1.0) < 0.01)) return false;
    heading = atan2(-f[0], f[1]);
    pitch = asin(f[2] / len);
    return true;
}

// The front for heading h and pitch p, and the frame's right and up (no roll).
struct Axes {
    float right[3], forward[3], up[3];
};
Axes axes(double h, double p) {
    const double ch = cos(h), sh = sin(h), cp = cos(p), sp = sin(p);
    return {{float(ch), float(sh), 0}, {float(-sh * cp), float(ch * cp), float(sp)}, {float(sh * sp), float(-ch * sp), float(cp)}};
}

// Turns a camera's front by the gyro's degrees (yaw right, pitch up); with frame, also its frame's rotation rows (a
// camera that no longer updates).
bool turn_camera(uintptr_t cam, double pitch_deg, double yaw_deg, bool frame) {
    double h, p;
    if (!read_front(cam + kFront, h, p)) return false;
    h -= yaw_deg * kPi / 180.0;
    p = std::fmax(-kMaxPitch, std::fmin(kMaxPitch, p + pitch_deg * kPi / 180.0));
    const Axes a = axes(h, p);
    if (!mem::guarded_store(cam + kFront, a.forward, sizeof a.forward)) return false;
    if (frame) {
        mem::guarded_store(cam + kFrame, a.right, sizeof a.right);
        mem::guarded_store(cam + kFrame + 0x10, a.forward, sizeof a.forward);
        mem::guarded_store(cam + kFrame + 0x20, a.up, sizeof a.up);
    }
    return true;
}

// Turns a camera's frame rows only (from its forward row).
bool turn_frame(uintptr_t cam, double pitch_deg, double yaw_deg) {
    double h, p;
    if (!read_front(cam + kFrame + 0x10, h, p)) return false;
    h -= yaw_deg * kPi / 180.0;
    p = std::fmax(-kMaxPitch, std::fmin(kMaxPitch, p + pitch_deg * kPi / 180.0));
    const Axes a = axes(h, p);
    return mem::guarded_store(cam + kFrame, a.right, sizeof a.right) &&
           mem::guarded_store(cam + kFrame + 0x10, a.forward, sizeof a.forward) &&
           mem::guarded_store(cam + kFrame + 0x20, a.up, sizeof a.up);
}

// The active camera's view (heading, pitch as read_front): its stored front, or, for a camera without one (the
// binoculars' first-person camera, vtable exe+0x3399c08: its frame is rebuilt every frame from elsewhere, so writes to
// it don't stick), its frame's forward row. front = it has the stored front the gyro turns.
bool read_view(uintptr_t cam, double& heading, double& pitch, bool& front) {
    if (!cam) return false;
    front = read_front(cam + kFront, heading, pitch);
    return front || read_front(cam + kFrame + 0x10, heading, pitch);
}

// The first-person camera (vtable exe+0x3396310; no stored front, the gyro turns its frame): it keeps the gyro's turn in
// its frame, but only up to about 88 degrees from the body, which turns after it at a limited speed. A flick stick 180
// (GyroLib's 150 ms) passed that edge, and the game moved the frame back to it on each update: flicks turned 126-136
// degrees, 90s were whole (MODLOG 2026-11-10).
bool first_person_camera(uintptr_t cam) {
    static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    return cam && mem::rdp(cam) == base + 0x3396310;
}

// The third-person cover camera (turns slower with the stick, and stops at the cover's edge).
bool cover_camera(uintptr_t cam) {
    static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    return cam && mem::rdp(cam) == base + 0x3399dc0;
}

// The first-person camera's heading of 1-2 frames before, in the object at cam+0x498 (level forward row at +0x50): the
// camera on it again right after a write means the write was dropped (MODLOG 2026-12-28). A copy: written, it is
// rewritten from the camera, and turning it with the camera kept nothing.
constexpr uintptr_t kBodyLink = 0x498, kBodyForward = 0x50;

bool body_heading(uintptr_t cam, double& heading) {
    const uintptr_t o = mem::rdp(cam + kBodyLink);
    float f[3];
    if (!o || !mem::rd(o + kBodyForward, f) || !std::isfinite(f[0]) || !std::isfinite(f[1]) ||
        std::abs(std::hypot(f[0], f[1]) - 1) > 0.02f)
        return false;
    heading = std::atan2(-f[0], f[1]);
    return true;
}

// The first-person camera's look component (MODLOG 2027-01-02): leading a horse, the game rebuilds the frame each update
// from the body's heading plus a look offset, so frame writes are undone. The offset lives in one of the camera's
// components (the list at cam+0x528, the entry with vtable exe+0x338f9f0; its sub-object at +0x30 has vtable
// exe+0x337e330): yaw at +0x60 (radians from the body, left positive) and pitch at +0x78 (radians, up), kept when
// written and followed by the view. On foot the same component reads 0 and writing it turns nothing.
constexpr uintptr_t kComponents = 0x528, kLookYaw = 0x60, kLookPitch = 0x78;

uintptr_t look_component(uintptr_t cam) {
    static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const uintptr_t list = cam ? mem::rdp(cam + kComponents) : 0;
    if (!list) return 0;
    for (int i = 0; i < 32; ++i) {
        const uintptr_t e = mem::rdp(list + 8 * i);
        if (e && mem::rdp(e) == base + 0x338f9f0 && mem::rdp(e + 0x30) == base + 0x337e330) return e;
    }
    return 0;
}

// The look component drives the view now: it isn't at rest (on foot the game keeps it at exactly 0) and the frame's
// heading is the body's plus its yaw (leading: a 15-degree write turned the view 15; seated: 0.5 degrees apart). On foot
// the frame turns by itself, so a value left there (a write while it wasn't active) doesn't match it for long.
bool look_active(uintptr_t cam, uintptr_t look) {
    float y, p;
    double h, vp, b;
    bool front;
    if (!look || !mem::rd(look + kLookYaw, y) || !mem::rd(look + kLookPitch, p) || !std::isfinite(y) ||
        !std::isfinite(p) || (y == 0 && p == 0) || !read_view(cam, h, vp, front) || !body_heading(cam, b))
        return false;
    return std::abs(std::remainder(h - (b + y), 2 * kPi)) < 3 * kPi / 180;
}

// Where the look component's turn stops, one axis (degrees, either sense), learnt like PitchStop (core/pitch_stop.hpp)
// but at any angle: leading a horse it stops at about +-50 degrees of yaw and -5..+25 of pitch, seated at +-45 of yaw
// (the game clamps the component's yaw to +-0.7854 rad) and -30..+30 of the view's pitch (the component's pitch goes on
// to -45 below that, without the view). A value that stays put for kStuckMs while every turn asks for more is a stop;
// the turn that way is dropped from then on, with one frame's push a second to find it gone. Soft: the game eases the
// view into its stop instead (third-person cover near its edge: 2.3, 1.1, 0.6, 0.3, 0.1 degrees of 4-5 asked each
// frame, all taken for undone writes, so the stick fallback started): a value moving less than 30% of the turn asked
// counts as put.
class AxisStop {
public:
    explicit AxisStop(bool soft = false) : soft_(soft) {}
    void reset() { low_ = -1e9, high_ = 1e9, dir_ = 0, last_ = NAN; }
    void trim(double value, double& turn) {
        const ULONGLONG now = GetTickCount64();
        const double asked = asked_ - last_, moved = value - last_;
        const bool recent = std::isfinite(last_) && now - asked_at_ < 100;
        const bool still = recent && (std::abs(moved) < 0.02 ||
                                      (soft_ && std::abs(asked) > 0.05 && moved / asked < 0.3));
        const int pushing = !still ? 0 : asked_ > value + 0.03 ? 1 : asked_ < value - 0.03 ? -1 : 0;
        if (!pushing || pushing != dir_) dir_ = pushing, since_ = now;
        else if (now - since_ >= (soft_ ? kSoftStuckMs : kStuckMs)) {
            if (pushing > 0) high_ = std::min(high_, value);
            else low_ = std::max(low_, value);
        }
        if (value > high_ + 0.05) high_ = 1e9;  // past a stop: it wasn't one
        if (value < low_ - 0.05) low_ = -1e9;
        if (low_ > high_) low_ = -1e9, high_ = 1e9;
        asked_ = value + turn;
        const double wanted = turn;
        turn = std::clamp(turn, low_ - value, high_ - value);
        if (pushing > 0) turn = std::min(turn, 0.0);
        if (pushing < 0) turn = std::max(turn, 0.0);
        if (turn != wanted && now - probe_at_ >= 1000) probe_at_ = now, turn = wanted;
        asked_at_ = now;
        last_ = value;
    }

private:
    static constexpr ULONGLONG kStuckMs = 40, kSoftStuckMs = 20;
    bool soft_;
    double low_ = -1e9, high_ = 1e9, last_ = NAN, asked_ = 0;
    int dir_ = 0;
    ULONGLONG since_ = 0, asked_at_ = 0, probe_at_ = 0;
};

// Turns the look component by the gyro's degrees (yaw right, pitch up).
bool turn_look(uintptr_t look, double pitch_deg, double yaw_deg) {
    float yaw, pitch;
    if (!look || !mem::rd(look + kLookYaw, yaw) || !mem::rd(look + kLookPitch, pitch) || !std::isfinite(yaw) ||
        !std::isfinite(pitch) || std::abs(yaw) > 4 || std::abs(pitch) > 2)
        return false;
    yaw = float(yaw - yaw_deg * kPi / 180.0);
    pitch = float(std::fmax(-kMaxPitch, std::fmin(kMaxPitch, pitch + pitch_deg * kPi / 180.0)));
    return mem::guarded_store(look + kLookYaw, &yaw, sizeof yaw) &&
           mem::guarded_store(look + kLookPitch, &pitch, sizeof pitch);
}

// Turns the active camera, and the camera it blends from after a switch. A camera without a stored front gets the
// turn in its frame, which the game undoes: the stick fallback then sees it and learns that camera's stick speeds.
bool turn_front(double pitch_deg, double yaw_deg) {
    const uintptr_t d = director();
    const uintptr_t cam = d ? mem::rdp(d + kActiveCamera) : 0;
    double h, p;
    bool front;
    if (!read_view(cam, h, p, front)) return false;
    if (!front) return turn_frame(cam, pitch_deg, yaw_deg);
    if (!turn_camera(cam, pitch_deg, yaw_deg, false)) return false;
    if (const uintptr_t from = mem::rdp(d + kBlendFromCamera); from && from != cam)
        turn_camera(from, pitch_deg, yaw_deg, true);
    return true;
}

bool cursor_shown() {
    CURSORINFO ci{sizeof ci};
    return GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor;
}

class RageEngine final : public Engine {
public:
    const char* name() const override { return "RAGE"; }

    // RDR2: <root>\<exe> with <root>\common_0.rpf and <root>\shaders_x64.rpf. GTA IV (and its episodes): <root>\<exe> with
    // the loose <root>\common\data and <root>\pc\data folders; its game exe is 32-bit, so only its 64-bit launcher can
    // load this DLL (is_launcher).
    bool detect(const std::wstring& exe_path) const override {
        const std::wstring dir = exe_path.substr(0, exe_path.find_last_of(L"\\/"));
        return (exists(dir + L"\\common_0.rpf") && exists(dir + L"\\shaders_x64.rpf")) ||
               (exists(dir + L"\\common\\data") && exists(dir + L"\\pc\\data"));
    }

    // GTA IV's PlayGTAIV.exe starts the game.
    bool is_launcher(const std::wstring& exe_path) const override {
        const std::wstring exe = exe_path.substr(exe_path.find_last_of(L"\\/") + 1);
        return _wcsicmp(exe.c_str(), L"PlayGTAIV.exe") == 0;
    }

    const wchar_t* window_class() const override { return L"sgaWindow"; }

    bool frame_source(FrameFn frame) override {
        g_frame = frame;
        if (HANDLE thread = CreateThread(nullptr, 0, &frame_thread, nullptr, 0, nullptr)) {
            CloseHandle(thread);
            return true;
        }
        log("rage: can't start the gyro frame thread (error %lu); the gyro frame stays on PeekMessageW", GetLastError());
        return false;
    }

    void configure() override {
        load_zoom_reference();
        Rdr2Diag::provide_watch();
    }
    void settings_changed() override { load_zoom_reference(); }

    // The unzoomed FOV for zoom compensation: the generic [Gyro4All] ZoomReferenceFOV= (horizontal degrees, profile or
    // Gyro4All.ini); 0 or implausible uses the FOV of the camera in use when it isn't a zoom camera. At start and on save.
    void load_zoom_reference() {
        const double fov = fov::reference_setting();
        if (fov != zoom_reference_fov_)
            log("rage: zoom reference FOV %.1f degrees ([Gyro4All] ZoomReferenceFOV%s)", fov,
                fov > 0 ? "" : ": 0, the unzoomed camera's FOV");
        zoom_reference_fov_ = fov;
    }

    // The weapon view inherits the default one: nothing changes until the player sets it up, e.g. the gyro on only there.
    std::vector<ViewInfo> views() const override {
        return {{kDefaultView, "Default", 0, true}, {kWeaponView, "Weapon drawn", kDefaultView, true}};
    }

    // A weapon drawn (kWeaponState), aimed or fired from the hip (their cameras), logged when it changes.
    bool weapon_drawn(uintptr_t cam) {
        static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        struct { uint32_t state, id; } w{};
        const uintptr_t vtable = cam ? mem::rdp(cam) : 0;
        const bool aim = vtable == base + 0x3399308 || vtable == base + 0x3399608;
        const bool now_drawn =
            aim || (build_ok() && mem::rd(base + kWeaponState, w) && w.state != 0 &&
                    !(w.state == kWeaponHolstered && w.id == kHolsteredId));
        // Diagnostics: picking up an object in first person read as a weapon drawn for ~2 s (MODLOG 2027-01-02); the raw
        // entry on each change tells that state from a real draw. At most 400 lines a session.
        if ((w.state != last_weapon_.state || w.id != last_weapon_.id) && weapon_lines_ < 400) {
            ++weapon_lines_;
            log("rage: weapon entry state %u id 0x%08x (camera RDR2.exe+0x%llX)", w.state, w.id,
                vtable ? (unsigned long long)(vtable - base) : 0ull);
        }
        last_weapon_ = {w.state, w.id};
        // The state drops for a frame or two when the aim camera comes and goes: holstered only after 300 ms below
        // drawn, so the view doesn't flip at each aim.
        const ULONGLONG now = GetTickCount64();
        if (now_drawn) holstered_since_ = 0;
        else if (!holstered_since_) holstered_since_ = now;
        const bool drawn = now_drawn || (drawn_ && now - holstered_since_ < 300);
        if (drawn != drawn_) log("rage: weapon %s", drawn ? (aim ? "aimed" : "drawn") : "holstered");
        drawn_ = drawn;
        return drawn;
    }

    // The default view, held while a mouse cursor is shown; turned through the active camera's front, else (no camera:
    // loading) the gyro as right stick.
    EngineFrame read_frame() override {
        EngineFrame f;
        const bool was = cursor_;
        cursor_ = cursor_shown();
        if (cursor_ != was) log("rage: mouse cursor %s", cursor_ ? "shown (menu)" : "hidden");
        double h, p;
        bool front;
        const uintptr_t cam = active_camera();
        g_diag.frame(director(), cam, vertical_fov());
        const bool menu = menu_open(cam);
        // With a weapon drawn or aimed, L2 on a character aims at it (the state is 1 then too, e.g. the aiming and
        // shooting tutorial at the start): the gyro stays on.
        const bool drawn = weapon_drawn(cam);
        const bool picking = !menu && picking_up_now();
        const bool interacting = !menu && !picking && interacting_now() && !drawn;
        const bool camera = read_view(cam, h, p, front);
        if (camera != camera_)
            log("rage: gameplay camera %s", camera ? "found (gyro turns the camera)" : "gone (gyro as right stick)");
        camera_ = camera;
        f.cursor = cursor_;
        f.no_camera = !camera;
        f.in_game = true;
        f.view_id = menu || picking || interacting ? 0 : drawn ? kWeaponView : kDefaultView;
        f.target = menu          ? "wheel or menu open (gyro off)"
                   : picking     ? "picking up an object (gyro off)"
                   : interacting ? "interacting with a character (gyro off)"
                   : camera      ? "gameplay camera front"
                                 : "no camera (gyro as right stick)";
        if (camera) {
            if (auto z = zoom_fov(cam)) f.zoom_fov = *z;
        }
        track_body_hold(camera && !menu && !picking && !interacting ? cam : 0);
        f.stick_yaw = body_hold_;
        // The game's stick turns these otherwise than the usual cameras (cover: about 40 deg/s, curve 1.75; the seat and
        // the lead: clamped), so the stick fallback doesn't learn its model from them: it saved cover's over the game's.
        f.stick_unlike = camera && (cover_camera(cam) || (first_person_camera(cam) && (look_active_ || look_cam_ == cam)));
        return f;
    }

    // The wheel, satchel, log or pause menu is open (kMenuState 2), logged when it changes. The binoculars set that state
    // too (~20 ms after their camera, exe+0x3399c08, comes in): not a menu while that camera is active.
    bool menu_open(uintptr_t cam) {
        static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        uint32_t v = 0;
        const bool binoculars = cam && mem::rdp(cam) == base + 0x3399c08;
        const bool open = build_ok() && !binoculars && mem::rd(base + kMenuState, v) && v == 2;
        if (open != menu_)
            log("rage: %s (%u)", open ? "wheel, satchel, log or pause open: the gyro is off" : "back in play", v);
        menu_ = open;
        return open;
    }

    // L2 holds a character or horse for an interaction (kInteractState 1), logged when it changes. The gyro is off
    // meanwhile: its writes would build up in the camera's front without turning the picture, and the game then undid
    // the writes after the release, so the stick fallback took the gyro for seconds.
    // Picking up an object (kPickupState 2), logged with the entry's value when it changes.
    bool picking_up_now() {
        static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        struct { uint32_t state, id; } e{};
        const bool read = build_ok() && mem::rd(base + kPickupState, e);
        const bool on = read && e.state == 2;
        if (read && (e.state != pickup_entry_.state || e.id != pickup_entry_.id) && pickup_lines_ < 200) {
            ++pickup_lines_;
            log("rage: pickup entry state %u id 0x%08x%s", e.state, e.id,
                on != picking_ ? on ? ": picking up an object, the gyro is off" : ": back in play" : "");
        }
        if (read) pickup_entry_ = {e.state, e.id};
        if (picking_ && !on) pickup_end_ = GetTickCount64();
        picking_ = on;
        // The camera is still held for a moment after the state ends (examining an object: the frame's writes undone
        // for the first 8 frames after it, so the stick fallback started and the gyro went to the look component).
        return on || GetTickCount64() - pickup_end_ < kPickupSettleMs;
    }

    bool interacting_now() {
        static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        uint32_t v = 0;
        const bool on = build_ok() && mem::rd(base + kInteractState, v) && v == 1;
        if (on != interacting_)
            log("rage: %s", on ? drawn_ ? "L2 on a character with a weapon drawn: aiming, the gyro stays on"
                                        : "interacting with a character (L2): the gyro is off"
                               : "interaction over");
        interacting_ = on;
        return on;
    }

    // The yaw the first-person camera cut from the last write (its body limit) goes again with the next frames' turns,
    // until the body has turned far enough to take it, so a flick turns its whole angle there (later than in third
    // person). A cut is the frame turned back against that write by the next update, at most that write's turn; a turn
    // the other way (the player changed direction) drops it, and so do another camera and 1.5 s of carrying.
    bool apply(double pitch, double yaw) override {
        applied_ = true;
        const uintptr_t cam = active_camera();
        const bool fp = first_person_camera(cam);
        if (fp && uses_look(cam)) {  // leading a horse, seated: the look component takes the turn
            const bool ok = turn_look(look_component(cam), pitch, yaw);
            remember_write(0, 0);
            return ok;
        }
        double owed = fp ? cut_yaw(cam) : 0;
        if (fp && owed != 0) note_body_hold(cam, owed);
        if (body_hold_) owed = 0;  // the yaw goes to the stick meanwhile
        if (owed != 0 && yaw * owed < 0 && std::abs(yaw) > 0.2) owed = 0;
        const ULONGLONG now = GetTickCount64();
        if (owed == 0) owed_since_ = 0;
        else if (!owed_since_) owed_since_ = now;
        else if (now - owed_since_ > 1500) owed = 0;
        if (owed != 0 && !logged_cut_) {
            logged_cut_ = true;
            log("rage: the first-person camera held back %.1f degrees of a turn (its limit against the body): carried to "
                "the next frames", std::abs(owed));
        }
        const double total = yaw + owed;
        g_diag.before_write();
        const bool ok = turn_front(pitch, total);
        if (ok) g_diag.after_write();
        remember_write(ok && fp ? cam : 0, total);
        return ok;
    }

    // A frame without a gyro turn right after a cut still carries it (a flick's turn ends while the body catches up).
    void after_frame(double, double) override {
        const bool applied = applied_;
        applied_ = false;
        if (applied || !wrote_cam_ || cursor_ || body_hold_) return;
        const uintptr_t cam = active_camera();
        const double owed = first_person_camera(cam) ? cut_yaw(cam) : 0;
        if (owed == 0 || (owed_since_ && GetTickCount64() - owed_since_ > 1500)) {
            remember_write(0, 0);
            return;
        }
        if (!owed_since_) owed_since_ = GetTickCount64();
        remember_write(turn_front(0, owed) ? cam : 0, owed);
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        const uintptr_t cam = active_camera();
        double h, p;
        bool front;
        if (!read_view(cam, h, p, front)) return false;
        pitch = p * 180 / kPi;
        yaw = -h * 180 / kPi;
        camera = cam;  // the game makes a new camera object on each switch (on foot, aiming, binoculars, horse)
        return true;
    }

    // Turning the look component: the turn stops where the game stops it (AxisStop), so pushing against the seat's or
    // the lead's limit isn't taken for writes the game undid.
    void limit_turn(double& pitch, double& yaw) override {
        const uintptr_t cam = active_camera();
        if (cover_camera(cam)) {  // its yaw eases into the cover's edge (AxisStop, soft)
            double h, p;
            bool front;
            if (!read_view(cam, h, p, front)) return;
            const double y = -h * 180 / kPi;
            if (cam != cover_cam_) cover_cam_ = cam, cover_yaw_ = y, cover_yaw_stop_.reset();
            cover_yaw_ += std::remainder(y - cover_yaw_, 360.0);  // unwrapped
            cover_yaw_stop_.trim(cover_yaw_, yaw);
            return;
        }
        // Only for a component that drives the view: one the switch only tries (the stick fallback on) learnt a stop
        // from turns that never moved it, and the stick then got no yaw either.
        if (!cam || !first_person_camera(cam) || !uses_look(cam) || !look_active_) return;
        float y;
        double h, p;
        bool front;
        if (!mem::rd(look_component(cam) + kLookYaw, y) || !std::isfinite(y) || !read_view(cam, h, p, front)) return;
        look_yaw_stop_.trim(-y * 180 / kPi, yaw);
        look_pitch_stop_.trim(p * 180 / kPi, pitch);
    }

    // The gyro turns the look component: it drives the view (look_active), or the frame's writes were undone while it
    // was still at rest (write_judged's switch).
    // It goes to rest when it stops matching the frame for kLookRestMs (the view lags it a little in a fast turn): then
    // the switch is dropped too, or the gyro would go on turning it on foot, where it turns nothing (standing up from the
    // domino table: no yaw and the fallback on for 18 s).
    bool uses_look(uintptr_t cam) {
        const uintptr_t look = look_component(cam);
        const ULONGLONG now = GetTickCount64();
        const bool blocked = look_blocked(cam, look);
        bool active = !blocked && look_active(cam, look);
        if (active) look_seen_at_ = now;
        else if (!blocked && look_active_ && look && now - look_seen_at_ < kLookRestMs) active = true;
        if (!active && look_active_) look_cam_ = 0;
        if (active != look_active_ && look_logs_ < 20) {
            ++look_logs_;
            log("rage: the first-person camera's look component %s", active ? "drives the view (leading a horse, seated): "
                "the gyro turns it" : "is at rest: the gyro turns the frame");
        }
        if (active && !look_active_) look_yaw_stop_.reset(), look_pitch_stop_.reset();
        look_active_ = active;
        return active || (look && look_cam_ == cam);
    }

    // The look component the gyro's turn was undone in (write_judged) isn't taken for the view's again until the game
    // itself changes it: the gyro's own writes can leave it matching the frame by chance (first-person cover, aiming:
    // the body turns with the view and the component's few degrees were within the match, so the gyro kept turning a
    // component that turned nothing for 25 s).
    bool look_blocked(uintptr_t cam, uintptr_t look) {
        if (!look_block_cam_) return false;
        float y, p;
        if (cam == look_block_cam_ && look && mem::rd(look + kLookYaw, y) && mem::rd(look + kLookPitch, p) &&
            y == look_block_[0] && p == look_block_[1])
            return true;
        look_block_cam_ = 0;
        return false;
    }

    // First person, the game undid the gyro's writes (the stick fallback starts): the frame's switch to the look
    // component, or back when that didn't keep them either; the fallback's probe writes then tell whether the new one
    // keeps the turn. At most kLookSwitches a camera object, so a camera that keeps neither settles on the fallback.
    void write_judged(WriteVerdict verdict) override {
        g_diag.judged(verdict);
        const uintptr_t cam = active_camera();
        if (cam != look_seen_cam_) look_seen_cam_ = cam, look_switches_ = 0, look_cam_ = 0;
        if (verdict == WriteVerdict::KeptAgain && look_cam_ == cam && cam)
            log("rage: the first-person camera keeps the gyro's turn in its look component");
        // Not right after picking up or examining an object: the camera is still coming back then, whatever it turns.
        if (verdict != WriteVerdict::Started || !first_person_camera(cam) || look_switches_ >= kLookSwitches ||
            GetTickCount64() - pickup_end_ < kPickupNoSwitchMs)
            return;
        ++look_switches_;
        const uintptr_t look = look_component(cam);
        if (look_cam_ == cam || look_active_) {
            look_cam_ = 0;
            look_active_ = false;
            if (look && mem::rd(look + kLookYaw, look_block_[0]) && mem::rd(look + kLookPitch, look_block_[1]))
                look_block_cam_ = cam;
            log("rage: the look component didn't keep the gyro's turn either: back to the first-person frame");
        } else if (look) {
            look_cam_ = cam;
            look_block_cam_ = 0;
            look_yaw_stop_.reset();
            look_pitch_stop_.reset();
            log("rage: the game undid the first-person frame's writes: the gyro turns its look component (leading a "
                "horse and the like)");
        }
    }

    // The current and unzoomed reference FOV, both vertical degrees, for GyroLib's zoom compensation: the rendered FOV,
    // against ZoomReferenceFOV= (converted with the window's aspect) or else the FOV of the last camera that isn't a zoom
    // camera (aim, binoculars), so the on-foot, horse and first-person cameras each count as unzoomed at their own FOV.
    // The widest FOV seen was wrong as a reference: a 90-degree frame when the camera appears after a load halved the
    // gyro everywhere (MODLOG 2026-11-03). The first-person camera's iron sight narrows the FOV without a camera change
    // (52 to 25 degrees): that camera's own unzoomed FOV, kept at cam+0xddc while it aims (MODLOG 2026-11-21), is used.
    std::optional<ZoomFov> zoom_fov(uintptr_t cam) {
        const double current = vertical_fov();
        if (current <= 0) return std::nullopt;
        double reference;
        if (zoom_reference_fov_ > 0) {
            reference = fov::vertical_from_horizontal(zoom_reference_fov_, fov::game_window_aspect());
        } else {
            const bool zoom = zoom_camera(cam);
            if (zoom && !zoom_camera_)
                log("rage: zoom camera (aim or binoculars): unzoomed FOV %.1f degrees vertical", unzoomed_fov_);
            zoom_camera_ = zoom;
            float base_fov = 0;
            if (first_person_camera(cam) && mem::rd(cam + 0xddc, base_fov) && fov::is_valid(base_fov)) {
                if (!first_person_base_)
                    log("rage: first-person camera: unzoomed FOV %.1f degrees vertical (its own)", base_fov);
                unzoomed_fov_ = base_fov;
                first_person_base_ = true;
            } else {
                first_person_base_ = false;
                if (!zoom) unzoomed_fov_ = current;
            }
            reference = unzoomed_fov_;
        }
        if (!fov::is_valid(reference)) return std::nullopt;
        return ZoomFov{current, reference};
    }

    // Only the mouse cursor tells menus apart: GyroLib's "menus only" automatic calibration would never run.
    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (cursor_) return "view=menu (cursor)";
        return camera_ ? "view=default (camera front)" : "view=default (gyro as right stick)";
    }

private:
    // The yaw (degrees, right) the game took back from the last first-person write, in that write's sense; 0 if none.
    double cut_yaw(uintptr_t cam) const {
        double h, p;
        if (cam != wrote_cam_ || wrote_yaw_ == 0 || !read_front(cam + kFrame + 0x10, h, p)) return 0;
        double back = h - wrote_heading_;  // heading grows to the left: yaw = -heading
        back = std::remainder(back, 2 * kPi) * 180 / kPi;
        const double cut = back * (wrote_yaw_ > 0 ? 1 : -1);  // > 0: turned back against the write
        if (cut < 0.05) return 0;
        return std::min(cut, std::abs(wrote_yaw_)) * (wrote_yaw_ > 0 ? 1 : -1);
    }
    // Walking, the game holds the first-person camera to the body for stretches (MODLOG 2026-12-28): the body turns after
    // the written heading slowly or not at all, so most of each yaw write is cut, while the game's stick turns the body
    // at its full speed and the pitch is still written. Seen right after a write that walking lost 30% or more of a
    // clear turn, or all of it (the camera still on its heading of the frame before, the body copy). The yaw goes to
    // the stick for kHoldMs from then; a hold still on then cuts the next write and comes back. The holds come every
    // 2.4-2.6 s walking in the camp (a step cycle?), their real length unknown: 750 ms felt long, so 250.
    void note_body_hold(uintptr_t cam, double owed) {
        double h, p, b;
        const bool frozen = read_front(cam + kFrame + 0x10, h, p) && body_heading(cam, b) &&
                            std::abs(std::remainder(h - b, 2 * kPi)) < kOnBody;
        const bool cut = walking_ && std::abs(wrote_yaw_) >= 0.3 && owed / wrote_yaw_ >= 0.3;
        if (!frozen && !cut) return;
        body_hold_seen_ = GetTickCount64();
        if (!body_hold_) set_body_hold(true);
    }
    // Walking: the first-person camera moves over the ground (cam+0x50, the frame's position) faster than 0.5 m/s.
    void track_body_hold(uintptr_t cam) {
        float pos[3];
        const auto now = std::chrono::steady_clock::now();
        if (!first_person_camera(cam) || !mem::rd(cam + kFrame + 0x30, pos)) {
            if (body_hold_) set_body_hold(false);
            last_fp_cam_ = 0;
            walking_ = false;
            return;
        }
        if (cam == last_fp_cam_) {
            const double dt = std::chrono::duration<double>(now - last_fp_time_).count();
            const double moved = std::hypot(pos[0] - last_fp_pos_[0], pos[1] - last_fp_pos_[1]);
            if (dt > 0.001 && dt < 0.2) {
                if (moved / dt > 0.5) walking_since_ = GetTickCount64();
                walking_ = GetTickCount64() - walking_since_ < 300;
            }
        }
        last_fp_cam_ = cam;
        last_fp_time_ = now;
        std::memcpy(last_fp_pos_, pos, sizeof pos);
        if (body_hold_ && GetTickCount64() - body_hold_seen_ > kHoldMs) set_body_hold(false);
    }
    void set_body_hold(bool on) {
        body_hold_ = on;
        const ULONGLONG now = GetTickCount64();
        if (on) ++body_holds_;
        if (!body_hold_logged_ || now - body_hold_logged_ >= 30000) {
            if (!body_hold_logged_)
                log("rage: the game holds the first-person camera to the body's heading (walking): its yaw goes to the "
                    "stick while it does, the pitch is still written");
            else
                log("rage: first-person camera held to the body's heading %d times in the last 30 s", body_holds_);
            body_hold_logged_ = now;
            body_holds_ = 0;
        }
    }
    static constexpr double kOnBody = 0.0004;  // radians: the camera on the body's heading
    static constexpr ULONGLONG kHoldMs = 250;  // the yaw to the stick this long after the last sign of a hold
    bool body_hold_ = false;
    ULONGLONG body_hold_seen_ = 0, body_hold_logged_ = 0;
    int body_holds_ = 0;
    uintptr_t last_fp_cam_ = 0;
    std::chrono::steady_clock::time_point last_fp_time_{};
    float last_fp_pos_[3] = {};
    ULONGLONG walking_since_ = 0;
    bool walking_ = false;

    void remember_write(uintptr_t cam, double yaw) {
        double h = 0, p = 0;
        wrote_cam_ = cam && read_front(cam + kFrame + 0x10, h, p) ? cam : 0;
        wrote_heading_ = wrote_cam_ ? h : 0;
        wrote_yaw_ = wrote_cam_ ? yaw : 0;
        if (!wrote_cam_) owed_since_ = 0;
    }

    static constexpr int kLookSwitches = 6;
    uintptr_t look_cam_ = 0;       // the first-person camera whose look component takes the gyro's turn, 0 = none
    uintptr_t look_seen_cam_ = 0;  // the camera the switches below count for
    int look_switches_ = 0;
    ULONGLONG pickup_end_ = 0;  // when the last pickup or examination ended
    static constexpr ULONGLONG kPickupSettleMs = 400, kPickupNoSwitchMs = 2000;
    AxisStop look_yaw_stop_, look_pitch_stop_;
    AxisStop cover_yaw_stop_{true};
    uintptr_t cover_cam_ = 0;
    double cover_yaw_ = 0;  // the cover camera's yaw, degrees right, unwrapped
    bool look_active_ = false;
    ULONGLONG look_seen_at_ = 0;
    uintptr_t look_block_cam_ = 0;  // the camera whose look component holds look_block_ since its turn was undone
    float look_block_[2] = {};
    static constexpr ULONGLONG kLookRestMs = 400;
    int look_logs_ = 0;
    uintptr_t wrote_cam_ = 0;   // the first-person camera last written, 0 = none
    double wrote_heading_ = 0;  // its frame's heading right after that write (radians)
    double wrote_yaw_ = 0;      // that write's yaw (degrees, right)
    ULONGLONG owed_since_ = 0;  // when the carried cut began, 0 = none
    bool applied_ = false;      // apply ran this frame
    bool logged_cut_ = false;
    bool cursor_ = false;
    bool camera_ = false;
    double zoom_reference_fov_ = 0;  // [Gyro4All] ZoomReferenceFOV=, horizontal degrees; 0 = the unzoomed camera's
    double unzoomed_fov_ = 0;        // vertical degrees, of the last camera that isn't a zoom camera
    bool zoom_camera_ = false;
    bool first_person_base_ = false;  // unzoomed_fov_ is the first-person camera's own (cam+0xddc)
    bool menu_ = false;               // the wheel, satchel, log or pause menu is open
    bool interacting_ = false;        // L2 holds a character or horse for an interaction
    bool picking_ = false;            // picking up an object
    struct { uint32_t state, id; } pickup_entry_{};
    int pickup_lines_ = 0;
    bool drawn_ = false;  // a weapon is drawn or aimed
    struct { uint32_t state, id; } last_weapon_{};
    int weapon_lines_ = 0;
    ULONGLONG holstered_since_ = 0;
};

}  // namespace

Engine& engine() {
    static RageEngine e;
    return e;
}

}  // namespace gyro4all::rage
