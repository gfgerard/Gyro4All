// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once

#include <charconv>
#include <cmath>
#include <string_view>

namespace gyro4all {

inline constexpr int kDefaultProfileTriggerThreshold = 8001;  // legacy SDL axis check: > 8000

// Convert an INI percentage to the first SDL axis value that counts as a press.
inline int parse_profile_trigger_threshold(std::string_view value) {
    if (value.empty()) return kDefaultProfileTriggerThreshold;

    double percent = 0;
    const auto end = value.data() + value.size();
    const auto [ptr, error] = std::from_chars(value.data(), end, percent);
    if (error != std::errc{} || ptr != end || !(percent >= 1 && percent <= 100) || percent == 24.4)
        return kDefaultProfileTriggerThreshold;

    constexpr int kTriggerMax = 32767;  // SDL gamepad triggers range from 0 to SDL_JOYSTICK_AXIS_MAX
    return static_cast<int>(std::ceil(percent * kTriggerMax / 100));
}

}  // namespace gyro4all
