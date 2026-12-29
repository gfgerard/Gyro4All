// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Gamebryo engine module, 32-bit: Fallout 3 (Fallout3.exe 1.7.0.4, the 2021 update) and Fallout: New Vegas (FalloutNV.exe
// 1.4.0.1338, Epic's). Same code in both, the player's fields at other offsets (MODLOG 2026-12-29).
//
// The view: the PlayerCharacter's pitch and yaw, radians, which first and third person follow (written from outside on a
// running Fallout 3: the drawn camera turned by the same angle within a frame or two). The game adds the mouse and the stick
// to them once per frame in its look update; the gyro's turn goes into them from the message pump, on the same thread,
// with that update's limits (gamebryo_look.hpp). Seated, the yaw goes to the head's own angle, as the game does.
//
// The gyro waits where the look update wouldn't turn the player: a menu (the interface's mode, what the script function
// MenuMode reads: Pip-Boy, pause, dialogue, terminals...), V.A.T.S. and the other scripted camera modes, the camera that
// orbits the player, look disabled by the game or by a script, a dead player.
//
// Everything is found once, on the first gyro frame, by the code that uses it (a packed exe is unpacked by then). In a
// build where the code differs (Fallout 3 1.7.0.3 comes from another compiler) the gyro goes to the game as right-stick
// input.
//
// Zoom compensation: the player's world FOV against fDefaultWorldFOV, to which the game brings it back after aiming.
#include "gamebryo.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "gamebryo_look.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace gyro4all::gamebryo {
namespace {

// Where the exe keeps things (addresses of globals).
struct Globals {
    const Layout* layout = nullptr;
    uintptr_t vtable = 0;       // PlayerCharacter's
    uintptr_t player = 0;       // PlayerCharacter*
    uintptr_t interface_ = 0;   // the interface manager*
    uintptr_t mode = 0;         // int, the camera mode
    uintptr_t orbit[2] = {};    // bytes
    uintptr_t seated_down = 0;  // float, degrees
    uintptr_t unzoomed = 0;     // float, degrees; 0 = no zoom compensation
    uint32_t controls = 0;      // field of the player: the controls a script disabled (bits); 0 = not found
};

// The one place where the code matches, 0 (logged) if there is none or more than one.
uintptr_t find(const std::vector<mem::Range>& code, const Code& c) {
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(c.pattern, bytes, mask);
    const std::vector<uintptr_t> hits = mem::find_pattern(code, bytes.data(), mask.data(), bytes.size());
    if (hits.size() == 1) return hits[0];
    log("gamebryo: the code for the %s: %zu matches", c.what, hits.size());
    return 0;
}

// The global whose address the matched code holds.
uintptr_t global(uintptr_t at, int operand) { return at ? mem::rdp(at + operand, 1) : 0; }

std::optional<Globals> locate() {
    const std::vector<mem::Range> code = mem::code_sections(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    Globals g;
    g.vtable = rtti::primary_vtable(rtti::exe_image(), ".?AVPlayerCharacter@@");
    SeatCode seat{};
    const uintptr_t seat_function = g.vtable ? mem::rdp(g.vtable + kSeatSlot, 1) : 0;
    if (seat_function && mem::guarded_copy(seat.data(), seat_function, seat.size())) g.layout = layout_of(seat);
    if (!g.layout) {
        log("gamebryo: PlayerCharacter's vtable %s", g.vtable ? "has another layout" : "not found");
        return std::nullopt;
    }
    const Layout& l = *g.layout;
    // Every one is looked up, so the log shows all that a new build lacks.
    const uintptr_t orbit = find(code, kOrbit);
    g.player = global(find(code, kPlayer), kPlayer.operand);
    g.interface_ = global(find(code, kInterface), kInterface.operand);
    g.mode = global(find(code, kMode), kMode.operand);
    g.orbit[0] = global(orbit, kOrbit.operand);
    g.orbit[1] = global(orbit, kOrbitSecond);
    g.seated_down = global(find(code, l.pitch_code), l.pitch_code.operand);
    const bool yaw = find(code, l.yaw_code) != 0, seated = find(code, l.seat_code) != 0,
               no_look = find(code, l.no_look_code) != 0;
    if (const uintptr_t at = find(code, kControls); !at || !mem::rd(at + kControls.operand, g.controls)) g.controls = 0;
    if (!g.player || !g.interface_ || !g.mode || !g.orbit[0] || !g.orbit[1] || !g.seated_down || !yaw || !seated || !no_look)
        return std::nullopt;
    const uintptr_t world = find(code, l.world_fov_code), unzoomed = find(code, kUnzoomedFov);
    // The FOV is read from the player: the code must take it from the same global.
    if (global(world, l.world_fov_code.operand) == g.player) g.unzoomed = global(unzoomed, kUnzoomedFov.operand);
    log("gamebryo: %s: player at %s, interface %s, camera mode %s, unzoomed FOV %s", l.game,
        mem::module_offset(g.player).c_str(), mem::module_offset(g.interface_).c_str(), mem::module_offset(g.mode).c_str(),
        g.unzoomed ? mem::module_offset(g.unzoomed).c_str() : "not found (no zoom compensation)");
    return g;
}

class GamebryoEngine final : public Engine {
public:
    const char* name() const override { return "Gamebryo"; }

    bool detect(const std::wstring& exe_path) const override { return is_game_exe(exe_path) || is_launcher(exe_path); }

    // The launcher sits in the game's folder, so it loads this DLL too.
    bool is_launcher(const std::wstring& exe_path) const override {
        const std::wstring_view exe = launched_exe(exe_path);
        if (exe.empty()) return false;
        const std::wstring game = exe_path.substr(0, exe_path.find_last_of(L"\\/") + 1).append(exe);
        return GetFileAttributesW(game.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    void configure() override { zoom_reference_ = fov::reference_setting(); }
    void settings_changed() override { zoom_reference_ = fov::reference_setting(); }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    EngineFrame read_frame() override {
        if (!tried_) {
            tried_ = true;
            globals_ = locate();
            if (!globals_) log("gamebryo: another build of the game: gyro as right stick");
        }
        EngineFrame f;
        player_ = 0;
        if (!globals_) {
            f.in_game = true;
            f.view_id = 1;
            f.no_camera = true;
            f.target = "no camera (gyro as right stick)";
            return f;
        }
        const uintptr_t player = mem::rdp(globals_->player);
        if (!player || mem::rdp(player) != globals_->vtable || !mem::rdp(player + globals_->layout->cell)) {
            f.target = "no player in the world";
            return f;
        }
        f.in_game = true;
        if (in_menu()) {
            f.view_id = 1;
            f.paused = true;
            f.target = "menu";
            return f;
        }
        if (const char* reason = no_look(player)) {
            f.target = reason;
            return f;
        }
        player_ = player;
        f.view_id = 1;
        f.target = "PlayerCharacter";
        f.zoom_fov = zoom_fov(player);
        return f;
    }

    void limit_turn(double& pitch, double& yaw) override {
        if (const auto look = read_look()) trim(*look, pitch, yaw, seated_down());
    }

    // Degrees, the gyro's senses: pitch up, yaw right.
    bool apply(double pitch, double yaw) override {
        const auto look = read_look();
        return look && write_look(*look, turned(*look, pitch, yaw, seated_down()));
    }

    Recenter recenter_support(std::string& detail) override {
        detail = "Default: the player's pitch, level at 0";
        return player_ ? Recenter::Yes : Recenter::NotYet;
    }

    bool recenter(double fraction) override {
        const auto look = read_look();
        if (!look) return false;
        Look level = *look;
        level.pitch *= 1 - std::clamp(fraction, 0.0, 1.0);
        return write_look(*look, level);
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        const auto look = read_look();
        if (!look) return false;
        pitch = -look->pitch / kRadian;
        yaw = (look->yaw + (look->seat == kSeated ? look->seat_yaw : 0)) / kRadian;
        camera = player_ + look->seat;  // sitting down or getting up turns the view: another camera
        return true;
    }

    std::string status_scene() const override {
        if (!globals_) return "view=default (Gamebryo: no camera, gyro as right stick)";
        const auto look = read_look();
        if (!look) return "view=none (Gamebryo: no player view)";
        return std::format("view=default player={:#x} pitch={:.1f} yaw={:.1f} seat={} (yaw {:.1f}) fov={:.1f} (unzoomed {:.1f})",
                           player_, -look->pitch / kRadian, look->yaw / kRadian, look->seat, look->seat_yaw / kRadian, fov_,
                           unzoomed_);
    }

private:
    bool in_menu() const {
        const uintptr_t ui = mem::rdp(globals_->interface_);
        uint8_t created = 0;
        uint32_t mode = 0;
        // No interface yet, or unreadable: not in play either.
        return !ui || !mem::rd(ui, created) || !created || !mem::rd(ui + kInterfaceMode, mode) || mode != kGameMode;
    }

    // Why the game's look update wouldn't turn the player now, nullptr when it would.
    const char* no_look(uintptr_t player) const {
        uint32_t mode = 0, life = 0, stopped = 0;
        uint8_t orbit[2] = {}, controls = 0;
        const Layout& l = *globals_->layout;
        if (!mem::rd(globals_->mode, mode) || !mem::rd(player + l.life, life) || !mem::rd(player + l.no_look, stopped) ||
            !mem::rd(globals_->orbit[0], orbit[0]) || !mem::rd(globals_->orbit[1], orbit[1]) ||
            (globals_->controls && !mem::rd(player + globals_->controls, controls)))
            return "player not readable";
        if (mode != kPlayMode) return "V.A.T.S. or a scripted camera";
        if (life != 0) return "player down";
        if (stopped != 0) return "look disabled by the game";
        if (controls & kLookDisabled) return "look disabled by a script";
        return orbit[0] || orbit[1] ? "orbit camera" : nullptr;
    }

    std::optional<Look> read_look() const {
        float pitch = 0, yaw = 0, seat_yaw = 0;
        Look look;
        if (!player_) return std::nullopt;
        const Layout& l = *globals_->layout;
        if (!mem::rd(player_ + l.pitch, pitch) || !mem::rd(player_ + l.yaw, yaw) || !mem::rd(player_ + l.seat_yaw, seat_yaw) ||
            !mem::rd(player_ + l.seat, look.seat) || !std::isfinite(pitch) || !std::isfinite(yaw) || !std::isfinite(seat_yaw))
            return std::nullopt;
        look.pitch = pitch;
        look.yaw = yaw;
        look.seat_yaw = seat_yaw;
        return look;
    }

    // Writes only what changed.
    bool write_look(const Look& before, const Look& after) const {
        const auto write = [&](uintptr_t field, double was, double is) {
            const float value = float(is);
            return was == is || mem::guarded_store(player_ + field, &value, sizeof value);
        };
        const Layout& l = *globals_->layout;
        const bool pitch = write(l.pitch, before.pitch, after.pitch), yaw = write(l.yaw, before.yaw, after.yaw);
        return write(l.seat_yaw, before.seat_yaw, after.seat_yaw) && pitch && yaw;
    }

    double seated_down() const {
        float degrees = 0;
        return mem::rd(globals_->seated_down, degrees) && degrees >= 0 && degrees <= 90 ? degrees * kRadian : kPitchLimit;
    }

    std::optional<ZoomFov> zoom_fov(uintptr_t player) {
        float now = 0, unzoomed = 0;
        if (!globals_->unzoomed || !mem::rd(player + globals_->layout->world_fov, now) || !mem::rd(globals_->unzoomed, unzoomed))
            return std::nullopt;
        fov_ = now;
        unzoomed_ = zoom_reference_ > 0 ? zoom_reference_ : unzoomed;
        const ZoomFov z{fov::vertical_from_horizontal(fov_, kFovAspect), fov::vertical_from_horizontal(unzoomed_, kFovAspect)};
        if (!fov::is_valid(z.current_vertical) || !fov::is_valid(z.reference_vertical)) return std::nullopt;
        return z;
    }

    bool tried_ = false;
    std::optional<Globals> globals_;
    uintptr_t player_ = 0;  // while the gyro may turn it, else 0
    double fov_ = 0, unzoomed_ = 0, zoom_reference_ = 0;  // degrees, horizontal at 4:3
};

}  // namespace

Engine& engine() {
    static GamebryoEngine e;
    return e;
}

}  // namespace gyro4all::gamebryo
