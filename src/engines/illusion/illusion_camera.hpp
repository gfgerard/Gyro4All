// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The player camera's values that need no game access (unit-tested).
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>

namespace gyro4all::illusion {

// The player camera's modes, in the order of /config/gameCamera/playerCamera.xml: Stay, StayAim, Run, RunAim, Crouch,
// CrouchAim, CrouchRun, CrouchRunAim, Sprint, ZoomStay, ZoomRun, ZoomCrouch, ZoomCrouchRun, Fight, Climb. The aiming
// ones zoom: their FOV is not the unzoomed reference.
inline bool is_aim_mode(uint32_t mode) { return mode <= 12 && (mode >= 9 || (mode < 8 && (mode & 1))); }

// The modes whose settled FOV is the unzoomed reference: not the aiming ones, and not Sprint, which widens the FOV
// while running (seen: 96.5 against 80.7 horizontal).
inline bool is_reference_mode(uint32_t mode) { return !is_aim_mode(mode) && mode != 8; }

// The name of the item in the player's hands (32 bytes from the inventory item's +4, e.g. "Colt 1911", "Remington 870";
// seen in game). Empty: not a printable name.
inline std::string item_name(const char (&raw)[32]) {
    std::string name;
    for (char c : raw) {
        if (!c) break;
        if (c < 0x20 || c > 0x7e) return {};
        name += c;
    }
    return name;
}

// Empty hands are an item too, "Prazdne ruce" (Czech). An unknown item (empty name) counts as no weapon.
inline bool is_weapon(const std::string& item) { return !item.empty() && item != "Prazdne ruce"; }

// An angle in radians to [-pi, pi], as the game keeps its yaw.
inline float wrap_pi(float radians) {
    const float pi = std::numbers::pi_v<float>;
    return radians > pi || radians < -pi ? radians - 2 * pi * std::round(radians / (2 * pi)) : radians;
}

}  // namespace gyro4all::illusion
