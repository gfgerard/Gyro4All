// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The camera direction and the modes' shares of the turn, with no game access (unit-tested).
#include <cmath>
#include <cstdint>

namespace gyro4all::fusion {

// Turns the camera's stored direction (x right, y forward, z up at yaw 0; any length) by yaw
// (from y towards x) and pitch (towards z), radians, stopping short of the poles. False, unchanged: not a direction.
inline bool turn_direction(float (&d)[3], float yaw, float pitch) {
    constexpr float kPole = 1.55f;
    const float flat = std::hypot(d[0], d[1]), length = std::hypot(flat, d[2]);
    if (!std::isfinite(length) || flat < 1e-4f || !std::isfinite(yaw) || !std::isfinite(pitch)) return false;
    const float y = std::atan2(d[0], d[1]) + yaw;
    const float p = std::fmax(-kPole, std::fmin(kPole, std::atan2(d[2], flat) + pitch));
    d[0] = length * std::sin(y) * std::cos(p);
    d[1] = length * std::cos(y) * std::cos(p);
    d[2] = length * std::sin(p);
    return true;
}

// Turns a point the camera looks at around the pivot, as turn_direction turns the direction from it to the pivot.
inline bool turn_point(float (&point)[3], const float (&pivot)[3], float yaw, float pitch) {
    float d[3] = {pivot[0] - point[0], pivot[1] - point[1], pivot[2] - point[2]};
    if (!turn_direction(d, yaw, pitch)) return false;
    for (int i = 0; i < 3; ++i) point[i] = pivot[i] - d[i];
    return true;
}

// How much of the gyro's turn so far each camera mode has taken. While the game blends two modes it runs both, and each has
// to turn the same way. One thread.
class TurnShares {
public:
    // The turn (radians) mode hasn't taken yet, of the totals so far. Zero for a mode new here or idle for longer than
    // idle_ms: it starts from now (a freed mode's address comes back, and what it missed went to other modes).
    void take(uintptr_t mode, double total_yaw, double total_pitch, uint64_t now, uint64_t idle_ms, float& yaw, float& pitch) {
        Taken* t = &taken_[0];  // the mode's, else the least recent one
        for (Taken& other : taken_) {
            if (other.mode == mode) {
                t = &other;
                break;
            }
            if (other.last < t->last) t = &other;
        }
        const bool fresh = t->mode == mode && now - t->last <= idle_ms;
        yaw = fresh ? float(total_yaw - t->yaw) : 0.0f;
        pitch = fresh ? float(total_pitch - t->pitch) : 0.0f;
        *t = {mode, total_yaw, total_pitch, now};
    }

private:
    struct Taken {
        uintptr_t mode = 0;
        double yaw = 0, pitch = 0;
        uint64_t last = 0;
    };
    Taken taken_[8];
};

}  // namespace gyro4all::fusion
