// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Illusion Engine (2K Czech): Mafia II: Definitive Edition, x64, D3D11 (MODLOG 2026-12-06). The exe sits in the game's
// pc\ folder next to sds\ (the game's archives). No RTTI for the game's classes; their names are in the Lua bindings.
//
// The view (found by reading the exe from the Lua camera method SetCameraRotation, then write-tested in game): the
// C_GameCamera singleton holds the cameras ([+8, +0x10): pointers; a camera's id at +0x140, 1 = the player's main
// camera). A camera has a stack of states ([+0x148, +0x150): pointers), the top one drives the view. On foot it is the
// player camera state, which keeps the view's angles itself: yaw at +0x22c and pitch at +0x230, radians, yaw in
// [-pi, pi] growing turning right, pitch growing looking down. The game keeps a write to them, the view follows, and it
// clamps the pitch to the mode's limits (degrees at +0x60, +0x64) itself. C_Camera::SetRotation calls the top state's
// virtual at vtable +0xd0; the player state's implementation stores those two fields, and that code identifies the
// state. In cover (the cover button) another state is on top, the cover camera state (found by the vtable its
// constructor stores; its SetRotation is the base class's stub): yaw at +0x64 and pitch at +0x68, same units and senses,
// write-tested the same way. The gyro waits in every other state (cars: not known yet, the log names them).
//
// The same state has a clock (+0x238, seconds), the camera mode (+0x264, the order of playerCamera.xml's modes), the
// time in that mode (+0x234) and the current horizontal FOV in degrees (+0x240; the config's FOV is for 4:3 and the game
// widens it to the screen's aspect). The clock stands still while the game is paused and during cutscenes, which play
// with the player state still on top of the stack: that is the gyro's gate. The cover state's clock is at +0x6c and
// its current horizontal FOV at +0x88.
#include "illusion.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "illusion_camera.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>
#include <string>
#include <vector>

namespace gyro4all::illusion {

namespace {

// C_GameCamera's creation: the new object's four fields cleared, then mov [rip+singleton], rax; call.
constexpr const char* kSingletonCode = "48 89 08 48 89 48 08 48 89 48 10 48 89 48 18 EB ?? 48 8B C1 48 8B C8 48 89 05 ?? ?? ?? ?? E8";
constexpr size_t kSingletonDisp = 26;
// The player camera state's SetRotation: movss [rbx+yaw],xmm0; movss [rbx+pitch],xmm10; movss xmm0,[rbx+yaw]; comiss.
constexpr const char* kSetRotationCode = "F3 0F 11 83 ?? ?? 00 00 F3 44 0F 11 93 ?? ?? 00 00 F3 0F 10 83 ?? ?? 00 00 44 0F 2F E8";
constexpr size_t kSetRotationYaw = 4, kSetRotationPitch = 13;
constexpr uintptr_t kSetRotationSize = 0x200;  // the stores lie within this from the function's start
// The cover camera state's constructor: mov [rcx+10h],rsi; lea rax,[rip+vtable]; mov [rcx],rax; ... mov dword [rcx+8],1.
constexpr const char* kCoverCode = "48 89 71 10 48 8D 05 ?? ?? ?? ?? 48 89 01 0F 57 DB 89 71 18 48 8B D9 40 88 71 1C C7 41 08 01 00 00 00";
constexpr size_t kCoverDisp = 7;
// The player's weapon (MODLOG 2026-12-16), read from the Lua functions game.game:GetActivePlayer() and
// human:InventoryGetSelected(). The first: mov rax,[rip+global]; mov rdx,[rax+player]; test rdx,rdx; je; ...
// mov edi,[rdx+24h] (the player entity, then its id).
constexpr const char* kPlayerCode = "48 8B 05 ?? ?? ?? ?? 48 8B 90 ?? ?? 00 00 48 85 D2 74 ?? 48 8B 0D ?? ?? ?? ?? 48 89 7C 24 30 8B 7A 24";
constexpr size_t kPlayerDisp = 3, kPlayerField = 10;
// The second's end: mov rax,[rbx+10h]; mov rcx,[rax+inventory]; mov rax,[rcx+selected]; mov eax,[rax]: the human's
// inventory, its selected item, whose name the item keeps at +4 (item_name).
// shortcut: rbx there is the Lua wrapper and +10h its entity, taken to be the entity GetActivePlayer finds (checked only by
// the names logged in game); if they ever differ, follow GetActivePlayer's id lookup to the wrapper instead.
constexpr const char* kSelectedCode = "48 8B 43 10 48 8B 88 ?? ?? 00 00 48 8B 81 ?? ?? 00 00 8B 00 48 83 C4 20 5B C3";
constexpr size_t kSelectedInventory = 7, kSelectedItem = 14;
constexpr uintptr_t kItemName = 4;

constexpr uintptr_t kCameras = 0x08, kCameraId = 0x140, kStates = 0x148, kVtSetRotation = 0xD0;
constexpr uint32_t kPlayerCameraId = 1;
constexpr uint32_t kDefaultView = 1, kWeaponView = 2;  // views()
// The player camera state (the layout the yaw offset below belongs to).
constexpr uintptr_t kYaw = 0x22C, kPitch = 0x230, kModeTime = 0x234, kClock = 0x238, kFov = 0x240, kMode = 0x264;
// The cover camera state: yaw, then pitch, then its clock.
constexpr uintptr_t kCoverYaw = 0x64, kCoverClock = 0x6C, kCoverFov = 0x88;
// The state's clock standing still this long: the game is paused or plays a cutscene (ms).
// shortcut: a pause is seen this late, so a turn made in that time shows when the game resumes; hold each turn until the
// clock ticks if that ever matters.
constexpr ULONGLONG kPausedMs = 150;
// Time in a mode before its FOV counts as settled (seconds; the blend between modes takes about 0.35).
constexpr float kSettledSeconds = 0.6f;

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// The pattern's only match in the exe's code, 0 otherwise (logged).
uintptr_t find_once(const char* pattern, const char* what) {
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(pattern, bytes, mask);
    const auto hits = mem::find_pattern(mem::code_sections(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))),
                                        bytes.data(), mask.data(), bytes.size());
    if (hits.size() != 1) log("illusion: %s: %zu matches, not used", what, hits.size());
    return hits.size() == 1 ? hits[0] : 0;
}

class IllusionEngine final : public Engine {
public:
    const char* name() const override { return "Illusion"; }

    // Mafia II: Definitive Edition: <root>\pc\Mafia II Definitive Edition.exe with <root>\pc\sds\.
    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        const std::wstring dir = exe_path.substr(0, slash), exe = exe_path.substr(slash + 1);
        return _wcsnicmp(exe.c_str(), L"Mafia II", 8) == 0 && exists(dir + L"\\sds");
    }

    void configure() override {
        zoom_reference_ = fov::reference_setting();
        const uintptr_t store = find_once(kSingletonCode, "the game camera's creation");
        const uintptr_t set = find_once(kSetRotationCode, "the player camera's SetRotation");
        int32_t disp = 0;
        uint32_t yaw = 0, pitch = 0;
        if (!store || !set || !mem::rd(store + kSingletonDisp, disp) || !mem::rd(set + kSetRotationYaw, yaw) ||
            !mem::rd(set + kSetRotationPitch, pitch))
            return log("illusion: camera code not found (another build): gyro as right stick");
        if (yaw != kYaw || pitch != kPitch)
            return log("illusion: the player camera keeps its angles at +0x%x, +0x%x (known: +0x%x, +0x%x): gyro as right stick",
                       yaw, pitch, unsigned(kYaw), unsigned(kPitch));
        singleton_ = store + kSingletonDisp + 4 + disp;
        set_rotation_ = set;
        if (const uintptr_t cover = find_once(kCoverCode, "the cover camera's constructor"); cover && mem::rd(cover + kCoverDisp, disp))
            cover_vtable_ = cover + kCoverDisp + 4 + disp;
        log("illusion: game camera at [%s], player camera's SetRotation stores at %s, cover camera %s",
            mem::module_offset(singleton_).c_str(), mem::module_offset(set_rotation_).c_str(),
            cover_vtable_ ? mem::module_offset(cover_vtable_).c_str() : "not found (the gyro waits in cover)");
        find_weapon();
    }

    void settings_changed() override { zoom_reference_ = fov::reference_setting(); }

    // The weapon view inherits the default one: nothing changes until the player sets it up, e.g. the gyro on there and
    // off in the default view (bare hands).
    std::vector<ViewInfo> views() const override {
        return {{kDefaultView, "Default", 0, true}, {kWeaponView, "Weapon in hand", kDefaultView, true}};
    }

    // The default view, or the weapon view with a weapon in hand, while the player or the cover camera state drives the
    // main camera, paused while its clock stands still (the pause menu, cutscenes); no view in other states and before a
    // game is loaded. Without the camera code: the gyro as right stick.
    EngineFrame read_frame() override {
        EngineFrame f;
        if (!singleton_) {
            f.in_game = true;
            f.view_id = kDefaultView;
            f.no_camera = true;
            f.target = "no camera hook (gyro as right stick)";
            return f;
        }
        const uintptr_t state = view_state();
        if (state != state_ || other_ != logged_other_) {
            state_ = state;
            logged_other_ = other_;
            clock_ = -1;
            if (logs_ < 40 && ++logs_) log("illusion: %s", scene().c_str());
        }
        if (!state) {
            f.target = scene();
            return f;
        }
        f.in_game = true;
        f.view_id = weapon_in_hand() ? kWeaponView : kDefaultView;
        f.target = cover_ ? "cover camera" : "player camera";
        const ULONGLONG now = GetTickCount64();
        float clock = 0;
        if (mem::rd(state + (cover_ ? kCoverClock : kClock), clock) && clock != clock_) {
            clock_ = clock;
            clock_ran_ = now;
        }
        f.paused = now - clock_ran_ > kPausedMs;
        f.zoom_fov = zoom_fov(state);
        return f;
    }

    // Degrees, the gyro's senses: pitch up, yaw right. The game's yaw grows turning right, its pitch looking down (both
    // checked in game); the game clamps the pitch to the mode's limits itself.
    bool apply(double pitch, double yaw) override {
        float a[2];  // yaw, pitch
        const uintptr_t at = state_ + (cover_ ? kCoverYaw : kYaw);
        if (!state_ || !mem::guarded_copy(a, at, sizeof a) || !std::isfinite(a[0]) || !std::isfinite(a[1])) return false;
        constexpr double kRad = std::numbers::pi / 180;
        a[0] = wrap_pi(a[0] + float(yaw * kRad));
        a[1] -= float(pitch * kRad);
        return mem::guarded_store(at, a, sizeof a);
    }

    std::string status_scene() const override {
        if (!singleton_) return "view=default (Illusion: no camera hook, gyro as right stick)";
        if (!state_) return "view=none (" + scene() + ")";
        float a[2] = {}, h = 0;
        uint32_t mode = 0;
        mem::guarded_copy(a, state_ + (cover_ ? kCoverYaw : kYaw), sizeof a);
        mem::rd(state_ + (cover_ ? kCoverFov : kFov), h);
        if (!cover_) mem::rd(state_ + kMode, mode);
        constexpr float kDeg = 180 / std::numbers::pi_v<float>;
        return std::format("view={} {}={} yaw={:.1f} pitch={:.1f} mode={} fov={:.1f}", is_weapon(item_) ? "weapon" : "default", cover_ ? "cover" : "state",
                           reinterpret_cast<void*>(state_), a[0] * kDeg, -a[1] * kDeg, mode, h);
    }

private:
    // What drives the view, for the log.
    std::string scene() const {
        if (state_) return std::format("{} camera state {}", cover_ ? "cover" : "player", reinterpret_cast<void*>(state_));
        return other_ ? "camera state " + mem::module_offset(other_) + " (not the player's: the gyro waits)" : "no player camera";
    }

    // The player's weapon: the global and the three offsets, read from the game's code (logged; without them the default
    // view stays).
    void find_weapon() {
        const uintptr_t player = find_once(kPlayerCode, "the active player's global");
        const uintptr_t selected = find_once(kSelectedCode, "the selected inventory item");
        int32_t disp = 0;
        if (!player || !selected || !mem::rd(player + kPlayerDisp, disp) || !mem::rd(player + kPlayerField, player_field_) ||
            !mem::rd(selected + kSelectedInventory, inventory_field_) || !mem::rd(selected + kSelectedItem, item_field_))
            return log("illusion: the player's weapon not found (no weapon view)");
        player_global_ = player + kPlayerDisp + 4 + disp;
        log("illusion: player at [%s]+0x%x, weapon in hand at +0x%x, +0x%x", mem::module_offset(player_global_).c_str(),
            player_field_, inventory_field_, item_field_);
    }

    // The player holds a weapon (logged when the item changes). False when it can't be read.
    bool weapon_in_hand() {
        std::string item;
        const uintptr_t holder = player_global_ ? mem::rdp(player_global_) : 0;
        const uintptr_t player = holder ? mem::rdp(holder + player_field_) : 0;
        const uintptr_t inventory = player ? mem::rdp(player + inventory_field_) : 0;
        const uintptr_t selected = inventory ? mem::rdp(inventory + item_field_, 4) : 0;  // seen 4-aligned
        if (char name[32]; selected && mem::guarded_copy(name, selected + kItemName, sizeof name)) item = item_name(name);
        if (item != item_) {
            item_ = item;
            if (weapon_logs_ < 100 && ++weapon_logs_)
                log("illusion: in hand: %s (%s view)", item.empty() ? "unknown" : item.c_str(),
                    is_weapon(item) ? "weapon" : "default");
        }
        return is_weapon(item_);
    }

    // The main camera's top state when it is the player camera state (its SetRotation is the one found) or the cover
    // camera state (its vtable; cover_ says which), else 0 and other_ names the state that drives the view instead.
    uintptr_t view_state() {
        other_ = 0;
        cover_ = false;
        const uintptr_t game_camera = mem::rdp(singleton_);
        if (!game_camera) return 0;
        const uintptr_t begin = mem::rdp(game_camera + kCameras), end = mem::rdp(game_camera + kCameras + 8);
        for (uintptr_t p = begin; begin && p < end && p < begin + 64 * sizeof(uintptr_t); p += sizeof(uintptr_t)) {
            const uintptr_t camera = mem::rdp(p);
            uint32_t id = 0;
            if (!camera || !mem::rd(camera + kCameraId, id) || id != kPlayerCameraId) continue;
            const uintptr_t first = mem::rdp(camera + kStates), last = mem::rdp(camera + kStates + 8);
            if (!first || last <= first) return 0;
            const uintptr_t state = mem::rdp(last - sizeof(uintptr_t));
            const uintptr_t vtable = state ? mem::rdp(state) : 0;
            const uintptr_t set = vtable ? mem::rdp(vtable + kVtSetRotation, 1) : 0;
            if (set && set_rotation_ >= set && set_rotation_ - set < kSetRotationSize) return state;
            cover_ = vtable && vtable == cover_vtable_;
            if (cover_) return state;
            other_ = vtable;
            return 0;
        }
        return 0;
    }

    // The current FOV against the unzoomed one: ZoomReferenceFOV=, else the last settled FOV of a player camera mode
    // that neither aims nor sprints (in cover: the one from before taking cover).
    std::optional<ZoomFov> zoom_fov(uintptr_t state) {
        float horizontal = 0, mode_time = 0;
        uint32_t mode = 1;  // cover: never the reference
        if (!mem::rd(state + (cover_ ? kCoverFov : kFov), horizontal) ||
            (!cover_ && (!mem::rd(state + kMode, mode) || !mem::rd(state + kModeTime, mode_time))))
            return std::nullopt;
        const double aspect = fov::game_window_aspect();
        ZoomFov z;
        z.current_vertical = fov::vertical_from_horizontal(horizontal, aspect);
        if (!fov::is_valid(z.current_vertical)) return std::nullopt;
        if (is_reference_mode(mode) && mode_time > kSettledSeconds) unzoomed_fov_ = z.current_vertical;
        z.reference_vertical = zoom_reference_ > 0 ? fov::vertical_from_horizontal(zoom_reference_, aspect) : unzoomed_fov_;
        if (!fov::is_valid(z.reference_vertical)) return std::nullopt;
        return z;
    }

    uintptr_t singleton_ = 0;     // the global holding the C_GameCamera pointer
    uintptr_t set_rotation_ = 0;  // inside the player camera state's SetRotation
    uintptr_t cover_vtable_ = 0;  // the cover camera state's vtable, 0 = not found
    uintptr_t player_global_ = 0;  // the global whose object holds the player entity, 0 = no weapon view
    uint32_t player_field_ = 0, inventory_field_ = 0, item_field_ = 0;
    std::string item_;            // the item in the player's hands, empty = unknown
    int weapon_logs_ = 0;
    uintptr_t state_ = 0;         // the player or cover camera state driving the view, 0 = none
    bool cover_ = false;          // state_ is the cover camera state
    uintptr_t other_ = 0;         // the vtable of the state that drives the view instead, and the one logged
    uintptr_t logged_other_ = 0;
    float clock_ = -1;            // the state's clock when it last changed, and when that was
    ULONGLONG clock_ran_ = 0;
    double zoom_reference_ = 0;   // ZoomReferenceFOV= (horizontal degrees), 0: the camera's own unzoomed FOV
    double unzoomed_fov_ = 0;     // vertical degrees
    int logs_ = 0;
};

}  // namespace

Engine& engine() {
    static IllusionEngine e;
    return e;
}

}  // namespace gyro4all::illusion
