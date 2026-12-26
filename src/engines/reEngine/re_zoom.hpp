// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Zoom compensation of the RE Engine camera models: the unzoomed FOV of a camera that says when the player aims. The other
// models learn it with core/unzoomed_fov.hpp. No game access, unit-tested.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace gyro4all::re {

// When an FOV has stopped moving: it still changes for a moment after an aim or a run, and creeps to its end value.
class SettledFov {
public:
    // The FOV once it has stood still for hold_ms, 0 before. fov 0: not a view to learn from now.
    double update(double fov, uint64_t now_ms, uint64_t hold_ms) {
        if (fov <= 0 || std::abs(fov - fov_) > 0.01) {
            fov_ = std::max(fov, 0.0);
            since_ = now_ms;
            return 0;
        }
        return now_ms - since_ >= hold_ms ? fov_ : 0;
    }

private:
    double fov_ = 0;
    uint64_t since_ = 0;
};

// The FOV to report: a view wider than the unzoomed one (running) is an effect, not a zoom, so it doesn't speed the gyro up.
inline double without_widening(double fov, double unzoomed) { return unzoomed > 0 ? std::min(fov, unzoomed) : fov; }

// The FOV that would show the world at the size a lens shows it at the crosshair: the lens enlarges the picture of a camera
// with this FOV `magnification` times more than a picture that fills the screen's height would.
inline double through_lens(double fov, double magnification) {
    constexpr double kHalf = std::numbers::pi / 360;
    return fov > 0 ? std::atan(std::tan(fov * kHalf) / magnification) / kHalf : 0;
}

}  // namespace gyro4all::re
