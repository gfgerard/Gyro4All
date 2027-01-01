// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Metal Gear Solid V: The Phantom Pain (Fox Engine), mgsvtpp.exe, x64 (found on EN 1.0.15.4).
//
// The player camera adds the look input to its own pitch and yaw in one function (+0x11115A0), for the mouse and the
// stick alike: void look(camera, x, y, dt, pad). The gyro's turn is added to those two angles right before it runs, so
// it is 1:1 (no stick curve, no smoothing), the game's own pitch and yaw limits apply to it, and the game still sees
// the gamepad as the active device (its button prompts stay).
// The game doesn't call it while something else has the camera (cutscenes, loading, scripted turns), and flags the look
// axes as masked while a menu has the stick: that is the gyro's gate.
// On a mounted gun the game adds the look to the gun's own two angles instead, in the player's state function for it (the
// helicopter's: +0x1221920, the stationary ones': +0x126C570 and +0x126F0F0): the same is done there.
// In a car or tank the gyro has a view of its own: L2, a usual aim button for the gyro on foot, is the brake there.
//
// Ground Zeroes (MgsGroundZeroes.exe, found on 1.0.0.5) has an older camera: three of them (walking, aiming, first person),
// with the look added to their pitch and yaw in one shared function (+0x63CA20). Its exe is encrypted on disk, so it is
// hooked late, and that function also runs in menus, so the gate reads the iDroid's and the pause menu's state.
//
// MGSV pumps messages with GetMessageW, so the core's PeekMessageW frame hook never fires: this module runs the gyro
// frame on a thread of its own (GyroLib needs one thread for its lifetime).
// Offline single-player only: never use in MGO / FOB (online).
#include "mgsv.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <iterator>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace gyro4all::mgsv {

namespace {

constexpr const char* kLookPattern =
    "48 8B C4 F3 0F 11 58 20 53 48 81 EC C0 00 00 00 0F 29 70 E8 0F 29 78 D8 44 0F 29 50 A8 8B 81 14 08 00 00 48 8B D9";
constexpr const char* kHelicopterGunPattern =
    "48 8B C4 55 56 57 41 54 41 55 41 56 41 57 48 8D A8 C8 FD FF FF 48 81 EC 00 03 00 00 48 C7 45 90 FE FF FF FF 48 89 58 18";
// Two functions, for two kinds of stationary guns, with the same start and the same layout.
constexpr const char* kStationaryGunPattern =
    "48 8B C4 55 56 57 41 54 41 55 41 56 41 57 48 8D A8 28 FE FF FF 48 81 EC A0 02 00 00 48 C7 45 90 FE FF FF FF 48 89 58 18";
// Loads the pointer to the script variables (Lua's `vars`), then adds playerVehicleGameObjectId's offset.
constexpr const char* kVehicleIdPattern = "4C 8B 05 ?? ?? ?? ?? 49 81 C0 10 01 00 00 8B 15";
constexpr uintptr_t kVehicleIdOff = 0x110;  // uint16, what the player rides
// The player camera.
constexpr uintptr_t kFlagsOff = 0x224;      // bit 5: the player turned the camera (set by the game for any look input)
constexpr uintptr_t kPitchOff = 0x290;      // float, radians, down positive
constexpr uintptr_t kYawOff = 0x294;        // float, radians, left positive
constexpr uintptr_t kLensOff = 0x380;       // render camera
constexpr uintptr_t kLookMaskOff = 0x814;   // bits 0 and 1: look X / Y masked
constexpr uintptr_t kFocalOff = 0x0C;       // in the render camera: focal length (float, 36 mm wide frame)
// A mounted gun's state: one slot per player.
constexpr uintptr_t kGunSlotsOff = 0x78;    // the slots, in the state function's object
constexpr uintptr_t kGunFirstOff = 0x24;    // in the object at +0x38: the first slot's player
struct GunLayout {
    uintptr_t slot_size;
    uintptr_t aiming;       // in the slot: a byte that, under the mask, has this value while the player aims the gun
    uint8_t aiming_mask, aiming_value;
    uintptr_t pitch, yaw;   // in the slot: floats, radians, down and left positive
    bool keeps_look_mask;   // the camera's look mask is set all the time on this gun, so it doesn't mean a menu
};
constexpr GunLayout kStationaryGun{0x480, 0x46C, 1, 1, 0x294, 0x290, true};
constexpr GunLayout kGuns[] = {{0x1D0, 0x13, 0xFF, 2, 0x180, 0x184, false}, kStationaryGun, kStationaryGun};
// Ground Zeroes.
constexpr const char* kGzLookPattern =
    "48 8B C4 56 57 41 54 41 56 41 57 48 81 EC 40 01 00 00 48 C7 44 24 40 FE FF FF FF 48 89 58 18 48 89 68 20 0F 29 70 C8";
// Both start with the distance to a pointer at +3: the menus' systems, each known by its size at its creation.
constexpr const char* kGzTerminalPattern = "48 8B 05 ?? ?? ?? ?? 48 85 C0 75 ?? E8 ?? ?? ?? ?? 44 8B 40 24 BA 10 00 00 00 B9 70 09 00 00";
constexpr const char* kGzPausePattern = "48 39 3D ?? ?? ?? ?? 0F 85 ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B 40 24 8D 57 10 B9 60 05 00 00";
constexpr uintptr_t kGzPitchOff = 0x6D0;    // float, radians, down positive
constexpr uintptr_t kGzYawOff = 0x6D4;      // float, radians, left positive
constexpr uintptr_t kGzFlagsOff = 0x790;    // bit 20: the camera doesn't take the look
constexpr uintptr_t kGzLensOff = 0xC0;      // the camera's parameters
constexpr uintptr_t kGzFocalOff = 0x34;     // in them: focal length
// The player's components for riding, as the game's own IsRidingVehicle and IsRidingStryker check them.
constexpr uint32_t kGzRideVehicle = 0x63, kGzRideStryker = 0x64;

constexpr double kFrameHalf = 18.0;
constexpr double kDefaultFocal = 21.0;      // the game's own reference: it scales look input by 21 / focal length
constexpr ULONGLONG kLookTimeoutMs = 250;   // no look update for this long: the player doesn't have the camera

constexpr uint32_t kVehicleView = 2;        // GyroLib settings context

// A game object id is its type << 9 | its index. 50: GAME_OBJECT_TYPE_VEHICLE, the cars and tanks.
constexpr bool is_vehicle(uint16_t id) { return id >> 9 == 50; }
static_assert(is_vehicle(0x6400) && is_vehicle(0x6404));  // a tank and a car, read in game
static_assert(!is_vehicle(0x5800) && !is_vehicle(0x1A00) && !is_vehicle(0xFFFF));  // D-Walker, D-Horse, on foot

using LookFn = void(__fastcall*)(uintptr_t camera, float x, float y, float dt, void* pad);
LookFn g_original_look = nullptr;
using GunFn = void(__fastcall*)(uintptr_t self, uint32_t player, uint32_t event, void* data);
GunFn g_original_gun[std::size(kGuns)] = {};
std::atomic<float> g_pending_pitch{0}, g_pending_yaw{0};  // radians, in the camera's senses
std::atomic<float> g_pitch{0}, g_yaw{0}, g_focal{0};      // after the last look update
std::atomic<ULONGLONG> g_last_look{0};
std::atomic<bool> g_on_gun{false};

Engine::FrameFn g_frame = nullptr;

// Masked too if it can't be read: no turn then.
bool look_masked(uintptr_t camera) {
    uint32_t mask = 0;
    return !mem::rd(camera + kLookMaskOff, mask) || (mask & 3) != 0;
}

// Right before the game adds the look to two angles: the gyro's turn. True: turned.
bool add_turn(uintptr_t camera, uintptr_t pitch_at, uintptr_t yaw_at, bool gun) {
    float pitch = 0, yaw = 0;
    if (!mem::rd(pitch_at, pitch) || !mem::rd(yaw_at, yaw)) return false;
    if (g_last_look.exchange(GetTickCount64()) == 0)
        log("mgsv: player camera %p on thread %lu", reinterpret_cast<void*>(camera), GetCurrentThreadId());
    g_on_gun = gun;
    const float turn_pitch = g_pending_pitch.exchange(0), turn_yaw = g_pending_yaw.exchange(0);
    if (turn_pitch == 0 && turn_yaw == 0) return false;
    pitch += turn_pitch;
    yaw += turn_yaw;
    return mem::guarded_store(pitch_at, &pitch, sizeof pitch) && mem::guarded_store(yaw_at, &yaw, sizeof yaw);
}

// Right after it: what the log and the zoom compensation read.
void after_look(uintptr_t camera, uintptr_t pitch_at, uintptr_t yaw_at, uintptr_t lens_off = kLensOff, uintptr_t focal_off = kFocalOff) {
    float value = 0;
    if (mem::rd(pitch_at, value)) g_pitch = value;
    if (mem::rd(yaw_at, value)) g_yaw = value;
    const uintptr_t lens = mem::rdp(camera + lens_off);
    if (lens && mem::rd(lens + focal_off, value)) g_focal = value;
}

void __fastcall hooked_look(uintptr_t camera, float x, float y, float dt, void* pad) {
    const uintptr_t pitch = camera + kPitchOff, yaw = camera + kYawOff;
    uint32_t flags = 0;
    if (!look_masked(camera) && add_turn(camera, pitch, yaw, false) && mem::rd(camera + kFlagsOff, flags)) {
        flags |= 0x20;
        mem::guarded_store(camera + kFlagsOff, &flags, sizeof flags);
    }
    g_original_look(camera, x, y, dt, pad);  // adds the stick or mouse, wraps and limits both angles
    after_look(camera, pitch, yaw);
}

// The player's slot while they aim the gun, else 0.
uintptr_t aimed_slot(uintptr_t self, uint32_t player, const GunLayout& gun) {
    const uintptr_t owner = mem::rdp(self + 0x38), slots = mem::rdp(self + kGunSlotsOff);
    uint32_t first = 0;
    if (!owner || !slots || !mem::rd(owner + kGunFirstOff, first)) return 0;
    const uintptr_t slot = slots + uintptr_t(player - first) * gun.slot_size;
    uint8_t aiming = 0;
    return mem::rd(slot + gun.aiming, aiming) && (aiming & gun.aiming_mask) == gun.aiming_value ? slot : 0;
}

// The player camera, the way the game's gun functions get to it. 0: not found.
uintptr_t gun_camera(uintptr_t self) {
    uintptr_t at = mem::rdp(self + 8);
    if (at) at = mem::rdp(at + 0x138);
    if (at) at = mem::rdp(at + 0xB8);
    return at ? at - 0x20 : 0;
}

template <size_t N>
void __fastcall hooked_gun(uintptr_t self, uint32_t player, uint32_t event, void* data) {
    constexpr GunLayout gun = kGuns[N];
    const uintptr_t slot = event == 0 ? aimed_slot(self, player, gun) : 0;  // event 0: the frame's update
    const uintptr_t camera = slot ? gun_camera(self) : 0;
    if (!camera) return g_original_gun[N](self, player, event, data);
    const uintptr_t pitch = slot + gun.pitch, yaw = slot + gun.yaw;
    if (gun.keeps_look_mask || !look_masked(camera)) add_turn(camera, pitch, yaw, true);
    g_original_gun[N](self, player, event, data);  // adds the stick or mouse, wraps and limits both angles
    after_look(camera, pitch, yaw);
}

using GzLookFn = void(__fastcall*)(uintptr_t camera, uintptr_t player);
GzLookFn g_original_gz_look = nullptr;
std::atomic<bool> g_gz_riding{false};
uintptr_t g_gz_terminal = 0, g_gz_pause = 0;  // where the pointers to the menus' systems are, 0: not found

bool gz_menu_open() {
    const uintptr_t ui = g_gz_terminal ? mem::rdp(g_gz_terminal) : 0, terminal = ui ? mem::rdp(ui + 0x7B0) : 0;
    const uintptr_t system = g_gz_pause ? mem::rdp(g_gz_pause) : 0, pause = system ? mem::rdp(system + 0x3E8) : 0;
    uint8_t open = 0;
    uint32_t kind = 0;
    return (terminal && mem::rd(terminal + 0x28, open) && open) || (pause && mem::rd(pause + 0x30, kind) && kind);
}

bool gz_component_active(uintptr_t player, uint32_t index) {
    uint32_t count = 0;
    uint8_t flags = 0;
    const uintptr_t components = mem::rdp(player + 0x68);
    if (!components || !mem::rd(player + 0x60, count) || index >= count) return false;
    const uintptr_t component = mem::rdp(components + index * sizeof(uintptr_t));
    return component && mem::rd(component + 0x28, flags) && !(flags & 0x40);  // bit 6: suspended
}

void __fastcall hooked_gz_look(uintptr_t camera, uintptr_t player) {
    const uintptr_t pitch = camera + kGzPitchOff, yaw = camera + kGzYawOff;
    uint32_t flags = 0;
    g_gz_riding = gz_component_active(player, kGzRideVehicle) || gz_component_active(player, kGzRideStryker);
    if (mem::rd(camera + kGzFlagsOff, flags) && !(flags & 0x100000) && !gz_menu_open()) add_turn(camera, pitch, yaw, false);
    g_original_gz_look(camera, player);  // adds the stick, wraps and limits both angles
    after_look(camera, pitch, yaw, kGzLensOff, kGzFocalOff);
}

bool player_has_camera() {
    const ULONGLONG last = g_last_look.load();
    return last && GetTickCount64() - last < kLookTimeoutMs;
}

// The one thread that runs the gyro frame (Engine::frame_source).
DWORD WINAPI frame_thread(void*) {
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    log("mgsv: gyro frame thread %lu (%s timer)", GetCurrentThreadId(), timer ? "high-resolution" : "Sleep");
    LARGE_INTEGER due{};
    due.QuadPart = -20000;  // 2 ms, in 100 ns units
    for (;;) {
        if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE);
        else Sleep(2);
        g_frame();
    }
}

std::vector<uintptr_t> find(const char* pattern) {
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(pattern, bytes, mask);
    const auto sections = mem::code_sections(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    return mem::find_pattern(sections, bytes.data(), mask.data(), bytes.size());
}

// The address an instruction found by this pattern names, its distance at +3; 0 if not found once.
uintptr_t named_address(const char* pattern) {
    const auto hits = find(pattern);
    int32_t rel = 0;
    return hits.size() == 1 && mem::rd(hits[0] + 3, rel) ? hits[0] + 7 + rel : 0;
}

struct Hook {
    void* hooked;
    void** original;
};

// One hook for each place the pattern matches, none if there are more or fewer.
void hook(const char* what, const char* pattern, std::initializer_list<Hook> wanted) {
    const auto hits = find(pattern);
    if (hits.size() != wanted.size()) {
        log("mgsv: %s: %zu matches, not %zu (another build?): no gyro there", what, hits.size(), wanted.size());
        return;
    }
    auto at = hits.begin();
    for (const Hook& h : wanted) {
        const bool ok = hooks::hook_function(reinterpret_cast<void*>(*at), h.hooked, h.original);
        log("mgsv: %s %s at %s", what, ok ? "hooked" : "hook failed, no gyro there,", mem::module_offset(*at++).c_str());
    }
}

template <size_t N>
Hook gun_hook() {
    return {reinterpret_cast<void*>(&hooked_gun<N>), reinterpret_cast<void**>(&g_original_gun[N])};
}

bool ground_zeroes() {
    static const bool gz = GetModuleHandleW(L"MgsGroundZeroes.exe") != nullptr;
    return gz;
}

double horizontal_fov(double focal) { return 2 * std::atan(kFrameHalf / focal) * 180 / std::numbers::pi; }

class MgsvEngine final : public Engine {
public:
    const char* name() const override { return "MGSV"; }

    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        const wchar_t* exe = exe_path.c_str() + slash + 1;
        return _wcsicmp(exe, L"mgsvtpp.exe") == 0 || _wcsicmp(exe, L"MgsGroundZeroes.exe") == 0;
    }

    void configure() override {
        zoom_reference_ = fov::reference_setting();
        if (ground_zeroes()) return;  // read_frame hooks it
        hook("camera look update", kLookPattern,
             {{reinterpret_cast<void*>(&hooked_look), reinterpret_cast<void**>(&g_original_look)}});
        hook("helicopter gun", kHelicopterGunPattern, {gun_hook<0>()});
        hook("stationary gun", kStationaryGunPattern, {gun_hook<1>(), gun_hook<2>()});
        vars_ptr_ = named_address(kVehicleIdPattern);
        log("mgsv: vehicle id %s", vars_ptr_ ? "found" : "not found (another build?): the on-foot view in vehicles too");
    }
    void settings_changed() override { zoom_reference_ = fov::reference_setting(); }

    std::vector<ViewInfo> views() const override {
        // Hold R1, the binoculars.
        return {{1, "Default", 0, true}, {kVehicleView, "Vehicle", 0, true, {{"gyro.activation", 3}, {"activation.button", 11}}}};
    }

    bool frame_source(FrameFn frame) override {
        g_frame = frame;
        if (HANDLE thread = CreateThread(nullptr, 0, &frame_thread, nullptr, 0, nullptr)) {
            CloseHandle(thread);
            return true;
        }
        log("mgsv: can't start the gyro frame thread (error %lu); no gyro frame", GetLastError());
        return false;
    }

    EngineFrame read_frame() override {
        if (ground_zeroes() && !gz_tried_ && fov::game_window_aspect() > 0) hook_ground_zeroes();
        EngineFrame f;
        f.in_game = player_has_camera();
        const bool vehicle = in_vehicle();
        f.view_id = !f.in_game ? 0 : vehicle ? kVehicleView : 1;
        f.target = g_on_gun ? "mounted gun" : vehicle ? "player camera, in a vehicle" : "player camera";
        // A turn the camera never took must not jump in when the player gets it back.
        if (!f.in_game) g_pending_pitch = g_pending_yaw = 0;
        f.zoom_fov = zoom_fov();
        return f;
    }

    bool apply(double pitch, double yaw) override {
        if (!player_has_camera()) return false;
        constexpr double kDegToRad = std::numbers::pi / 180.0;
        g_pending_pitch.fetch_sub(float(pitch * kDegToRad));
        g_pending_yaw.fetch_sub(float(yaw * kDegToRad));
        return true;
    }

    std::string status_scene() const override {
        return std::format("view={} pitch={:.1f} yaw={:.1f} focal={:.1f}", !player_has_camera() ? "none" : g_on_gun ? "mounted gun" : in_vehicle() ? "vehicle" : "player camera",
                           g_pitch.load() * 180 / std::numbers::pi, g_yaw.load() * 180 / std::numbers::pi, g_focal.load());
    }

private:
    // Once the game has a window: Steam's DRM has decrypted the code by then.
    void hook_ground_zeroes() {
        gz_tried_ = true;
        g_gz_terminal = named_address(kGzTerminalPattern);
        g_gz_pause = named_address(kGzPausePattern);
        log("mgsv: Ground Zeroes: iDroid state %s, pause state %s", g_gz_terminal ? "found" : "not found (gyro on in it)",
            g_gz_pause ? "found" : "not found (gyro on in it)");
        hook("Ground Zeroes camera look update", kGzLookPattern,
             {{reinterpret_cast<void*>(&hooked_gz_look), reinterpret_cast<void**>(&g_original_gz_look)}});
    }

    bool in_vehicle() const {
        if (ground_zeroes()) return g_gz_riding;
        uint16_t id = 0;
        const uintptr_t vars = vars_ptr_ ? mem::rdp(vars_ptr_) : 0;
        return vars && mem::rd(vars + kVehicleIdOff, id) && is_vehicle(id);
    }

    std::optional<ZoomFov> zoom_fov() const {
        const double focal = g_focal.load();
        const double aspect = fov::game_window_aspect();
        if (!(focal > 0.01) || aspect <= 0) return std::nullopt;
        ZoomFov z;
        z.current_vertical = fov::vertical_from_horizontal(horizontal_fov(focal), aspect);
        z.reference_vertical = fov::vertical_from_horizontal(
            zoom_reference_ > 0 ? zoom_reference_ : horizontal_fov(kDefaultFocal), aspect);
        if (!fov::is_valid(z.current_vertical) || !fov::is_valid(z.reference_vertical)) return std::nullopt;
        return z;
    }

    bool gz_tried_ = false;
    uintptr_t vars_ptr_ = 0;     // where the pointer to the script variables is, 0: not found
    double zoom_reference_ = 0;  // ZoomReferenceFOV= (horizontal degrees), 0: the default (focal 21)
};

}  // namespace

Engine& engine() {
    static MgsvEngine e;
    return e;
}

}  // namespace gyro4all::mgsv
