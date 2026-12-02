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
// The singleton's address and the offsets are this build's (Steam, PE timestamp 2018-01-09). Another build (a player's
// BH6.exe called PeekMessageW from +0xb2ef8e, this one from +0xb3555e) left that address empty: while it holds no
// sCamera, the exe's data is searched (every 5 s at most) for a pointer to an object of class sBioCamera (search_slot).
// Each step is checked through the class names (sCamera, uCameraCtrl, uPlayer, uCameraQFPS, uCameraWep*,
// uSmPlAircraft), so a build whose offsets differ finds no camera: the gyro rests.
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
constexpr uintptr_t kAiming = 0x2cc;          // uCameraQFPS: 2 while raising the weapon (about 0.27 s after L2), then 1 while aiming, 0 otherwise
constexpr uintptr_t kAimState = 0x2dc;        // uCameraQFPS: 0 standing, 3 knocked down, 2 aiming (either)
// Aiming while knocked down (on the ground, shooting): the uCameraQFPS's yaw and pitch, and the player's +0x4e9c..
// +0x4edc, are copies rewritten every frame. BH6.exe+0x645da0 copies the player's from its uPlIntel (+0xcb4..+0xccc to
// +0x4ecc..+0x4ed8); the aim's own values there take writes (write-tested on the ground).
constexpr uintptr_t kIntel = 0x4e50;           // player: its uPlIntel
constexpr uintptr_t kDownHeading = 0x4e9c;     // player: the view's heading, degrees (+ = left, as kYaw); read only
constexpr uintptr_t kDownAimYaw = 0xcc8;       // uPlIntel: the aim's yaw off the body, degrees (+ = left), -10..10; the
                                               // game turns the body by what a write puts beyond that
constexpr uintptr_t kDownAimPitch = 0xccc;     // uPlIntel: minus the pitch blend (kAim's curve; + = down)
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

    void configure() override {
        load_zoom_reference();
    }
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
        if (downed_) return apply_downed(pitch, yaw);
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
        if (downed_) {
            float blend = 0, heading = 0;
            if (!read_blend(blend) || !mem::rd(player_ + kDownHeading, heading) || !std::isfinite(heading)) return false;
            pitch = kAim.at(blend);
            yaw = -double(heading);
            camera = player_;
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
                : aiming_ && downed_ ? ", aiming knocked down (the uPlIntel's aim yaw and pitch written)"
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
            log("mt: sBioCamera at %s %s (%s)", mem::module_offset(slot_).c_str(), cameras_ok_ ? "found" : "NOT found",
                cls.empty() ? "no MT class" : cls.c_str());
        }
        if (!cameras_ok_) search_slot();
        ctrl_ = cameras_ok_ ? mem::rdp(cameras + kFirstCtrl) : 0;
        const uintptr_t player = ctrl_ ? mem::rdp(ctrl_ + kCtrlOwner) : 0;
        player_ = player;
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
        aiming_ = scope_ || (mem::rd(qfps_ + kAiming, aiming) && (aiming == 1 || aiming == 2));
        // On the ground: state 3, out of the aim (knocked down) or during it (a dodge or a slide while aiming drops the
        // player prone, 2 -> 3). Kept through the aim (a knocked-down aim reads 2, as standing) and a scope; cleared
        // only out of the aim.
        uint8_t state = 0;
        if (mem::rd(qfps_ + kAimState, state)) {
            if (state == 3)
                downed_ = true;
            else if (!aiming_)
                downed_ = false;
        }
        if (downed_ != logged_downed_) {
            logged_downed_ = downed_;
            log("mt: %s", downed_ ? "knocked down: the uPlIntel's aim yaw and pitch written while aiming"
                                  : "standing: the uCameraQFPS's yaw and pitch written while aiming");
        }
        if (aiming_ != logged_aiming_) {
            logged_aiming_ = aiming_;
            log("mt: %s", aiming_ ? "aiming: gyro on" : "not aiming (free look): gyro off");
        }
        return qfps_;
    }

    // Another build keeps the singleton's pointer elsewhere: the dwords of the exe's data that point to an object of
    // class sBioCamera (its vtable in the exe). Other globals hold it for a while too and go stale (a test found two,
    // later pointing at a uModel and a cFSMOrder), so the slot is the one the exe's code names most often (the
    // singleton is read from dozens of places). Every 5 s at most, until the singleton exists.
    void search_slot() {
        const ULONGLONG now = GetTickCount64();
        if (now < next_search_) return;
        next_search_ = now + 5000;
        const auto exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(exe);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(exe + dos->e_lfanew);
        const uintptr_t exe_end = exe + nt->OptionalHeader.SizeOfImage;
        std::vector<uintptr_t> slots;
        std::vector<uint32_t> chunk;
        for (const mem::Range& r : mem::writable_sections()) {
            if (r.begin < exe || r.begin >= exe_end) continue;  // the exe's own data
            for (uintptr_t at = r.begin; at + 4 <= r.end; at += chunk.size() * 4) {
                chunk.resize(std::min<size_t>((r.end - at) / 4, 0x10000));
                if (!mem::guarded_copy(chunk.data(), at, chunk.size() * 4)) continue;
                for (size_t i = 0; i < chunk.size(); ++i) {
                    const uintptr_t object = chunk[i];
                    if (!mem::plausible(object) || (object >= exe && object < exe_end)) continue;  // heap objects only
                    const uintptr_t vtable = mem::rdp(object);
                    if (vtable < exe || vtable >= exe_end || dti_name(dti_of(object)) != "sBioCamera") continue;
                    slots.push_back(at + i * 4);  // all of them: stale copies can outnumber the slot
                }
            }
        }
        if (slots.empty()) {
            if (!search_logged_) log("mt: no pointer to an sBioCamera in the exe's data yet (searched every 5 s)");
            search_logged_ = true;
            return;
        }
        std::sort(slots.begin(), slots.end());
        const std::vector<size_t> refs = code_references(exe, slots);
        const size_t best = size_t(std::max_element(refs.begin(), refs.end()) - refs.begin());
        // None named in code: only stale copies so far (a player's build picked such a copy, an array at
        // +0x140d070, and had no camera for half a minute, until that copy went stale); searched again.
        if (refs[best] == 0) {
            if (!search_logged_)
                log("mt: only pointers to an sBioCamera the exe's code never names yet, %zu (searched every 5 s)",
                    slots.size());
            search_logged_ = true;
            return;
        }
        if (slots[best] == slot_) return;
        std::string all;
        for (size_t i = 0; i < slots.size(); ++i)
            all += (i ? ", " : "") + mem::module_offset(slots[i]) + " (" + std::to_string(refs[i]) + ")";
        log("mt: sBioCamera's pointer found at %s by search, the most named in code of %s (this build's exe+0x%x "
            "holds none: another build of BH6.exe)",
            mem::module_offset(slots[best]).c_str(), all.c_str(), unsigned(kCamerasRva));
        slot_ = slots[best];
        checked_cameras_ = 0;  // checked and logged on the next frame
    }

    // How often the exe's code names each address as a 32-bit operand (mov reg, [slot] and the like). The slots are sorted,
    // looked up by binary search (there can be many).
    static std::vector<size_t> code_references(uintptr_t exe, const std::vector<uintptr_t>& slots) {
        std::vector<size_t> refs(slots.size(), 0);
        std::vector<uint8_t> chunk;
        for (const mem::Range& r : mem::code_sections(exe)) {
            for (uintptr_t at = r.begin; at + 4 <= r.end;) {
                const size_t n = std::min<size_t>(r.end - at, 0x100000);
                chunk.resize(n);
                if (mem::guarded_copy(chunk.data(), at, n))
                    for (size_t i = 0; i + 4 <= n; ++i) {
                        uint32_t value = 0;
                        std::memcpy(&value, &chunk[i], 4);
                        if (value < slots.front() || value > slots.back()) continue;
                        const auto it = std::lower_bound(slots.begin(), slots.end(), uintptr_t(value));
                        if (it != slots.end() && *it == value) ++refs[size_t(it - slots.begin())];
                    }
                at += n > 3 ? n - 3 : n;  // overlap 3 bytes so no operand is split between chunks
            }
        }
        return refs;
    }

    // The helicopter's rotation, a unit quaternion.
    bool read_quat(Quat& q) const {
        if (!aircraft_ || !mem::guarded_copy(q.data(), aircraft_ + kQuat, sizeof(q))) return false;
        const double norm = double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3];
        return std::isfinite(norm) && std::abs(norm - 1) <= 0.01;
    }

    uintptr_t intel() const { return player_ ? mem::rdp(player_ + kIntel) : 0; }

    bool apply_downed(double pitch, double yaw) {
        const uintptr_t aim = intel();
        bool written = false;
        float offset = 0;
        if (yaw != 0 && aim && mem::rd(aim + kDownAimYaw, offset) && std::isfinite(offset)) {
            const float out = float(offset - yaw);  // + = left: the gyro's right lowers it; the game turns the body past 10
            written = mem::guarded_store(aim + kDownAimYaw, &out, sizeof(out));
        }
        float blend = 0;
        if (pitch != 0 && aim && read_blend(blend)) {
            const float out = -float(solve(kAim, kAim.at(blend) + pitch));
            written = mem::guarded_store(aim + kDownAimPitch, &out, sizeof(out)) || written;
        }
        return written;
    }

    // The aim's pitch blend, -1..1 (+ = up): the uCameraQFPS's, or the uPlIntel's (negated) while knocked down.
    bool read_blend(float& blend) const {
        if (aircraft_ || !camera_) return false;
        if (downed_) {
            const uintptr_t aim = intel();
            if (!aim || !mem::rd(aim + kDownAimPitch, blend) || !std::isfinite(blend)) return false;
            blend = -blend;
        } else if (!mem::rd(camera_ + kPitch, blend) || !std::isfinite(blend)) {
            return false;
        }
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
    ULONGLONG next_search_ = 0;
    bool search_logged_ = false;
    uintptr_t ctrl_ = 0, checked_ctrl_ = 0, checked_player_ = 0, checked_running_ = 0, checked_sub_ = 0, qfps_ = 0, aircraft_ = 0;
    uintptr_t camera_ = 0, player_ = 0;
    bool scope_ = false, aiming_ = false, logged_aiming_ = false, downed_ = false, logged_downed_ = false;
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
