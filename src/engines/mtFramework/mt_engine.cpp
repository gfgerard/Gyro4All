// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Capcom's MT Framework, 32-bit: Resident Evil 5 (Steam, re5dx9.exe; MODLOG 2026-11-24). Resident Evil 6 is
// re6_engine.cpp. Classes are checked through MT Framework's own reflection (mt_dti.hpp), not C++ RTTI.
//
// RE5 turns the player with the camera: the yaw is the player's uCoord rotation, a yaw-only quaternion at +0x40
// (x, y, z, w); every other yaw (the Euler copy at +0x13b0, the camera's positions) is rebuilt from it each frame. The
// player is the one of the sPlayer singleton's two (+0x24 Chris, +0x28 Sheva) the pad controls: +0x2db1 is its pad index
// (0xff for the AI partner, which also has +0x2da8 set). In split screen both have one (keyboard and mouse pad 0, the
// controller pad 1): the gyro's is the one whose sBioPad pad is XInput (type byte +7 = 3) and reads (+0x10) the XInput
// slot Gyro4All shows the gyro's controller in (two controllers: both pads are XInput), else the first on an XInput
// pad, else the first with a pad. sBioMain+0x210 looked like the player's slot but is any unit's: after a cutscene it held Chris for a
// frame, then a uBioShadow.
//
// The gyro turns the view only while aiming, in the cases below. In free look a player found that fast turns broke
// some of the game's mechanics, so there the gyro rests (no gameplay view), as in cutscenes, QTEs and while no
// player is found. Free look's own camera (its pitch a blend of camera poses) is described in MODLOG.
//
// The camera is the player's over-the-shoulder one: the player's uCameraCtrl (+0x1040, its +0x140 back to the player)
// runs the camera at +0x1b0, a uCameraQFPS. Its +0x1d0 is no angle but a blend in -1..1 between three camera poses
// (low, middle, high); +0x1b1 is 1 while aiming. The pitch is the player's aim, and the view's pitch is linear in it:
// - aiming (L2 held, +0x1b1 is 1): the camera sets the blend to -Chris+0x2dc8 every frame (re5dx9.exe+0x4455cd, the pad
//   branch), and +0x2dc8 is copied from the player's uPlIntel (+0x2d64) +0x6d8 (re5dx9.exe+0x7607a9), the aim's
//   pitch, which the stick integrates and clamps to +-sParameter+0x29c (0.997). Write tests: +0x2dc8 is undone within
//   a frame, uPlIntel+0x6d8 is kept (-0.8 looked up 41 degrees, +0.8 down 44). The yaw stays the quaternion. The gun
//   (its laser sight, uLaserSight+0x310 a unit vector) doesn't follow the camera: it is linear in the aim, about 61.5
//   degrees per unit up and 73.5 down (stepped write test, r 0.999; the scope's line agrees), while the poses give 66
//   per unit in the middle and 32 near the ends. The gyro turns the gun 1:1 (the crosshair), so the aim's pitch is
//   that line, not the poses (with the poses the gun moved up to twice the gyro's turn: users found aiming too fast).
// - through a scope (sniper rifles): the uCameraCtrl runs a uCameraCallback whose +0x1b8 is a uCameraWep (it holds no
//   poses) or, through other scopes (zoom down to 5.3 degrees), the player itself. The pitch is still the aim, uPlIntel+0x6d8, linear in it: the view's pitch is -2.3 - 66.4 * aim degrees
//   (fit over -0.997..0.997, 62.5 up to -71.1 down, 1.6 degrees rms with the frame's lag and the scope's sway). The yaw
//   stays the quaternion.
// - on a mounted machine gun (the truck's turret; the right stick aims it, L2 does nothing): the uCameraCallback's
//   +0x1b8 is a uCameraVehicle, whose +0x1b0 is the gun (uWp2d). Chris is attached to the gun, so the yaw is the
//   gun's own yaw-only quaternion (+0x40, relative to the truck: 180 degrees when getting on, the stick stops it at
//   180 +-80); writing Chris's quaternion turned him off the gun. The stick continues from a written yaw. The pitch is
//   the aim again (+-0.997), not linear: 30 degrees per unit up and 14.6 down from -0.3 at aim 0 (write tests: -0.6
//   looked up 18 degrees, 0.9 down 13.4). player+0x1024 follows the gun's yaw in radians but is rebuilt each frame
//   (writes undone). After the scene's short cut the callback runs the player again (like a scope) with the
//   uCameraVehicle at its +0x1cc: still the gun while player+0x18 is that gun.
// - on a ground machine gun (grabbed with L2): the camera stays the uCameraQFPS, aiming (the pitch the aim, as on
//   foot), and player+0x18 is the gun (uWp2f; nothing on foot). Its yaw is again its own quaternion (r 0.998 with the
//   view; Chris's doesn't move), stopped at its rest yaw +-100 (+0x13e4, radians: 35 degrees there, -65..135 seen).
// A uCameraCallback with any other sub-camera (cutscenes): the gyro rests.
// An event turns the gyro off (no gameplay view): the player's current action (+0x10f8) is its own outside them, a
// cPlAction_pl_act_<name> (walk, wait, weapon_ready_begin/loop/end, weapon_fire...), also through scopes and on the
// guns, but the event's during a cutscene or a QTE: an enemy's grab (cEm10ActNeckHang_PL, the camera a
// uCameraCallback for its 2 s), the truck scene's cuts and button prompts (uOmJeep::cActPlActEv00, cActPlActBtn,
// cActPlActResult, cActPlDmgFire when hit on the gun), aS109::cActEvPlBikeAppear. Those cuts run a uCameraCallback
// with the player as its sub-camera, like a scope, or with the mounted gun's uCameraVehicle still at +0x1cc.
// The rendered vertical FOV (uCameraCtrl+0x24: about 43 degrees in free look, 33 to 36 aiming, 26.2 and 10.6 at the
// scope's zoom levels, 35 on the mounted gun) feeds zoom compensation.
//
// The singletons' addresses and every offset are this build's (PE timestamp 2023-02-13); each step is checked through
// the class names (sPlayer, uPlayer, uCameraCtrl, uCameraQFPS, uCameraCallback, uCameraWep, uCameraVehicle, uCoord,
// uPlIntel, sParameter, sPad), so another build only finds no player or no aim: the gyro then rests.
#include "mt.hpp"
#include "mt_dti.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "xinput.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

namespace gyro4all::mt {

namespace {

constexpr uintptr_t kPlayersRva = 0xdb27dc;  // re5dx9.exe: the sPlayer singleton's pointer
constexpr uintptr_t kPlayerSlots[] = {0x24, 0x28};  // sPlayer: Chris and Sheva
constexpr uintptr_t kPadIndex = 0x2db1;     // uPlayer: its pad (0xff: the AI partner)
constexpr uintptr_t kPadsRva = 0xe49c40;     // re5dx9.exe: the sBioPad singleton's pointer (the game's pads)
constexpr uintptr_t kPadFirst = 0x34;        // sBioPad: the first pad
constexpr uintptr_t kPadStride = 0x2c0;      // sBioPad: one pad
constexpr uintptr_t kPadType = 7;            // pad: its device type
constexpr uint8_t kPadXInput = 3;            // pad type: an XInput controller
constexpr uintptr_t kPadSlot = 0x10;         // XInput pad: the XInput slot it reads (user index)
constexpr uint8_t kPadCount = 4;
constexpr uintptr_t kQuat = 0x40;            // uCoord: rotation quaternion (x, y, z, w)
constexpr uintptr_t kCameraCtrl = 0x1040;    // uPlayer: its uCameraCtrl
constexpr uintptr_t kCtrlOwner = 0x140;      // uCameraCtrl: its character
constexpr uintptr_t kCtrlCamera = 0x1b0;     // uCameraCtrl: the camera it runs
constexpr uintptr_t kPoseSet = 0x1b1;        // uCameraQFPS: 1 while aiming (the aiming poses)
constexpr uintptr_t kIntel = 0x2d64;         // uPlayer: its uPlIntel (the player's input)
constexpr uintptr_t kIntelAim = 0x6d8;       // uPlIntel: the aim's pitch, the aiming camera's blend negated
constexpr uintptr_t kParameterRva = 0xdb27b4;  // re5dx9.exe: the sParameter singleton's pointer (game tuning)
constexpr uintptr_t kAimLimit = 0x29c;       // sParameter: the aim's pitch limit (0.997)
constexpr uintptr_t kFov = 0x24;             // uCameraCtrl: the rendered vertical FOV, degrees
constexpr uintptr_t kSubCamera = 0x1b8;      // uCameraCallback: the camera it runs (a uCameraWep through a scope)
constexpr double kAimGunUp = 61.5;           // aiming: the gun's pitch per unit of the blend (aim negated) up, degrees
constexpr double kAimGunDown = 73.5;         // and down (the laser sight; the camera's poses follow it less)
constexpr double kScopePitchAtZero = -2.3;   // the scope view's pitch at aim 0, degrees
constexpr double kScopeDegrees = 66.4;       // the scope view's pitch per unit of the blend (the aim negated)
constexpr uintptr_t kOtherCamera = 0x1cc;    // uCameraCallback: a uCameraVehicle while it runs the player on a gun
constexpr uintptr_t kVehicleGun = 0x1b0;     // uCameraVehicle: the mounted gun it follows (a uCoord, e.g. uWp2d)
constexpr uintptr_t kAttachedTo = 0x18;      // uPlayer: what it is attached to (the mounted gun while on it)
constexpr uintptr_t kAction = 0x10f8;        // uPlayer: its current action (cPlAction_pl_act_<name>, or an event's)
constexpr double kGunCentre = 180;           // the gun's quaternion yaw when getting on, degrees (+ = left)
constexpr double kGunYawLimit = 80;          // the stick stops the gun at kGunCentre +- this, degrees
constexpr uintptr_t kGroundGunRest = 0x13e4;  // uWp2f (ground gun): its rest yaw, radians (the middle of its range)
constexpr double kGroundGunYawLimit = 100;   // the stick stops a ground gun at its rest yaw +- this, degrees
constexpr double kGunPitchAtZero = -0.3;     // the mounted gun's view pitch at aim 0, degrees
constexpr double kGunUp = 30.0;              // its pitch per unit of the blend (the aim negated) above that
constexpr double kGunDown = 14.6;            // and below
constexpr double kPi = 3.14159265358979323846;

// What the player aims with: nothing (free look, cutscenes, no uPlIntel: the gyro rests), over the shoulder, through a
// scope, or a mounted gun.
enum class Mode { None, Aim, Scope, Gun };

// The view's pitch this frame: a line in the aim (the gun's, the scope's or the mounted gun's), the aim negated (the
// blend the camera takes), and where the game keeps the aim.
struct Pitch {
    double at_zero = 0, up = 0, down = 0;  // the line's pitch at blend 0, and per unit above and below it
    double blend = 0;     // -limit..limit
    uintptr_t store = 0;  // the aim (the blend negated)
    double limit = 1;

    // The view's pitch (degrees, + up) at a blend.
    double at(double b) const { return at_zero + (b >= 0 ? up : down) * b; }

    // The blend whose view pitch is `pitch`, within -limit..limit.
    double solve(double pitch) const {
        return std::clamp((pitch - at_zero) / (pitch >= at_zero ? up : down), -limit, limit);
    }
};

class MtEngine final : public Engine {
public:
    const char* name() const override { return "MTFramework"; }

    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        const std::wstring file = exe_path.substr(slash == std::wstring::npos ? 0 : slash + 1);
        return _wcsicmp(file.c_str(), L"re5dx9.exe") == 0;
    }

    void configure() override { load_zoom_reference(); }
    void settings_changed() override { load_zoom_reference(); }
    // The one gameplay view: aiming (L2, a scope, a mounted or ground gun). Everything else has none (the module's
    // header comment).
    std::vector<ViewInfo> views() const override { return {{1, "Aim only", 0, true}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        f.in_game = true;
        player_ = find_player();
        camera_ = 0;
        mode_ = Mode::None;
        yaw_gun_ = 0;
        if (!player_) {
            f.target = "no player (gyro off)";  // loading, menus, another build
            return f;
        }
        camera_ = find_camera();
        mode_ = find_mode();
        find_yaw_gun();
        f.target = player_class_ + (camera_ ? " " + camera_class_ : std::string());
        if (in_event()) {
            f.target += " (in an event: gyro off)";
            return f;
        }
        if (auto z = zoom_fov()) f.zoom_fov = *z;  // also out of the aim: it learns the unzoomed FOV there
        if (mode_ == Mode::None) {
            f.target += " (not aiming: gyro off)";
            return f;
        }
        f.view_id = 1;
        return f;
    }

    void limit_turn(double& pitch, double& yaw) override {
        // A mounted gun stops at its centre +- its limit (the game doesn't clamp a written yaw).
        float q[4] = {};
        if (yaw != 0 && yaw_gun_ && read_yaw(q)) {
            const double from_centre = std::remainder(quat_yaw(q) - gun_centre_, 360.0);  // + = left
            yaw = from_centre - std::clamp(from_centre - yaw, -gun_limit_, gun_limit_);
        }
        // The blend stops at -limit and +limit: the view's pitch limits.
        Pitch p;
        if (pitch == 0 || !read_pitch(p)) return;
        const double now = p.at(p.blend);
        pitch = std::clamp(now + pitch, p.at(-p.limit), p.at(p.limit)) - now;
    }

    bool apply(double pitch, double yaw) override {
        bool written = false;
        float q[4] = {};
        if (yaw != 0 && read_yaw(q)) {
            // q' = rotation about the vertical by the turn, then q. A positive quaternion angle turns the player (and
            // the mounted gun) left (verified in game), so the gyro's yaw right is a negative angle.
            const double half = -yaw * kPi / 360.0;
            const float s = float(std::sin(half)), c = float(std::cos(half));
            const float out[4] = {c * q[0] + s * q[2], c * q[1] + s * q[3], c * q[2] - s * q[0], c * q[3] - s * q[1]};
            written = mem::guarded_store(yaw_owner() + kQuat, out, sizeof(out));
        }
        Pitch p;
        if (pitch != 0 && read_pitch(p)) {
            const float next = -float(p.solve(p.at(p.blend) + pitch));
            written = mem::guarded_store(p.store, &next, sizeof(next)) || written;
        }
        return written;
    }

    // No view_angles: the core's stick fallback stays off. The gyro only aims (free look, events and menus have no
    // gameplay view), and the moves that undo written turns (a melee camera) are no aim: there the fallback's right
    // stick turned the camera instead of resting the gyro.

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (!player_) return "view=none (no player: gyro off)";
        const char* what = mode_ == Mode::None    ? " (not aiming: gyro off)"
                           : mode_ == Mode::Gun   ? ", on a mounted gun (its yaw and the pitch written)"
                           : yaw_gun_             ? ", on a ground gun (its yaw written, the pitch as on foot)"
                           : mode_ == Mode::Scope ? ", through a scope (yaw and pitch written)"
                                                  : ", aiming (yaw and pitch written)";
        return std::string(mode_ == Mode::None ? "view=none" : "view=aim") + " player " + player_class_ +
               (camera_ ? " camera " + camera_class_ : std::string()) + what;
    }

private:
    // The player is in an event (a cutscene, a QTE, an enemy's grab): its current action (+0x10f8) is then not one of
    // its own (cPlAction_pl_act_<name>) but the event's (module header comment).
    bool in_event() {
        const uintptr_t dti = dti_of(mem::rdp(player_ + kAction));
        if (dti != checked_action_) {
            checked_action_ = dti;
            const std::string name = dti_name(dti);
            const bool event = name.rfind("cPlAction_", 0) != 0;
            weapon_action_ = name.rfind("cPlAction_pl_act_weapon", 0) == 0;
            if (event != event_)
                log(event ? "mt: the player's action is %s, not its own: an event (a cutscene, a QTE or a grab), "
                            "the gyro off"
                          : "mt: the player's action is %s, its own again",
                    name.empty() ? "none" : name.c_str());
            event_ = event;
        }
        return event_;
    }

    // What the yaw turns: the mounted gun Chris is on, else the player.
    uintptr_t yaw_owner() const { return yaw_gun_ ? yaw_gun_ : player_; }

    // The gun whose yaw the gyro turns, with its centre and limit: the truck's (Mode::Gun), or a ground gun the player
    // holds (attached at +0x18 to a uWp2f: the camera stays the uCameraQFPS, aiming, the pitch the aim as on foot).
    void find_yaw_gun() {
        yaw_gun_ = 0;
        if (mode_ == Mode::Gun) {
            yaw_gun_ = gun_;
            gun_centre_ = kGunCentre;
            gun_limit_ = kGunYawLimit;
            return;
        }
        const uintptr_t attached = mem::rdp(player_ + kAttachedTo);
        if (attached != checked_attached_) {
            checked_attached_ = attached;
            std::string cls;
            ground_gun_ = attached && is_a(attached, "uWp2f", cls);
            float rest = 0;
            ground_centre_ = ground_gun_ && mem::rd(attached + kGroundGunRest, rest) && std::isfinite(rest)
                                 ? rest * 180.0 / kPi
                                 : 0;
            if (ground_gun_)
                log("mt: the player holds a ground gun, %s (%s): its yaw written, %.0f +-%.0f degrees",
                    mem::module_offset(attached).c_str(), cls.c_str(), ground_centre_, kGroundGunYawLimit);
        }
        if (!ground_gun_) return;
        yaw_gun_ = attached;
        gun_centre_ = ground_centre_;
        gun_limit_ = kGroundGunYawLimit;
    }

    // The yaw owner's rotation, a unit quaternion.
    bool read_yaw(float (&q)[4]) const {
        const uintptr_t owner = yaw_owner();
        return owner && mem::guarded_copy(q, owner + kQuat, sizeof(q)) &&
               std::abs(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] - 1.0f) <= 0.01f;
    }

    // A yaw-only quaternion's angle, degrees (+ = left).
    static double quat_yaw(const float (&q)[4]) { return 2 * std::atan2(q[1], q[3]) * 180.0 / kPi; }

    uintptr_t find_player() {
        if (!slot_) {
            const uintptr_t exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            slot_ = exe + kPlayersRva;
            param_slot_ = exe + kParameterRva;
            pads_slot_ = exe + kPadsRva;
        }
        const uintptr_t players = mem::rdp(slot_);
        if (players != checked_players_) {  // checked again when the singleton changes (none before it exists)
            checked_players_ = players;
            std::string cls;
            players_ok_ = players && is_a(players, "sPlayer", cls);
            log("mt: sPlayer at exe+0x%x %s (%s)", unsigned(kPlayersRva), players_ok_ ? "found" : "NOT found",
                cls.empty() ? "no MT class" : cls.c_str());
        }
        if (!players_ok_) return 0;
        // In split screen both have a pad: the gyro's player is the one whose pad reads the XInput slot Gyro4All shows
        // the gyro's controller in, else the first on any XInput pad, else the first with a pad.
        uint32_t shown = 0;
        const bool has_shown = xinput::shown_slot(shown);
        uintptr_t player = 0, on_xinput = 0, any = 0;
        for (const uintptr_t slot : kPlayerSlots) {
            const uintptr_t unit = mem::rdp(players + slot);
            uint8_t pad = 0xff;
            if (!unit || !mem::rd(unit + kPadIndex, pad) || pad == 0xff) continue;
            if (!any) any = unit;
            uint32_t xinput_slot = 0;
            if (!xinput_pad(pad, xinput_slot)) continue;
            if (!on_xinput) on_xinput = unit;
            if (has_shown && xinput_slot == shown) {
                player = unit;
                break;
            }
        }
        if (!player) player = on_xinput ? on_xinput : any;
        if (!player) return 0;
        if (player != checked_player_) {
            checked_player_ = player;
            std::string cls;
            checked_ok_ = is_a(player, "uPlayer", cls);
            player_class_ = cls;
            log("mt: player unit %s (%s)%s", mem::module_offset(player).c_str(), cls.c_str(),
                checked_ok_ ? "" : ": not a uPlayer, ignored");
        }
        return checked_ok_ ? player : 0;
    }

    // The game's pad `index` is an XInput controller (sBioPad: pads at +0x34 + index * 0x2c0, type byte +7 = 3); `slot`
    // gets the XInput slot it reads (+0x10).
    bool xinput_pad(uint8_t index, uint32_t& slot) {
        if (index >= kPadCount) return false;
        const uintptr_t pads = pads_slot_ ? mem::rdp(pads_slot_) : 0;
        if (pads != checked_pads_) {
            checked_pads_ = pads;
            std::string cls;
            pads_ok_ = pads && is_a(pads, "sPad", cls);
            log("mt: sPad at exe+0x%x %s (%s)", unsigned(kPadsRva), pads_ok_ ? "found" : "NOT found",
                cls.empty() ? "no MT class" : cls.c_str());
        }
        const uintptr_t pad = pads + kPadFirst + index * kPadStride;
        uint8_t type = 0;
        return pads_ok_ && mem::rd(pad + kPadType, type) && type == kPadXInput && mem::rd(pad + kPadSlot, slot);
    }

    // The player's camera run by the player's uCameraCtrl: the over-the-shoulder uCameraQFPS, or a uCameraCallback
    // running a uCameraWep or the player (a scope: scope_ set) or a uCameraVehicle (a mounted gun: gun_ set); else 0.
    uintptr_t find_camera() {
        scope_ = player_scope_ = false;
        gun_ = 0;
        const uintptr_t ctrl = mem::rdp(player_ + kCameraCtrl);
        ctrl_ = ctrl && mem::rdp(ctrl + kCtrlOwner) == player_ ? ctrl : 0;
        const uintptr_t camera = ctrl_ ? mem::rdp(ctrl_ + kCtrlCamera) : 0;
        if (camera != checked_camera_) {
            checked_camera_ = camera;
            checked_sub_ = 0;
            checked_gun_ = 0;
            sub_kind_ = SubKind::None;
            std::string ctrl_class, cls;
            const bool ctrl_ok = camera && is_a(ctrl_, "uCameraCtrl", ctrl_class);
            camera_kind_ = !ctrl_ok                                ? CameraKind::None
                           : is_a(camera, "uCameraQFPS", cls)     ? CameraKind::Qfps
                           : is_a(camera, "uCameraCallback", cls) ? CameraKind::Callback
                                                                  : CameraKind::None;
            camera_class_ = cls;
            if (camera) {
                log("mt: player camera %s (%s)%s", mem::module_offset(camera).c_str(), cls.c_str(),
                    camera_kind_ == CameraKind::Qfps       ? ""
                    : camera_kind_ == CameraKind::Callback ? ": a callback camera, written through a scope or on a gun"
                                                           : ": not a uCameraQFPS, pitch as right stick");
            } else {
                log("mt: no player camera (pitch as right stick)");
            }
        }
        if (camera_kind_ == CameraKind::Qfps) return camera;
        if (camera_kind_ != CameraKind::Callback) return 0;
        // The callback's sub-camera changes without the callback: a uCameraWep through some scopes, the player itself
        // through others (and for a frame or two on entering the first kind), a uCameraVehicle on a mounted gun. After
        // the truck scene's short cut the callback runs the player again on the same gun, the uCameraVehicle moved to
        // +0x1cc: that is the gun while the player is attached to it (+0x18; a uOm off the gun).
        const uintptr_t sub = mem::rdp(camera + kSubCamera);
        const uintptr_t vehicle = sub == player_ ? mem::rdp(camera + kOtherCamera) : sub;
        uintptr_t gun = vehicle ? mem::rdp(vehicle + kVehicleGun) : 0;
        if (sub == player_ && gun != mem::rdp(player_ + kAttachedTo)) gun = 0;
        if (sub != checked_sub_ || gun != checked_gun_) {
            checked_sub_ = sub;
            checked_gun_ = gun;
            std::string cls = sub == player_ ? player_class_ : std::string(), gun_cls, vehicle_cls;
            SubKind kind = SubKind::None;
            if (gun && is_a(vehicle, "uCameraVehicle", vehicle_cls) && is_a(gun, "uCoord", gun_cls))
                kind = SubKind::Gun;
            else if (sub && (sub == player_ || is_a(sub, "uCameraWep", cls)))
                kind = SubKind::Scope;
            if (kind != sub_kind_) {
                if (kind == SubKind::Gun)
                    log("mt: the callback camera runs %s (%s), %s: a mounted gun, %s (%s), its yaw written",
                        mem::module_offset(sub).c_str(), cls.empty() ? vehicle_cls.c_str() : cls.c_str(),
                        sub == player_ ? "the uCameraVehicle at +0x1cc, the player on its gun" : "a uCameraVehicle",
                        mem::module_offset(gun).c_str(), gun_cls.c_str());
                else
                    log("mt: the callback camera runs %s (%s)%s", sub ? mem::module_offset(sub).c_str() : "nothing",
                        cls.empty() ? "no MT class" : cls.c_str(),
                        kind == SubKind::Scope ? ": a scope" : ": no scope or mounted gun, pitch as right stick");
            }
            sub_kind_ = kind;
        }
        scope_ = sub_kind_ == SubKind::Scope;
        player_scope_ = scope_ && sub == player_;
        gun_ = sub_kind_ == SubKind::Gun ? gun : 0;
        return scope_ || gun_ ? camera : 0;
    }

    // What the player aims with this frame (the module's header comment): a scope or mounted gun, over the shoulder
    // (pose set 1), else nothing; each needs the player's aim (uPlIntel).
    Mode find_mode() {
        uint8_t set = 0;
        Mode mode = Mode::None;
        const char* why = "no player camera (a cutscene)";
        in_event();  // the player's action, for weapon_action_
        if (camera_ && player_scope_ && !weapon_action_) {
            // A callback running the player outside a weapon action (pl_act_weapon_*): a melee attack or another
            // move with its own camera, which undoes written turns; not a scope.
            why = "the player's own camera, not a weapon action: a melee or move camera";
        } else if (camera_ && (scope_ || gun_)) {
            mode = !find_intel() ? Mode::None : scope_ ? Mode::Scope : Mode::Gun;
            why = "a scope or mounted gun, no uPlIntel";
        } else if (camera_ && mem::rd(camera_ + kPoseSet, set)) {
            mode = set == 1 && find_intel() ? Mode::Aim : Mode::None;
            why = set == 1 ? "aiming, no uPlIntel" : "free look";
        }
        if (mode != logged_mode_) {
            logged_mode_ = mode;
            if (mode == Mode::Gun) {
                log("mt: pitch: the player's aim on a mounted gun (uPlIntel +0x6d8, %.1f degrees per unit up, %.1f "
                    "down, limit %.3f), written; yaw: the gun's, %.0f +-%.0f degrees",
                    kGunUp, kGunDown, aim_limit(), kGunCentre, kGunYawLimit);
            } else if (mode == Mode::Scope) {
                log("mt: pitch: the player's aim through a scope (uPlIntel +0x6d8, %.1f degrees per unit, limit %.3f), "
                    "written", kScopeDegrees, aim_limit());
            } else if (mode == Mode::Aim) {
                log("mt: pitch: the player's aim (aiming: uPlIntel +0x6d8, limit %.3f), written", aim_limit());
            } else {
                log("mt: not aiming (%s): gyro off", why);
            }
        }
        return mode;
    }

    // The player's uPlIntel (it holds the aim's pitch), else 0.
    uintptr_t find_intel() {
        const uintptr_t intel = mem::rdp(player_ + kIntel);
        if (intel != checked_intel_) {
            checked_intel_ = intel;
            std::string cls;
            intel_ok_ = intel && is_a(intel, "uPlIntel", cls);
            if (!intel_ok_)
                log("mt: player input %s (%s): not a uPlIntel, aim pitch as right stick",
                    intel ? mem::module_offset(intel).c_str() : "none", cls.c_str());
        }
        intel_ = intel_ok_ ? intel : 0;
        return intel_;
    }

    // The aim's pitch limit, the game's own (sParameter +0x29c, 0.997); 1 (the camera's clamp) if it can't be read.
    double aim_limit() {
        const uintptr_t param = param_slot_ ? mem::rdp(param_slot_) : 0;
        if (param != checked_param_) {
            checked_param_ = param;
            std::string cls;
            param_ok_ = param && is_a(param, "sParameter", cls);
            if (!param_ok_) log("mt: sParameter not found (%s): aim pitch limit 1", cls.empty() ? "no MT class" : cls.c_str());
        }
        float limit = 0;
        return param_ok_ && mem::rd(param + kAimLimit, limit) && std::isfinite(limit) && limit > 0.5f && limit <= 1
                   ? limit
                   : 1.0;
    }

    // The view's pitch, a line in the player's aim (the gun's, the scope's or the mounted gun's), and where the game
    // keeps the aim; false if not aiming or unreadable.
    bool read_pitch(Pitch& p) {
        if (mode_ == Mode::Aim) {  // the gun's pitch (the crosshair), not the camera's poses
            p.at_zero = 0;
            p.up = kAimGunUp;
            p.down = kAimGunDown;
        } else if (mode_ == Mode::Scope) {
            p.at_zero = kScopePitchAtZero;
            p.up = p.down = kScopeDegrees;
        } else if (mode_ == Mode::Gun) {
            p.at_zero = kGunPitchAtZero;
            p.up = kGunUp;
            p.down = kGunDown;
        } else {
            return false;
        }
        p.store = intel_ + kIntelAim;
        p.limit = aim_limit();
        float stored = 0;
        if (!mem::rd(p.store, stored) || !std::isfinite(stored)) return false;
        p.blend = std::clamp(-double(stored), -p.limit, p.limit);
        return true;
    }

    // The unzoomed FOV for zoom compensation: [Gyro4All] ZoomReferenceFOV= (horizontal degrees, profile or
    // Gyro4All.ini); 0 uses the FOV last seen out of the aim. At start and on save.
    void load_zoom_reference() {
        const double fov = fov::reference_setting();
        if (fov != zoom_reference_fov_)
            log("mt: zoom reference FOV %.1f degrees ([Gyro4All] ZoomReferenceFOV%s)", fov,
                fov > 0 ? "" : ": 0, the FOV out of the aim");
        zoom_reference_fov_ = fov;
    }

    // The rendered vertical FOV (uCameraCtrl +0x24) against the unzoomed one, for GyroLib's zoom compensation.
    std::optional<ZoomFov> zoom_fov() {
        float current = 0;
        if (!camera_ || !mem::rd(ctrl_ + kFov, current) || !fov::is_valid(current)) return std::nullopt;
        if (mode_ == Mode::None) unzoomed_fov_ = current;
        const double reference = zoom_reference_fov_ > 0
                                     ? fov::vertical_from_horizontal(zoom_reference_fov_, fov::game_window_aspect())
                                     : unzoomed_fov_;
        if (!fov::is_valid(reference)) return std::nullopt;
        return ZoomFov{current, reference};
    }

    uintptr_t checked_players_ = 0;
    bool players_ok_ = false;
    uintptr_t slot_ = 0, param_slot_ = 0, pads_slot_ = 0, checked_pads_ = 0;
    bool pads_ok_ = false;
    uintptr_t checked_player_ = 0;
    bool checked_ok_ = false;
    uintptr_t player_ = 0;
    std::string player_class_;
    enum class CameraKind { None, Qfps, Callback };
    enum class SubKind { None, Scope, Gun };
    uintptr_t ctrl_ = 0, checked_camera_ = 0, camera_ = 0, checked_sub_ = 0, checked_gun_ = 0, gun_ = 0;
    CameraKind camera_kind_ = CameraKind::None;
    SubKind sub_kind_ = SubKind::None;
    uintptr_t yaw_gun_ = 0, checked_attached_ = 0, checked_action_ = 0;
    bool weapon_action_ = false;  // the player's action is a weapon one (cPlAction_pl_act_weapon*)
    bool player_scope_ = false;   // the scope is a callback running the player (not a uCameraWep)
    bool event_ = false;
    bool ground_gun_ = false;
    double ground_centre_ = 0, gun_centre_ = 0, gun_limit_ = 0;
    bool scope_ = false;
    std::string camera_class_;
    Mode mode_ = Mode::None, logged_mode_ = Mode::None;
    uintptr_t checked_intel_ = 0, intel_ = 0;
    bool intel_ok_ = false;
    uintptr_t checked_param_ = 0;
    bool param_ok_ = false;
    double zoom_reference_fov_ = 0;  // ZoomReferenceFOV=, horizontal degrees; 0 = the FOV out of the aim
    double unzoomed_fov_ = 0;
};

}  // namespace

Engine& engine() {
    static MtEngine e;
    return e;
}

}  // namespace gyro4all::mt
