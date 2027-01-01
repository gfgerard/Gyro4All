// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Creation Engine module, 64-bit: Fallout 4 (Fallout4.exe 1.10.980). The successor of Fallout 3's engine (engines/gamebryo),
// with the same model and another layout (MODLOG 2026-12-29).
//
// The view: the PlayerCharacter's pitch and yaw, radians. The game adds the mouse and the stick to them; the gyro's turn goes
// into them from the message pump, with the game's own limits (creation_look.hpp). Two cameras keep angles of their own, and
// the turn goes there: third person while it orbits the player (yaw), first person while seated (pitch and yaw). At a mounted
// gun the gun's animation has the view, and the turn goes into the look the game adds up for it.
//
// The gyro waits where the game doesn't take the look either: a menu, the Pip-Boy, a film, controls or look disabled by the
// game or a script, a player down or knocked down, V.A.T.S., dialogue and the other scripted cameras.
//
// Everything is found once, on the first gyro frame, by the code that uses it. In a build where that code differs the gyro
// goes to the game as right-stick input.
//
// Zoom compensation: the FOV the game draws with against the one its camera has before the zoom.
#include "creation.hpp"

#include "creation_look.hpp"
#include "engine.hpp"
#include "fov.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace gyro4all::creation {
namespace {

// Where the exe keeps things (addresses of globals).
struct Globals {
    uintptr_t player_vtable = 0, first_vtable = 0, third_vtable = 0, furniture_vtable = 0;
    uintptr_t player = 0;       // PlayerCharacter*
    uintptr_t camera = 0;       // PlayerCamera*
    uintptr_t menus = 0;        // the interface*
    uintptr_t controls = 0;     // PlayerControls*
    uintptr_t enabled = 0;      // the enabled controls*
    uintptr_t pipboy = 0;       // PipboyManager*
    uintptr_t film = 0;         // the film player*
    uintptr_t held = 0;         // byte: the interface holds the controls
    uintptr_t up = 0, down = 0, seated_down = 0;  // floats, degrees (looking down is negative in the first)
    uintptr_t side = 0;         // float, radians
    uintptr_t side_other = 0;   // the object that replaces it*
    uintptr_t scene = 0;        // the world's scene*; 0 = no zoom compensation
    // A mounted gun's sums: their classes, and the settings with how far they go. 0 = no gyro there.
    uintptr_t gun_yaw_vtable = 0, gun_pitch_vtable = 0, gun_yaw_most = 0, gun_pitch_most = 0;
};

// The one place where the code matches, 0 (logged) if there is none or more than one.
uintptr_t find(const std::vector<mem::Range>& code, const Code& c) {
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(c.pattern, bytes, mask);
    const std::vector<uintptr_t> hits = mem::find_pattern(code, bytes.data(), mask.data(), bytes.size());
    if (hits.size() == 1) return hits[0];
    log("creation: the code for the %s: %zu matches", c.what, hits.size());
    return 0;
}

// The address an instruction names by its distance from the end of the operand.
uintptr_t relative(uintptr_t at, int operand) {
    int32_t distance = 0;
    return at && mem::rd(at + operand, distance) ? at + operand + sizeof distance + distance : 0;
}

// The function called at `call`, if it starts with this code; else 0 (logged).
uintptr_t called(uintptr_t at, int call, const char* pattern, const char* what) {
    if (!at) return 0;
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(pattern, bytes, mask);
    std::vector<uint8_t> code(bytes.size());
    const uintptr_t function = relative(at, call + 1);
    bool same = function && mem::guarded_copy(code.data(), function, code.size());
    for (size_t i = 0; same && i < code.size(); ++i) same = (code[i] & mask[i]) == (bytes[i] & mask[i]);
    if (same) return function;
    log("creation: the function for the %s has other code", what);
    return 0;
}

std::optional<Globals> locate() {
    const std::vector<mem::Range> code = mem::code_sections(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    const rtti::Image image = rtti::exe_image();
    Globals g;
    bool ok = true;
    const auto need = [&ok](uintptr_t value) {
        ok = ok && value;
        return value;
    };
    // Every one is looked up, so the log shows all that a new build lacks.
    g.player_vtable = need(rtti::primary_vtable(image, ".?AVPlayerCharacter@@"));
    g.first_vtable = need(rtti::primary_vtable(image, ".?AVFirstPersonState@@"));
    g.third_vtable = need(rtti::primary_vtable(image, ".?AVThirdPersonState@@"));
    g.furniture_vtable = need(rtti::primary_vtable(image, ".?AVFurnitureCameraState@@"));
    if (!ok) log("creation: the player's or a camera's class not found");

    g.menus = need(relative(find(code, kMenus), kMenus.operand));
    const uintptr_t gates = need(find(code, kGates));
    g.player = need(relative(gates, kGates.operand));
    g.camera = need(relative(gates, kGatesCamera));
    g.film = need(relative(gates, kGatesFilm));
    g.pipboy = need(relative(gates, kGatesPipboy));
    need(called(gates, kCallNoControl, kNoControlCode, "first control flag"));
    need(called(gates, kCallScripted, kScriptedCode, "second control flag"));
    need(called(gates, kCallCameraState, kCameraStateCode, "camera's state"));
    need(called(need(called(gates, kCallProcess, kProcessCode, "AI process")), kCallProcessFlag, kProcessFlagCode, "AI process's flag"));
    g.held = need(relative(called(gates, kCallHeld, kHeldCode, "interface's flag"), 3));

    const uintptr_t yaw = need(find(code, kYaw));
    if (g.player_vtable && mem::rdp(g.player_vtable + kHeadingSlot, 1) != yaw) {
        log("creation: the player's heading function is another one");
        ok = false;
    }
    need(called(yaw, kCallYaw, kYawCode, "yaw"));
    need(find(code, kPitch));
    const uintptr_t limits = need(find(code, kPitchLimits));
    g.down = need(relative(limits, kPitchLimits.operand));
    g.up = need(relative(limits, kPitchLimitsUp));

    g.controls = need(relative(find(code, kThirdLook), kThirdLook.operand));
    need(find(code, kOrbit));
    const uintptr_t head = need(find(code, kHeadGates));
    g.enabled = need(relative(head, kHeadGates.operand));
    need(called(head, kCallHeadOnly, kHeadOnlyCode, "head-only flag"));
    need(find(code, kHead));
    const uintptr_t side = need(find(code, kHeadSide));
    g.side = need(relative(side, kHeadSide.operand));
    g.side_other = need(relative(side, kHeadSideOther));
    g.seated_down = need(relative(find(code, kSeatedDown), kSeatedDown.operand));
    for (const Code* c : {&kKnock, &kSeat, &kEnabled, &kCell}) need(find(code, *c));
    if (!ok) return std::nullopt;

    const uintptr_t fov = find(code, kFov), base = find(code, kBaseFov);
    if (fov && base && relative(fov, kFov.operand) == g.camera && relative(fov, kFovCall + 1) == base) g.scene = relative(fov, kFovScene);
    const uintptr_t gun_yaw = relative(find(code, kGunYaw), kGunYaw.operand), gun_pitch = relative(find(code, kGunPitch), kGunPitch.operand);
    g.gun_yaw_vtable = rtti::primary_vtable(image, kGunYawClass);
    g.gun_pitch_vtable = rtti::primary_vtable(image, kGunPitchClass);
    bool gun = gun_yaw && gun_pitch && g.gun_yaw_vtable && g.gun_pitch_vtable;
    for (const Code* c : {&kAnimation, &kChannels, &kVariables, &kVariable}) gun = find(code, *c) && gun;
    if (gun) {
        g.gun_yaw_most = gun_yaw;
        g.gun_pitch_most = gun_pitch;
    } else {
        log("creation: no gyro at mounted guns");
    }
    log("creation: player at %s, camera %s, controls %s, interface %s, FOV %s", mem::module_offset(g.player).c_str(),
        mem::module_offset(g.camera).c_str(), mem::module_offset(g.controls).c_str(), mem::module_offset(g.menus).c_str(),
        g.scene ? mem::module_offset(g.scene).c_str() : "not found (no zoom compensation)");
    return g;
}

class CreationEngine final : public Engine {
public:
    const char* name() const override { return "Creation"; }

    bool detect(const std::wstring& exe_path) const override { return is_game_exe(exe_path) || is_launcher(exe_path); }
    bool is_launcher(const std::wstring& exe_path) const override { return is_launcher_exe(exe_path); }

    void configure() override { zoom_reference_ = fov::reference_setting(); }
    void settings_changed() override { zoom_reference_ = fov::reference_setting(); }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    EngineFrame read_frame() override {
        if (!tried_) {
            tried_ = true;
            globals_ = locate();
            if (!globals_) log("creation: another build of the game: gyro as right stick");
        }
        EngineFrame f;
        view_ = {};
        if (!globals_) {
            f.in_game = true;
            f.view_id = 1;
            f.no_camera = true;
            f.target = "no camera (gyro as right stick)";
            return f;
        }
        const uintptr_t player = mem::rdp(globals_->player), cell = player ? mem::rdp(player + field::kCell) : 0;
        uint8_t attached = 0;
        if (!player || mem::rdp(player) != globals_->player_vtable || !cell || !mem::rd(cell + field::kCellState, attached) ||
            attached != field::kCellAttached) {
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
        const char* why = no_look(player);
        if (!why) why = find_view(player);
        if (why) {
            view_ = {};
            f.target = why;
            return f;
        }
        f.view_id = 1;
        f.target = view_.name;
        f.zoom_fov = zoom_fov();
        return f;
    }

    void limit_turn(double& pitch, double& yaw) override {
        if (const auto look = read_look()) trim(*look, pitch, yaw, view_.limits);
    }

    // Degrees, the gyro's senses: pitch up, yaw right.
    bool apply(double pitch, double yaw) override {
        const auto look = read_look();
        return look && write_look(*look, turned(*look, pitch, yaw, view_.limits));
    }

    Recenter recenter_support(std::string& detail) override {
        detail = "Default: the player's pitch, level at 0";
        return view_.mode != Mode::None ? Recenter::Yes : Recenter::NotYet;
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
        yaw = look->yaw / kRadian;
        camera = view_.yaw;  // another field to turn: another camera
        return true;
    }

    std::string status_scene() const override {
        if (!globals_) return "view=default (Creation: no camera, gyro as right stick)";
        const auto look = read_look();
        if (!look) return "view=none (Creation: no player view)";
        return std::format("view=default ({}) pitch={:.1f} yaw={:.1f} fov={:.1f} (unzoomed {:.1f})", view_.name,
                           -look->pitch / kRadian, look->yaw / kRadian, fov_, unzoomed_);
    }

private:
    // What the gyro turns this frame.
    struct View {
        Mode mode = Mode::None;
        const char* name = "";
        uintptr_t pitch = 0, yaw = 0;  // addresses of the angles
        Limits limits;
        // The angles, radians, are unit * value + middle.
        double pitch_unit = 1, yaw_unit = 1, pitch_middle = 0;
    };

    struct Gun {
        uintptr_t pitch = 0, yaw = 0;  // addresses of the sums
    };

    bool in_menu() const {
        const uintptr_t menus = mem::rdp(globals_->menus), pipboy = mem::rdp(globals_->pipboy);
        uint32_t open = 0, animation = 0;
        uint16_t moving = 0;
        // No interface yet, or unreadable: not in play either.
        if (!menus || !mem::rd(menus + field::kMenuCount, open) || open) return true;
        return !pipboy || !mem::rd(pipboy + field::kPipboyMoving, moving) || !mem::rd(pipboy + field::kPipboyAnimation, animation) ||
               moving || animation;
    }

    // Why the game wouldn't take the look now, whatever the camera; nullptr when it would.
    const char* no_look(uintptr_t player) const {
        const uintptr_t controls = mem::rdp(globals_->controls), enabled = mem::rdp(globals_->enabled);
        uint32_t state = 0, state2 = 0, forced = 0, allowed = 0;
        uint16_t flags = 0;
        uint8_t zoom = 0, block = 0, held = 0;
        if (!controls || !enabled || !mem::rd(player + field::kState, state) || !mem::rd(player + field::kState2, state2) ||
            !mem::rd(player + field::kFlags, flags) || !mem::rd(controls + field::kZoomHeld, zoom) ||
            !mem::rd(controls + field::kBlocked, block) || !mem::rd(globals_->held, held) ||
            !mem::rd(enabled + field::kForced, forced) || !mem::rd(enabled + field::kEnabled, allowed))
            return "player not readable";
        if (state & field::kLife) return "player down";
        if (const uint32_t knocked = state & field::kKnocked; knocked && knocked != field::kKnockedCanTurn) return "player knocked down";
        if ((flags & field::kNoControl) || (state2 & field::kLocked) || held || blocked(block, state2)) return "controls held by the game";
        if (!((forced | allowed) & field::kLooking)) return "look disabled";
        if (zoom) return "the stick moves the camera's distance";
        const uintptr_t process = mem::rdp(player + field::kProcess), data = process ? mem::rdp(process + field::kProcessData) : 0;
        uint8_t busy = 0;
        if (data && mem::rd(data + field::kProcessFlag, busy) && busy) return "player held by an animation";
        const uintptr_t player_of_films = mem::rdp(globals_->film), film = player_of_films ? mem::rdp(player_of_films + field::kFilm) : 0;
        uint32_t playing = 0;
        return film && mem::rd(film + field::kFilmPlaying, playing) && playing ? "film" : nullptr;
    }

    // The mounted gun's sums while its animation follows them (the game sets them to 0 the rest of the time).
    std::optional<Gun> mounted_gun(uintptr_t player) const {
        if (!globals_->gun_yaw_most) return std::nullopt;
        const uintptr_t process = mem::rdp(player + field::kProcess), data = process ? mem::rdp(process + field::kProcessData) : 0,
                        animation = data ? mem::rdp(data + field::kAnimation) : 0, variables = data ? mem::rdp(data + field::kVariables) : 0,
                        list = variables ? mem::rdp(variables + field::kVariableList) : 0,
                        variable = list ? mem::rdp(list + field::kGunVariable, alignof(uint32_t)) : 0;
        uint32_t on = 0, count = 0;
        if (!animation || !variable || !mem::rd(variable, on) || !on || !mem::rd(animation + field::kChannelCount, count) || count > 256)
            return std::nullopt;
        const uintptr_t channels = mem::rdp(animation + field::kChannels);
        Gun gun;
        for (uint32_t i = 0; channels && i < count && !(gun.pitch && gun.yaw); ++i) {
            const uintptr_t channel = mem::rdp(channels + i * sizeof(void*)), vtable = channel ? mem::rdp(channel) : 0;
            if (!vtable || (vtable != globals_->gun_yaw_vtable && vtable != globals_->gun_pitch_vtable) ||
                mem::rdp(channel + field::kGunActor) != player)
                continue;
            (vtable == globals_->gun_yaw_vtable ? gun.yaw : gun.pitch) = channel + field::kGunSum;
        }
        return gun.pitch && gun.yaw ? std::optional(gun) : std::nullopt;
    }

    // Fills view_; the reason when the camera has no look to turn.
    const char* find_view(uintptr_t player) {
        const uintptr_t camera = mem::rdp(globals_->camera), state = camera ? mem::rdp(camera + field::kCameraState) : 0;
        uint32_t state2 = 0;
        uint16_t flags = 0;
        Scene s;
        if (!state || !mem::rd(state + field::kStateId, s.camera) || s.camera >= kCameraCount ||
            mem::rdp(camera + field::kCameraStates + s.camera * sizeof(void*)) != state ||
            !mem::rd(player + field::kState2, state2) || !mem::rd(player + field::kFlags, flags))
            return "camera not readable";
        s.seat = state2 >> field::kSeatShift & 3;
        s.head_only = (flags & field::kHeadOnly) != 0;
        const uintptr_t vtable = mem::rdp(state);
        uint8_t levelling = 0, orbiting = 0, scripted = 0;
        if (s.camera == kFirstPerson) {
            if (vtable != globals_->first_vtable || !mem::rd(state + field::kLevelling, levelling)) return "camera not readable";
        } else if (s.camera == kThirdPerson || s.camera == kFurniture) {
            if (vtable != (s.camera == kThirdPerson ? globals_->third_vtable : globals_->furniture_vtable) ||
                !mem::rd(state + field::kOrbiting, orbiting) || !mem::rd(state + field::kOrbitScripted, scripted))
                return "camera not readable";
        }
        s.levelling = levelling != 0;
        const std::optional<Gun> gun = s.levelling ? mounted_gun(player) : std::nullopt;
        s.gun = gun.has_value();
        s.free_look = orbiting != 0;
        s.scripted = scripted != 0;
        const Choice choice = choose(s);
        if (choice.mode == Mode::None) return choice.name;
        view_.mode = choice.mode;
        view_.name = choice.name;
        view_.limits = {.up = degrees(globals_->up, 80), .down = degrees(globals_->down, 80)};
        if (seated_limit(choice.mode, s.seat)) view_.limits.down = degrees(globals_->seated_down, 40);
        view_.pitch = player + field::kPitch;
        view_.yaw = player + field::kYaw;
        if (choice.mode == Mode::Orbit) {
            view_.yaw = state + field::kOrbitYaw;
            view_.limits.from = -std::numbers::pi;
        }
        if (choice.mode == Mode::Head) {
            view_.pitch = state + field::kHeadPitch;
            view_.yaw = state + field::kHeadYaw;
            view_.limits.side = side_limit();
        }
        if (choice.mode == Mode::Gun) {
            view_.pitch = gun->pitch;
            view_.yaw = gun->yaw;
            view_.pitch_unit = kGunRange.pitch;
            view_.yaw_unit = kGunRange.yaw;
            view_.pitch_middle = kGunRange.middle;
            view_.limits = gun_limits(most(globals_->gun_yaw_most), most(globals_->gun_pitch_most));
        }
        return nullptr;
    }

    // How far a mounted gun's sum goes to each side.
    static double most(uintptr_t setting) {
        float value = 0;
        return mem::rd(setting, value) && value > 0 && value <= 1 ? value : 0.5;
    }

    // A limit's size in radians, from a setting in degrees; the game's default when it makes no sense.
    static double degrees(uintptr_t setting, double fallback) {
        float value = 0;
        const bool ok = mem::rd(setting, value) && std::isfinite(value) && std::abs(value) <= 90;
        return (ok ? std::abs(double(value)) : fallback) * kRadian;
    }

    double side_limit() const {
        float value = 0;
        const uintptr_t other = mem::rdp(globals_->side_other);
        if (other && mem::rd(other + field::kSideLimit, value) && value > 0 && value <= 4) return value;
        return mem::rd(globals_->side, value) && value > 0 && value <= 4 ? value : 90 * kRadian;
    }

    std::optional<Look> read_look() const {
        float pitch = 0, yaw = 0;
        if (view_.mode == Mode::None || !mem::rd(view_.pitch, pitch) || !mem::rd(view_.yaw, yaw) || !std::isfinite(pitch) ||
            !std::isfinite(yaw))
            return std::nullopt;
        return Look{pitch * view_.pitch_unit + view_.pitch_middle, yaw * view_.yaw_unit};
    }

    // Writes only what changed.
    bool write_look(const Look& before, const Look& after) const {
        const auto write = [](uintptr_t field, double was, double is, double unit, double middle) {
            const float value = float((is - middle) / unit);
            return was == is || mem::guarded_store(field, &value, sizeof value);
        };
        const bool pitch = write(view_.pitch, before.pitch, after.pitch, view_.pitch_unit, view_.pitch_middle);
        return write(view_.yaw, before.yaw, after.yaw, view_.yaw_unit, 0) && pitch;
    }

    std::optional<ZoomFov> zoom_fov() {
        const uintptr_t scene = globals_->scene ? mem::rdp(globals_->scene) : 0, camera = mem::rdp(globals_->camera);
        float now = 0, unzoomed = 0;
        if (!scene || !camera || !mem::rd(scene + field::kFov, now) || !mem::rd(camera + field::kBaseFov, unzoomed)) return std::nullopt;
        fov_ = now;
        unzoomed_ = zoom_reference_ > 0 ? zoom_reference_ : unzoomed;
        const ZoomFov z{fov::vertical_from_horizontal(fov_, kFovAspect), fov::vertical_from_horizontal(unzoomed_, kFovAspect)};
        if (!fov::is_valid(z.current_vertical) || !fov::is_valid(z.reference_vertical)) return std::nullopt;
        return z;
    }

    bool tried_ = false;
    std::optional<Globals> globals_;
    View view_;  // while the gyro may turn it, else empty
    double fov_ = 0, unzoomed_ = 0, zoom_reference_ = 0;  // degrees, horizontal at 16:9
};

}  // namespace

Engine& engine() {
    static CreationEngine e;
    return e;
}

}  // namespace gyro4all::creation
