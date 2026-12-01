// Capcom's MT Framework, 32-bit: Resident Evil 6 (Steam, BH6.exe; MODLOG 2026-11-26).
//
// RE6 keeps the view's yaw and pitch in the gameplay camera itself (RE5 turns the player: mt_engine.cpp). The sBioCamera
// singleton (< sCamera) holds the first viewport's uCameraCtrl at +0x34; the uCameraCtrl's +0x80 is its character (a
// uPlayer: Leon, Helena, Ada, ...; sPlayer's slots differ per campaign, so the player is taken from the camera) and its
// +0x1b0 the camera it runs, a uCameraQFPS in gameplay. The uCameraQFPS keeps:
// - +0x294: the yaw, radians in -pi..pi; the view's atan2(x, z) direction (uCameraCtrl eye +0x50, target +0x70) is this
//   angle, so a positive change turns the view left (as RE5's quaternion). +0x29c is a copy the game rewrites.
// - +0x290: the pitch, a blend in -1..1 (+ up), the stick adding into it; +0x298 is a copy the game rewrites. While
//   aiming (L2, +0x2cc = 1) the view's pitch is a quadratic in it, fitted on still frames with Ada: -5.35 b^2 + 59.15 b
//   + 4.62 degrees (-60.3 at -1, 58.5 at +1, 0.56 rms).
// Write tests in free look and while aiming: both values are kept and the view follows them. The rendered vertical FOV
// is uCameraCtrl +0x4c (37 in free look, 33 aiming) and feeds zoom compensation.
//
// The gyro turns the view only while aiming (L2, a scope) and in the helicopter, as in RE5 (mt_engine.cpp): in free
// look fast turns can break some of the game's mechanics, so there the gyro rests (no gameplay view), as with every
// camera below that is not one of these. Free look's pitch curve is in MODLOG.
//
// Through a scope the uCameraCtrl runs a uCameraCallback whose +0x1b8 is a uCameraWep00 (or another uCameraWep*): the
// uCameraQFPS behind it (uCameraCtrl +0x1b8) still holds the view's yaw and pitch, +0x2cc = 1, the view following the
// blend at the aim's slope (58.5 degrees per unit, 0.14 rms; FOV 6.4); write tests kept. Every other camera
// (cutscenes, events, other vehicles) has no gameplay view: the gyro rests.
//
// A helicopter (Ada's Harrier: a uCameraCallback running the aircraft, uSm5060 < uSmPlHarrier < uSmPlAircraft): the
// stick turns the aircraft itself. Its uCoord quaternion (+0x60, RE6's layout; position +0x50) is the view's source:
// write tests kept a world rotation about the vertical (+15 degrees turned the view 14.2) and one about its own side
// axis (+10 lowered the view 9.9). The game clamps the nose's pitch to +-30 degrees; the view looks 12 below it (0.4
// rms). The pitch it reports at +0x3558 is read back from the camera (BH6.exe+0xb74638), a copy. Its machine gun (L2)
// zooms 50 -> 20 degrees and still turns the aircraft (recorded: pitch -43..17, yaw over 30 degrees, the crosshair
// also moving on the screen): the same writes, with zoom compensation against the helicopter's widest FOV.
//
// The singleton's address and the offsets are this build's; each step is checked through the class names (sCamera,
// uCameraCtrl, uPlayer, uCameraQFPS, uCameraWep*, uSmPlAircraft), so another build finds no camera: the gyro rests.
// Only the first viewport is read (split screen untested).
#include "mt.hpp"
#include "mt_dti.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>

namespace gyro4all::mt {

namespace {

constexpr uintptr_t kCamerasRva = 0x146e23c;  // BH6.exe: the sBioCamera singleton's pointer
constexpr uintptr_t kFirstCtrl = 0x34;        // sBioCamera: the first viewport's uCameraCtrl
constexpr uintptr_t kCtrlOwner = 0x80;        // uCameraCtrl: its character
constexpr uintptr_t kCtrlCamera = 0x1b0;      // uCameraCtrl: the camera it runs
constexpr uintptr_t kCtrlQfps = 0x1b8;       // uCameraCtrl: its uCameraQFPS, also while another camera runs
constexpr uintptr_t kSubCamera = 0x1b8;      // uCameraCallback: the camera it runs (a uCameraWep* through a scope)
constexpr uintptr_t kFov = 0x4c;              // uCameraCtrl: the rendered vertical FOV, degrees
constexpr uintptr_t kPitch = 0x290;           // uCameraQFPS: the pitch, a blend in -1..1
constexpr uintptr_t kYaw = 0x294;             // uCameraQFPS: the yaw, radians
constexpr uintptr_t kAiming = 0x2cc;          // uCameraQFPS: 1 while aiming
constexpr uintptr_t kQuat = 0x60;             // uCoord (RE6): rotation quaternion (x, y, z, w); position at +0x50
constexpr double kAircraftPitchLimit = 30;    // the aircraft's nose pitch, degrees (the game's clamp)
constexpr double kAircraftViewBelow = 12;     // the helicopter's view looks this far below the aircraft's nose
constexpr double kPi = 3.14159265358979323846;

using Quat = std::array<float, 4>;  // x, y, z, w

Quat multiply(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}

// A rotation by `degrees` about the x (0) or y (1) axis.
Quat axis_rotation(int axis, double degrees) {
    const double half = degrees * kPi / 360.0;
    Quat q = {0, 0, 0, float(std::cos(half))};
    q[axis] = float(std::sin(half));
    return q;
}

// The aircraft's nose (its local +z): pitch (degrees, + up) and atan2(x, z) heading (degrees, + = left).
void nose(const Quat& q, double& pitch, double& heading) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const double fx = 2 * (x * z + w * y), fy = 2 * (y * z - w * x), fz = 1 - 2 * (x * x + y * y);
    pitch = std::atan2(fy, std::hypot(fx, fz)) * 180.0 / kPi;
    heading = std::atan2(fx, fz) * 180.0 / kPi;
}

// The view's pitch (degrees, + up) at a blend: a * b^2 + b1 * b + c.
struct PitchCurve {
    double a, b1, c;
    double at(double b) const { return (a * b + b1) * b + c; }
};
constexpr PitchCurve kAim{-5.35, 59.15, 4.62};  // aiming and through a scope

// The blend in -1..1 whose pitch is `pitch` (the curve rises over -1..1).
double solve(const PitchCurve& curve, double pitch) {
    double lo = -1, hi = 1;
    for (int i = 0; i < 40; ++i) {
        const double mid = (lo + hi) / 2;
        (curve.at(mid) < pitch ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}

class Re6Engine final : public Engine {
public:
    const char* name() const override { return "MTFrameworkRE6"; }

    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        const std::wstring file = exe_path.substr(slash == std::wstring::npos ? 0 : slash + 1);
        return _wcsicmp(file.c_str(), L"BH6.exe") == 0;
    }

    void configure() override { load_zoom_reference(); }
    void settings_changed() override { load_zoom_reference(); }
    std::vector<ViewInfo> views() const override { return {{1, "Aim only", 0, true}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        f.in_game = true;
        camera_ = find_camera();
        if (!camera_) {
            f.target = "no gameplay camera (gyro off)";  // menus, cutscenes, other cameras, another build
            return f;
        }
        f.target = player_class_ + " " + camera_class_;
        // Also out of the aim: it learns the unzoomed FOV there.
        if (auto z = aircraft_ ? aircraft_zoom_fov() : zoom_fov()) f.zoom_fov = *z;
        if (!aircraft_ && !aiming_) {
            f.target += " (not aiming: gyro off)";
            return f;
        }
        f.view_id = 1;
        return f;
    }

    void limit_turn(double& pitch, double& /*yaw*/) override {
        if (aircraft_) {
            Quat q;
            double now = 0, heading = 0;
            if (pitch == 0 || !read_quat(q)) return;
            nose(q, now, heading);
            pitch = std::clamp(now + pitch, -kAircraftPitchLimit, kAircraftPitchLimit) - now;
            return;
        }
        float blend = 0;
        if (pitch == 0 || !read_blend(blend)) return;
        const double now = kAim.at(blend);
        pitch = std::clamp(now + pitch, kAim.at(-1), kAim.at(1)) - now;
    }

    bool apply(double pitch, double yaw) override {
        if (aircraft_) {
            // The helicopter turns itself: a world rotation about the vertical for the yaw (a positive angle turns
            // left), then one about its own side axis for the pitch (a positive angle lowers the nose).
            Quat q;
            if ((yaw == 0 && pitch == 0) || !read_quat(q)) return false;
            const Quat out = multiply(multiply(axis_rotation(1, -yaw), q), axis_rotation(0, -pitch));
            return mem::guarded_store(aircraft_ + kQuat, out.data(), sizeof(out));
        }
        bool written = false;
        float angle = 0;
        if (yaw != 0 && camera_ && mem::rd(camera_ + kYaw, angle) && std::isfinite(angle)) {
            // A positive angle turns the view left: the gyro's yaw right is a smaller angle. Kept in -pi..pi.
            double next = angle - yaw * kPi / 180.0;
            next = std::remainder(next, 2 * kPi);
            const float out = float(next);
            written = mem::guarded_store(camera_ + kYaw, &out, sizeof(out));
        }
        float blend = 0;
        if (pitch != 0 && read_blend(blend)) {
            const float out = float(solve(kAim, kAim.at(blend) + pitch));
            written = mem::guarded_store(camera_ + kPitch, &out, sizeof(out)) || written;
        }
        return written;
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        if (aircraft_) {
            Quat q;
            double heading = 0;
            if (!read_quat(q)) return false;
            nose(q, pitch, heading);
            pitch -= kAircraftViewBelow;
            yaw = -heading;  // + = right, as apply turns it
            camera = aircraft_;
            return true;
        }
        float blend = 0, angle = 0;
        if (!read_blend(blend) || !mem::rd(camera_ + kYaw, angle) || !std::isfinite(angle)) return false;
        pitch = kAim.at(blend);
        yaw = -double(angle) * 180.0 / kPi;  // + = right, as apply turns it
        camera = camera_;
        return true;
    }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (!camera_) return "view=none (no gameplay camera: gyro off)";
        const bool on = aircraft_ || aiming_;
        return std::string(on ? "view=aim" : "view=none") + " player " + player_class_ + " camera " + camera_class_ +
               (aircraft_ ? ", a helicopter (its rotation written)"
                : scope_  ? ", through a scope (yaw and pitch written)"
                : aiming_ ? ", aiming (yaw and pitch written)"
                          : " (not aiming: gyro off)");
    }

private:
    // The first viewport's uCameraQFPS (sBioCamera +0x34 -> uCameraCtrl -> +0x1b0), its character a uPlayer, or through
    // a scope the uCameraCtrl's +0x1b8 (the uCameraQFPS behind the uCameraCallback that runs a uCameraWep*); else 0.
    uintptr_t find_camera() {
        if (!slot_) slot_ = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + kCamerasRva;
        const uintptr_t cameras = mem::rdp(slot_);
        if (cameras != checked_cameras_) {  // checked again when the singleton changes (none before it exists)
            checked_cameras_ = cameras;
            std::string cls;
            cameras_ok_ = cameras && is_a(cameras, "sCamera", cls);
            log("mt: sBioCamera at exe+0x%x %s (%s)", unsigned(kCamerasRva), cameras_ok_ ? "found" : "NOT found",
                cls.empty() ? "no MT class" : cls.c_str());
        }
        ctrl_ = cameras_ok_ ? mem::rdp(cameras + kFirstCtrl) : 0;
        const uintptr_t player = ctrl_ ? mem::rdp(ctrl_ + kCtrlOwner) : 0;
        const uintptr_t running = player ? mem::rdp(ctrl_ + kCtrlCamera) : 0;
        // A callback camera's sub-camera changes without the callback (RE5): read every frame.
        const uintptr_t sub = running ? mem::rdp(running + kSubCamera) : 0;
        if (ctrl_ != checked_ctrl_ || player != checked_player_ || running != checked_running_ || sub != checked_sub_) {
            checked_ctrl_ = ctrl_;
            checked_player_ = player;
            checked_running_ = running;
            checked_sub_ = sub;
            std::string ctrl_class, cls, sub_class;
            qfps_ = 0;
            aircraft_ = 0;
            aircraft_fov_ = 0;
            scope_ = false;
            if (running && is_a(ctrl_, "uCameraCtrl", ctrl_class) && is_a(player, "uPlayer", player_class_)) {
                if (is_a(running, "uCameraQFPS", cls)) {
                    qfps_ = running;
                } else if (is_a(running, "uCameraCallback", cls) && sub) {
                    // Through a scope: a uCameraWep00, uCameraWep01, ... (no common parent but uCameraBase).
                    is_a(sub, "uCameraBase", sub_class);
                    const uintptr_t behind = mem::rdp(ctrl_ + kCtrlQfps);
                    std::string behind_class;
                    if (sub_class.rfind("uCameraWep", 0) == 0 && is_a(behind, "uCameraQFPS", behind_class)) {
                        qfps_ = behind;
                        scope_ = true;
                    } else if (is_a(sub, "uSmPlAircraft", sub_class)) {
                        aircraft_ = sub;  // a helicopter the player flies or guns (uSm5060 < uSmPlHarrier)
                    }
                }
            }
            camera_class_ = scope_ || aircraft_ ? cls + " " + sub_class : cls;
            if (running)
                log("mt: camera %s (%s%s%s) of %s (%s)%s", mem::module_offset(running).c_str(), cls.c_str(),
                    sub_class.empty() ? "" : " running ", sub_class.c_str(), mem::module_offset(player).c_str(),
                    player_class_.c_str(),
                    aircraft_ ? ": a helicopter, its rotation written"
                    : scope_  ? ": a scope, the uCameraQFPS behind it written"
                    : qfps_   ? ": yaw and pitch written while aiming"
                            : ": not the gameplay camera, gyro off");
            else
                log("mt: no gameplay camera (gyro off)");
        }
        if (aircraft_) {
            aiming_ = false;
            return aircraft_;
        }
        if (!qfps_) return 0;
        uint8_t aiming = 0;
        aiming_ = scope_ || (mem::rd(qfps_ + kAiming, aiming) && aiming == 1);
        if (aiming_ != logged_aiming_) {
            logged_aiming_ = aiming_;
            log("mt: %s", aiming_ ? "aiming: gyro on" : "not aiming (free look): gyro off");
        }
        return qfps_;
    }

    // The helicopter's rotation, a unit quaternion.
    bool read_quat(Quat& q) const {
        if (!aircraft_ || !mem::guarded_copy(q.data(), aircraft_ + kQuat, sizeof(q))) return false;
        const double norm = double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3];
        return std::isfinite(norm) && std::abs(norm - 1) <= 0.01;
    }

    bool read_blend(float& blend) const {
        if (aircraft_ || !camera_ || !mem::rd(camera_ + kPitch, blend) || !std::isfinite(blend)) return false;
        blend = std::clamp(blend, -1.0f, 1.0f);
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

    // The rendered vertical FOV (uCameraCtrl +0x4c) against the unzoomed one, for GyroLib's zoom compensation.
    std::optional<ZoomFov> zoom_fov() {
        float current = 0;
        if (!mem::rd(ctrl_ + kFov, current) || !fov::is_valid(current)) return std::nullopt;
        if (!aiming_) unzoomed_fov_ = current;
        const double reference = zoom_reference_fov_ > 0
                                     ? fov::vertical_from_horizontal(zoom_reference_fov_, fov::game_window_aspect())
                                     : unzoomed_fov_;
        if (!fov::is_valid(reference)) return std::nullopt;
        return ZoomFov{current, reference};
    }

    // The helicopter's zoom (L2, its machine gun: 50 -> 20 degrees) against its widest FOV seen since it took the view.
    std::optional<ZoomFov> aircraft_zoom_fov() {
        float current = 0;
        if (!mem::rd(ctrl_ + kFov, current) || !fov::is_valid(current)) return std::nullopt;
        aircraft_fov_ = std::max(aircraft_fov_, double(current));
        return ZoomFov{current, aircraft_fov_};
    }

    uintptr_t slot_ = 0, checked_cameras_ = 0;
    bool cameras_ok_ = false;
    uintptr_t ctrl_ = 0, checked_ctrl_ = 0, checked_player_ = 0, checked_running_ = 0, checked_sub_ = 0, qfps_ = 0, aircraft_ = 0;
    uintptr_t camera_ = 0;
    bool scope_ = false, aiming_ = false, logged_aiming_ = false;
    std::string player_class_, camera_class_;
    double zoom_reference_fov_ = 0;  // ZoomReferenceFOV=, horizontal degrees; 0 = the FOV out of the aim
    double unzoomed_fov_ = 0;
    double aircraft_fov_ = 0;  // the helicopter's widest FOV since it took the view
};

}  // namespace

Engine& re6_engine() {
    static Re6Engine e;
    return e;
}

}  // namespace gyro4all::mt
