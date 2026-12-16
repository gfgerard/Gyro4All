// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once

#include "nms_camera.hpp"

#include <bit>
#include <span>

namespace gyro4all::nms {

// An entity stores only the components named by its bitset, in type order.
inline std::optional<unsigned> component_slot(std::span<const uint64_t> types, unsigned type) {
    const unsigned word = type / 64;
    const uint64_t mask = uint64_t{1} << (type % 64);
    if (word >= types.size() || !(types[word] & mask)) return std::nullopt;
    unsigned slot = std::popcount(types[word] & (mask - 1));
    for (unsigned i = 0; i < word; ++i) slot += std::popcount(types[i]);
    return slot;
}

inline bool cockpit_view(uint32_t camera_mask, bool has_ship) {
    return has_ship && camera_mask == 0x10;
}

struct ShipAxes {
    float yaw = 0;
    float pitch = 0;
};

struct CockpitFrame {
    Camera camera{};
    ShipAxes offset{};
    bool accepts_gyro = false;

    void update(Camera current, bool cursor) {
        // A slow frame must not discard the current cockpit's absolute look target.
        if (camera != current) offset = {};
        camera = current;
        accepts_gyro = current.owner && !cursor;
    }
};

inline ShipAxes add_ship_input(ShipAxes native, ShipAxes gyro) {
    const auto mix = [](float input, float turn) {
        return std::abs(input) <= 1 && std::isfinite(turn) && turn != 0
            ? std::clamp(input + turn, -1.0f, 1.0f) : input;
    };
    return {mix(native.yaw, gyro.yaw), mix(native.pitch, gyro.pitch)};
}

inline bool valid_cockpit_range(float degrees) {
    return degrees > 0 && degrees <= 180;
}

// The cockpit consumes an absolute look target as a fraction of its native range.
inline ShipAxes advance_cockpit_look(ShipAxes offset, float pitch, float yaw, float yaw_range, float pitch_range) {
    if (!valid_cockpit_range(yaw_range) || !valid_cockpit_range(pitch_range)) return offset;
    return {std::clamp(offset.yaw + yaw / yaw_range, -1.0f, 1.0f),
            std::clamp(offset.pitch + pitch / pitch_range, -1.0f, 1.0f)};
}

}  // namespace gyro4all::nms
