// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Call of Juarez: Gunslinger (GOG), CoJGunslinger.exe, Chrome Engine 5, x86 (MODLOG 2026-12-14). The exe keeps MSVC
// RTTI. The view's angles are PlayerDI's floats +0x83C (yaw) and +0x840 (pitch), in degrees, in the gyro's senses (tested in game). The
// player's per-frame update (slot 107 of the vtable of PlayerDI's subobject at +0x18) adds the look input to them and
// builds the view; the hook adds the gyro's turn right before it. An update that hasn't run for kIdleMs isn't the view
// (paused, menus, a cutscene): the gyro waits.
//
// Call of Juarez: Bound in Blood (GOG), CoJBiBGame_x86.exe, Chrome Engine 4, x86: the game's code is in CoJ2_x86.dll.
// The view's source is PlayerBeingCoJ2 +0x5D4, a unit vector opposite to the view's forward (y up; write tested); the
// player's per-frame update (vtable slot 819) builds the view from it, so the hook rotates it right before. +0x5F8 is a
// second copy, rebuilt from +0x5D4 in normal play; in concentration mode it is the source and +0x5D4 the copy, so both turn.
//
// Call of Juarez (GOG), CoJ.exe / CoJ_DX10.exe, Chrome Engine 3: the game is Java, turned through JNI (java_view.hpp).
//
// Gunslinger's duels don't aim with these angles (PlayerDI's update stops) and where their aim is stored isn't known: while one of
// the duel's updates runs, the gyro goes to the game as right-stick input (the stick fallback), which the duel takes.
#include "chrome.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "java_view.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <numbers>
#include <optional>
#include <string>

namespace gyro4all::chrome {

namespace {

constexpr ULONGLONG kIdleMs = 150;
constexpr uint32_t kSubobject = 0x18;  // the hooked vtable's object within PlayerDI
constexpr int kSlot = 107;
constexpr uintptr_t kYaw = 0x83C, kPitch = 0x840;
// A byte of PlayerDI: 2 while a tutorial slows time and turns the view by itself, 0 in play. The gyro waits then.
constexpr uintptr_t kSequence = 0x1A08;
constexpr uint8_t kTutorial = 2;
// The view's projection matrix (16 floats) in the GOG exe's static data: [0][0] = cot(horizontal / 2), [1][1] =
// cot(vertical / 2). 50 degrees vertical unaimed, 25 aiming (MODLOG 2026-12-14).
constexpr uintptr_t kProjection = 0x2A7379C;
constexpr ULONGLONG kSettledMs = 600;  // a FOV unchanged this long counts as the unzoomed one, if wider than the last
// The update's start: push ebp; mov ebp,esp; and esp,-8; sub esp,2Ch; push ebx; push esi; mov ebx,ecx; push edi;
// mov edi,[ebx+8]; mov esi,[edi+58h]
constexpr uint8_t kCode[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x2C, 0x53,
                             0x56, 0x8B, 0xD9, 0x57, 0x8B, 0x7B, 0x08, 0x8B, 0x77, 0x58};
using Fn = uintptr_t(__fastcall*)(void* self, void* edx);  // thiscall without stack arguments

Fn g_original = nullptr;
Engine::FrameFn g_frame = nullptr;
std::atomic<double> g_yaw{0}, g_pitch{0};  // the gyro's turn so far, degrees, in the senses of +0x83C and +0x840
std::atomic<ULONGLONG> g_last{0};
std::atomic<uintptr_t> g_player{0};
double g_taken_yaw = 0, g_taken_pitch = 0;  // the update's thread only

// Diagnosis of the view spinning by itself (MODLOG 2026-12-14): a yaw that moved far between two updates on its own.
constexpr float kJump = 20;  // degrees in one update
float g_left_yaw = 0;        // the yaw as the last update left it
int g_jumps = 0;             // lines logged
bool g_tutorial = false;     // the update's thread only
int g_tutorial_logs = 0;

struct Turn {
    double yaw, pitch;  // the gyro's turn since the last update
    bool fresh;         // false: an update back from idle, which starts from now (what it missed went nowhere)
};

Turn take_turn(uintptr_t player) {
    const ULONGLONG now = GetTickCount64();
    const bool fresh = now - g_last.load() <= kIdleMs && g_player.load() == player;
    g_last.store(now);
    g_player.store(player);
    if (g_frame) g_frame();  // the gyro's turn up to now, when this is the thread of the gyro frames
    const double total_yaw = g_yaw.load(), total_pitch = g_pitch.load();
    const Turn t{fresh ? total_yaw - g_taken_yaw : 0, fresh ? total_pitch - g_taken_pitch : 0, fresh};
    g_taken_yaw = total_yaw;
    g_taken_pitch = total_pitch;
    return t;
}

// A yaw jump, with what could have made it: the look rates +84C / +850 (degrees per second) and the pitch.
void log_jump(uintptr_t player, const char* where, float from, float to) {
    if (std::fabs(to - from) <= kJump || g_jumps >= 200) return;
    ++g_jumps;
    float pitch = 0, yaw_rate = 0, pitch_rate = 0, b = 0;
    mem::rd(player + kPitch, pitch);
    mem::rd(player + 0x84C, yaw_rate);
    mem::rd(player + 0x850, pitch_rate);
    mem::rd(player + 0x8B0, b);
    log("chrome: yaw moved %.1f %s (%.1f -> %.1f), pitch %.1f, rates %.1f %.1f, +8B0=%.1f", to - from, where, from, to,
        pitch, yaw_rate, pitch_rate, b);
}

void turn(uintptr_t player) {
    const auto [yaw, pitch, fresh] = take_turn(player);
    float y = 0, p = 0;
    if (!mem::rd(player + kYaw, y) || !mem::rd(player + kPitch, p)) return;
    if (fresh) log_jump(player, "between updates", g_left_yaw, y);
    uint8_t sequence = 0;
    const bool tutorial = mem::rd(player + kSequence, sequence) && sequence == kTutorial;
    if (tutorial != g_tutorial) {
        g_tutorial = tutorial;
        if (g_tutorial_logs < 100 && ++g_tutorial_logs) log("chrome: tutorial sequence %s", tutorial ? "on: gyro off" : "off");
    }
    if (tutorial || (yaw == 0 && pitch == 0)) return;
    y += float(yaw);
    p += float(pitch);
    mem::guarded_store(player + kYaw, &y, sizeof y);
    mem::guarded_store(player + kPitch, &p, sizeof p);
}

uintptr_t __fastcall hooked_update(void* self, void* edx) {
    const uintptr_t player = reinterpret_cast<uintptr_t>(self) - kSubobject;
    turn(player);
    float before = 0, after = 0;
    mem::rd(player + kYaw, before);
    const uintptr_t result = g_original(self, edx);
    if (mem::rd(player + kYaw, after)) {
        log_jump(player, "in the update", before, after);
        g_left_yaw = after;
    }
    return result;
}

// Bound in Blood: the look direction as yaw and pitch, turned and put back.
constexpr uintptr_t kLooks[] = {0x5D4, 0x5F8};
constexpr int kBibSlot = 819;
constexpr double kBibPitchLimit = 85;  // degrees; keeps the vector off the poles
// engine_x86.dll's static pointer to the active CBaseCamera, whose +0x45C is the vertical FOV in radians: 46.8 degrees
// unaimed, 32.2 aiming (MODLOG 2026-12-14).
constexpr uintptr_t kBibCamera = 0x4AA654, kBibFov = 0x45C;
// The update's start: push ebp; mov ebp,esp; and esp,-8; sub esp,34h; mov eax,[ebp+0Ch]; fld [ebp+8]; push ebx
constexpr uint8_t kBibCode[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC,
                                0x34, 0x8B, 0x45, 0x0C, 0xD9, 0x45, 0x08, 0x53};
using BibFn = uintptr_t(__fastcall*)(void* self, void* edx, float dt, uintptr_t a, uintptr_t b);
BibFn g_bib_original = nullptr;

void rotate(uintptr_t vector, double yaw, double pitch) {
    float d[3] = {};
    if (!mem::guarded_copy(d, vector, sizeof d)) return;
    const double length = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    if (!(length > 0.9 && length < 1.1)) return;
    constexpr double kRad = std::numbers::pi / 180;
    const double a = std::atan2(d[0], d[2]) - yaw * kRad;  // the senses as tested in game
    const double e = std::clamp(std::asin(std::clamp(double(d[1]), -1.0, 1.0)) + pitch * kRad, -kBibPitchLimit * kRad,
                                kBibPitchLimit * kRad);
    const float turned[3] = {float(std::cos(e) * std::sin(a)), float(std::sin(e)), float(std::cos(e) * std::cos(a))};
    mem::guarded_store(vector, turned, sizeof turned);
}

void turn_look(uintptr_t player) {
    const auto [yaw, pitch, fresh] = take_turn(player);
    if (yaw == 0 && pitch == 0) return;
    for (const uintptr_t look : kLooks) rotate(player + look, yaw, pitch);
}

uintptr_t __fastcall hooked_bib(void* self, void* edx, float dt, uintptr_t a, uintptr_t b) {
    turn_look(reinterpret_cast<uintptr_t>(self));
    return g_bib_original(self, edx, dt, a, b);
}

bool hook_bib() {
    const rtti::Image im = rtti::module_image(GetModuleHandleW(L"CoJ2_x86.dll"));
    const uintptr_t vtable = im.base ? rtti::vtable(im, ".?AVPlayerBeingCoJ2@@", 0) : 0;
    const uintptr_t function = vtable ? mem::rdp(vtable + kBibSlot * sizeof(uintptr_t), 1) : 0;
    uint8_t code[sizeof kBibCode] = {};
    if (!function || !mem::guarded_copy(code, function, sizeof code) || std::memcmp(code, kBibCode, sizeof code) != 0) {
        log("chrome: PlayerBeingCoJ2's update not found (another build?): gyro as right stick");
        return false;
    }
    g_bib_original = reinterpret_cast<BibFn>(function);  // before the patch: the game may call it at once
    if (!rtti::patch_slot(vtable, kBibSlot, reinterpret_cast<void*>(&hooked_bib))) return false;
    log("chrome: PlayerBeingCoJ2's update hooked (slot %d, %s)", kBibSlot, mem::module_offset(function).c_str());
    return true;
}

// The duel's updates, thiscall with one float (the time step): DuelController's subobject at +0x2C (slot 0) and
// DuelMinigameHand (slot 0).
using DuelFn = uintptr_t(__fastcall*)(void* self, void* edx, float dt);
struct DuelUpdate {
    const char* rtti_name;
    uint32_t subobject;
    uint8_t code[16];
    DuelFn original = nullptr;
    std::atomic<ULONGLONG> last{0};
};
DuelUpdate g_controller{".?AVDuelController@@", 0x2C,
                        {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x14, 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x10, 0x83}};
DuelUpdate g_hand{".?AVDuelMinigameHand@@", 0,
                  {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x0C, 0xD9, 0xEE, 0x53, 0x8B, 0xD9, 0xD9, 0x5C}};

uintptr_t __fastcall hooked_controller(void* self, void* edx, float dt) {
    g_controller.last.store(GetTickCount64());
    if (g_frame) g_frame();
    return g_controller.original(self, edx, dt);
}

uintptr_t __fastcall hooked_hand(void* self, void* edx, float dt) {
    g_hand.last.store(GetTickCount64());
    if (g_frame) g_frame();
    return g_hand.original(self, edx, dt);
}

bool hook_duel(DuelUpdate& d, const rtti::Image& im, void* replacement) {
    const uintptr_t vtable = rtti::vtable(im, d.rtti_name, d.subobject);
    const uintptr_t function = vtable ? mem::rdp(vtable, 1) : 0;
    uint8_t code[sizeof d.code] = {};
    if (!function || !mem::guarded_copy(code, function, sizeof code) || std::memcmp(code, d.code, sizeof code) != 0) {
        log("chrome: %s's update not found (another build?): no gyro in it", d.rtti_name);
        return false;
    }
    d.original = reinterpret_cast<DuelFn>(function);  // before the patch: the game may call it at once
    if (!rtti::patch_slot(vtable, 0, replacement)) return false;
    log("chrome: %s's update hooked (%s)", d.rtti_name, mem::module_offset(function).c_str());
    return true;
}

bool hook() {
    const uintptr_t vtable = rtti::vtable(rtti::exe_image(), ".?AVPlayerDI@@", kSubobject);
    const uintptr_t function = vtable ? mem::rdp(vtable + kSlot * sizeof(uintptr_t), 1) : 0;
    uint8_t code[sizeof kCode] = {};
    if (!function || !mem::guarded_copy(code, function, sizeof code) || std::memcmp(code, kCode, sizeof code) != 0) {
        log("chrome: PlayerDI's update not found (another build?): gyro as right stick");
        return false;
    }
    g_original = reinterpret_cast<Fn>(function);  // before the patch: the game may call it at once
    if (!rtti::patch_slot(vtable, kSlot, reinterpret_cast<void*>(&hooked_update))) {
        log("chrome: can't patch PlayerDI's vtable at %s", mem::module_offset(vtable).c_str());
        return false;
    }
    log("chrome: PlayerDI's update hooked (vtable %s, slot %d, %s)", mem::module_offset(vtable).c_str(), kSlot,
        mem::module_offset(function).c_str());
    return true;
}

class ChromeEngine final : public Engine {
public:
    const char* name() const override { return "Chrome"; }

    bool detect(const std::wstring& exe_path) const override {
        const wchar_t* exe = exe_path.c_str() + (exe_path.find_last_of(L"\\/") + 1);
        return _wcsicmp(exe, L"CoJGunslinger.exe") == 0 || _wcsicmp(exe, L"CoJBiBGame_x86.exe") == 0 || is_java(exe);
    }

    // Bound in Blood's code is in DLLs: engine_x86.dll looks Direct3DCreate9 up at run time (the settings panel).
    std::wstring module_prefix(const std::wstring& exe_stem) const override {
        return _wcsicmp(exe_stem.c_str(), L"CoJBiBGame_x86") == 0 ? L"engine_x86|coj2_x86" : L"";
    }

    void extra_frames(FrameFn frame) override { g_frame = frame; }

    void configure() override { zoom_reference_ = fov::reference_setting(); }

    void settings_changed() override { zoom_reference_ = fov::reference_setting(); }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    EngineFrame read_frame() override {
        if (!tried_ && is_java_game()) tried_ = hooked_ = java_ = true;
        if (java_) {
            const JavaView::State state = view_.read();
            EngineFrame f;
            active_ = state == JavaView::State::Play;
            f.in_game = state != JavaView::State::None;
            f.view_id = active_ ? 1 : 0;
            f.target = active_ ? "PlayerBeing" : f.in_game ? "a look-at or a duel" : "no Java player";
            return f;
        }
        if (!tried_) {
            tried_ = true;
            bib_ = GetModuleHandleW(L"CoJ2_x86.dll") != nullptr;
            if (bib_) {
                hooked_ = hook_bib();
            } else {
                hooked_ = hook();
                const rtti::Image im = rtti::exe_image();
                hook_duel(g_controller, im, reinterpret_cast<void*>(&hooked_controller));
                hook_duel(g_hand, im, reinterpret_cast<void*>(&hooked_hand));
            }
        }
        EngineFrame f;
        if (!hooked_) {
            f.in_game = true;
            f.view_id = 1;
            f.no_camera = true;
            f.target = "no camera hook (gyro as right stick)";
            return f;
        }
        const ULONGLONG now = GetTickCount64();
        const bool controller = now - g_controller.last.load() <= kIdleMs, hand = now - g_hand.last.load() <= kIdleMs;
        if (const bool duel = controller || hand; duel != duel_) {
            duel_ = duel;
            if (duel_logs_ < 40 && ++duel_logs_)
                log("chrome: duel %s (controller %d, hand %d)", duel ? "on: gyro as right stick" : "off", controller, hand);
        }
        active_ = !duel_ && now - g_last.load() <= kIdleMs;
        if (duel_) {
            f.in_game = true;
            f.view_id = 1;
            f.no_camera = true;
            f.no_camera_for_now = true;
            f.target = "duel (gyro as right stick)";
            return f;
        }
        f.target = !active_ ? "no player update (paused, menus, a cutscene)" : bib_ ? "PlayerBeingCoJ2" : "PlayerDI";
        if (!active_) return f;
        f.in_game = true;
        f.view_id = 1;
        f.zoom_fov = zoom_fov(GetTickCount64());
        return f;
    }

    // Degrees, the gyro's senses: pitch up, yaw right. The game's angles grow the same way.
    bool apply(double pitch, double yaw) override {
        if (!hooked_ || !active_) return false;
        if (java_) return view_.turn(yaw, pitch);
        g_yaw.fetch_add(yaw);
        g_pitch.fetch_add(pitch);
        return true;
    }

    std::string status_scene() const override {
        if (java_) return view_.status();
        if (!hooked_) return "view=default (Chrome: no camera hook, gyro as right stick)";
        if (duel_) return "view=default (duel: gyro as right stick)";
        if (!active_) return "view=none (no player update)";
        const uintptr_t player = g_player.load();
        if (bib_) {
            float d[3] = {};
            mem::guarded_copy(d, player + kLooks[0], sizeof d);
            return std::format("view=default PlayerBeingCoJ2 {:#x} look={:.3f},{:.3f},{:.3f} vfov={:.1f} (unzoomed {:.1f})",
                               player, d[0], d[1], d[2], vertical_, unzoomed_);
        }
        float y = 0, p = 0;
        mem::rd(player + kYaw, y);
        mem::rd(player + kPitch, p);
        return std::format("view=default PlayerDI {:#x} yaw={:.1f} pitch={:.1f} vfov={:.1f} (unzoomed {:.1f})", player,
                           y, p, vertical_, unzoomed_);
    }

private:
    static bool is_java(const wchar_t* exe) { return _wcsicmp(exe, L"CoJ.exe") == 0 || _wcsicmp(exe, L"CoJ_DX10.exe") == 0; }

    static bool is_java_game() {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        const wchar_t* slash = wcsrchr(path, L'\\');
        return is_java(slash ? slash + 1 : path);
    }

    // The view's vertical FOV in degrees, 0 when it can't be read.
    static double gunslinger_fov() {
        const uintptr_t matrix = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + kProjection;
        float m[6] = {};  // [0][0] .. [1][1]; a perspective matrix has zeros between them
        if (!mem::rd(matrix, m) || !(m[0] > 0.05f && m[5] > 0.05f) || m[1] != 0 || m[4] != 0) return 0;
        return 2 * std::atan(1.0 / m[5]) * 180 / std::numbers::pi;
    }

    static double bib_fov() {
        const uintptr_t engine = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"engine_x86.dll"));
        const uintptr_t camera = engine ? mem::rdp(engine + kBibCamera, 1) : 0;
        float radians = 0;
        if (!camera || !mem::rd(camera + kBibFov, radians) || !(radians > 0.05f && radians < 3)) return 0;
        return radians * 180 / std::numbers::pi;
    }

    // The view's vertical FOV against the unzoomed one: ZoomReferenceFOV= (horizontal degrees), else the widest FOV that
    // stood still for kSettledMs in this player's gameplay.
    std::optional<ZoomFov> zoom_fov(ULONGLONG now) {
        vertical_ = bib_ ? bib_fov() : gunslinger_fov();
        if (vertical_ <= 0) return std::nullopt;
        if (const uintptr_t player = g_player.load(); player != reference_player_) {
            reference_player_ = player;
            unzoomed_ = 0;
        }
        if (std::fabs(vertical_ - settling_) > 0.05) {
            settling_ = vertical_;
            settling_since_ = now;
        }
        if (now - settling_since_ > kSettledMs && vertical_ > unzoomed_) unzoomed_ = vertical_;
        ZoomFov z;
        z.current_vertical = vertical_;
        z.reference_vertical =
            zoom_reference_ > 0 ? fov::vertical_from_horizontal(zoom_reference_, fov::game_window_aspect()) : unzoomed_;
        if (!fov::is_valid(z.current_vertical) || !fov::is_valid(z.reference_vertical)) return std::nullopt;
        return z;
    }

    double vertical_ = 0, unzoomed_ = 0, settling_ = 0, zoom_reference_ = 0;  // degrees
    ULONGLONG settling_since_ = 0;
    uintptr_t reference_player_ = 0;
    bool tried_ = false, hooked_ = false, active_ = false, duel_ = false, bib_ = false;
    int duel_logs_ = 0;
    bool java_ = false;
    JavaView view_;
};

}  // namespace

Engine& engine() {
    static ChromeEngine e;
    return e;
}

}  // namespace gyro4all::chrome
