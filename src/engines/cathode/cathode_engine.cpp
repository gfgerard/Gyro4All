// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Cathode (Creative Assembly): Alien: Isolation, 32-bit, D3D11 (MODLOG 2026-11-26). The exe (AI.exe) sits in the game's
// root folder next to DATA\, whose ENGINE_SETTINGS.XML ("the hierarchical settings exposed by the engine") and
// ENV\PRODUCTION\<level>\ (each level's WORLD\COMMANDS.PAK, the Cathode scripts) detect the game; the exe's own build
// paths say source\CATHODE\. The game reads the DualSense itself over HID and the Xbox pad through XInput1_3.
//
// The view (MODLOG 2026-11-26, found with camtrace): the first-person camera is driven by a "Follow" camera controller
// (vtable exe+0xdc65f0 in the 2015 Steam build, its name "Follow" at +0x38), which keeps the view's angles itself:
// yaw at +0x1fc in half-turns (1.0 = 180 degrees) and pitch at +0x200 in quarter-turns (1.0 = 90 degrees, growing looking
// down), each eased toward its target at +0x204/+0x208 (the stick input lands in both). Every frame it rebuilds its
// camera's state from them (the camera object at [controller+0x34], states of quaternion, eye, vertical FOV at +0x04,
// +0x2c, +0x54) and keeps its own copy of that state at +0x0c; the camera's quaternions and the render copies are all
// rewritten. Nothing static points to the controller: it is found by its vtable with a heap scan on a thread of its own,
// again whenever it goes away (loads). Several Follow controllers may exist; the active one is the one whose state is
// its camera's (the camera's +0x2c quaternion equals the controller's +0x0c one). Without an active one (another
// controller drives the view, another build): the gyro goes to the game as right-stick input (the core's stick fallback).
#include "cathode.hpp"

#include "engine.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>

namespace gyro4all::cathode {

namespace {

// The build the offsets were found in (AI.exe's PE timestamp, the 2015-02-17 Steam build) and the controller's vtable.
constexpr DWORD kBuildTimestamp = 0x54E3199D;
constexpr uintptr_t kFollowVtable = 0xDC65F0;  // exe-relative
// The Follow controller: its state (quaternion x, y, z, w first), its camera, its name, its angles and their targets,
// and the pitch limits (quarter-turns; -0.85/0.85 when found, taken when sane).
constexpr uintptr_t kState = 0x0C, kCamera = 0x34, kName = 0x38, kYaw = 0x1FC, kPitch = 0x200, kYawTarget = 0x204,
                    kPitchTarget = 0x208, kPitchMin = 0xB4, kPitchMax = 0xB8;
// The camera object's state the controller fills each frame (quaternion first).
constexpr uintptr_t kCameraState = 0x2C;
constexpr float kDefaultPitchLimit = 0.85f;
constexpr ULONGLONG kRescanMs = 5000;
constexpr int kMaxControllers = 16;

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

uintptr_t exe_base() { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)); }

DWORD exe_timestamp() {
    const uintptr_t base = exe_base();
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return nt->FileHeader.TimeDateStamp;
}

// A Follow controller: its vtable, its name, a camera and sane angles.
bool valid_controller(uintptr_t c, uintptr_t vtable) {
    uintptr_t vt = 0;
    char name[7] = {};
    float angles[2] = {};
    if (!mem::rd(c, vt) || vt != vtable || !mem::guarded_copy(name, c + kName, sizeof name) ||
        std::memcmp(name, "Follow", sizeof name) != 0 || !mem::rdp(c + kCamera) ||
        !mem::guarded_copy(angles, c + kYaw, sizeof angles))
        return false;
    return std::isfinite(angles[0]) && std::isfinite(angles[1]) && std::fabs(angles[0]) <= 2 && std::fabs(angles[1]) <= 1;
}

// The controller drives its camera now: the camera's state quaternion is the controller's (same rotation: |dot| near 1;
// the camera's modifiers may move it a little).
bool active_controller(uintptr_t c) {
    float own[4], cam[4];
    const uintptr_t camera = mem::rdp(c + kCamera);
    if (!camera || !mem::guarded_copy(own, c + kState, sizeof own) || !mem::guarded_copy(cam, camera + kCameraState, sizeof cam))
        return false;
    const float dot = own[0] * cam[0] + own[1] * cam[1] + own[2] * cam[2] + own[3] * cam[3];
    return std::isfinite(dot) && std::fabs(dot) > 0.99f;
}

// Background heap scan for the controllers: every committed private read-write region, for a dword equal to the vtable.
std::atomic<uintptr_t> g_vtable{0};
std::atomic<uintptr_t> g_found[kMaxControllers];
std::atomic<int> g_found_count{0};
std::atomic<bool> g_scanning{false};

void scan_region(uintptr_t begin, uintptr_t end, uintptr_t vtable, int& count) {
    __try {
        for (uintptr_t a = begin; a + 4 <= end; a += 4)
            if (*reinterpret_cast<const uintptr_t*>(a) == vtable && valid_controller(a, vtable) && count < kMaxControllers)
                g_found[count++] = a;
    } __except (mem::guard_filter(GetExceptionInformation())) {
    }
}

DWORD WINAPI scan_thread(void*) {
    const ULONGLONG start = GetTickCount64();
    const uintptr_t vtable = g_vtable;
    uint64_t bytes = 0;
    int count = 0;
    for (uintptr_t a = 0x10000; a < mem::kUserEnd;) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<void*>(a), &mbi, sizeof mbi)) break;
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress), end = base + mbi.RegionSize;
        if (end <= a) break;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && mbi.Protect == PAGE_READWRITE) {
            scan_region(base, end, vtable, count);
            bytes += mbi.RegionSize;
        }
        a = end;
    }
    if (count)
        log("cathode: %d Follow camera controller(s), the first at %p (%.0f MB scanned in %llu ms)", count,
            reinterpret_cast<void*>(g_found[0].load()), double(bytes) / (1024.0 * 1024.0),
            static_cast<unsigned long long>(GetTickCount64() - start));
    g_found_count = count;
    g_scanning = false;
    return 0;
}

float wrap_half_turns(float v) {  // to (-1, 1]
    v = std::fmod(v + 1.0f, 2.0f);
    return (v < 0 ? v + 2.0f : v) - 1.0f;
}

class CathodeEngine final : public Engine {
public:
    const char* name() const override { return "Cathode"; }

    bool detect(const std::wstring& exe_path) const override {
        const std::wstring dir = exe_path.substr(0, exe_path.find_last_of(L"\\/"));
        return exists(dir + L"\\DATA\\ENGINE_SETTINGS.XML") && exists(dir + L"\\DATA\\ENV\\PRODUCTION");
    }

    void configure() override {
        const DWORD stamp = exe_timestamp();
        if (stamp == kBuildTimestamp) {
            g_vtable = exe_base() + kFollowVtable;
            log("cathode: Follow camera controller vtable %s", mem::module_offset(g_vtable).c_str());
        } else {
            log("cathode: unknown build (exe timestamp 0x%08lX, offsets known for 0x%08lX): gyro as right stick", stamp,
                kBuildTimestamp);
        }
    }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, false}}; }

    // The default view while a Follow controller drives the camera; otherwise (another camera, no build offsets, before
    // the scan finds one) the gyro as right stick.
    EngineFrame read_frame() override {
        EngineFrame f;
        f.in_game = true;
        f.view_id = 1;
        find_controller();
        if (!controller_) {
            f.no_camera = true;
            f.target = g_vtable ? "no active Follow camera (gyro as right stick)" : "no camera hook (gyro as right stick)";
            return f;
        }
        f.target = "Follow camera";
        return f;
    }

    // Degrees, the gyro's senses: pitch up, yaw right. The game's pitch grows looking down (quarter-turns); its yaw is in
    // half-turns, growing turning right (both confirmed in game, MODLOG 2026-11-26). Current angles and their targets alike, so the
    // game's easing doesn't pull the view back.
    bool apply(double pitch, double yaw) override {
        float a[4];  // yaw, pitch, yaw target, pitch target
        if (!controller_ || !mem::guarded_copy(a, controller_ + kYaw, sizeof a)) return false;
        float lo = -kDefaultPitchLimit, hi = kDefaultPitchLimit, limits[2];
        if (mem::guarded_copy(limits, controller_ + kPitchMin, sizeof limits) && std::isfinite(limits[0]) &&
            std::isfinite(limits[1]) && limits[0] < 0 && limits[1] > 0 && limits[1] - limits[0] <= 2.0f)
            lo = limits[0], hi = limits[1];
        const float dyaw = float(yaw / 180.0), dpitch = float(-pitch / 90.0);
        a[0] = wrap_half_turns(a[0] + dyaw);
        a[2] = wrap_half_turns(a[2] + dyaw);
        a[1] = std::clamp(a[1] + dpitch, lo, hi);
        a[3] = std::clamp(a[3] + dpitch, lo, hi);
        return mem::guarded_store(controller_ + kYaw, a, sizeof a);
    }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (!g_vtable) return "view=default (Cathode: unknown build, gyro as right stick)";
        if (!controller_) return "view=default (Cathode: no active Follow camera, gyro as right stick)";
        float a[2] = {};
        mem::guarded_copy(a, controller_ + kYaw, sizeof a);
        return std::format("view=default controller={} yaw={:.1f} pitch={:.1f}", reinterpret_cast<void*>(controller_),
                           a[0] * 180.0f, -a[1] * 90.0f);
    }

private:
    // Keeps the active controller while it stays valid and active; else picks the active one among the last scan's, or
    // starts a scan (every kRescanMs at most).
    void find_controller() {
        if (!g_vtable) return;
        if (controller_ && valid_controller(controller_, g_vtable) && active_controller(controller_)) return;
        if (controller_) {
            log("cathode: Follow camera controller %p no longer drives the view", reinterpret_cast<void*>(controller_));
            controller_ = 0;
        }
        if (g_scanning) return;
        for (int i = 0, n = g_found_count; i < n; ++i)
            if (const uintptr_t c = g_found[i]; valid_controller(c, g_vtable) && active_controller(c)) {
                controller_ = c;
                log("cathode: Follow camera controller %p drives the view", reinterpret_cast<void*>(c));
                return;
            }
        const ULONGLONG now = GetTickCount64();
        if (now < next_scan_) return;
        next_scan_ = now + kRescanMs;
        g_scanning = true;
        if (HANDLE thread = CreateThread(nullptr, 0, &scan_thread, nullptr, 0, nullptr)) CloseHandle(thread);
        else g_scanning = false;
    }

    uintptr_t controller_ = 0;
    ULONGLONG next_scan_ = 0;
};

}  // namespace

Engine& engine() {
    static CathodeEngine e;
    return e;
}

}  // namespace gyro4all::cathode
