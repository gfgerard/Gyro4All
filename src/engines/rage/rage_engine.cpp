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
        const bool interacting = !menu && interacting_now();
        const bool camera = read_view(cam, h, p, front);
        if (camera != camera_)
            log("rage: gameplay camera %s", camera ? "found (gyro turns the camera)" : "gone (gyro as right stick)");
        camera_ = camera;
        f.cursor = cursor_;
        f.no_camera = !camera;
        f.in_game = true;
        f.view_id = menu || interacting ? 0 : weapon_drawn(cam) ? kWeaponView : kDefaultView;
        f.target = menu          ? "wheel or menu open (gyro off)"
                   : interacting ? "interacting with a character (gyro off)"
                   : camera      ? "gameplay camera front"
                                 : "no camera (gyro as right stick)";
        if (camera) {
            if (auto z = zoom_fov(cam)) f.zoom_fov = *z;
        }
        track_body_hold(camera && !menu && !interacting ? cam : 0);
        f.stick_yaw = body_hold_;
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
    bool interacting_now() {
        static const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        uint32_t v = 0;
        const bool on = build_ok() && mem::rd(base + kInteractState, v) && v == 1;
        if (on != interacting_) log("rage: %s", on ? "interacting with a character (L2): the gyro is off" : "interaction over");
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

    void write_judged(WriteVerdict verdict) override { g_diag.judged(verdict); }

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
    bool drawn_ = false;  // a weapon is drawn or aimed
    ULONGLONG holstered_since_ = 0;
};

}  // namespace

Engine& engine() {
    static RageEngine e;
    return e;
}

}  // namespace gyro4all::rage
