// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Fusion Engine (Hangar 13, grown out of the Illusion Engine): Mafia: Definitive Edition, x64, D3D11 (MODLOG 2026-12-08).
// The exe sits in the game's root next to sds_retail\. Nothing of Mafia II's camera code is left in it.
//
// The view (found by reading the exe, from the camera evaluators' names): a camera's mode (player, aim, cover, melee...)
// is a list of evaluators run on the game's camera update; "ApplyInput" is the one that adds the player's stick or mouse.
// It takes the direction stored in the mode's data (+0x1c0: a unit vector from the pivot to the eye, so the reverse of
// the view), adds the input to its yaw atan2(x, y) and pitch, clamps them to the mode's limits and stores the result. Its
// run function (vtable slot +0x20) is hooked: the gyro's turn goes into that direction right before the game reads it.
// Every on-foot mode (player, aim, cover, melee, ladder, swimming) has this evaluator and the cutscenes and scripted
// cameras don't; it doesn't run while the game is paused. That is the gyro's gate.
//
// Into another mode (drawing a gun to aim) the camera blends: each update runs the old mode, then the new one, and shows
// the sum of their views by weight. Each mode keeps its own direction, so each takes the whole turn (TurnShares).
// After the blend, the camera's "preserve aim" holds the aim mode on the point aimed at before, for some tenths of a second:
// it sets the mode's direction to the one from that point (in the camera) to the pivot, whatever the input was. That point
// takes the turn too, around the pivot.
#include "fusion.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "fusion_camera.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>
#include <string>
#include <vector>

namespace gyro4all::fusion {

namespace {

// ApplyInput's constructor: mov dword [rcx+1Ch],25h (its type); add rcx,20h; mov qword [rcx],0; call; lea rax,[rip+vtable].
constexpr const char* kConstructorCode = "C7 41 1C 25 00 00 00 48 83 C1 20 48 C7 01 00 00 00 00 E8 ?? ?? ?? ?? 48 8D 05 ?? ?? ?? ??";
constexpr size_t kConstructorDisp = 26;
// Its run function: cmp byte [r8+220h],0; jne; cmp byte [rdx+1Fh],0; jne (the two ways the input is off), then the read of
// the direction, movsd xmm0,[rbp+1C0h]; mov eax,[rbp+1C8h]. They give the offsets below.
constexpr const char* kRunCode = "41 80 B8 20 02 00 00 00 0F 85 ?? ?? ?? ?? 80 7A 1F 00 0F 85";
constexpr const char* kDirectionCode = "F2 0F 10 85 C0 01 00 00 8B 85 C8 01 00 00";
constexpr uintptr_t kRunSize = 0x200;  // both lie within this from the function's start

// Preserve aim's process(mode, seconds, pivot, eye, up), and the read of the held point in what it calls: movsd
// xmm0,[rax+23Ch]; mov eax,[rax+244h].
constexpr const char* kHoldCode =
    "48 89 5C 24 10 48 89 6C 24 18 56 48 83 EC 20 49 8B F1 49 8B E8 48 8B D9 E8 ?? ?? ?? ?? 48 8B 43 08 48 85 C0 0F 84 ?? ?? "
    "?? ?? F6 40 1C 01 74 ?? 48 89 7C 24 30 48 8B 7B 18 48 85 FF 74 ?? 48 83 7B 20 00 74 ?? 48 83 7B 28 00 74 ?? 48 8B 43 30 "
    "C6 43 5C 00";
constexpr const char* kHoldPointCode = "F2 0F 10 80 3C 02 00 00 8B 80 44 02 00 00";
constexpr uintptr_t kHoldCamera = 0x10, kHoldOn = 0x5C;  // its camera; byte: it set the direction on the last update
constexpr uintptr_t kCameraHeldPoint = 0x23C;            // float[3], world

constexpr int kRunSlot = 4;                                          // evaluator vtable: run(input, data, parameters)
constexpr uintptr_t kInputOff = 0x1F, kDataOff = 0x220;              // bytes: the mode takes no input now
constexpr uintptr_t kDirection = 0x1C0;                              // the mode's data: float[3]
constexpr uintptr_t kEvaluatorMode = 0x10, kModeCamera = 0x60;       // evaluator -> its mode -> the camera
constexpr uintptr_t kCameraFov = 0x6C;                               // horizontal degrees, on screen (zoom blends too)
constexpr uintptr_t kCameraModesEnd = 0x1B8;                         // the end of its mode stack; the last one drives it
constexpr uintptr_t kModeBlendSeconds = 0x78, kModeBlendKind = 0x81;  // float; byte, 0: from the old mode as it goes on
constexpr uintptr_t kVtModeId = 0x38;                                // mode vtable: mov eax, E_GCM_...; ret
constexpr int kPlayerMode = 9;                                       // E_GCM_MAFIA_PLAYER: on foot, not aiming
constexpr ULONGLONG kIdleMs = 150;     // no input taken for this long: paused, a cutscene, another camera
constexpr ULONGLONG kSettledMs = 600;  // the player mode's FOV unchanged this long: the unzoomed reference

using RunFn = void (*)(void* evaluator, void* input, void* data, void* parameters);
RunFn g_run = nullptr;
using HoldFn = void (*)(void* hold, void* mode, const float* seconds, const float* pivot, float* eye, float* up);
HoldFn g_hold = nullptr;
Engine::FrameFn g_frame = nullptr;                // the core's gyro frame (Engine::extra_frames)
std::atomic<double> g_yaw{0}, g_pitch{0};         // the gyro's turn so far (radians, the game's senses)
TurnShares g_shares;                              // the modes' parts of it (camera thread only)
std::atomic<ULONGLONG> g_last{0};                 // when a mode last took the input (GetTickCount64)
std::atomic<DWORD> g_thread{0};                   // the game's camera thread
std::atomic<uintptr_t> g_mode{0};                 // the vtable of the mode driving the view, its id (-1: not known)
std::atomic<int> g_mode_id{-1};
std::atomic<float> g_blend_seconds{0};            // and its blend from the mode before it, for the log
std::atomic<int> g_blend_kind{0};
std::atomic<float> g_fov{0}, g_direction_yaw{0}, g_direction_pitch{0};

// The E_GCM_ id of a mode: the constant its getter returns, read from its code (mov eax, imm32). -1 if it is another one.
int mode_id(uintptr_t vtable) {
    const uintptr_t getter = vtable ? mem::rdp(vtable + kVtModeId, 1) : 0;
    uint8_t opcode = 0;
    int32_t id = -1;
    return getter && mem::rd(getter, opcode) && opcode == 0xB8 && mem::rd(getter + 1, id) ? id : -1;
}

// The game's camera thread.
void hooked_run(void* evaluator, void* input, void* data, void* parameters) {
    const auto in = reinterpret_cast<uintptr_t>(input), at = reinterpret_cast<uintptr_t>(data);
    uint8_t input_off = 1, data_off = 1;
    if (mem::rd(in + kInputOff, input_off) && mem::rd(at + kDataOff, data_off) && !input_off && !data_off) {
        const ULONGLONG now = GetTickCount64();
        g_last.store(now);
        g_thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
        if (g_frame) g_frame();  // the gyro's turn up to now, when this is the thread of the gyro frames
        const uintptr_t mode = mem::rdp(reinterpret_cast<uintptr_t>(evaluator) + kEvaluatorMode);
        const uintptr_t camera = mode ? mem::rdp(mode + kModeCamera) : 0;
        float yaw = 0, pitch = 0, d[3];
        g_shares.take(at, g_yaw.load(), g_pitch.load(), now, kIdleMs, yaw, pitch);
        const bool read = mem::guarded_copy(d, at + kDirection, sizeof d);
        if (read && (yaw != 0 || pitch != 0) && turn_direction(d, yaw, pitch)) mem::guarded_store(at + kDirection, d, sizeof d);
        // What drives the view: not a mode it is blending out of.
        const uintptr_t end = camera ? mem::rdp(camera + kCameraModesEnd) : 0;
        if (end && mem::rdp(end - sizeof(uintptr_t)) == mode) {
            if (read) {
                g_direction_yaw.store(std::atan2(d[0], d[1]), std::memory_order_relaxed);
                g_direction_pitch.store(std::atan2(d[2], std::hypot(d[0], d[1])), std::memory_order_relaxed);
            }
            const uintptr_t vtable = mem::rdp(mode);
            if (vtable != g_mode.load(std::memory_order_relaxed)) {
                float seconds = 0;
                uint8_t kind = 0;
                mem::rd(mode + kModeBlendSeconds, seconds);
                mem::rd(mode + kModeBlendKind, kind);
                g_blend_seconds = seconds;
                g_blend_kind = kind;
                g_mode_id = mode_id(vtable);
                g_mode = vtable;
            }
        }
        float fov = 0;
        g_fov.store(camera && mem::rd(camera + kCameraFov, fov) ? fov : 0.0f, std::memory_order_relaxed);
    }
    g_run(evaluator, input, data, parameters);
}

// The game's camera thread, after the modes of this update have run.
void hooked_hold(void* hold, void* mode, const float* seconds, const float* pivot, float* eye, float* up) {
    const auto at = reinterpret_cast<uintptr_t>(hold);
    float yaw = 0, pitch = 0, p[3], o[3];
    g_shares.take(at, g_yaw.load(), g_pitch.load(), GetTickCount64(), kIdleMs, yaw, pitch);
    uint8_t on = 0;
    const uintptr_t camera = mem::rdp(at + kHoldCamera);
    if ((yaw != 0 || pitch != 0) && camera && mem::rd(at + kHoldOn, on) && on &&
        mem::guarded_copy(p, camera + kCameraHeldPoint, sizeof p) &&
        mem::guarded_copy(o, reinterpret_cast<uintptr_t>(pivot), sizeof o) && turn_point(p, o, yaw, pitch))
        mem::guarded_store(camera + kCameraHeldPoint, p, sizeof p);
    g_hold(hold, mode, seconds, pivot, eye, up);
}

// The pattern's matches in the exe's code.
std::vector<uintptr_t> find(const char* pattern) {
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(pattern, bytes, mask);
    return mem::find_pattern(mem::code_sections(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))), bytes.data(),
                             mask.data(), bytes.size());
}

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

class FusionEngine final : public Engine {
public:
    const char* name() const override { return "Fusion"; }

    // Mafia: Definitive Edition: <root>\mafiadefinitiveedition.exe with <root>\sds_retail\.
    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        return _wcsicmp(exe_path.c_str() + slash + 1, L"mafiadefinitiveedition.exe") == 0 &&
               exists(exe_path.substr(0, slash) + L"\\sds_retail");
    }

    void extra_frames(FrameFn frame) override { g_frame = frame; }

    void configure() override { zoom_reference_ = fov::reference_setting(); }

    void settings_changed() override { zoom_reference_ = fov::reference_setting(); }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    // The default view while a camera mode takes the player's input. Without the camera code: the gyro as right stick.
    EngineFrame read_frame() override {
        if (!tried_) {  // the first gyro frame: a protected exe's code is unpacked by then
            tried_ = true;
            hooked_ = hook();
        }
        EngineFrame f;
        if (!hooked_) {
            f.in_game = true;
            f.view_id = 1;
            f.no_camera = true;
            f.target = "no camera hook (gyro as right stick)";
            return f;
        }
        active_ = GetTickCount64() - g_last.load() <= kIdleMs;
        const uintptr_t mode = active_ ? g_mode.load() : 0;
        if (mode != logged_) {
            logged_ = mode;
            if (logs_ < 60 && ++logs_)
                log("fusion: %s%s", scene().c_str(),
                    active_ ? std::format(", blend kind {}, {:.2f} s", g_blend_kind.load(), g_blend_seconds.load()).c_str()
                            : "");
        }
        f.target = scene();
        if (!active_) return f;
        f.in_game = true;
        f.view_id = 1;
        f.zoom_fov = zoom_fov();
        return f;
    }

    // Degrees, the gyro's senses: pitch up, yaw right. The game's yaw grows turning right, its pitch looking down.
    bool apply(double pitch, double yaw) override {
        if (!hooked_ || !active_) return false;
        constexpr double kRad = std::numbers::pi / 180;
        g_yaw.fetch_add(yaw * kRad);
        g_pitch.fetch_add(-pitch * kRad);
        return true;
    }

    std::string status_scene() const override {
        if (!hooked_) return "view=default (Fusion: no camera hook, gyro as right stick)";
        if (!active_) return "view=none (" + scene() + ")";
        constexpr float kDeg = 180 / std::numbers::pi_v<float>;
        return std::format("view=default {} yaw={:.1f} pitch={:.1f} fov={:.1f} camera thread={}", scene(),
                           g_direction_yaw.load() * kDeg, -g_direction_pitch.load() * kDeg, g_fov.load(), g_thread.load());
    }

private:
    // Replaces ApplyInput's run function in its vtable.
    static bool hook() {
        const auto constructor = find(kConstructorCode), run = find(kRunCode), direction = find(kDirectionCode);
        int32_t disp = 0;
        if (constructor.size() != 1 || !mem::rd(constructor[0] + kConstructorDisp, disp)) {
            log("fusion: camera input's constructor: %zu matches (another build): gyro as right stick", constructor.size());
            return false;
        }
        const uintptr_t vtable = constructor[0] + kConstructorDisp + 4 + disp;
        const uintptr_t function = mem::rdp(vtable + kRunSlot * sizeof(uintptr_t), 1);
        const auto inside = [&](const std::vector<uintptr_t>& hits) {
            for (const uintptr_t hit : hits)
                if (function && hit >= function && hit - function < kRunSize) return true;
            return false;
        };
        if (!inside(run) || !inside(direction)) {
            log("fusion: the camera input's code at %s isn't the known one (another build): gyro as right stick",
                mem::module_offset(function).c_str());
            return false;
        }
        g_run = reinterpret_cast<RunFn>(function);  // before the patch: the camera thread may call it at once
        if (!rtti::patch_slot(vtable, kRunSlot, reinterpret_cast<void*>(&hooked_run))) {
            log("fusion: can't patch the camera input's vtable at %s: gyro as right stick", mem::module_offset(vtable).c_str());
            return false;
        }
        log("fusion: camera input hooked (vtable %s, run %s)", mem::module_offset(vtable).c_str(),
            mem::module_offset(function).c_str());
        hook_hold();
        return true;
    }

    // Replaces preserve aim's process function in its vtable. Without it the gyro only waits while the aim is held.
    static void hook_hold() {
        const auto function = find(kHoldCode), point = find(kHoldPointCode);
        std::vector<uintptr_t> slots;
        if (function.size() == 1 && !point.empty())
            for (const auto& [begin, end] : rtti::exe_image().data)
                for (uintptr_t at = (begin + 7) & ~uintptr_t{7}; at + sizeof(uintptr_t) <= end; at += sizeof(uintptr_t))
                    if (uintptr_t value = 0; mem::rd(at, value) && value == function[0]) slots.push_back(at);
        if (slots.size() == 1) {
            g_hold = reinterpret_cast<HoldFn>(function[0]);
            if (rtti::patch_slot(slots[0], 0, reinterpret_cast<void*>(&hooked_hold))) {
                log("fusion: aim hold hooked (%s)", mem::module_offset(function[0]).c_str());
                return;
            }
        }
        log("fusion: no aim hold hook (%zu functions, %zu point reads, %zu slots): the gyro stops a moment when aiming starts",
            function.size(), point.size(), slots.size());
    }

    // What drives the view, for the log.
    std::string scene() const {
        if (!active_) return "no camera takes the player's input (paused, a cutscene, another camera: the gyro waits)";
        return std::format("camera mode {} ({})", g_mode_id.load(), mem::module_offset(g_mode.load()));
    }

    // The current FOV against the unzoomed one: ZoomReferenceFOV=, else the last FOV that stood still on foot without
    // aiming (the player mode).
    std::optional<ZoomFov> zoom_fov() {
        const float horizontal = g_fov.load();
        const ULONGLONG now = GetTickCount64();
        const bool player = g_mode_id.load() == kPlayerMode;
        if (!player || std::fabs(horizontal - settling_fov_) > 0.05f) {
            settling_fov_ = horizontal;
            settling_since_ = now;
        }
        const double aspect = fov::game_window_aspect();
        ZoomFov z;
        z.current_vertical = fov::vertical_from_horizontal(horizontal, aspect);
        if (!fov::is_valid(z.current_vertical)) return std::nullopt;
        if (player && now - settling_since_ > kSettledMs) unzoomed_fov_ = z.current_vertical;
        z.reference_vertical = zoom_reference_ > 0 ? fov::vertical_from_horizontal(zoom_reference_, aspect) : unzoomed_fov_;
        if (!fov::is_valid(z.reference_vertical)) return std::nullopt;
        return z;
    }

    bool tried_ = false, hooked_ = false;
    bool active_ = false;        // a mode takes the player's input now
    uintptr_t logged_ = 0;       // the mode last logged
    int logs_ = 0;
    float settling_fov_ = 0;     // the player mode's FOV (horizontal degrees), unchanged since settling_since_
    ULONGLONG settling_since_ = 0;
    double zoom_reference_ = 0;  // ZoomReferenceFOV= (horizontal degrees), 0: the camera's own unzoomed FOV
    double unzoomed_fov_ = 0;    // vertical degrees
};

}  // namespace

Engine& engine() {
    static FusionEngine e;
    return e;
}

}  // namespace gyro4all::fusion
