// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// RAGE: Red Dead Redemption (2010; the PC port of 2024, `RDR.exe`, DX12; MODLOG 2026-12-10). Detected by `RDR.exe` with
// the game's archives in `game\` (`game\camera.rpf`); `PlayRDR.exe` starts it and loads no winmm.dll.
//
// Static triage of the exe: no Denuvo or Themida sections, no RTTI of the camera classes, imports WINMM.dll (the proxy
// loads), XINPUT1_4 and PeekMessageW. The world is Y up.
//
// The on-foot camera is an orbit camera (vtable exe+0x1cac5b0, its object in the exe's large static arena). Its update
// (slot +0x70, exe+0x41de90) rebuilds the view each frame by looking from the camera's position (+0x4c0, the translation
// row of its frame at +0x490) at a point beside the player (+0x3c0 plus offsets): every stored angle and matrix is
// derived from that position (exe+0x41f610), so writes to them never stay. Turning the position around +0x3c0 together
// with the frame's three rows (+0x490/+0x4a0/+0x4b0) is kept, and the view follows (write tests: 30 and 60 degrees of
// yaw, 15 of pitch, MODLOG 2026-12-10). The slot is replaced: the gyro's turn since the last update turns the position
// and the frame, then the original runs. While the camera doesn't update (horse, cutscenes, other cameras), the gyro goes
// to the game as right-stick input (the core's blind stick fallback).
//
// Riding shotgun on a wagon uses a second orbit camera (vtable exe+0x1cac4f8, the same update and layout). It eases its
// position back to its stored angles (+0x150 yaw and +0x164 pitch, radians), so there the turn is added to those too
// (write tests, MODLOG 2026-12-14); writing the position alone was undone within a second.
//
// The wagon's Gatling gun has its own camera, not an orbit one: an object named "Gatling_Camera" (vtable exe+0x1c58d18)
// that keeps the yaw at +0x40 and copies of the pitch (+0x90) and of its position (+0x100). The pitch it reads is a
// variable of the camera scripts' current state (see below). The gyro's turn is written to those two values (radians; write
// tests, MODLOG 2026-12-15) while the gun's scripted camera (also "Gatling_Camera", vtable exe+0x1cac890, update
// exe+0x4245e0) updates. Its position is the render camera's (exe+0x22f8330) only at rest: in play the two part for a frame
// or for many seconds (MODLOG 2026-12-24), so that match is only the second sign of the gun, kept with a margin.
//
// The game's cameras are scripted (CMX, `game\camera.rpf`): one object each, {vtable, name}, all updated through slot
// +0x70 (list in MODLOG 2026-12-23). While one runs, +0xb8 points to the scripts' state: {previous, current, game}, each a
// pointer to a pointer to a set of variables, whose table (+8) holds a pointer per variable. In the first two, variable 4
// is the view's pitch (up positive) and 13 its yaw (left positive), radians.
//
// Cover ("Cover_Camera", vtable exe+0x1cac410, update exe+0x41c3e0) starts each update from the previous state's yaw and
// pitch (its parameter 1 is that very yaw variable) and adds the stick to them, so the gyro's turn is added to them just
// before. Its script also turns the view to the cover's direction when the cover begins and each time the player stops,
// until it gets there or the stick is touched: a yes/no value kept between frames, which its pitch and yaw both read. The
// gyro's turn clears it, as the stick does.
//
// Zoom compensation: the game viewport's vertical FOV (a static viewport at exe+0x2b66d50: 1920x1080, near 0.1, far 7500;
// FOV at +0x68 in degrees, the tangents of the half angles at +0x78/+0x7c): 55.52 on foot, eased to 40.65 while aiming,
// 7.38 through a rifle's scope, 60 for moments (MODLOG 2026-12-10). It is used only while the vertical tangent matches
// it. The reference is fixed, the on-foot FOV (kUnzoomedFov, the same in three installs, Epic and Steam): menus and
// cutscenes hold other FOVs for minutes, so none taken from what is held stays right (MODLOG 2026-12-14).
//
// Weapon wheel: the byte at exe+0x7b273df is 0xff while it is open, 0 otherwise (cued search and two cued checks,
// MODLOG 2026-12-10); the gyro is off meanwhile. It lies in the exe's static arena and held another value for a whole
// session in another install (MODLOG 2026-12-11): only 0xff counts, and a wheel "open" for over kStuckMs is taken for a
// stuck flag and ignored; and it counts only after having been seen at 0.
//
// The slot is patched only when it holds its known function (another build: nothing is).
#include "rage.hpp"

#include "engine.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace gyro4all::rage {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

constexpr double kPi = 3.14159265358979323846, kRadians = kPi / 180;
// RDR.exe as installed on 2026-12-10 (Epic).
constexpr uintptr_t kOrbitVtable = 0x1cac5b0, kUpdateSlot = 0x70, kUpdate = 0x41de90;
constexpr uintptr_t kRideVtable = 0x1cac4f8;          // the riding (wagon passenger) orbit camera
constexpr uintptr_t kRideYaw = 0x150, kRidePitch = 0x164;  // its stored angles, radians
// In the camera object: the point it orbits (the player), its frame (right, up, forward rows, then the position).
constexpr uintptr_t kPivot = 0x3c0, kFrame = 0x490, kPosition = 0x4c0;
// The view's pitch is kept inside this (the game's own limits aren't known yet).
constexpr double kMaxPitch = 70 * kRadians;
constexpr ULONGLONG kIdleMs = 150;  // no update for this long: the camera isn't shown
constexpr uintptr_t kViewportFov = 0x2b66db8, kViewportTan = 0x2b66dc8;
constexpr uintptr_t kWeaponWheel = 0x7b273df;
constexpr uintptr_t kRenderEye = 0x22f8330;  // the render camera's world position
// The Gatling gun's camera: its object and fields, and the arena it is searched in.
constexpr uintptr_t kGatlingVtable = 0x1c58d18, kGatlingName = 0x150, kGatlingYaw = 0x40, kGatlingEye = 0x100;
constexpr double kGatlingEnter = 0.05, kGatlingLeave = 1.0;  // from the render camera's position
constexpr uintptr_t kGunVtable = 0x1cac890, kGunUpdate = 0x4245e0;  // the gun's scripted camera
constexpr uintptr_t kArenaBegin = 0xe000000, kArenaEnd = 0x10000000;
// The cover camera, and the camera scripts' state (see the header).
constexpr uintptr_t kCoverVtable = 0x1cac410, kCoverUpdate = 0x41c3e0;
constexpr uintptr_t kScriptState = 0xb8;
constexpr int kPrevious = 0, kCurrent = 1;  // its sets of variables
constexpr int kPitchVar = 4, kYawVar = 13;
// The script nodes from the cover camera's pitch to its "recentring" value, by vtable (exe+0x41c5a0 reads the parameters).
constexpr uintptr_t kParameters = 0xa0, kPitchParameter = 0x50, kNodeInput = 0x18, kNodeIndex = 0x20;
constexpr uintptr_t kOutputNode = 0x1d0b148, kFunctionNode = 0x1d0ac60, kFunctionOutputs = 0xa0;
constexpr uintptr_t kNamedNode = 0x1d03080, kNamedValue = 0x38, kSelectNode = 0x1d07750;
constexpr uintptr_t kDelayNode = 0x1d07890, kDelayNext = 0x40, kDelayValue = 0x48;
constexpr ULONGLONG kSearchEveryMs = 3000;
constexpr ULONGLONG kStuckMs = 30000;  // a weapon wheel "open" this long is a stuck flag
constexpr float kUnzoomedFov = 55.517078f;  // vertical degrees, on foot

using UpdateFn = uintptr_t (*)(void* camera, void* a2, void* a3, void* a4);
UpdateFn g_original = nullptr, g_cover_original = nullptr, g_gun_original = nullptr;
uintptr_t g_base = 0;
Engine::FrameFn g_frame = nullptr;  // the core's gyro frame (Engine::extra_frames)

// The gyro's whole turn so far (radians; yaw turns right, pitch up), added by apply; the camera takes what it hasn't.
std::atomic<double> g_total_yaw{0}, g_total_pitch{0};
std::atomic<ULONGLONG> g_last_update{0};
std::atomic<ULONGLONG> g_gun_update{0};  // the Gatling gun's scripted camera
std::atomic<uint64_t> g_gun_updates{0};
std::atomic<DWORD> g_hook_thread{0};
std::atomic<uint64_t> g_updates{0}, g_turns{0};
std::atomic<uintptr_t> g_script_state{0};  // the camera scripts' state, from the last camera updated

struct V3 {
    double x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
bool finite(V3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Rodrigues: v turned by angle a about the unit axis k.
V3 rotate(V3 v, V3 k, double a) {
    const double c = std::cos(a), s = std::sin(a);
    return v * c + cross(k, v) * s + k * (dot(k, v) * (1 - c));
}

bool read3(uintptr_t at, V3& v) {
    float f[3];
    if (!mem::guarded_copy(f, at, sizeof f)) return false;
    v = {f[0], f[1], f[2]};
    return finite(v);
}

void write3(uintptr_t at, V3 v) {
    const float f[3] = {float(v.x), float(v.y), float(v.z)};
    mem::guarded_store(at, f, sizeof f);
}

// Turns the orbit camera: its position around the pivot and its frame's rows, by yaw about the world's up (positive
// turns right) and then pitch about the horizontal axis across the view (positive looks up). `stored`: the camera keeps
// its angles and eases back to them, so they take the turn too.
void turn_orbit(uintptr_t cam, double yaw, double pitch, bool stored) {
    V3 pivot{}, pos{}, rows[3]{};
    if (!read3(cam + kPivot, pivot) || !read3(cam + kPosition, pos)) return;
    for (int i = 0; i < 3; ++i)
        if (!read3(cam + kFrame + 0x10 * i, rows[i])) return;
    V3 offset = pos - pivot;
    const double distance = std::sqrt(dot(offset, offset));
    const double forward_len = std::sqrt(dot(rows[2], rows[2]));
    if (!(distance > 0.1 && distance < 50) || !(forward_len > 0.9 && forward_len < 1.1)) return;
    // Yaw: about +Y; a positive angle turns the forward row from +Z toward +X, to the view's left.
    const V3 up{0, 1, 0};
    offset = rotate(offset, up, -yaw);
    for (V3& r : rows) r = rotate(r, up, -yaw);
    // Pitch: about the view's horizontal right axis (from the forward row, not the offset: aiming over the shoulder or
    // through a scope the offset points sideways, and an axis from it rolled the view instead); a positive angle moves
    // the camera down behind the player and the view looks up. Kept inside kMaxPitch (forward row's elevation).
    const double current = std::asin(std::fmax(-1.0, std::fmin(1.0, rows[2].y / forward_len)));
    const double target = std::fmax(std::fmin(-kMaxPitch, current), std::fmin(std::fmax(kMaxPitch, current), current + pitch));
    const double dp = target - current;
    const double horizontal = std::hypot(rows[2].x, rows[2].z);
    if (dp != 0 && horizontal > 1e-3) {
        const V3 axis{rows[2].z / horizontal, 0, -rows[2].x / horizontal};
        offset = rotate(offset, axis, -dp);
        for (V3& r : rows) r = rotate(r, axis, -dp);
    }
    for (int i = 0; i < 3; ++i) write3(cam + kFrame + 0x10 * i, rows[i]);
    write3(cam + kPosition, pivot + offset);
    if (!stored) return;
    float angle = 0;
    if (mem::rd(cam + kRideYaw, angle) && std::isfinite(angle)) {
        angle = float(std::remainder(angle - yaw, 2 * kPi));
        mem::guarded_store(cam + kRideYaw, &angle, sizeof angle);
    }
    if (dp != 0 && horizontal > 1e-3 && mem::rd(cam + kRidePitch, angle) && std::isfinite(angle)) {
        angle = float(angle + dp);
        mem::guarded_store(cam + kRidePitch, &angle, sizeof angle);
    }
}

bool in_arena(uintptr_t at) { return at >= g_base + kArenaBegin && at + 8 <= g_base + kArenaEnd; }

// Follows pointers from `at`, one per offset; 0 when it can't. Only through the arena, which is mapped as a whole: a wild
// pointer would raise an access violation, and the game's own handler reports it as a crash even in a guarded read.
uintptr_t follow(uintptr_t at, std::initializer_list<uintptr_t> offsets) {
    for (const uintptr_t offset : offsets)
        if (!in_arena(at + offset) || !mem::rd(at + offset, at)) return 0;
    return in_arena(at) ? at : 0;
}

uintptr_t script_variable(int set, int index) {
    return follow(g_script_state.load(), {uintptr_t(8 * set), 0, 8, uintptr_t(8 * index)});
}

// The same, to a script node of a known kind.
uintptr_t follow_node(uintptr_t at, std::initializer_list<uintptr_t> offsets, uintptr_t vtable) {
    uintptr_t kind = 0;
    const uintptr_t node = follow(at, offsets);
    return node && mem::rd(node, kind) && kind == g_base + vtable ? node : 0;
}

void add_to_variable(int set, int index, double turn) {
    const uintptr_t at = turn != 0 ? script_variable(set, index) : 0;
    float value = 0;
    if (!at || !mem::rd(at, value) || !std::isfinite(value)) return;
    value = float(index == kYawVar ? std::remainder(value + turn, 2 * kPi) : value + turn);
    mem::guarded_store(at, &value, sizeof value);
}

// The gyro's turn one kind of camera hasn't taken yet.
struct Taker {
    double yaw = 0, pitch = 0;
    ULONGLONG last = 0;

    // At each of its updates. False on the first one after a pause: what was turned meanwhile isn't given all at once.
    bool take(double& dy, double& dp) {
        const ULONGLONG now = GetTickCount64();
        const bool fresh = now - last <= kIdleMs;
        const double total_yaw = g_total_yaw.load(), total_pitch = g_total_pitch.load();
        dy = fresh ? total_yaw - yaw : 0;
        dp = fresh ? total_pitch - pitch : 0;
        yaw = total_yaw;
        pitch = total_pitch;
        last = now;
        g_last_update = now;
        g_hook_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
        g_updates.fetch_add(1, std::memory_order_relaxed);
        if (dy != 0 || dp != 0) g_turns.fetch_add(1, std::memory_order_relaxed);
        return fresh;
    }
};

// The cover's script stops turning the view to the cover's direction, as when the stick is touched.
void stop_cover_recentring(uintptr_t cam) {
    const uintptr_t output = follow_node(cam, {kParameters, 0, kPitchParameter}, kOutputNode);
    const uintptr_t function = follow_node(output, {kNodeInput}, kFunctionNode);
    uint32_t index = 0;
    if (!function || !mem::rd(output + kNodeIndex, index) || index > 16) return;
    const uintptr_t pitch = follow_node(function, {kFunctionOutputs, 0, uintptr_t(16 * index)}, kNamedNode);
    const uintptr_t select = follow_node(pitch, {kNodeInput}, kSelectNode);
    const uintptr_t recentring = follow_node(select, {kNodeInput}, kNamedNode);
    const uintptr_t delay = follow_node(recentring, {kNodeInput}, kDelayNode);
    if (!delay) {
        static bool told = false;
        if (!told) log("rdr: the cover's recentring wasn't found: the game may turn the view back");
        told = true;
        return;
    }
    const uint8_t no = 0;
    for (const uintptr_t value : {follow(delay, {kDelayValue}), follow(delay, {kDelayNext}), follow(recentring, {kNamedValue})})
        if (value) mem::guarded_store(value, &no, sizeof no);
}

void note_script_state(uintptr_t cam) {
    uintptr_t state = 0;
    if (mem::rd(cam + kScriptState, state) && state) g_script_state = state;
}

uintptr_t hooked_update(void* camera, void* a2, void* a3, void* a4) {
    if (g_frame) g_frame();  // the gyro's turn up to now, when the game thread updates the camera (else nothing)
    static Taker taker;
    const auto cam = reinterpret_cast<uintptr_t>(camera);
    note_script_state(cam);
    double dy = 0, dp = 0;
    taker.take(dy, dp);
    if (dy != 0 || dp != 0) {
        uintptr_t vtable = 0;
        turn_orbit(cam, dy, dp, mem::rd(cam, vtable) && vtable == g_base + kRideVtable);
    }
    return g_original(camera, a2, a3, a4);
}

uintptr_t hooked_cover_update(void* camera, void* a2, void* a3, void* a4) {
    if (g_frame) g_frame();
    static Taker taker;
    note_script_state(reinterpret_cast<uintptr_t>(camera));
    double dy = 0, dp = 0;
    if (!taker.take(dy, dp)) log("rdr: cover camera shown: the gyro turns it");
    if (dy != 0 || dp != 0) {
        add_to_variable(kPrevious, kYawVar, -dy);
        add_to_variable(kPrevious, kPitchVar, dp);
        stop_cover_recentring(reinterpret_cast<uintptr_t>(camera));
    }
    return g_cover_original(camera, a2, a3, a4);
}

// The gyro frame's own writes (RdrEngine::apply) turn the gun: here only the sign that its camera runs.
uintptr_t hooked_gun_update(void* camera, void* a2, void* a3, void* a4) {
    note_script_state(reinterpret_cast<uintptr_t>(camera));
    g_gun_update = GetTickCount64();
    g_gun_updates.fetch_add(1, std::memory_order_relaxed);
    if (g_frame) g_frame();
    return g_gun_original(camera, a2, a3, a4);
}

// The arena's addresses that hold `value` (8-byte aligned).
std::vector<uintptr_t> arena_find(uintptr_t value) {
    std::vector<uintptr_t> found;
    std::vector<uint64_t> chunk(0x10000 / 8);
    for (uintptr_t at = g_base + kArenaBegin; at < g_base + kArenaEnd; at += 0x10000) {
        if (!mem::guarded_copy(chunk.data(), at, 0x10000)) continue;
        for (size_t i = 0; i < chunk.size(); ++i)
            if (chunk[i] == value) found.push_back(at + 8 * i);
    }
    return found;
}

// The wagon Gatling gun's camera: the yaw is its own, the pitch is the scripts' current one.
class Gatling {
public:
    // The gun's camera is in use: its scripted camera runs, or its position is the render camera's.
    bool shown(bool running) {
        // Each time the gun is taken its object is looked for again: another gun, or a load, may have another one.
        if (object_ && ((running && !running_) || !is_gun(object_))) {
            object_ = 0;
            next_search_ = 0;
        }
        running_ = running;
        if (!object_) search();
        if (!object_ || running) {
            matched_ = false;
            return object_ != 0;
        }
        matched_ = distance(object_) < (matched_ ? kGatlingLeave : kGatlingEnter);
        return matched_;
    }

    // Radians, yaw right.
    void turn_yaw(double yaw) const {
        float angle = 0;
        if (yaw != 0 && mem::rd(object_ + kGatlingYaw, angle) && std::isfinite(angle)) {
            angle = float(std::remainder(angle - yaw, 2 * kPi));
            mem::guarded_store(object_ + kGatlingYaw, &angle, sizeof angle);
        }
    }

private:
    static bool is_gun(uintptr_t at) {
        uintptr_t vtable = 0;
        char name[15] = {};
        return mem::rd(at, vtable) && vtable == g_base + kGatlingVtable &&
               mem::guarded_copy(name, at + kGatlingName, sizeof name) &&
               std::memcmp(name, "Gatling_Camera", sizeof name) == 0;
    }

    // From the render camera's position.
    static double distance(uintptr_t at) {
        V3 eye{}, render{};
        if (!read3(at + kGatlingEye, eye) || !read3(g_base + kRenderEye, render)) return HUGE_VAL;
        const V3 d = eye - render;
        return std::sqrt(dot(d, d));
    }

    // The gun's camera nearest to the render camera.
    void search() {
        const ULONGLONG now = GetTickCount64();
        if (now < next_search_) return;
        next_search_ = now + kSearchEveryMs;
        int count = 0;
        double nearest = 0;
        for (const uintptr_t found : arena_find(g_base + kGatlingVtable)) {
            if (!is_gun(found)) continue;
            const double d = distance(found);
            if (count++ == 0 || d < nearest) {
                object_ = found;
                nearest = d;
            }
        }
        if (!object_ || object_ == logged_) return;
        logged_ = object_;
        log("rdr: the Gatling gun's camera at exe+%#llx (%d found, %.2f from the render camera)",
            static_cast<unsigned long long>(object_ - g_base), count, nearest);
    }

    uintptr_t logged_ = 0;
    bool running_ = false, matched_ = false;
    uintptr_t object_ = 0;
    ULONGLONG next_search_ = 0;
};

class RdrEngine final : public Engine {
public:
    const char* name() const override { return "RAGE-RDR"; }

    bool detect(const std::wstring& exe_path) const override {
        const size_t at = exe_path.find_last_of(L"\\/");
        const std::wstring dir = exe_path.substr(0, at), exe = exe_path.substr(at + 1);
        return _wcsicmp(exe.c_str(), L"RDR.exe") == 0 && exists(dir + L"\\game\\camera.rpf");
    }

    void extra_frames(FrameFn frame) override { g_frame = frame; }
    void configure() override {}
    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    // The default view while the orbit camera updates; otherwise the gyro as right stick.
    EngineFrame read_frame() override {
        if (state_ == 0) install();
        ++frames_;
        const bool shown = state_ > 0 && GetTickCount64() - g_last_update.load() <= kIdleMs;
        const bool gun_runs = state_ > 0 && GetTickCount64() - g_gun_update.load() <= kIdleMs;
        const bool gun = state_ > 0 && !shown && gatling_.shown(gun_runs);
        // Without the scripts' pitch (no hooked camera has updated since the load) the gyro goes as right stick.
        const bool turret = gun && script_variable(kCurrent, kPitchVar);
        if (gun && !turret && !pitch_warned_) {
            pitch_warned_ = true;
            log("rdr: Gatling gun camera shown, but its pitch isn't known yet: gyro as right stick");
        }
        if (turret != turret_) {
            turret_ = turret;
            log("rdr: Gatling gun camera %s", !turret    ? "left"
                                              : gun_runs ? "shown (it updates): the gyro turns it"
                                                         : "shown (at the render camera): the gyro turns it");
        }
        if (shown != shown_) {
            shown_ = shown;
            if (shown)
                log("rdr: orbit camera updating on thread %lu (gyro frames on %lu): the gyro turns it",
                    g_hook_thread.load(), GetCurrentThreadId());
            else
                log("rdr: orbit camera not updating (turret, horse, cutscene, menu or loading)");
        }
        uint8_t wheel_byte = 0;
        const bool read = state_ > 0 && mem::rd(g_base + kWeaponWheel, wheel_byte);
        const ULONGLONG tick = GetTickCount64();
        // Only a change from 0 to 0xff seen in play is the wheel: a flag that has been 0xff since the load never was.
        if (read && wheel_byte == 0) wheel_armed_ = true;
        if (read && wheel_byte == 0xff && !wheel_armed_ && !wheel_warned_) {
            wheel_warned_ = true;
            log("rdr: the weapon wheel flag was %#x since the load and hasn't been 0 yet: ignored until it is", 0xffu);
        }
        bool wheel = read && wheel_byte == 0xff && wheel_armed_;
        if (wheel && !wheel_) wheel_since_ = tick;
        if (wheel && tick - wheel_since_ > kStuckMs) {
            if (!wheel_stuck_) log("rdr: the weapon wheel flag has been set for over %llu s: taken for a stuck flag, ignored",
                                   static_cast<unsigned long long>(kStuckMs / 1000));
            wheel_stuck_ = true;
        }
        if (!wheel) wheel_stuck_ = false;
        wheel = wheel && !wheel_stuck_;
        if (read && wheel_byte != last_wheel_byte_) {
            last_wheel_byte_ = wheel_byte;
            log("rdr: weapon wheel byte is %#x", unsigned(wheel_byte));
        }
        if (wheel != wheel_) {
            wheel_ = wheel;
            log("rdr: weapon wheel %s", wheel ? "open: the gyro is off" : "closed");
        }
        EngineFrame f;
        f.in_game = true;
        f.view_id = wheel ? 0 : 1;
        f.no_camera = !shown && !turret && !wheel;
        f.no_camera_for_now = f.no_camera && state_ > 0;
        f.target = shown    ? "rdr orbit camera"
                   : turret ? "rdr gatling camera"
                            : "no hooked camera (gyro as right stick)";
        fov_ = shown || turret ? viewport_fov() : 0.0f;
        if (fov_ > 0) f.zoom_fov = ZoomFov{fov_, kUnzoomedFov};
        return f;
    }

    // Degrees, the gyro's senses (pitch up, yaw right).
    bool apply(double pitch, double yaw) override {
        if (state_ <= 0) return false;
        if (turret_) {
            gatling_.turn_yaw(yaw * kRadians);
            add_to_variable(kCurrent, kPitchVar, pitch * kRadians);
            ++turret_turns_;
            return true;
        }
        g_total_yaw.store(g_total_yaw.load() + yaw * kRadians);
        g_total_pitch.store(g_total_pitch.load() + pitch * kRadians);
        return true;
    }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (state_ <= 0) return "view=default (rdr: no hook, gyro as right stick)";
        return "view=default rdr: " + std::to_string(g_updates.load()) + " camera updates, " +
               std::to_string(g_turns.load()) + " turned by the gyro, " + std::to_string(turret_turns_) + " turret turns, " +
               std::to_string(g_gun_updates.load()) + " turret updates, " + std::to_string(frames_) + " gyro frames, fov " +
               std::to_string(fov_) + " of " + std::to_string(kUnzoomedFov);
    }

    void status_details() override {
        g_updates = g_turns = g_gun_updates = 0;
        frames_ = turret_turns_ = 0;
    }

private:
    // The render viewport's vertical FOV (degrees), 0 when it can't be read or isn't one.
    static float viewport_fov() {
        float fov = 0, tangent = 0;
        if (!mem::rd(g_base + kViewportFov, fov) || !mem::rd(g_base + kViewportTan, tangent)) return 0;
        if (!std::isfinite(fov) || !(fov > 1 && fov < 130)) return 0;
        return std::fabs(std::tan(fov * kRadians / 2) - tangent) < 1e-3 ? fov : 0.0f;
    }

    void install() {
        g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        uintptr_t slot = 0;
        if (!mem::rd(g_base + kOrbitVtable + kUpdateSlot, slot) || slot != g_base + kUpdate) {
            log("rdr: vtable exe+%#llx slot +%#llx holds exe+%#llx, not the known exe+%#llx (another game build?): not "
                "hooked (gyro as right stick)",
                static_cast<unsigned long long>(kOrbitVtable), static_cast<unsigned long long>(kUpdateSlot),
                static_cast<unsigned long long>(slot - g_base), static_cast<unsigned long long>(kUpdate));
            state_ = -1;
            return;
        }
        g_original = reinterpret_cast<UpdateFn>(slot);
        if (!rtti::patch_slot(g_base + kOrbitVtable, int(kUpdateSlot / sizeof(void*)),
                              reinterpret_cast<void*>(&hooked_update))) {
            log("rdr: can't patch the orbit camera's vtable (gyro as right stick)");
            state_ = -1;
            return;
        }
        state_ = 1;
        log("rdr: orbit camera update hooked (vtable exe+%#llx slot +%#llx)",
            static_cast<unsigned long long>(kOrbitVtable), static_cast<unsigned long long>(kUpdateSlot));
        uintptr_t ride = 0;
        if (mem::rd(g_base + kRideVtable + kUpdateSlot, ride) && ride == g_base + kUpdate &&
            rtti::patch_slot(g_base + kRideVtable, int(kUpdateSlot / sizeof(void*)),
                             reinterpret_cast<void*>(&hooked_update)))
            log("rdr: riding camera update hooked (vtable exe+%#llx)", static_cast<unsigned long long>(kRideVtable));
        else
            log("rdr: riding camera not hooked (gyro as right stick there)");
        uintptr_t cover = 0;
        g_cover_original = reinterpret_cast<UpdateFn>(g_base + kCoverUpdate);  // before the slot: it may run at once
        if (mem::rd(g_base + kCoverVtable + kUpdateSlot, cover) && cover == g_base + kCoverUpdate &&
            rtti::patch_slot(g_base + kCoverVtable, int(kUpdateSlot / sizeof(void*)),
                             reinterpret_cast<void*>(&hooked_cover_update)))
            log("rdr: cover camera update hooked (vtable exe+%#llx)", static_cast<unsigned long long>(kCoverVtable));
        else
            log("rdr: cover camera not hooked (gyro as right stick there)");
        uintptr_t gun = 0;
        g_gun_original = reinterpret_cast<UpdateFn>(g_base + kGunUpdate);
        if (mem::rd(g_base + kGunVtable + kUpdateSlot, gun) && gun == g_base + kGunUpdate &&
            rtti::patch_slot(g_base + kGunVtable, int(kUpdateSlot / sizeof(void*)),
                             reinterpret_cast<void*>(&hooked_gun_update)))
            log("rdr: Gatling gun camera update hooked (vtable exe+%#llx)", static_cast<unsigned long long>(kGunVtable));
        else
            log("rdr: Gatling gun camera not hooked (known by its position only)");
    }

    int state_ = 0;  // 0 = not tried, 1 = hooked, -1 = no hook
    bool shown_ = false;
    bool wheel_ = false;  // the weapon wheel is open
    uint64_t frames_ = 0, turret_turns_ = 0;
    Gatling gatling_;
    bool turret_ = false, pitch_warned_ = false;
    float fov_ = 0;
    ULONGLONG wheel_since_ = 0;
    bool wheel_stuck_ = false;
    bool wheel_armed_ = false;  // the wheel flag has been seen at 0
    bool wheel_warned_ = false;
    int last_wheel_byte_ = -1;
};

}  // namespace

Engine& rdr_engine() {
    static RdrEngine e;
    return e;
}

}  // namespace gyro4all::rage
