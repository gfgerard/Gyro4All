// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Field-of-view values shared by the engine-neutral core and the engine modules. GyroLib's zoom compensation takes
// vertical FOV in degrees; an engine that only has horizontal FOV converts it with the camera's actual aspect ratio.
#include <cmath>
#include <numbers>

namespace gyro4all::fov {

inline bool is_valid(double degrees) {
    return std::isfinite(degrees) && degrees > 0 && degrees < 179;
}

inline double vertical_from_horizontal(double horizontal, double aspect_ratio) {
    if (!is_valid(horizontal) || !std::isfinite(aspect_ratio) || aspect_ratio <= 0) return 0;
    const double vertical = 2 * std::atan(std::tan(horizontal * std::numbers::pi / 360) / aspect_ratio) *
                            180 / std::numbers::pi;
    return is_valid(vertical) ? vertical : 0;
}

// [Gyro4All] ZoomReferenceFOV= (the profile's, else Gyro4All.ini's): the unzoomed horizontal FOV in degrees, 0 when unset
// or not a valid FOV (logged). The one parse for the core and every engine module. The settings panel edits it, so it goes
// before anything a profile's engine section says.
double reference_setting();

// The game window's client aspect (width / height) for the horizontal-to-vertical conversion: the largest visible
// top-level window of this process, as in notify.cpp. Looked up again at most every 500 ms (EnumWindows is too costly
// for every frame); 0 while there is no such window. Game thread.
double game_window_aspect();

}  // namespace gyro4all::fov
