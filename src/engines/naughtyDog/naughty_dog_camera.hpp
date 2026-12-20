// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once

#include "fov.hpp"
#include "mem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>

namespace gyro4all::naughtyDog {

inline constexpr uintptr_t kManagerSlot = 0x4729AA8;
inline constexpr uintptr_t kManagerVtable = 0x29F3660;
inline constexpr uintptr_t kControlTypeIndex = 0x48062A8;
inline constexpr uintptr_t kStrafeVtable = 0x2D2F290;
// The three swimming cameras (surface, underwater, their base): the strafe camera's update and fields, another follow point.
inline constexpr std::array<uintptr_t, 3> kSwimVtables{0x2D30040, 0x2D30458, 0x2D30870};
inline constexpr uintptr_t kZoomVtable = 0x2D316D0;
// CameraControlAnimatedStick: an animation holds the camera and the stick turns it within limits (hanging upside down from a
// rope). Its update, and the turn: two angles in degrees, followed by their limits.
inline constexpr uintptr_t kAnimatedVtable = 0x2D27520;
inline constexpr uintptr_t kAnimatedPrepare = 0x167D980;
inline constexpr uintptr_t kAnimatedTurn = 0xE60;
// The zoom camera that shows a hint (the player presses the stick, the game looks at the place): its kind, and the flag its
// update keeps set while it ignores the right stick. The other kinds never use the flag.
inline constexpr uintptr_t kZoomKind = 0x8A0;
inline constexpr uint32_t kHintKind = 12;
inline constexpr uintptr_t kStickIgnored = 0xA52;
inline constexpr uintptr_t kTimerSlot = 0x6433108;
inline constexpr uintptr_t kFreePrepare = 0x16B2B4C;
inline constexpr uintptr_t kAimPrepare = 0x16CED88;
inline constexpr uintptr_t kStrafeSettingsGetter = 0x16800D8;
inline constexpr uintptr_t kStrafeNominalFov = 0x888;
inline constexpr uintptr_t kFovGlobalScale = 0x35635C4;
inline constexpr uintptr_t kScaledFovGetter = 0x1680078;
inline constexpr uintptr_t kDisplayedHorizontalFov = 0x1E0;
inline constexpr uintptr_t kProjectionX = 0x270;
inline constexpr uintptr_t kProjectionY = 0x284;
inline constexpr double kRad = std::numbers::pi / 180.0;
inline constexpr double kAimPitchLimit = 85.0;

enum class Mode { none, free, aim, animated };
// How the gyro turns a camera of this class; none for the classes it doesn't turn.
inline Mode camera_mode(uintptr_t image, uintptr_t vtable) {
    if (vtable == image + kZoomVtable) return Mode::aim;
    if (vtable == image + kStrafeVtable) return Mode::free;
    if (vtable == image + kAnimatedVtable) return Mode::animated;
    for (const uintptr_t swim : kSwimVtables)
        if (vtable == image + swim) return Mode::free;
    return Mode::none;
}
struct Camera {
    uintptr_t object = 0;
    uint32_t generation = 0;
    Mode mode = Mode::none;
    uintptr_t manager = 0;
    uint32_t manager_generation = 0;
    bool operator==(const Camera&) const = default;
};

// Hands the gyro's turn to every camera the game updates, the same degrees to each. While one control blends into another
// (aiming starts or ends) the game updates both and turns both with the stick: turning only the active one leaves the
// other where it was, and the view goes back to it as the blend ends. Not thread-safe: the caller locks.
struct Turn { double pitch = 0, yaw = 0; };
class TurnLedger {
public:
    void add(double pitch, double yaw) {
        total_.pitch += pitch;
        total_.yaw += yaw;
    }
    // The turn this camera hasn't had yet. None for a camera not updated in the last max_age (a new one starts in the
    // view's current direction), nor when not allowed: that turn is dropped, never applied later.
    Turn take(const Camera& camera, uint64_t now, uint64_t max_age, bool allowed) {
        Slot* slot = &slots_[0];
        for (Slot& s : slots_) {
            if (s.camera == camera) {
                slot = &s;
                break;
            }
            if (s.updated < slot->updated) slot = &s;
        }
        const bool known = slot->camera == camera && now - slot->updated <= max_age;
        const Turn turn = known && allowed ? Turn{total_.pitch - slot->had.pitch, total_.yaw - slot->had.yaw} : Turn{};
        *slot = {camera, total_, now};
        return turn;
    }

private:
    struct Slot {
        Camera camera{};
        Turn had{};
        uint64_t updated = 0;
    };
    Turn total_{};
    std::array<Slot, 8> slots_{};
};

// Whether the game is moving this camera itself and ignores the right stick: the gyro must not turn it either.
template <typename Read>
bool game_holds_view(const Camera& camera, const Read& read) {
    uint32_t kind = 0;
    uint8_t ignored = 0;
    return camera.mode == Mode::aim && read(camera.object + kZoomKind, kind) && kind == kHintKind &&
           read(camera.object + kStickIgnored, ignored) && ignored != 0;
}

struct Point2 { float x, y; };
struct PitchCurves {
    std::array<Point2, 7> eye, target;
};
struct Direction { float x, y, z, w; };
struct AimDirections { Direction first, second; };
struct Angles { double yaw, pitch; };
struct PitchRange { double low, high; };

struct ProjectionFov {
    double horizontal, vertical, aspect;
};

// The manager's actual perspective projection is horizontally specified. Agreement between the angle and
// its X scale rejects incomplete updates, and the Y scale supplies the actual render aspect (including ultrawide).
inline std::optional<ProjectionFov> projection_fov(double horizontal, double scale_x, double scale_y) {
    if (!fov::is_valid(horizontal) || !std::isfinite(scale_x) || !std::isfinite(scale_y) ||
        scale_x == 0 || scale_y == 0) return {};
    const double x = std::abs(scale_x), y = std::abs(scale_y);
    const double projected_horizontal = 2 * std::atan(1 / x) / kRad;
    const double vertical = 2 * std::atan(1 / y) / kRad;
    const double aspect = y / x;
    if (std::abs(projected_horizontal - horizontal) > 0.05 || !fov::is_valid(vertical) ||
        !std::isfinite(aspect) || aspect <= 0) return {};
    return ProjectionFov{horizontal, vertical, aspect};
}

// Learn the configured strafe FOV only when its displayed projection agrees, so the aim blend or a temporary
// wider FOV cannot become the unzoomed reference. Some strafe cameras are zoomed in themselves (53 degrees instead of 74,
// without aiming): one much narrower than the learned FOV is a zoom, not a new reference. Discard a learned value when
// the camera manager changes.
class ZoomReference {
public:
    double observe(const Camera& camera, const ProjectionFov& projected, double nominal, double global_scale,
                   double configured) {
        if (manager_ != camera.manager || generation_ != camera.manager_generation) {
            manager_ = camera.manager;
            generation_ = camera.manager_generation;
            learned_ = 0;
        }
        const double scaled = nominal * global_scale;
        const bool valid_scale = std::isfinite(global_scale) && global_scale > 0;
        if (camera.mode == Mode::free && valid_scale && fov::is_valid(nominal) && fov::is_valid(scaled) &&
            std::abs(projected.horizontal - scaled) <= 0.1 && nominal >= learned_ * kZoomedStrafe) learned_ = nominal;
        if (fov::is_valid(configured)) return configured;
        const double reference = learned_ * global_scale;
        return valid_scale && fov::is_valid(reference) ? reference : 0;
    }

private:
    static constexpr double kZoomedStrafe = 0.8;  // measured: zoomed in 0.73 of the usual FOV; usual 0.85 of the widest
    uintptr_t manager_ = 0;
    uint32_t generation_ = 0;
    double learned_ = 0;
};

// Two cubic segments and a shared middle point for the eye and the target.
// The curve is evaluated in the vertical plane relative to the character.
inline std::optional<double> curve_pitch(const PitchCurves& curves, double t) {
    if (!std::isfinite(t) || t < 0 || t > 1) return {};
    const size_t start = t <= 0.5 ? 0 : 3;
    const double u = 2 * t - (start ? 1 : 0), v = 1 - u;
    const std::array<double, 4> weights{v*v*v, 3*u*v*v, 3*u*u*v, u*u*u};
    double distance = 0, height = 0;
    for (size_t i = 0; i < weights.size(); ++i) {
        const auto eye = curves.eye[start + i], target = curves.target[start + i];
        if (!std::isfinite(eye.x) || !std::isfinite(eye.y) || !std::isfinite(target.x) || !std::isfinite(target.y))
            return {};
        distance += weights[i] * (double(eye.x) - target.x);
        height += weights[i] * (double(target.y) - eye.y);
    }
    if (!std::isfinite(distance) || !std::isfinite(height) || distance <= 1e-5) return {};
    return std::atan2(height, distance) / kRad;
}

inline bool falling_curve(const PitchCurves& curves, double low, double high) {
    auto last = curve_pitch(curves, low);
    if (!last) return false;
    for (int i = 1; i <= 32; ++i) {
        auto current = curve_pitch(curves, i == 32 ? high : low + (high - low) * i / 32.0);
        if (!current || *current >= *last) return false;
        last = current;
    }
    return true;
}

// Where the curve looks highest; from there to high the pitch only falls, so it can be inverted. That is low itself, except
// in the diving camera, whose curve first rises by half a degree. None for other shapes.
inline std::optional<double> curve_top(const PitchCurves& curves, double low, double high) {
    if (!std::isfinite(low) || !std::isfinite(high) || low < 0 || high > 1 || low >= high) return {};
    if (falling_curve(curves, low, high)) return low;
    double lo = low, hi = low + (high - low) / 8;
    for (int i = 0; i < 40; ++i) {
        const double a = lo + (hi - lo) / 3, b = hi - (hi - lo) / 3;
        const auto at_a = curve_pitch(curves, a), at_b = curve_pitch(curves, b);
        if (!at_a || !at_b) return {};
        if (*at_a < *at_b) lo = a;
        else hi = b;
    }
    const double top = (lo + hi) / 2;
    const auto start = curve_pitch(curves, low), highest = curve_pitch(curves, top);
    if (!start || !highest || *highest - *start > 2 || !falling_curve(curves, top, high)) return {};
    return top;
}

inline std::optional<float> turn_pitch(const PitchCurves& curves, float t, float low, float high, double delta) {
    if (!std::isfinite(delta) || !std::isfinite(t) || t < low || t > high) return {};
    const auto top = curve_top(curves, low, high);
    if (!top) return {};
    const auto current = curve_pitch(curves, t);
    const auto upper = curve_pitch(curves, *top), lower = curve_pitch(curves, high);
    if (!current || !upper || !lower) return {};
    const double target = std::clamp(*current + delta, *lower, *upper);
    if (target == *current) return t;
    if (target >= *upper) return static_cast<float>(*top);
    if (target <= *lower) return high;
    double lo = *top, hi = high;
    for (int i = 0; i < 28; ++i) {
        const double mid = (lo + hi) / 2;
        auto pitch = curve_pitch(curves, mid);
        if (!pitch) return {};
        if (*pitch > target) lo = mid;
        else hi = mid;
    }
    return static_cast<float>((lo + hi) / 2);
}

// The native yaw increases to the left; GyroLib's yaw increases to the right.
inline std::optional<std::array<float, 4>> turn_yaw(const std::array<float, 4>& current, double yaw) {
    if (!std::isfinite(yaw)) return {};
    auto next = current;
    for (auto& value : next) {
        if (!std::isfinite(value) || std::abs(value) > 180.01) return {};
        value = static_cast<float>(std::remainder(double(value) - yaw, 360.0));
    }
    return next;
}

using Vec3 = std::array<double, 3>;

inline double dot(const Vec3& a, const Vec3& b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]};
}
inline std::optional<Vec3> normalized(Vec3 v) {
    const double norm = std::hypot(v[0], v[1], v[2]);
    if (!std::isfinite(norm) || norm < 1e-6) return {};
    for (auto& x : v) x /= norm;
    return v;
}
inline std::optional<Vec3> unit_direction(const Direction& v) {
    const double norm = std::hypot(double(v.x), double(v.y), double(v.z));
    if (!std::isfinite(norm) || norm < 0.98 || norm > 1.02) return {};
    return Vec3{v.x / norm, v.y / norm, v.z / norm};
}
inline Angles direction_angles(const Vec3& v) {
    return {-std::atan2(v[0], v[2]) / kRad, std::asin(std::clamp(v[1], -1.0, 1.0)) / kRad};
}

// CameraControlZoom interpolates two directions and rotates both by the same turn.
inline std::optional<Vec3> blended_direction(const AimDirections& directions, double blend) {
    if (!std::isfinite(blend) || blend < 0 || blend > 1) return {};
    const auto a = unit_direction(directions.first), b = unit_direction(directions.second);
    if (!a || !b) return {};
    if (blend == 0) return a;
    if (blend == 1) return b;
    const double cosine = std::clamp(dot(*a, *b), -1.0, 1.0);
    if (cosine < -0.9999) return {}; // No unique shortest arc at opposite directions.
    double wa = 1 - blend, wb = blend;
    if (cosine < 0.9999) {
        const double theta = std::acos(cosine), sine = std::sin(theta);
        wa = std::sin((1 - blend) * theta) / sine;
        wb = std::sin(blend * theta) / sine;
    }
    return normalized({wa * (*a)[0] + wb * (*b)[0], wa * (*a)[1] + wb * (*b)[1], wa * (*a)[2] + wb * (*b)[2]});
}
inline std::optional<Angles> aim_angles(const AimDirections& directions, double blend) {
    auto v = blended_direction(directions, blend);
    if (!v) return {};
    return direction_angles(*v);
}
inline double limit_pitch(double current, double delta, double low, double high) {
    return std::clamp(delta, std::min(0.0, low - current), std::max(0.0, high - current));
}
inline Vec3 rotate(const Vec3& v, const Vec3& axis, double radians) {
    const double cosine = std::cos(radians), sine = std::sin(radians), along = dot(axis, v) * (1 - cosine);
    const Vec3 perpendicular = cross(axis, v);
    return {v[0]*cosine + perpendicular[0]*sine + axis[0]*along,
            v[1]*cosine + perpendicular[1]*sine + axis[1]*along,
            v[2]*cosine + perpendicular[2]*sine + axis[2]*along};
}
// The limits the game's own stick obeys while aiming (degrees, both positive): the override for both when it is set (not
// negative), else the camera's own, once it has them. The game applies them only while the stick moves, and then brings
// a view beyond them back at once, so the gyro must stop there too. Never past kAimPitchLimit (the game's can be 90).
struct AimLimits { float override_both = -1, up = 0, down = 0; bool has_up = false, has_down = false; };
inline PitchRange aim_pitch_range(const AimLimits& limits) {
    const auto limit = [&limits](float own, bool has_own) {
        const double value = limits.override_both >= 0 ? limits.override_both : has_own ? own : kAimPitchLimit;
        return std::isfinite(value) && value >= 0 ? std::min(value, kAimPitchLimit) : kAimPitchLimit;
    };
    return {-limit(limits.down, limits.has_down), limit(limits.up, limits.has_up)};
}
inline std::optional<AimDirections> turn_aim(const AimDirections& directions, double blend, double pitch, double yaw,
                                             const PitchRange& range) {
    auto view = blended_direction(directions, blend);
    if (!view || !std::isfinite(yaw) || !std::isfinite(pitch)) return {};
    pitch = limit_pitch(direction_angles(*view).pitch, pitch, range.low, range.high);
    const Vec3 up{0, 1, 0};
    const auto turned_view = rotate(*view, up, -yaw * kRad);
    // Positive pitch is up, so its horizontal rotation axis points left.
    const auto axis = normalized({-turned_view[2], 0, turned_view[0]});
    if (!axis && pitch != 0) return {};
    auto next = directions;
    for (auto* direction : {&next.first, &next.second}) {
        auto v = unit_direction(*direction);
        if (!v) return {};
        Vec3 result = rotate(*v, up, -yaw * kRad);
        if (pitch != 0) result = rotate(result, *axis, pitch * kRad);
        const auto normalized_result = normalized(result);
        if (!normalized_result) return {};
        direction->x = static_cast<float>((*normalized_result)[0]);
        direction->y = static_cast<float>((*normalized_result)[1]);
        direction->z = static_cast<float>((*normalized_result)[2]);
    }
    return next;
}

// The animated camera's turn from its animation, in the camera's own frame: the same on screen when it is upside down.
// Positive yaw looks right and positive pitch down. The game clamps both to the limits that follow.
struct AnimatedTurn {
    float yaw = 0, pitch = 0;
    float yaw_max = 0, yaw_min = 0, pitch_max = 0, pitch_min = 0;
};
inline bool valid_animated(const AnimatedTurn& t) {
    const auto range = [](float low, float high) {
        return std::isfinite(low) && std::isfinite(high) && low <= high && low >= -180 && high <= 180;
    };
    return range(t.yaw_min, t.yaw_max) && range(t.pitch_min, t.pitch_max) && std::isfinite(t.yaw) && std::isfinite(t.pitch) &&
           std::abs(t.yaw) <= 180 && std::abs(t.pitch) <= 180;
}
// GyroLib's turn (yaw right, pitch up) added to it, stopping at the limits.
inline std::optional<std::array<float, 2>> turn_animated(const AnimatedTurn& t, double pitch, double yaw) {
    if (!valid_animated(t) || !std::isfinite(pitch) || !std::isfinite(yaw)) return {};
    return std::array<float, 2>{static_cast<float>(t.yaw + limit_pitch(t.yaw, yaw, t.yaw_min, t.yaw_max)),
                                static_cast<float>(t.pitch + limit_pitch(t.pitch, -pitch, t.pitch_min, t.pitch_max))};
}

template <typename Read>
Camera active_camera(uintptr_t image, const Read& read) {
    const auto pointer = [&read](uintptr_t address) -> uintptr_t {
        uintptr_t value = 0;
        return mem::plausible(address) && read(address, value) && mem::plausible(value) ? value : 0;
    };
    const auto resolve = [&pointer, &read](uintptr_t slot, uint32_t& generation) -> uintptr_t {
        const uintptr_t handle = pointer(slot);
        uint32_t live = 0;
        if (!handle || !read(slot + 8, generation) || !generation) return 0;
        const uintptr_t object = pointer(handle + 8);
        return object && read(object + 0x98, live) && live == generation ? object : 0;
    };
    uint32_t manager_generation = 0, type_index = 0;
    const uintptr_t manager = resolve(image + kManagerSlot, manager_generation);
    if (!manager || pointer(manager) != image + kManagerVtable ||
        !read(image + kControlTypeIndex, type_index) || type_index >= 4096) return {};
    int16_t head = -1;
    const uintptr_t entries = pointer(manager + 0x190);
    if (!entries || !read(manager + 0x188, head) || head < 0 || head >= 256) return {};
    const auto entry = [entries](int16_t i) { return entries + uintptr_t(i) * 0x38; };

    // GetCurrentCameraIncludingOverride builds a chain from the top entry,
    // its previous entry and the latter's parents, then visits it in reverse.
    std::array<int16_t, 32> pending{};
    std::array<bool, 256> expanded{};
    size_t count = 0;
    const auto append_parents = [&](int16_t index) {
        while (index >= 0) {
            if (index >= 256 || count == pending.size()) return false;
            pending[count++] = index;
            if (!read(entry(index) + 0x34, index)) return false;
        }
        return true;
    };
    pending[count++] = head;
    int16_t previous = -1;
    if (!read(entry(head) + 0x32, previous) || !append_parents(previous)) return {};
    while (count) {
        const int16_t index = pending[--count];
        uint32_t generation = 0;
        const uintptr_t object = resolve(entry(index), generation);
        if (object) {
            const uintptr_t type = pointer(object + 0x50);
            uint64_t bits = 0;
            if (!type || !read(type + 0x28 + (type_index / 64) * 8, bits)) return {};
            if (bits & (uint64_t{1} << (type_index % 64))) {
                uint32_t state = 0;
                if (!read(object + 0x2B8, state)) return {};
                if (state != 1 && state != 4) {
                    // An unknown topmost camera is a valid override, not a reason to use one below it.
                    const Mode mode = camera_mode(image, pointer(object));
                    return state == 2 && mode != Mode::none ?
                           Camera{object, generation, mode, manager, manager_generation} : Camera{};
                }
            }
        }
        if (expanded[index]) continue;
        expanded[index] = true;
        if (!read(entry(index) + 0x32, previous) || !append_parents(previous)) return {};
    }
    return {};
}

}  // namespace gyro4all::naughtyDog
