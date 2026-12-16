// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once

#include "mem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace gyro4all::insomniac {

struct CameraLayout {
    uintptr_t view_table;
    uintptr_t actor_pool_pointer;
    uintptr_t actor_pool_count;
    uintptr_t mover_descriptor;
    uintptr_t camera_node_vtable;
    std::array<uintptr_t, 2> mover_vtables;  // the movers the gyro turns (0: unused)
    uintptr_t node_handle = 0xB8;            // in a camera node: its camera actor's handle
    uintptr_t actor_generation = 0x10;
    uintptr_t blend_target = 0;  // in a blend node: the node it blends to, whose camera the game uses (0: no gyro in blends)
    uintptr_t pitch_limits = 0;  // in the mover: its own lowest and highest pitch, radians (0: kPitchLimit)
    uintptr_t node_fov = 0;      // in a node: the view's horizontal FOV, radians (0: unknown)
    uintptr_t game_ticks = 0;    // a counter that stops in pause (0: a view that doesn't move counts as paused)
};

// The engine verifies the PE before using a layout. Spider-Man: Steam 4.0630.0.0 in both games.
inline constexpr CameraLayout kRemasteredCamera{0x60444D0, 0x7A44380, 0x7A4439C, 0x6D04170, 0x3CF3730, {0x3871FD8}};
inline constexpr CameraLayout kMilesMoralesCamera{0x6A4B920, 0x83FA000, 0x83FA01C, 0x7763C20, 0x43E9A00, {0x3DC8708}};
// Ratchet & Clank: Rift Apart, Steam 3.630.1.0. The descriptor is LookCameraMover's, which every mover derived from it
// registers too; of those, StrafeCameraMover (on foot) and TurretCameraMover.
inline constexpr CameraLayout kRiftApartCamera{
    .view_table = 0x52DEDE0,
    .actor_pool_pointer = 0x6748978,
    .actor_pool_count = 0x6748994,
    .mover_descriptor = 0x68AFA00,
    .camera_node_vtable = 0x32C0D50,
    .mover_vtables = {0x2EE5A00, 0x2EE5D30},
    .node_handle = 0xF8,
    .actor_generation = 0x8,
    .blend_target = 0x100,
    .pitch_limits = 0x2C4,
    .node_fov = 0xA4,
    .game_ticks = 0x6794FD4,
};

constexpr uintptr_t kViewTransform = 0x0C;
constexpr uintptr_t kMoverAngles = 0x2B4;
constexpr double kRad = std::numbers::pi / 180.0;
constexpr double kPitchLimit = 85.0;

struct Camera {
    uintptr_t node = 0;  // the view's node: its transform is what the game shows, blends included
    uintptr_t mover = 0;
    uint32_t actor_handle = 0;
};

struct Angles {
    float yaw;
    float pitch;
};

// How far the view can look down and up, in degrees (up positive, the gyro's sense).
struct PitchRange {
    double down = -kPitchLimit;
    double up = kPitchLimit;
};

// The mover's own limits are in its sense (down positive). Anything that isn't a range around level: the default.
inline PitchRange pitch_range(float lowest, float highest) {
    if (!(lowest >= -1.6f && lowest <= 0 && highest >= 0 && highest <= 1.6f && highest > lowest)) return {};
    return {-highest / kRad, -lowest / kRad};
}

// Negative angles correspond to gyro right/up. Leave any out-of-range pitch set by the game alone until it moves inward.
inline double limit_pitch(float old_pitch, double delta, PitchRange range = {}) {
    const double pitch = -old_pitch / kRad;
    return std::clamp(delta, std::min(0.0, range.down - pitch), std::max(0.0, range.up - pitch));
}

inline Angles turn(Angles old, double pitch, double yaw, PitchRange range = {}) {
    return {static_cast<float>(std::remainder(old.yaw - yaw * kRad, 2 * std::numbers::pi)),
            static_cast<float>(old.pitch - limit_pitch(old.pitch, pitch, range) * kRad)};
}

// The view's camera and the mover that holds its angles. `other_mover` (optional) gets a mover the layout doesn't list.
template <typename Read>
Camera active_camera(uintptr_t image, const CameraLayout& layout, const Read& read, uintptr_t* other_mover = nullptr) {
    const auto pointer = [&read](uintptr_t address) -> uintptr_t {
        uintptr_t value = 0;
        return mem::plausible(address) && read(address, value) && mem::plausible(value) ? value : 0;
    };

    // Alternate and composite views can be transitions, photo mode or cutscenes. Only turn the verified primary camera.
    const uintptr_t views = image + layout.view_table;
    uint32_t count = 0;
    uint8_t alternate = 0;
    if (!read(views + 0xB0, count) || count != 1 || !read(views + 0x106, alternate) || alternate) return {};
    const uintptr_t node = pointer(pointer(views));
    uintptr_t source = node;
    uint32_t kind = 0, handle = 0;
    if (!node || !read(node + 8, kind)) return {};
    for (int depth = 0; layout.blend_target && kind == 2 && depth < 8; ++depth) {
        source = pointer(source + layout.blend_target);
        if (!source || !read(source + 8, kind)) return {};
    }
    if (kind != 1 || pointer(source) != image + layout.camera_node_vtable ||
        !read(source + layout.node_handle, handle) || !handle) return {};

    const uint32_t index = handle & 0xFFFFF, generation = (handle >> 20) & 0x7FF;
    uint32_t limit = 0;
    const uintptr_t pool = pointer(image + layout.actor_pool_pointer);
    if (!pool || !generation || !read(image + layout.actor_pool_count, limit) || index >= limit) return {};
    const uintptr_t actor = pool + 0xC0 * index;
    uint16_t live_generation = 0, size = 0;
    if (!read(actor + layout.actor_generation, live_generation) || live_generation != generation || !read(actor + 0x88, size)) return {};

    // The camera actor's descriptor-to-component table uses linear probing. Small actors can use a flat list.
    const uintptr_t descriptor = image + layout.mover_descriptor;
    uintptr_t mover = 0;
    if (size) {
        const uintptr_t entries = pointer(actor + 0x80);
        if (!entries || size > 4096 || (size & (size - 1))) return {};
        for (uintptr_t probe = 0; probe < size; ++probe) {
            const uintptr_t slot = entries + 16 * (((descriptor >> 4) + probe) & (size - 1));
            const uintptr_t key = pointer(slot);
            if (!key) break;
            if (key != descriptor) continue;
            mover = pointer(slot + 8);
            break;
        }
    } else {
        const uintptr_t entries = pointer(actor + 0x68);
        if (!entries || !read(actor + 0x70, size) || size > 512) return {};
        for (uintptr_t i = 0; i < size; ++i) {
            const uintptr_t slot = entries + 16 * i;
            if (pointer(slot) != descriptor) continue;
            mover = pointer(slot + 8);
            break;
        }
    }
    const uintptr_t vtable = mover ? pointer(mover) : 0;
    if (!vtable) return {};
    for (const uintptr_t accepted : layout.mover_vtables)
        if (accepted && vtable == image + accepted) return {node, mover, handle};
    if (other_mover) *other_mover = mover;
    return {};
}

}  // namespace gyro4all::insomniac
