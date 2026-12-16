// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// SurfaceUp= views (Cronos' gravity boots): a world rotator turned and read relative to a surface's up axis instead of
// the world's vertical. No game access, so it is unit-tested (tests/profile_tests.cpp); ue.cpp and ue_engine.cpp do the
// memory reads and writes.
#include <algorithm>
#include <cmath>

namespace gyro4all::unreal::surface {

constexpr double kRad = 3.14159265358979323846 / 180.0;
// The turn keeps the view this far from the surface's up and down (degrees); a view the game holds beyond it stays.
constexpr double kMaxElevation = 85.0;

// A rotator's axes (rows forward, right, up) as FRotationMatrix builds them.
inline void axes_of(double pitch, double yaw, double roll, double a[3][3]) {
    const double sp = std::sin(pitch * kRad), cp = std::cos(pitch * kRad), sy = std::sin(yaw * kRad),
                 cy = std::cos(yaw * kRad), sr = std::sin(roll * kRad), cr = std::cos(roll * kRad);
    a[0][0] = cp * cy, a[0][1] = cp * sy, a[0][2] = sp;
    a[1][0] = sr * sp * cy - cr * sy, a[1][1] = sr * sp * sy + cr * cy, a[1][2] = -sr * cp;
    a[2][0] = -(cr * sp * cy + sr * sy), a[2][1] = cy * sr - cr * sp * sy, a[2][2] = cr * cp;
}

// Back to a rotator as FMatrix::Rotator does it. The roll is measured against the right axis of (pitch, yaw, 0), not read
// from the up components alone: near a world pitch of +-90 (looking straight up or down a wall) yaw and roll are both
// read from near-zero values, and only this keeps the roll consistent with whatever yaw comes out.
inline bool rotator_of(const double a[3][3], double& pitch, double& yaw, double& roll) {
    const double p = std::atan2(a[0][2], std::hypot(a[0][0], a[0][1]));
    const double y = std::atan2(a[0][1], a[0][0]);
    const double y0[2] = {-std::sin(y), std::cos(y)};  // right axis of (p, y, 0)
    const double r = std::atan2(a[2][0] * y0[0] + a[2][1] * y0[1], a[1][0] * y0[0] + a[1][1] * y0[1]);
    if (!std::isfinite(p) || !std::isfinite(y) || !std::isfinite(r)) return false;
    pitch = p / kRad, yaw = y / kRad, roll = r / kRad;
    return true;
}

inline double dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// `up` made unit length; false for a vector too short or not finite to be an axis.
inline bool unit(const double up[3], double u[3]) {
    const double l = std::sqrt(dot(up, up));
    if (!std::isfinite(l) || l < 0.5) return false;
    u[0] = up[0] / l, u[1] = up[1] / l, u[2] = up[2] / l;
    return true;
}

// The rotator turned by `yaw` around `up` (a world vector) and then by `pitch` around its own right axis, kept within
// kMaxElevation of the surface (only a turn further out is stopped), roll following.
inline bool turn(double& pitch_deg, double& yaw_deg, double& roll_deg, double pitch, double yaw, const double up[3]) {
    double u[3], a[3][3];
    if (!unit(up, u)) return false;
    axes_of(pitch_deg, yaw_deg, roll_deg, a);
    // Yaw: Rodrigues rotation of every axis around the surface's up.
    const double cs = std::cos(yaw * kRad), sn = std::sin(yaw * kRad);
    for (auto& v : a) {
        const double d = dot(u, v);
        const double cross[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        for (int i = 0; i < 3; ++i) v[i] = v[i] * cs + cross[i] * sn + u[i] * d * (1 - cs);
    }
    // Pitch: forward toward the view's up.
    const double elevation = std::asin(std::clamp(dot(u, a[0]), -1.0, 1.0)) / kRad;
    const double limit = std::max(kMaxElevation, std::abs(elevation));
    const double dp = (std::clamp(elevation + pitch, -limit, limit) - elevation) * kRad;
    const double cd = std::cos(dp), sd = std::sin(dp);
    for (int i = 0; i < 3; ++i) {
        const double f = a[0][i], w = a[2][i];
        a[0][i] = f * cd + w * sd;
        a[2][i] = w * cd - f * sd;
    }
    return rotator_of(a, pitch_deg, yaw_deg, roll_deg);
}

// The view's angles as the gyro turns them, for the stick fallback's check of the gyro's writes and the recenter:
// pitch is the forward's elevation above the surface, yaw the turns around the surface's up added up from frame to
// frame (a world yaw says little on a wall: a turn there moves the world pitch and roll instead). The first read, and
// the first after reset(), starts the yaw at the rotator's world yaw.
struct Angles {
    bool have_last = false;
    double last_forward[3] = {};
    double yaw = 0;

    void reset() { have_last = false; }

    bool read(double pitch_deg, double yaw_deg, double roll_deg, const double up[3], double& pitch, double& out_yaw) {
        double u[3], a[3][3];
        if (!unit(up, u)) return false;
        axes_of(pitch_deg, yaw_deg, roll_deg, a);
        const double* f = a[0];
        pitch = std::asin(std::clamp(dot(u, f), -1.0, 1.0)) / kRad;
        if (have_last) {
            // The turn from last frame's forward to this one's, both on the surface's plane, around its up.
            const double* l = last_forward;
            const double ld = dot(u, l), fd = dot(u, f);
            const double lp[3] = {l[0] - u[0] * ld, l[1] - u[1] * ld, l[2] - u[2] * ld};
            const double fp[3] = {f[0] - u[0] * fd, f[1] - u[1] * fd, f[2] - u[2] * fd};
            const double cross[3] = {lp[1] * fp[2] - lp[2] * fp[1], lp[2] * fp[0] - lp[0] * fp[2], lp[0] * fp[1] - lp[1] * fp[0]};
            const double turned = std::atan2(dot(u, cross), dot(lp, fp)) / kRad;
            if (std::isfinite(turned)) yaw = std::remainder(yaw + turned, 360.0);
        } else {
            yaw = std::remainder(yaw_deg, 360.0);
        }
        last_forward[0] = f[0], last_forward[1] = f[1], last_forward[2] = f[2];
        have_last = true;
        out_yaw = yaw;
        return true;
    }
};

}  // namespace gyro4all::unreal::surface
