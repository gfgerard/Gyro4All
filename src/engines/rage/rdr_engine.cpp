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
// Zoom compensation: the game viewport's vertical FOV (a static viewport at exe+0x2b66d50: 1920x1080, near 0.1, far 7500;
// FOV at +0x68 in degrees, the tangents of the half angles at +0x78/+0x7c): 55.52 on foot, eased to 40.65 while aiming,
// 7.38 through a rifle's scope, 60 for moments (MODLOG 2026-12-10). It is used only while the vertical tangent matches
// it. The reference is the FOV the orbit camera spent most time at (the menus hold 60 for seconds).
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

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace gyro4all::rage {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

constexpr double kPi = 3.14159265358979323846, kRadians = kPi / 180;
// RDR.exe as installed on 2026-12-10 (Epic).
constexpr uintptr_t kOrbitVtable = 0x1cac5b0, kUpdateSlot = 0x70, kUpdate = 0x41de90;
// In the camera object: the point it orbits (the player), its frame (right, up, forward rows, then the position).
constexpr uintptr_t kPivot = 0x3c0, kFrame = 0x490, kPosition = 0x4c0;
// The view's pitch is kept inside this (the game's own limits aren't known yet).
constexpr double kMaxPitch = 70 * kRadians;
constexpr ULONGLONG kIdleMs = 150;  // no update for this long: the camera isn't shown
constexpr uintptr_t kViewportFov = 0x2b66db8, kViewportTan = 0x2b66dc8;
constexpr uintptr_t kWeaponWheel = 0x7b273df;
constexpr ULONGLONG kStuckMs = 30000;  // a weapon wheel "open" this long is a stuck flag
constexpr float kFovBin = 0.25f;       // FOVs within this are the same one when counting time

using UpdateFn = uintptr_t (*)(void* camera, void* a2, void* a3, void* a4);
UpdateFn g_original = nullptr;
uintptr_t g_base = 0;
Engine::FrameFn g_frame = nullptr;  // the core's gyro frame (Engine::extra_frames)

// The gyro's whole turn so far (radians; yaw turns right, pitch up), added by apply; the camera takes what it hasn't.
std::atomic<double> g_total_yaw{0}, g_total_pitch{0};
std::atomic<ULONGLONG> g_last_update{0};
std::atomic<DWORD> g_hook_thread{0};
std::atomic<uint64_t> g_updates{0}, g_turns{0};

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
// turns right) and then pitch about the horizontal axis across the view (positive looks up).
void turn_orbit(uintptr_t cam, double yaw, double pitch) {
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
}

uintptr_t hooked_update(void* camera, void* a2, void* a3, void* a4) {
    if (g_frame) g_frame();  // the gyro's turn up to now, when the game thread updates the camera (else nothing)
    static uintptr_t last_camera = 0;  // hook thread only
    static double taken_yaw = 0, taken_pitch = 0;
    const ULONGLONG now = GetTickCount64();
    const auto cam = reinterpret_cast<uintptr_t>(camera);
    const double total_yaw = g_total_yaw.load(), total_pitch = g_total_pitch.load();
    // A turn made while this camera wasn't updating isn't given all at once.
    const bool fresh = cam == last_camera && now - g_last_update.load() <= kIdleMs;
    const double dy = total_yaw - taken_yaw, dp = total_pitch - taken_pitch;
    taken_yaw = total_yaw;
    taken_pitch = total_pitch;
    last_camera = cam;
    g_last_update = now;
    g_hook_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
    g_updates.fetch_add(1, std::memory_order_relaxed);
    if (fresh && (dy != 0 || dp != 0)) {
        turn_orbit(cam, dy, dp);
        g_turns.fetch_add(1, std::memory_order_relaxed);
    }
    return g_original(camera, a2, a3, a4);
}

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
        if (shown != shown_) {
            shown_ = shown;
            if (shown)
                log("rdr: orbit camera updating on thread %lu (gyro frames on %lu): the gyro turns it",
                    g_hook_thread.load(), GetCurrentThreadId());
            else
                log("rdr: orbit camera not updating (horse, cutscene, menu or loading: gyro as right stick)");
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
        f.no_camera = !shown && !wheel;
        f.no_camera_for_now = f.no_camera && state_ > 0;
        f.target = shown ? "rdr orbit camera" : "no hooked camera (gyro as right stick)";
        fov_ = shown ? viewport_fov() : 0.0f;
        if (fov_ > 0) {
            // The reference: the FOV the camera spent most time at (time per FOV, in bins of kFovBin).
            const ULONGLONG now = GetTickCount64();
            if (last_fov_tick_) {
                const int bin = int(fov_ / kFovBin);
                if (bin >= 0 && bin < kBins) {
                    fov_ms_[bin] += float(std::min<ULONGLONG>(now - last_fov_tick_, 200));
                    bin_fov_[bin] = fov_;
                }
            }
            last_fov_tick_ = now;
            int best = -1;
            for (int i = 0; i < kBins; ++i)
                if (fov_ms_[i] > 0 && (best < 0 || fov_ms_[i] > fov_ms_[best])) best = i;
            if (best >= 0 && fov_ms_[best] >= 2000) {
                const float reference = bin_fov_[best];
                if (std::fabs(reference - widest_) > kFovBin) {
                    widest_ = reference;
                    log("rdr: unzoomed FOV %.2f (vertical degrees, the one held longest)", widest_);
                }
            }
            f.zoom_fov = ZoomFov{fov_, widest_ > 0 ? widest_ : fov_};
        } else {
            last_fov_tick_ = 0;
        }
        return f;
    }

    // Degrees, the gyro's senses (pitch up, yaw right).
    bool apply(double pitch, double yaw) override {
        if (state_ <= 0) return false;
        g_total_yaw.store(g_total_yaw.load() + yaw * kRadians);
        g_total_pitch.store(g_total_pitch.load() + pitch * kRadians);
        return true;
    }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (state_ <= 0) return "view=default (rdr: no hook, gyro as right stick)";
        return "view=default rdr: " + std::to_string(g_updates.load()) + " camera updates, " +
               std::to_string(g_turns.load()) + " turned by the gyro, " + std::to_string(frames_) + " gyro frames, fov " +
               std::to_string(fov_) + " of " + std::to_string(widest_);
    }

    void status_details() override {
        g_updates = g_turns = 0;
        frames_ = 0;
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
    }

    int state_ = 0;  // 0 = not tried, 1 = hooked, -1 = no hook
    bool shown_ = false;
    bool wheel_ = false;  // the weapon wheel is open
    uint64_t frames_ = 0;
    float fov_ = 0, widest_ = 0;
    static constexpr int kBins = 600;  // FOVs up to 150 degrees
    float fov_ms_[kBins] = {}, bin_fov_[kBins] = {};
    ULONGLONG last_fov_tick_ = 0;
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
