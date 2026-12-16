// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once

#include "engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

namespace gyro4all::nms {

struct Direction {
    float x, y, z;
};

struct Look {
    Direction direction;
    float pitch;
};

enum class View : uint32_t {
    None, FirstPerson, ThirdPerson, ShipFreeLook = 4, Minotaur, Roamer, Exocraft, ExocraftCockpit
};

struct Camera {
    uintptr_t owner = 0;
    View view = View::None;
    uintptr_t manager = 0;
    bool operator==(const Camera&) const = default;
};

inline EngineFrame stick_fallback_frame(bool cursor) {
    EngineFrame frame{};
    frame.in_game = true;
    frame.view_id = uint32_t(View::FirstPerson);
    frame.no_camera = true;
    frame.cursor = cursor;
    frame.target = "unknown camera layout (gyro as right stick)";
    return frame;
}

inline View exocraft_view(uint32_t camera_mask, uint32_t vehicle_type) {
    // cGcVehicleType lists Buggy through Mech in this executable build.
    if (camera_mask != (1u << 5) || vehicle_type > 6) return View::None;
    if (vehicle_type == 0) return View::Roamer;
    if (vehicle_type == 6) return View::Minotaur;
    return View::Exocraft;
}

inline bool is_exocraft(View view) {
    return view == View::Minotaur || view == View::Roamer || view == View::Exocraft;
}

inline View on_foot_view(uint32_t camera_mask, uint8_t gameplay_ui) {
    if (gameplay_ui != 1) return View::None;
    switch (camera_mask) {
        case 1u << 4: return View::FirstPerson;
        case 1u << 6: return View::ThirdPerson;
        default:      return View::None;
    }
}

struct OrbitAngles {
    float yaw, pitch;
};

inline bool valid_orbit(OrbitAngles angles) {
    return std::abs(angles.yaw) <= 360 && std::abs(angles.pitch) <= 90;
}

inline double limit_orbit_pitch(float old_pitch, double pitch) {
    return std::clamp(pitch, std::min(0.0, -89.0 - old_pitch), std::max(0.0, 89.0 - old_pitch));
}

inline std::optional<OrbitAngles> turn_orbit(OrbitAngles current, double pitch, double yaw,
                                           View view = View::ThirdPerson) {
    if (!valid_orbit(current) || !std::isfinite(pitch) || !std::isfinite(yaw)) return std::nullopt;
    const double yaw_delta = is_exocraft(view) ? -yaw : yaw;
    return OrbitAngles{static_cast<float>(std::fmod(current.yaw + yaw_delta, 360.0)),
                       static_cast<float>(current.pitch + limit_orbit_pitch(current.pitch, pitch))};
}

inline bool valid_pitch(float pitch) {
    return std::abs(pitch) <= 90;
}

inline double limit_pitch(float old_pitch, double pitch) {
    return std::clamp(pitch, std::min(0.0, old_pitch - 84.0), std::max(0.0, old_pitch + 65.0));
}

inline std::optional<Look> turn_look(Look current, Direction up, double pitch, double yaw) {
    if (!valid_pitch(current.pitch) || !std::isfinite(pitch) || !std::isfinite(yaw)) return std::nullopt;

    const Direction direction = current.direction;
    const double up_length = std::hypot(up.x, up.y, up.z);
    const double direction_length = std::hypot(direction.x, direction.y, direction.z);
    if (!(up_length > 0.98 && up_length < 1.02 && direction_length > 0.98 && direction_length < 1.02))
        return std::nullopt;
    up = {static_cast<float>(up.x / up_length), static_cast<float>(up.y / up_length), static_cast<float>(up.z / up_length)};

    const double dot = up.x * direction.x + up.y * direction.y + up.z * direction.z;
    if (std::abs(dot) > 0.2) return std::nullopt;
    // The first-person direction has the opposite yaw sense around the local up. Positive stored pitch looks down.
    const double radians = -yaw * (std::numbers::pi / 180.0);
    const double cosine = std::cos(radians), sine = std::sin(radians), projection = dot * (1.0 - cosine);
    current.direction = {
        static_cast<float>(cosine * direction.x + sine * (up.y * direction.z - up.z * direction.y) + projection * up.x),
        static_cast<float>(cosine * direction.y + sine * (up.z * direction.x - up.x * direction.z) + projection * up.y),
        static_cast<float>(cosine * direction.z + sine * (up.x * direction.y - up.y * direction.x) + projection * up.z),
    };
    current.pitch = static_cast<float>(current.pitch - limit_pitch(current.pitch, pitch));
    return current;
}

}
