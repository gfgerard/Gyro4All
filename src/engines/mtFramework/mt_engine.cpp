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
// The pitch is the player's over-the-shoulder camera's: the player's uCameraCtrl (+0x1040, its +0x140 back to the
// player) runs the camera at +0x1b0, a uCameraQFPS. Its +0x1d0 is no angle but a blend in -1..1 between three camera
// poses (each 0x30 bytes: +0x00 target, +0x10 eye, +0x24 FOV; low, middle and high at +0x450/+0x420/+0x3f0 when +0x1b1
// is 1, else +0x4e0/+0x4b0/+0x480): 0 is the middle pose, +1 the one the view looks up from. The view's pitch is the
// negated pitch of the blended target - eye (the poses' local z points backwards): checked against the uCameraCtrl's
// eye and target at five blends in free look (-29.8 to +27.8 degrees) and while aiming (-50.1 to +48.1), exact. A turn
// is applied by solving the blend for the new pitch, written where the game keeps it:
// - free look (+0x1b1 is 0, +0x634 set): the blend itself; the right stick adds into it (re5dx9.exe+0x445c3a), clamped
//   to -1..1. With +0x634 clear the stick's Y is the blend, rewritten every frame: the pitch then goes to the game as
//   right-stick input (EngineFrame::stick_pitch);
// - aiming (L2 held, +0x1b1 is 1): the camera sets the blend to -Chris+0x2dc8 every frame (re5dx9.exe+0x4455cd, the pad
//   branch), and +0x2dc8 is copied from the player's uPlIntel (+0x2d64) +0x6d8 (re5dx9.exe+0x7607a9), the aim's
//   pitch, which the stick integrates and clamps to +-sParameter+0x29c (0.997). Write tests: +0x2dc8 is undone within
//   a frame, uPlIntel+0x6d8 is kept (-0.8 looked up 41 degrees, +0.8 down 44). The yaw stays the quaternion.
// - through a scope (sniper rifles): the uCameraCtrl runs a uCameraCallback whose +0x1b8 is a uCameraWep (it holds no
//   poses) or, through other scopes (zoom down to 5.3 degrees), the player itself. The pitch is still the aim, uPlIntel+0x6d8, linear in it: the view's pitch is -2.3 - 66.4 * aim degrees
//   (fit over -0.997..0.997, 62.5 up to -71.1 down, 1.6 degrees rms with the frame's lag and the scope's sway). The yaw
//   stays the quaternion. A uCameraCallback with any other sub-camera (cutscenes) leaves the pitch to the stick.
// The rendered vertical FOV (uCameraCtrl+0x24: about 43 degrees in free look, 33 to 36 aiming, 26.2 and 10.6 at the
// scope's zoom levels) feeds zoom compensation.
//
// The singletons' addresses and every offset are this build's (PE timestamp 2023-02-13); each step is checked through
// the class names (sPlayer, uPlayer, uCameraCtrl, uCameraQFPS, uCameraCallback, uCameraWep, uPlIntel, sParameter,
// sPad), so another build only finds no player (the blind stick on both axes) or no camera (the yaw written, the pitch
// as right stick).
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
constexpr uintptr_t kBlend = 0x1d0;          // uCameraQFPS: the pitch, a pose blend in -1..1
constexpr uintptr_t kPoseSet = 0x1b1;        // uCameraQFPS: 1 = the poses at +0x3f0, else at +0x480
constexpr uintptr_t kAccumulates = 0x634;    // uCameraQFPS: the stick adds into the blend (else it is the stick)
constexpr uintptr_t kIntel = 0x2d64;         // uPlayer: its uPlIntel (the player's input)
constexpr uintptr_t kIntelAim = 0x6d8;       // uPlIntel: the aim's pitch, the aiming camera's blend negated
constexpr uintptr_t kParameterRva = 0xdb27b4;  // re5dx9.exe: the sParameter singleton's pointer (game tuning)
constexpr uintptr_t kAimLimit = 0x29c;       // sParameter: the aim's pitch limit (0.997)
constexpr uintptr_t kFov = 0x24;             // uCameraCtrl: the rendered vertical FOV, degrees
constexpr uintptr_t kSubCamera = 0x1b8;      // uCameraCallback: the camera it runs (a uCameraWep through a scope)
constexpr double kScopePitchAtZero = -2.3;   // the scope view's pitch at aim 0, degrees
constexpr double kScopeDegrees = 66.4;       // the scope view's pitch per unit of the blend (the aim negated)
constexpr double kPi = 3.14159265358979323846;

struct Vec3 {
    float x, y, z;
};
struct Pose {  // 0x30 bytes
    Vec3 target;
    float pad0;
    Vec3 eye;
    float pad1[5];
};
static_assert(sizeof(Pose) == 0x30);

// Which value holds the view's pitch: none (the blend is the stick itself: pitch as right stick), the camera's blend
// (free look), or the player's aim (aiming over the shoulder, or through a scope).
enum class Mode { Stick, Free, Aim, Scope };

// The view's pitch (degrees, + up) at a blend of the high, middle and low poses, as the game blends them.
double pose_pitch(const Pose (&poses)[3], double blend) {
    const Pose& mid = poses[1];
    const Pose& other = blend >= 0 ? poses[0] : poses[2];
    const double w = std::abs(blend);
    auto mix = [w](float a, float b) { return a * (1 - w) + b * w; };
    const double dx = mix(mid.target.x, other.target.x) - mix(mid.eye.x, other.eye.x);
    const double dy = mix(mid.target.y, other.target.y) - mix(mid.eye.y, other.eye.y);
    const double dz = mix(mid.target.z, other.target.z) - mix(mid.eye.z, other.eye.z);
    return -std::atan2(dy, std::hypot(dx, dz)) * 180.0 / kPi;
}

// The view's pitch this frame: how it follows the blend (the poses, or the scope's line), the blend, and the float the
// game keeps it in.
struct Pitch {
    Pose poses[3];
    bool scope = false;   // the scope's linear pitch instead of the poses
    double blend = 0;     // -limit..limit
    uintptr_t store = 0;  // the camera's blend, or the aim (the blend negated)
    float sign = 1;       // stored value = sign * blend
    double limit = 1;

    // The view's pitch (degrees, + up) at a blend.
    double at(double b) const { return scope ? kScopePitchAtZero + kScopeDegrees * b : pose_pitch(poses, b); }

    // The blend whose view pitch is `pitch`, within -limit..limit (the pitch rises with the blend: checked by
    // read_pitch).
    double solve(double pitch) const {
        if (scope) return std::clamp((pitch - kScopePitchAtZero) / kScopeDegrees, -limit, limit);
        double lo = -limit, hi = limit;
        for (int i = 0; i < 40; ++i) {
            const double mid = (lo + hi) / 2;
            (at(mid) < pitch ? lo : hi) = mid;
        }
        return (lo + hi) / 2;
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
    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        f.in_game = true;
        f.view_id = 1;
        player_ = find_player();
        camera_ = 0;
        mode_ = Mode::Stick;
        if (!player_) {
            f.no_camera = true;  // no player found (loading, menus, another build): the gyro as right stick
            f.target = "no player (gyro as right stick)";
            return f;
        }
        camera_ = find_camera();
        mode_ = find_mode();
        f.stick_pitch = mode_ == Mode::Stick;
        f.target = player_class_ + (camera_ ? " " + camera_class_ : std::string(" (pitch as right stick)"));
        if (auto z = zoom_fov()) f.zoom_fov = *z;
        return f;
    }

    void limit_turn(double& pitch, double& /*yaw*/) override {
        // The blend stops at -limit and +limit: the view's pitch limits.
        Pitch p;
        if (pitch == 0 || !read_pitch(p)) return;
        const double now = p.at(p.blend);
        pitch = std::clamp(now + pitch, p.at(-p.limit), p.at(p.limit)) - now;
    }

    bool apply(double pitch, double yaw) override {
        bool written = false;
        float q[4] = {};
        if (yaw != 0 && player_ && mem::guarded_copy(q, player_ + kQuat, sizeof(q)) &&
            std::abs(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] - 1.0f) <= 0.01f) {
            // q' = rotation about the vertical by the turn, then q. A positive quaternion angle turns the player left
            // (verified in game), so the gyro's yaw right is a negative angle.
            const double half = -yaw * kPi / 360.0;
            const float s = float(std::sin(half)), c = float(std::cos(half));
            const float out[4] = {c * q[0] + s * q[2], c * q[1] + s * q[3], c * q[2] - s * q[0], c * q[3] - s * q[1]};
            written = mem::guarded_store(player_ + kQuat, out, sizeof(out));
        }
        Pitch p;
        if (pitch != 0 && read_pitch(p)) {
            const float next = p.sign * float(p.solve(p.at(p.blend) + pitch));
            written = mem::guarded_store(p.store, &next, sizeof(next)) || written;
        }
        return written;
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        Pitch p;
        float q[4] = {};
        if (!read_pitch(p) || !mem::guarded_copy(q, player_ + kQuat, sizeof(q))) return false;
        pitch = p.at(p.blend);
        yaw = -2 * std::atan2(q[1], q[3]) * 180.0 / kPi;  // a yaw-only quaternion; + = right, as apply turns it
        camera = camera_;
        return true;
    }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (!player_) return "view=default (no player: gyro as right stick)";
        const char* pitch = mode_ == Mode::Scope  ? ", through a scope (yaw and pitch written)"
                            : mode_ == Mode::Aim  ? ", aiming (yaw and pitch written)"
                            : mode_ == Mode::Free ? " (yaw and pitch written)"
                                                  : " (yaw written, pitch as right stick)";
        return "view=default player " + player_class_ + (camera_ ? " camera " + camera_class_ : std::string()) + pitch;
    }

private:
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
    // running a uCameraWep or the player (a scope: scope_ set); else 0.
    uintptr_t find_camera() {
        scope_ = false;
        const uintptr_t ctrl = mem::rdp(player_ + kCameraCtrl);
        ctrl_ = ctrl && mem::rdp(ctrl + kCtrlOwner) == player_ ? ctrl : 0;
        const uintptr_t camera = ctrl_ ? mem::rdp(ctrl_ + kCtrlCamera) : 0;
        if (camera != checked_camera_) {
            checked_camera_ = camera;
            checked_sub_ = 0;
            sub_ok_ = false;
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
                    : camera_kind_ == CameraKind::Callback ? ": a callback camera, pitch written only through a scope"
                                                           : ": not a uCameraQFPS, pitch as right stick");
            } else {
                log("mt: no player camera (pitch as right stick)");
            }
        }
        if (camera_kind_ == CameraKind::Qfps) return camera;
        if (camera_kind_ != CameraKind::Callback) return 0;
        // The callback's sub-camera changes without the callback: a uCameraWep through some scopes, the player itself
        // through others (and for a frame or two on entering the first kind).
        const uintptr_t sub = mem::rdp(camera + kSubCamera);
        if (sub != checked_sub_) {
            checked_sub_ = sub;
            std::string cls = sub == player_ ? player_class_ : std::string();
            const bool ok = sub && (sub == player_ || is_a(sub, "uCameraWep", cls));
            if (ok != sub_ok_)
                log("mt: the callback camera runs %s (%s)%s", sub ? mem::module_offset(sub).c_str() : "nothing",
                    cls.empty() ? "no MT class" : cls.c_str(), ok ? ": a scope" : ": no scope, pitch as right stick");
            sub_ok_ = ok;
        }
        scope_ = sub_ok_;
        return scope_ ? camera : 0;
    }

    // Where the camera takes its pitch from this frame (the module's header comment): aiming (pose set 1) the player's
    // aim, in free look the blend while the stick adds into it, else the stick itself.
    Mode find_mode() {
        uint8_t set = 0, accumulates = 0;
        Mode mode = Mode::Stick;
        const char* why = "no player camera";
        if (camera_ && scope_) {
            mode = find_intel() ? Mode::Scope : Mode::Stick;
            why = "a scope, no uPlIntel";
        } else if (camera_ && mem::rd(camera_ + kPoseSet, set) && mem::rd(camera_ + kAccumulates, accumulates)) {
            if (set == 1) {
                mode = find_intel() ? Mode::Aim : Mode::Stick;
                why = "aiming, no uPlIntel";
            } else if (accumulates) {
                mode = Mode::Free;
            } else {
                why = "the camera's blend is the stick itself";
            }
        }
        if (mode != logged_mode_) {
            logged_mode_ = mode;
            if (mode == Mode::Scope) {
                log("mt: pitch: the player's aim through a scope (uPlIntel +0x6d8, %.1f degrees per unit, limit %.3f), "
                    "written", kScopeDegrees, aim_limit());
            } else if (mode == Mode::Aim) {
                log("mt: pitch: the player's aim (aiming: uPlIntel +0x6d8, limit %.3f), written", aim_limit());
            } else if (mode == Mode::Free) {
                log("mt: pitch: the camera's blend (free look: the stick adds into it), written");
            } else {
                log("mt: pitch as right stick (%s)", why);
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

    // The view's pitch, from the camera's poses (high, middle, low) or the scope's line, and where the game keeps the
    // blend; false if unreadable, not a usable pitch, or the pitch goes to the stick.
    bool read_pitch(Pitch& p) {
        if (mode_ == Mode::Stick) return false;
        const bool aim = mode_ != Mode::Free;
        p.scope = mode_ == Mode::Scope;
        p.store = aim ? intel_ + kIntelAim : camera_ + kBlend;
        p.sign = aim ? -1.0f : 1.0f;
        p.limit = aim ? aim_limit() : 1.0;
        float stored = 0;
        if (!mem::rd(p.store, stored) || !std::isfinite(stored)) return false;
        p.blend = std::clamp(double(p.sign * stored), -p.limit, p.limit);
        if (p.scope) return true;
        uint8_t set = 0;
        if (!mem::rd(camera_ + kPoseSet, set)) return false;
        if (!mem::guarded_copy(p.poses, camera_ + (set == 1 ? 0x3f0 : 0x480), sizeof(p.poses))) return false;
        // The view must look up as the blend rises (Pitch::solve's bisection), with real poses.
        const double low = p.at(-p.limit), mid = p.at(0), high = p.at(p.limit);
        return std::isfinite(low) && std::isfinite(high) && low < mid && mid < high;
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
        if (mode_ != Mode::Aim && mode_ != Mode::Scope) unzoomed_fov_ = current;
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
    uintptr_t ctrl_ = 0, checked_camera_ = 0, camera_ = 0, checked_sub_ = 0;
    CameraKind camera_kind_ = CameraKind::None;
    bool sub_ok_ = false, scope_ = false;
    std::string camera_class_;
    Mode mode_ = Mode::Stick, logged_mode_ = Mode::Stick;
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
