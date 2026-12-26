// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Resident Evil 4 remake (TDB 71; classes from the TDB, offline with tools/reEngine/tdbdump.py; checked live by the user).
// The camera system (chainsaw.CameraSystem, a singleton) keeps one chainsaw.MainCameraController per camera role
// (_CameraControllerList; the only role is Main = 0), which names the controller in use (_BusyCameraController). The
// player's own cameras, chainsaw.PlayerCameraController (on foot, free look and aim) and chainsaw.VehicleCameraController
// (the boat), derive from chainsaw.TwirlerCameraControllerRoot, which keeps the stick-driven angles as two floats,
// _Yaw and _Pitch (radians), like RE2's twirler cameras; the gyro adds to them, so the game's own pitch limits apply.
// Pause: share.PauseManager's _CurrentTargetPauseUpdate (bits of the paused update targets).
// Zoom compensation: aiming narrows the main camera's own FOV (_Camera), but a telescopic scope is drawn by a camera of
// its own: chainsaw.ScopeController of the equipped chainsaw.Gun, whose updateFov writes _FOVMin.._FOVMax by the zoom
// into _CameraRef. The gun: the camera's _TargetContext -> PlayerHeadUpdater -> PlayerEquipment.WeaponList[_EquipWeaponID].
// That camera's picture is square and the lens bends it: the centre is shown larger than the edges (kScopeLens).
// Scope hold: the scope's camera hangs from the gun, which chainsaw.PlayerBehaviorTreeAction_MFSM_Wheel takes off the
// hands and holds still while the player looks through the scope. The gun follows for 10 frames when the stick, or the
// game's own gyro, passes _ScopeInputThreshold (static), or when the hands have moved 1 mm. Our turns aren't input for
// the game, so a slow one moved the view in jumps of about 0.2 degrees; while the gyro turns, that threshold is 0.
#include "re_camera.hpp"
#include "re_zoom.hpp"

#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace gyro4all::re {

namespace {

constexpr double kRadians = std::numbers::pi / 180;
constexpr double kScopeLens = 1.39;  // a scope's enlargement at the crosshair (measured, one scope: MODLOG 2026-12-26)

class Re4Camera final : public Camera {
public:
    const char* game() const override { return "Resident Evil 4 (chainsaw.CameraSystem)"; }

    bool resolve(const Tdb& tdb) override {
        tdb_ = &tdb;
        t_.camera_system = find_type(tdb, "chainsaw", "CameraSystem");
        t_.twirler = find_type(tdb, "chainsaw", "TwirlerCameraControllerRoot");
        if (!t_.camera_system || !t_.twirler) return false;
        t_.main = find_type(tdb, "chainsaw", "MainCameraController");
        t_.root = find_type(tdb, "chainsaw", "CameraControllerRoot");
        t_.pause_manager = find_type(tdb, "share", "PauseManager");
        t_.controllers = field_offset(tdb, t_.camera_system, "_CameraControllerList");
        t_.role = field_offset(tdb, t_.main, "_Role");
        t_.busy = field_offset(tdb, t_.main, "_BusyCameraController");
        t_.pitch = field_offset(tdb, t_.twirler, "_Pitch");
        t_.yaw = field_offset(tdb, t_.twirler, "_Yaw");
        t_.input_control = field_offset(tdb, t_.root, "_IsInputControl");
        t_.rotation = field_offset(tdb, t_.root, "_CameraRotation");
        t_.pause_bits = field_offset(tdb, t_.pause_manager, "_CurrentTargetPauseUpdate");
        log("re: scene types: CameraSystem %u (_CameraControllerList +0x%x), MainCameraController %u (_Role +0x%x, "
            "_BusyCameraController +0x%x), TwirlerCameraControllerRoot %u (_Pitch +0x%x, _Yaw +0x%x), "
            "CameraControllerRoot %u (_IsInputControl +0x%x, _CameraRotation +0x%x), PauseManager %u "
            "(_CurrentTargetPauseUpdate +0x%x)",
            t_.camera_system, t_.controllers, t_.main, t_.role, t_.busy, t_.twirler, t_.pitch, t_.yaw, t_.root,
            t_.input_control, t_.rotation, t_.pause_manager, t_.pause_bits);
        resolve_zoom(tdb);
        resolve_scope_hold(tdb);
        return t_.main && t_.root && t_.pause_manager && t_.controllers >= 0 && t_.role >= 0 && t_.busy >= 0 &&
               t_.pitch >= 0 && t_.yaw >= 0 && t_.input_control >= 0 && t_.rotation >= 0 && t_.pause_bits >= 0;
    }

    bool reports_fov() const override { return zoom_ok_; }

    bool find_singletons(const std::vector<uintptr_t>& slots) override {
        for (uintptr_t slot : slots) {
            const uint32_t type = object_type(*tdb_, mem::rdp(slot));
            if (type == t_.camera_system) camera_system_slot_ = slot;
            if (type == t_.pause_manager) pause_manager_slot_ = slot;
        }
        if (!camera_system_slot_ || !pause_manager_slot_) return false;
        log("re: chainsaw.CameraSystem slot at %s, share.PauseManager slot at %s",
            mem::module_offset(camera_system_slot_).c_str(), mem::module_offset(pause_manager_slot_).c_str());
        return true;
    }

    // One view: the player's twirler cameras (on foot and the boat). Event, gimmick, inventory, merchant, photo mode
    // and other cameras are left to the game.
    CameraFrame read() override {
        s_ = read_scene();
        // The game has read the threshold since the last frame: back to its own value once a frame didn't turn.
        release_gun(turned_in_scope_);
        turned_in_scope_ = false;
        CameraFrame f;
        f.in_game = s_.controller != 0;
        f.paused = s_.pause_bits != 0;
        f.free_look = s_.free_look();
        f.target = s_.controller ? short_name(s_.controller) : "no camera";
        f.object = s_.object;
        f.system = mem::rdp(camera_system_slot_);
        f.fov = s_.fov;
        f.fov_reference = fov_reference_;
        f.view = std::format("{}{}{}", f.target, s_.twirler && !s_.input_control ? " (no input control)" : "",
                             s_.pause_bits ? std::format(" (paused, bits 0x{:x})", s_.pause_bits) : "");
        return f;
    }

    // GyroLib: yaw right, pitch up positive.
    bool turn(double pitch, double yaw) override {
        if (!s_.free_look()) return false;
        float p = 0, y = 0;
        if (!mem::rd(s_.fields + t_.pitch, p) || !mem::rd(s_.fields + t_.yaw, y)) return false;
        p = float(p + kPitchSign * pitch * kRadians);
        y = float(std::remainder(y + kYawSign * yaw * kRadians, 2 * std::numbers::pi));
        if (s_.scope && (pitch != 0 || yaw != 0)) {
            turned_in_scope_ = true;
            release_gun(true);
        }
        return mem::guarded_store(s_.fields + t_.pitch, &p, sizeof(p)) &&
               mem::guarded_store(s_.fields + t_.yaw, &y, sizeof(y));
    }

    // Read now, not from read(): the core reads them back before this frame's turn.
    bool angles(double& pitch, double& yaw, uintptr_t& camera) override {
        float p = 0, y = 0;
        if (!s_.free_look() || !mem::rd(s_.fields + t_.pitch, p) || !mem::rd(s_.fields + t_.yaw, y)) return false;
        pitch = kPitchSign * p / kRadians;
        yaw = kYawSign * y / kRadians;
        camera = s_.object;
        return true;
    }

    bool pitch(double& degrees) override {
        float p = 0;
        if (!s_.free_look() || !mem::rd(s_.fields + t_.pitch, p)) return false;
        degrees = kPitchSign * p / kRadians;
        return true;
    }

    std::string status() const override {
        if (!s_.controller) return camera_system_slot_ ? "no camera" : "no CameraSystem";
        return std::format("camera={} input={} pause=0x{:x} Pitch={:.3f} Yaw={:.3f} rot=({:.1f}, {:.1f}) state={} "
                           "fov={:.1f}/{:.1f}{}",
                           short_name(s_.controller), int(s_.input_control), s_.pause_bits, s_.raw_pitch, s_.raw_yaw,
                           s_.rot_pitch, s_.rot_yaw, s_.state, s_.fov, fov_reference_, s_.scope ? " (scope)" : "");
    }

private:
    // Which way the floats turn the camera: RE2's twirler signs (<Yaw> grows to the left), also right in RE4 (user).
    static constexpr double kPitchSign = 1, kYawSign = -1;
    // CameraDefine.PlayerCameraState: Normal, BattleNormal, then Jog, Sprint, Crouch, the aims...
    static constexpr int32_t kStateNormal = 0, kStateBattleNormal = 1;
    static constexpr uint64_t kSettleMs = 250;
    // Dictionary<int enum, object>: the entries array and the used count; an entry is hash (-1 = free), next, key, value.
    static constexpr uintptr_t kDictionaryEntries = 0x18, kDictionaryCount = 0x20, kDictionaryEntrySize = 24,
                               kDictionaryKey = 8, kDictionaryValue = 16;

    struct Types {
        uint32_t camera_system = 0, main = 0, twirler = 0, root = 0, pause_manager = 0;
        int32_t controllers = -1;                  // CameraSystem._CameraControllerList (MainCameraController[])
        int32_t role = -1, busy = -1;              // MainCameraController._Role, _BusyCameraController
        int32_t pitch = -1, yaw = -1;              // TwirlerCameraControllerRoot._Pitch, _Yaw (radians)
        int32_t input_control = -1, rotation = -1;  // CameraControllerRoot._IsInputControl, _CameraRotation
        int32_t pause_bits = -1;                   // PauseManager._CurrentTargetPauseUpdate
        // Zoom compensation.
        uint32_t player = 0, head_updater = 0, gun = 0, scope = 0;
        int32_t main_camera = -1, context = -1;      // MainCameraController._Camera, _TargetContext
        int32_t state_param = -1, state = -1;        // PlayerCameraController._CurrentStateParam, its State
        int32_t via_scope = -1;                      // PlayerCameraController._IsViaScope
        int32_t head = -1, equipment = -1;           // CharacterContext._HeadUpdater, PlayerHeadUpdater.Equipment
        int32_t weapons = -1, weapon_id = -1;        // Equipment.WeaponList (Dictionary<WeaponID, Arms>), _EquipWeaponID
        int32_t gun_scope = -1;                      // Gun.ScopeController
        int32_t scope_active = -1, scope_camera = -1;  // ScopeController._IsActive, _CameraRef (via.Camera)
    };

    struct Scene {
        uint32_t controller = 0;  // type of the main camera's busy controller
        uintptr_t object = 0;     // that controller
        uintptr_t fields = 0;     // where its fields start
        bool twirler = false;     // one of the player's twirler cameras
        bool input_control = false;
        uint32_t pause_bits = 0;
        float raw_pitch = 0, raw_yaw = 0;
        double rot_yaw = 0, rot_pitch = 0;
        int32_t state = -1;  // CameraDefine.PlayerCameraState, -1 outside the player's own camera
        double fov = 0;      // what the player looks through: the main camera or the scope's (vertical, 0 = unknown)
        bool scope = false;
        // _IsInputControl is shown in the status line but not required: its meaning in play is not checked yet.
        bool free_look() const { return twirler && !pause_bits && fields; }
    };

    // Field address of a managed object (its field base plus offset), 0 if unreadable.
    static uintptr_t field(uintptr_t obj, int32_t offset) {
        const int32_t base = field_base(obj);
        return obj && base >= 0 ? obj + base + offset : 0;
    }

    void resolve_zoom(const Tdb& tdb) {
        t_.player = find_type(tdb, "chainsaw", "PlayerCameraController");
        t_.head_updater = find_type(tdb, "chainsaw", "PlayerHeadUpdater");
        t_.gun = find_type(tdb, "chainsaw", "Gun");
        t_.scope = find_type(tdb, "chainsaw", "ScopeController");
        const uint32_t equipment = find_type(tdb, "chainsaw", "PlayerEquipment");
        t_.main_camera = field_offset(tdb, t_.main, "_Camera");
        t_.context = field_offset(tdb, t_.main, "_TargetContext");
        t_.state_param = field_offset(tdb, t_.player, "_CurrentStateParam");
        t_.state = field_offset(tdb, find_type(tdb, "chainsaw", "PlayerCameraStateParam"), "<State>k__BackingField");
        t_.via_scope = field_offset(tdb, t_.player, "_IsViaScope");
        t_.head = field_offset(tdb, find_type(tdb, "chainsaw", "CharacterContext"), "_HeadUpdater");
        t_.equipment = field_offset(tdb, t_.head_updater, "<Equipment>k__BackingField");
        t_.weapons = field_offset(tdb, equipment, "WeaponList");
        t_.weapon_id = field_offset(tdb, equipment, "_EquipWeaponID");
        t_.gun_scope = field_offset(tdb, t_.gun, "<ScopeController>k__BackingField");
        t_.scope_active = field_offset(tdb, t_.scope, "_IsActive");
        t_.scope_camera = field_offset(tdb, t_.scope, "_CameraRef");
        // All or nothing: without the scope's camera, a scope would count as the main camera's milder zoom.
        zoom_ok_ = t_.player && t_.head_updater && t_.gun && t_.scope &&
                   std::min({t_.main_camera, t_.context, t_.state_param, t_.state, t_.via_scope, t_.head, t_.equipment,
                             t_.weapons, t_.weapon_id, t_.gun_scope, t_.scope_active, t_.scope_camera}) >= 0;
        log("re: zoom compensation %s: MainCameraController _Camera +0x%x, _TargetContext +0x%x; PlayerCameraController "
            "_CurrentStateParam +0x%x, _IsViaScope +0x%x; Gun ScopeController +0x%x; ScopeController _IsActive +0x%x, "
            "_CameraRef +0x%x",
            zoom_ok_ ? "available" : "off (fields missing)", t_.main_camera, t_.context, t_.state_param, t_.via_scope,
            t_.gun_scope, t_.scope_active, t_.scope_camera);
    }

    void resolve_scope_hold(const Tdb& tdb) {
        const uint32_t wheel = find_type(tdb, "chainsaw", "PlayerBehaviorTreeAction_MFSM_Wheel");
        const uintptr_t statics = static_fields(tdb, wheel);
        for (const FieldDesc& f : own_fields(tdb, wheel))
            if (statics && f.is_static && f.name == "_ScopeInputThreshold" && f.offset >= 0)
                scope_threshold_ = statics + f.offset;
        log("re: scope hold: _ScopeInputThreshold %s",
            scope_threshold_ ? mem::module_offset(scope_threshold_).c_str() : "not found (slow turns jerk in a scope)");
    }

    // Lets the gun follow the camera in a scope (see the top), or gives the threshold its own value back.
    void release_gun(bool released) {
        if (!scope_threshold_ || released == gun_released_) return;
        // The game sets it at startup: its value is read when it is first needed.
        if (released && (!mem::rd(scope_threshold_, own_threshold_) || !(own_threshold_ > 0 && own_threshold_ < 1))) {
            log("re: scope hold: unexpected _ScopeInputThreshold %g, left alone", own_threshold_);
            scope_threshold_ = 0;
            return;
        }
        const float value = released ? 0.0f : own_threshold_;
        if (mem::guarded_store(scope_threshold_, &value, sizeof(value))) gun_released_ = released;
    }

    // The camera of the equipped gun's scope while the player looks through it, 0 if none.
    uintptr_t active_scope_camera(uintptr_t main) const {
        const uintptr_t head = mem::rdp(field(mem::rdp(field(main, t_.context)), t_.head));
        if (!is_a(*tdb_, object_type(*tdb_, head), t_.head_updater)) return 0;
        const uintptr_t equipment = mem::rdp(field(head, t_.equipment));
        const uintptr_t weapons = mem::rdp(field(equipment, t_.weapons));
        int32_t id = 0, count = 0, length = 0;
        const uintptr_t entries = weapons ? mem::rdp(weapons + kDictionaryEntries) : 0;
        if (!entries || !mem::rd(field(equipment, t_.weapon_id), id) || !mem::rd(weapons + kDictionaryCount, count) ||
            !mem::rd(entries + kArrayCount, length))
            return 0;
        count = std::min({count, length, 256});
        for (int32_t i = 0; i < count; ++i) {
            const uintptr_t entry = entries + kArrayItems + kDictionaryEntrySize * uintptr_t(i);
            int32_t hash = -1, key = 0;
            if (!mem::rd(entry, hash) || hash < 0 || !mem::rd(entry + kDictionaryKey, key) || key != id) continue;
            const uintptr_t gun = mem::rdp(entry + kDictionaryValue);
            if (!is_a(*tdb_, object_type(*tdb_, gun), t_.gun)) return 0;
            const uintptr_t scope = mem::rdp(field(gun, t_.gun_scope));
            uint8_t active = 0;
            if (object_type(*tdb_, scope) != t_.scope || !mem::rd(field(scope, t_.scope_active), active) || !active)
                return 0;
            return mem::rdp(field(scope, t_.scope_camera));
        }
        return 0;
    }

    // The FOV on screen and the unzoomed one. Only in the player's own camera: the boat's reports none.
    void read_zoom(uintptr_t main, Scene& s) {
        if (!zoom_ok_ || !is_a(*tdb_, s.controller, t_.player)) return;
        s.fov = camera_fov(mem::rdp(field(main, t_.main_camera)));
        mem::rd(field(mem::rdp(s.fields + t_.state_param), t_.state), s.state);
        uint8_t via = 0;
        if (mem::rd(s.fields + t_.via_scope, via) && via) {
            const double scope = through_lens(camera_fov(active_scope_camera(main)), kScopeLens);
            if (scope > 0) s.fov = scope, s.scope = true;
        }
        // The unzoomed FOV (the game has an option for it): the main camera's standing or walking, once it has stopped
        // moving, as it is still changing for a moment after an aim or a jog. It creeps to its end value: small steps
        // don't count as a new one.
        const bool on_foot = !s.scope && !s.pause_bits && s.state >= kStateNormal && s.state <= kStateBattleNormal;
        const double settled = settled_.update(on_foot ? s.fov : 0, GetTickCount64(), kSettleMs);
        if (settled > 0 && std::abs(settled - fov_reference_) > 0.1) fov_reference_ = settled;
        // Jogging widens the view (68 to 75.6 degrees horizontal).
        s.fov = without_widening(s.fov, fov_reference_);
    }

    Scene read_scene() {
        Scene s;
        if (const uintptr_t bits = field(mem::rdp(pause_manager_slot_), t_.pause_bits)) mem::rd(bits, s.pause_bits);
        const uintptr_t system = mem::rdp(camera_system_slot_);
        const uintptr_t list = system ? mem::rdp(field(system, t_.controllers)) : 0;
        int32_t count = 0;
        if (!list || !mem::rd(list + kArrayCount, count)) return s;
        uintptr_t main = 0;
        for (int32_t i = 0; i < count && i < 8 && !main; ++i) {
            const uintptr_t controller = mem::rdp(list + kArrayItems + 8 * i);
            int32_t role = -1;
            if (controller && mem::rd(field(controller, t_.role), role) && role == 0) main = controller;
        }
        const uintptr_t controller = main ? mem::rdp(field(main, t_.busy)) : 0;
        const int32_t base = field_base(controller);
        s.controller = object_type(*tdb_, controller);
        if (!s.controller || base < 0) return s;
        s.object = controller;
        s.fields = controller + base;
        s.twirler = is_a(*tdb_, s.controller, t_.twirler);
        uint8_t flag = 0;
        s.input_control = mem::rd(s.fields + t_.input_control, flag) && flag;
        mem::rd(s.fields + t_.pitch, s.raw_pitch);
        mem::rd(s.fields + t_.yaw, s.raw_yaw);
        read_rotation(s.fields + t_.rotation, s.rot_yaw, s.rot_pitch);
        read_zoom(main, s);
        return s;
    }

    // "PlayerCameraController" for chainsaw.PlayerCameraController.
    std::string short_name(uint32_t type) const {
        const std::string name = type ? type_name(*tdb_, type) : "none";
        return name.substr(name.find_last_of('.') + 1);
    }

    const Tdb* tdb_ = nullptr;
    Types t_;
    uintptr_t camera_system_slot_ = 0, pause_manager_slot_ = 0;
    Scene s_;
    bool zoom_ok_ = false;
    double fov_reference_ = 0;  // the unzoomed FOV (0 = not seen yet)
    SettledFov settled_;
    uintptr_t scope_threshold_ = 0;  // PlayerBehaviorTreeAction_MFSM_Wheel._ScopeInputThreshold (0 = not found)
    float own_threshold_ = 0;        // the game's value
    bool gun_released_ = false, turned_in_scope_ = false;
};

}  // namespace

std::unique_ptr<Camera> make_re4_camera() { return std::make_unique<Re4Camera>(); }

}  // namespace gyro4all::re
