// PlatinumGames' engine, 32-bit: Vanquish (2017 PC port, Vanquish.exe, D3D9, data in data\*.cpk; MODLOG 2026-11-28,
// found with camtrace in the build whose PE timestamp is 0x591EF281). The exe has a fixed image base and plain code.
//
// The camera: a static C++ object at exe+0xbd93f0 (the render camera: view matrix +0x130, eye +0x230, look-at +0x240,
// FOV +0x114). Its update builds the goal eye and look-at from the followed node and offsets rotated by the view angles,
// and eases the eye and look-at toward them. The angles (float radians; x pitch, growing looking up; y yaw, growing
// turning left; z 0) live at +0x2bd0: the source, a write there is kept and the view follows. +0x2be0 eases toward them
// within a few frames; the gyro turns both, so its turn isn't delayed by that easing. Zoom compensation reads the
// camera's vertical FOV (+0x2af4, float radians, 45 degrees unzoomed; the render camera's +0x114 copies it) against 45
// degrees or ZoomReferenceFOV=.
//
// The camera's mode (+0x2c20, int; the camera's update copies it to +0x2c24): 0 = the orbit camera above (also when
// aiming), 2 = a camera that follows a node of the scene (the mounted machine gun turret: the character turns the
// turret, the view follows its bone, the angles above don't move it); the code also tests 4. The gyro turns the angles
// in mode 0; in other modes it goes to the game as right-stick input (the core's stick fallback), except on the turret.
//
// The turret: its object (heap, no static pointer to it) keeps its own angles, float radians: +0x6d84 pitch (clamped by
// the game) and +0x6d88 yaw (grows turning left, clamped at 70 degrees each side). The player's turret input (exe+0x152f65
// on, the right stick of the game's pad object exe+0xbd8078 +0x18/+0x1c) adds the stick to them through two thiscall
// methods with one float argument (ret 4): exe+0x4a1580 (pitch, called from exe+0x1530f4) and exe+0x4a1650 (yaw, from
// exe+0x153107). Both are hooked: called from those two places, the gyro's pending turn goes into the angle right before
// the method adds the stick and applies the game's own limits. The input chain to there: XInput pad 0 -> pad array
// exe+0xd334b0 (0x30 per pad, sticks scaled to +-1000, right stick +0x18) -> its copy exe+0xd33570 -> exe+0xbd8078.
//
// Aiming (L2): during the aim-in transition (under half a second) a player state method (exe+0x13c980, thiscall, four
// stack arguments, ret 0x10) sets the angles itself, from a point it aims at: the direction to [this+0x110] (one branch,
// stores at exe+0x13daea/0x13db12) or [this+0x15b0] (the other, exe+0x13dd75/0x13dd9d). That point eases toward a target
// which follows the camera, so a turn written into the angles is lost (the point pulls them back), and one added after
// each of the method's writes is counted again through the target. The method is hooked: while it sets the angles, the
// gyro's turn is turned into both points instead (about the view's origin, found from the angles and the player's
// position [[this+0x40]+0x50]), right before the method runs, once each turn. In cover (L2 and R2) a second method does
// the same (exe+0x13ddc0, same signature, points and branches; its [this+0x15b0] branch runs on a timer, 1 to 3 s): it
// gets the same hook.
#include "platinum.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>
#include <intrin.h>

#include <cmath>
#include <cstdint>
#include <atomic>
#include <cstring>
#include <format>
#include <mutex>
#include <string>

namespace gyro4all::platinum {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

constexpr double kPi = 3.14159265358979323846;
constexpr DWORD kBuildTimestamp = 0x591EF281;
// exe-relative, in the camera object at exe+0xbd93f0: the angles (+0x2bd0), their eased copy (+0x2be0), the FOV (+0x2af4).
constexpr uintptr_t kAngles = 0xBDBFC0, kEasedAngles = 0xBDBFD0, kFov = 0xBDBEE4, kMode = 0xBDC010;
// The gyro keeps the pitch within this (radians, 74 degrees); the game's own limit is not known yet.
constexpr float kMaxPitch = 1.3f;
constexpr double kDefaultFov = 45;  // vertical degrees, the unzoomed reference without ZoomReferenceFOV=
// The aim transition's player state methods and the start of their code (push ebp; mov ebp,esp; and esp,-16;
// sub esp,94h / 84h; mov eax,[exe+0xb59618] (the stack cookie)): the free one and the one in cover (exe+0x13ddc0, the
// same aim points and branches, plus one more writing the angles at exe+0x13e407/0x13e466).
constexpr uintptr_t kAimStateMethod = 0x13C980, kCoverAimStateMethod = 0x13DDC0;
constexpr uint8_t kAimStateCode[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0x94, 0x00, 0x00, 0x00, 0xA1};
constexpr uint8_t kCoverAimStateCode[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0x84, 0x00, 0x00, 0x00, 0xA1};
constexpr ULONGLONG kOverrideMs = 100;
// A yaw no game writes (a quiet NaN with a payload): left in place by the method when it didn't set the angles.
constexpr uint32_t kYawSentinel = 0x7FC0A5A5;
// The turret's angle methods, the start of their code (the absolute address is exe+0xb0015c, the image base is fixed),
// and the return addresses of the player's turret input calls.
constexpr uintptr_t kTurretPitchMethod = 0x4A1580, kTurretYawMethod = 0x4A1650;
constexpr uint8_t kTurretPitchCode[] = {0xF3, 0x0F, 0x10, 0x0D, 0x5C, 0x01, 0xF0, 0x00, 0x56, 0x8B, 0xF1};
constexpr uint8_t kTurretYawCode[] = {0x51, 0xF3, 0x0F, 0x10, 0x15, 0x5C, 0x01, 0xF0, 0x00, 0x56, 0x8B, 0xF1};
constexpr uintptr_t kTurretPitchCaller = 0x1530F9, kTurretYawCaller = 0x15310C;
constexpr uintptr_t kTurretPitch = 0x6D84, kTurretYaw = 0x6D88;  // in the turret object
constexpr int32_t kTurretMode = 2;

uintptr_t exe_base() { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)); }

DWORD exe_timestamp() {
    const uintptr_t base = exe_base();
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return nt->FileHeader.TimeDateStamp;
}

bool sane_angles(const float a[2]) {
    return std::isfinite(a[0]) && std::isfinite(a[1]) && std::fabs(a[0]) < 3.2f && std::fabs(a[1]) < 1.0e4f;
}

// The gyro's turn not yet given to the aim transition (radians, the game's senses), and when the method last set the
// angles.
std::mutex g_lock;
float g_offset_pitch = 0, g_offset_yaw = 0;
std::atomic<ULONGLONG> g_override_tick{0};
std::atomic<uint32_t> g_overrides{0};

// The gyro's turn not yet given to the turret (radians, the game's senses), and when the player's turret input last ran.
float g_turret_pitch = 0, g_turret_yaw = 0;
std::atomic<ULONGLONG> g_turret_tick{0};

using TurretAngle_t = void(__fastcall*)(void* self, void* edx, float delta);
TurretAngle_t g_turret_pitch_fn = nullptr, g_turret_yaw_fn = nullptr;

// Adds a pending turn to the turret's angle at +field when the player's input calls, before the method adds the stick
// and applies the game's limits.
void turret_add(void* self, uintptr_t field, uintptr_t caller, uintptr_t expected, float& pending) {
    if (caller != exe_base() + expected) return;
    g_turret_tick = GetTickCount64();
    float turn = 0;
    {
        std::lock_guard<std::mutex> l(g_lock);
        turn = pending, pending = 0;
    }
    float angle = 0;
    const uintptr_t at = reinterpret_cast<uintptr_t>(self) + field;
    if (turn != 0 && mem::rd(at, angle) && std::isfinite(angle)) {
        angle += turn;
        mem::guarded_store(at, &angle, sizeof angle);
    }
}

void __fastcall hk_turret_pitch(void* self, void* edx, float delta) {
    turret_add(self, kTurretPitch, reinterpret_cast<uintptr_t>(_ReturnAddress()), kTurretPitchCaller, g_turret_pitch);
    g_turret_pitch_fn(self, edx, delta);
}

void __fastcall hk_turret_yaw(void* self, void* edx, float delta) {
    turret_add(self, kTurretYaw, reinterpret_cast<uintptr_t>(_ReturnAddress()), kTurretYawCaller, g_turret_yaw);
    g_turret_yaw_fn(self, edx, delta);
}

using AimState_t = void(__fastcall*)(void* self, void* edx, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
AimState_t g_aim_state = nullptr, g_cover_aim_state = nullptr;

// The game's view direction for its angles (pitch up, yaw growing turning left; x, y up, z).
void view_dir(float pitch, float yaw, float d[3]) {
    d[0] = -std::sin(yaw) * std::cos(pitch), d[1] = std::sin(pitch), d[2] = -std::cos(yaw) * std::cos(pitch);
}

// Turns point p about origin o by the turn (radians, the game's senses), pitch kept within kMaxPitch.
void turn_point(float p[3], const float o[3], float dpitch, float dyaw) {
    const float v[3] = {p[0] - o[0], p[1] - o[1], p[2] - o[2]};
    const float flat = std::sqrt(v[0] * v[0] + v[2] * v[2]), r = std::sqrt(flat * flat + v[1] * v[1]);
    if (!(r > 1e-3f)) return;
    const float yaw = std::atan2(-v[0], -v[2]) + dyaw;
    const float pitch = std::fmax(-kMaxPitch, std::fmin(kMaxPitch, std::atan2(v[1], flat) + dpitch));
    float d[3];
    view_dir(pitch, yaw, d);
    for (int i = 0; i < 3; ++i) p[i] = o[i] + r * d[i];
}

// Runs on the game's update thread, as the camera update does. A pending turn during a transition goes into the aim
// points first. The yaw gets a sentinel: still there afterwards, the method didn't set the angles (the saved yaw goes
// back, the points too, and a pending turn goes straight into the angles); otherwise it did.
void aim_state(AimState_t original, void* self, void* edx, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    const uintptr_t me = reinterpret_cast<uintptr_t>(self), angles = exe_base() + kAngles;
    float dpitch = 0, dyaw = 0;
    {
        std::lock_guard<std::mutex> l(g_lock);
        dpitch = g_offset_pitch, dyaw = g_offset_yaw;
        g_offset_pitch = g_offset_yaw = 0;
    }
    float view[2] = {}, pos[3] = {}, pa[3] = {}, pb[3] = {}, saved_a[3] = {}, saved_b[3] = {};
    bool turned = false;
    if ((dpitch != 0 || dyaw != 0) && mem::guarded_copy(view, angles, sizeof view) && sane_angles(view) &&
        mem::guarded_copy(pos, mem::rdp(me + 0x40) + 0x50, sizeof pos) && mem::guarded_copy(pa, me + 0x110, sizeof pa) &&
        mem::guarded_copy(pb, me + 0x15b0, sizeof pb) && std::isfinite(pa[0] + pa[1] + pa[2] + pb[0] + pb[1] + pb[2])) {
        // The view's origin: back from the point along the view, as far as the point is from the player (flat).
        float dir[3];
        view_dir(view[0], view[1], dir);
        const float flat = std::hypot(pa[0] - pos[0], pa[2] - pos[2]) / std::fmax(0.2f, std::cos(view[0]));
        const float o[3] = {pa[0] - flat * dir[0], pa[1] - flat * dir[1], pa[2] - flat * dir[2]};
        std::memcpy(saved_a, pa, sizeof pa), std::memcpy(saved_b, pb, sizeof pb);
        turn_point(pa, o, dpitch, dyaw);
        turn_point(pb, o, dpitch, dyaw);
        turned = mem::guarded_store(me + 0x110, pa, sizeof pa) && mem::guarded_store(me + 0x15b0, pb, sizeof pb);
    }
    float saved = 0;
    const bool armed = mem::rd(angles + 4, saved) && mem::guarded_store(angles + 4, &kYawSentinel, sizeof kYawSentinel);
    original(self, edx, a, b, c, d);
    if (!armed) return;
    uint32_t now_bits = 0;
    mem::rd(angles + 4, now_bits);
    if (now_bits != kYawSentinel) {  // the method set the angles (from the turned points)
        g_override_tick = GetTickCount64();
        ++g_overrides;
        return;
    }
    mem::guarded_store(angles + 4, &saved, sizeof saved);
    if (dpitch == 0 && dyaw == 0) return;
    if (turned) mem::guarded_store(me + 0x110, saved_a, sizeof saved_a), mem::guarded_store(me + 0x15b0, saved_b, sizeof saved_b);
    float v[2], e[2];  // the transition is over: the turn goes into the angles, as apply() does
    if (mem::guarded_copy(v, angles, sizeof v) && sane_angles(v) && mem::guarded_copy(e, exe_base() + kEasedAngles, sizeof e) &&
        sane_angles(e)) {
        const float p = std::fmax(-kMaxPitch, std::fmin(kMaxPitch, v[0] + dpitch)), applied = p - v[0];
        v[0] = p, v[1] += dyaw, e[0] += applied, e[1] += dyaw;
        mem::guarded_store(angles, v, sizeof v), mem::guarded_store(exe_base() + kEasedAngles, e, sizeof e);
    }
}

// Hooks the exe's function at rva when its code starts with the expected bytes.
bool install_hook(const char* what, uintptr_t rva, const uint8_t* expected, size_t size, void* detour, void** original) {
    const uintptr_t fn = exe_base() + rva;
    uint8_t code[16];
    if (size > sizeof code || !mem::guarded_copy(code, fn, size) || std::memcmp(code, expected, size) != 0) {
        log("platinum: %s at %s has unknown code: not hooked", what, mem::module_offset(fn).c_str());
        return false;
    }
    if (!hooks::hook_function(reinterpret_cast<void*>(fn), detour, original)) {
        log("platinum: %s at %s could not be hooked", what, mem::module_offset(fn).c_str());
        return false;
    }
    log("platinum: %s hooked at %s", what, mem::module_offset(fn).c_str());
    return true;
}

void __fastcall hk_aim_state(void* self, void* edx, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    aim_state(g_aim_state, self, edx, a, b, c, d);
}

void __fastcall hk_cover_aim_state(void* self, void* edx, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    aim_state(g_cover_aim_state, self, edx, a, b, c, d);
}

void install_aim_hooks() {
    install_hook("aim state method", kAimStateMethod, kAimStateCode, sizeof kAimStateCode,
                 reinterpret_cast<void*>(&hk_aim_state), reinterpret_cast<void**>(&g_aim_state));
    install_hook("cover aim state method", kCoverAimStateMethod, kCoverAimStateCode, sizeof kCoverAimStateCode,
                 reinterpret_cast<void*>(&hk_cover_aim_state), reinterpret_cast<void**>(&g_cover_aim_state));
}

// Both or neither in use: a turret the gyro turns only one way is worse than the stick fallback.
bool install_turret_hooks() {
    return install_hook("turret pitch method", kTurretPitchMethod, kTurretPitchCode, sizeof kTurretPitchCode,
                        reinterpret_cast<void*>(&hk_turret_pitch), reinterpret_cast<void**>(&g_turret_pitch_fn)) &&
           install_hook("turret yaw method", kTurretYawMethod, kTurretYawCode, sizeof kTurretYawCode,
                        reinterpret_cast<void*>(&hk_turret_yaw), reinterpret_cast<void**>(&g_turret_yaw_fn));
}

class VanquishEngine final : public Engine {
public:
    const char* name() const override { return "Platinum"; }

    // Vanquish: <root>\Vanquish*.exe with <root>\data\data000.cpk.
    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        const std::wstring dir = exe_path.substr(0, slash), exe = exe_path.substr(slash + 1);
        return _wcsnicmp(exe.c_str(), L"Vanquish", 8) == 0 && exists(dir + L"\\data\\data000.cpk");
    }

    void configure() override {
        const DWORD stamp = exe_timestamp();
        known_ = stamp == kBuildTimestamp;
        if (known_) {
            log("platinum: Vanquish camera angles at %s", mem::module_offset(exe_base() + kAngles).c_str());
            install_aim_hooks();
            turret_hooked_ = install_turret_hooks();
        }
        else log("platinum: unknown Vanquish build (exe timestamp 0x%08lX, offsets known for 0x%08lX): gyro as right stick",
                 stamp, kBuildTimestamp);
        load_zoom_reference();
    }

    void settings_changed() override { load_zoom_reference(); }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, known_}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        f.in_game = true;
        f.view_id = 1;
        float a[2];
        if (!known_ || !mem::guarded_copy(a, exe_base() + kAngles, sizeof a) || !sane_angles(a)) {
            f.no_camera = true;
            f.target = known_ ? "no camera angles (gyro as right stick)" : "unknown build (gyro as right stick)";
            return f;
        }
        int32_t mode = -1;
        mem::rd(exe_base() + kMode, mode);
        if (mode != mode_) {
            if (mode_logs_ < 100) {
                ++mode_logs_;
                log("platinum: camera mode %d%s", mode,
                    mode == 0             ? " (orbit camera: the gyro turns its angles)"
                    : mode == kTurretMode ? " (turret: the gyro turns its angles while the player's turret input runs)"
                                          : " (gyro as right stick)");
            }
            mode_ = mode;
            std::lock_guard<std::mutex> l(g_lock);  // a turn not given to the turret doesn't wait for the next one
            g_turret_pitch = g_turret_yaw = 0;
        }
        if (mode == kTurretMode && on_turret()) {
            f.target = "turret";
            f.zoom_fov = zoom_fov();
            return f;
        }
        if (mode != 0) {
            f.no_camera = true;
            f.target = std::format("camera mode {} (gyro as right stick)", mode);
            return f;
        }
        f.target = "camera";
        f.zoom_fov = zoom_fov();
        return f;
    }

    // Degrees from GyroLib (pitch up, yaw right); the game's yaw grows turning left. Both the angles and their eased copy.
    bool apply(double pitch, double yaw) override {
        if (!known_) return false;
        const float dpitch = float(pitch * kPi / 180), dyaw = float(-yaw * kPi / 180);
        if (mode_ == kTurretMode) {  // given to the turret by its hooks, on the game's update thread
            if (!on_turret()) return false;
            std::lock_guard<std::mutex> l(g_lock);
            g_turret_pitch += dpitch, g_turret_yaw += dyaw;
            return true;
        }
        if (mode_ != 0) return false;
        if (GetTickCount64() - g_override_tick.load() <= kOverrideMs) {  // the aim transition sets the angles
            std::lock_guard<std::mutex> l(g_lock);
            g_offset_pitch += dpitch, g_offset_yaw += dyaw;
            return true;
        }
        if (const uint32_t n = g_overrides.load(); n != logged_overrides_) {
            if (transition_logs_ < 50) {
                ++transition_logs_;
                log("platinum: aim transition over (%u angle writes of the game's so far)", n);
            }
            logged_overrides_ = n;
            // A turn the hook didn't take (it runs only in some player states) must not wait for the next transition.
            std::lock_guard<std::mutex> l(g_lock);
            g_offset_pitch = g_offset_yaw = 0;
        }
        float a[2], e[2];
        const uintptr_t base = exe_base();
        if (!mem::guarded_copy(a, base + kAngles, sizeof a) || !sane_angles(a) ||
            !mem::guarded_copy(e, base + kEasedAngles, sizeof e) || !sane_angles(e))
            return false;
        const float pa = std::fmax(-kMaxPitch, std::fmin(kMaxPitch, a[0] + dpitch)), applied = pa - a[0];
        a[0] = pa, a[1] += dyaw;
        e[0] += applied, e[1] += dyaw;
        return mem::guarded_store(base + kAngles, a, sizeof a) && mem::guarded_store(base + kEasedAngles, e, sizeof e);
    }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (!known_) return "view=default (Vanquish: unknown build, gyro as right stick)";
        float a[2] = {};
        mem::guarded_copy(a, exe_base() + kAngles, sizeof a);
        return std::format("view=default (Vanquish) mode={} yaw={:.1f} pitch={:.1f}", mode_, -a[1] * 180 / kPi,
                           a[0] * 180 / kPi);
    }

private:
    // The player's turret input ran lately (both turret hooks installed).
    bool on_turret() const { return turret_hooked_ && GetTickCount64() - g_turret_tick.load() <= kOverrideMs; }

    // [Gyro4All] ZoomReferenceFOV= (horizontal degrees, profile or Gyro4All.ini); 0 uses the game's default. At start and
    // on save.
    void load_zoom_reference() {
        const double fov = fov::reference_setting();
        if (fov != zoom_reference_fov_)
            log("platinum: zoom reference FOV %.1f degrees%s", fov > 0 ? fov : kDefaultFov,
                fov > 0 ? " horizontal ([Gyro4All] ZoomReferenceFOV)" : " vertical (the game's default)");
        zoom_reference_fov_ = fov;
    }

    // The current and unzoomed FOV, both vertical degrees, for GyroLib's zoom compensation. Changes are logged (a few).
    std::optional<ZoomFov> zoom_fov() {
        float radians = 0;
        if (!mem::rd(exe_base() + kFov, radians)) return std::nullopt;
        ZoomFov z;
        z.current_vertical = radians * 180 / kPi;
        z.reference_vertical = zoom_reference_fov_ > 0
                                   ? fov::vertical_from_horizontal(zoom_reference_fov_, fov::game_window_aspect())
                                   : kDefaultFov;
        if (!fov::is_valid(z.current_vertical) || !fov::is_valid(z.reference_vertical)) return std::nullopt;
        if (std::fabs(z.current_vertical - logged_fov_) > 1 && fov_logs_ < 200) {
            ++fov_logs_;
            log("platinum: FOV %.1f degrees vertical (unzoomed %.1f)", z.current_vertical, z.reference_vertical);
            logged_fov_ = z.current_vertical;
        }
        return z;
    }

    bool known_ = false;
    bool turret_hooked_ = false;
    int32_t mode_ = -1;  // the camera's mode last frame (kMode)
    int mode_logs_ = 0;
    uint32_t logged_overrides_ = 0;
    int transition_logs_ = 0;
    double zoom_reference_fov_ = -1;  // [Gyro4All] ZoomReferenceFOV=, horizontal degrees; 0 = the game's default, -1 unread
    double logged_fov_ = 0;
    int fov_logs_ = 0;
};

}  // namespace

Engine& vanquish_engine() {
    static VanquishEngine e;
    return e;
}

}  // namespace gyro4all::platinum
