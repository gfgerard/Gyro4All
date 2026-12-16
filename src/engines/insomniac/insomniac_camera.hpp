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

// Where a view keeps its camera: the node trees of the Spider-Man games and Rift Apart, or Sunset Overdrive's older
// CameraSystem, a flat array with one record per view (no nodes, no blends).
enum class ViewTable { NodeTree, Array };

struct CameraLayout {
    uintptr_t view_table;
    uintptr_t actor_pool_pointer;
    uintptr_t actor_pool_count;
    uintptr_t mover_descriptor;
    uintptr_t camera_node_vtable;             // NodeTree only
    std::array<uintptr_t, 2> mover_vtables;  // the movers the gyro turns (0: unused)
    uintptr_t node_handle = 0xB8;            // in a camera node (or view record): its camera actor's handle
    uintptr_t actor_generation = 0x10;
    uintptr_t blend_target = 0;  // in a blend node: the node it blends to, whose camera the game uses (0: no gyro in blends)
    uintptr_t pitch_limits = 0;  // in the mover: its own lowest and highest pitch, radians (0: kPitchLimit)
    uintptr_t node_fov = 0;      // in a node: the view's horizontal FOV, radians (0: unknown)
    uintptr_t game_ticks = 0;    // a counter that stops in pause (0: a view that doesn't move counts as paused)
    ViewTable views = ViewTable::NodeTree;
    uintptr_t node_transform = 0x0C;  // in a node: the view's 4x4 transform
    uintptr_t actor_stride = 0xC0;
    uintptr_t mover_angles = 0x2B4;   // in the mover: yaw and pitch, radians
    uintptr_t on_foot_fov = 0;        // the game's on-foot horizontal FOV, degrees; 0 until a level loads (0: unknown)
    uintptr_t mover_speed = 0;        // in the mover: the yaw speed the game turns it at, radians/s (0: unknown)
    uintptr_t frame_time = 0;         // the game's last frame time, seconds (a double), for mover_speed
    // The camera actor's components that turn the view by themselves until the player's stick moves (0: unknown):
    // FollowModifierFollower, back behind the player, and FollowModifierTargetFacing, along a rail while grinding.
    // With them, game_ticks is the game time in seconds, a double.
    uintptr_t follower_vtable = 0;
    uintptr_t target_facing_vtable = 0;
    uintptr_t hud = 0;                // pointer to the HUD, which holds the weapon wheel's control (0: unknown)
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

// Sunset Overdrive, Steam build 3373500 (file version 2693). The descriptor is LookCameraMover's, as in Rift Apart.
inline constexpr CameraLayout kSunsetOverdriveCamera{
    .view_table = 0x37ABED0,
    .actor_pool_pointer = 0x4278FD0,
    .actor_pool_count = 0x4278FEC,
    .mover_descriptor = 0x3C8DD30,
    .camera_node_vtable = 0,
    .mover_vtables = {0x24E3380, 0x24E3298},
    .node_handle = 0,
    .pitch_limits = 0x270,
    .node_fov = 0x108,
    .game_ticks = 0x427CE88,
    .views = ViewTable::Array,
    .node_transform = 0xA8,
    .actor_stride = 0xA0,
    .mover_angles = 0x260,
    .on_foot_fov = 0x3B42718,
    .mover_speed = 0x268,
    .frame_time = 0x427CEA8,
    .follower_vtable = 0x24E23B8,
    .target_facing_vtable = 0x24E20F8,
    .hud = 0x420F1C8,
};

constexpr double kRad = std::numbers::pi / 180.0;
constexpr double kPitchLimit = 85.0;

struct Camera {
    uintptr_t node = 0;  // the view's node (or record): its transform is what the game shows, blends included
    uintptr_t mover = 0;
    uint32_t actor_handle = 0;
    uintptr_t actor = 0;
};

struct Angles {
    float yaw;
    float pitch;
};

// The horizontal FOV that counts as unzoomed, degrees. A view wider than the game's on-foot FOV (Sunset Overdrive while
// grinding and bouncing) isn't zoomed either: it is its own reference, so the gyro keeps its on-foot speed.
inline double unzoomed_fov(double setting, double on_foot, double current, double widest) {
    if (setting > 0) return setting;
    return on_foot >= 20 && on_foot <= 150 ? std::max(on_foot, current) : widest;
}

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

// The weapon wheel is open. Its control (the HUD's quickSelectManager) starts with a pointer back to the HUD; the byte is
// set by the game's OpenQuickselect and cleared by its CloseQuickselect.
template <typename Read>
bool weapon_wheel_open(uintptr_t image, const CameraLayout& layout, const Read& read) {
    constexpr uintptr_t kControl = 0x1528, kOpen = 0xC;
    uintptr_t hud = 0, owner = 0;
    uint8_t open = 0;
    return layout.hud && read(image + layout.hud, hud) && mem::plausible(hud) && read(hud + kControl, owner) && owner == hud &&
           read(hud + kControl + kOpen, open) && open == 1;
}

// The view's camera and the mover that holds its angles. `other_mover` (optional) gets a mover the layout doesn't list.
template <typename Read>
Camera active_camera(uintptr_t image, const CameraLayout& layout, const Read& read, uintptr_t* other_mover = nullptr) {
    const auto pointer = [&read](uintptr_t address) -> uintptr_t {
        uintptr_t value = 0;
        return mem::plausible(address) && read(address, value) && mem::plausible(value) ? value : 0;
    };

    const uintptr_t views = image + layout.view_table;
    uintptr_t node = 0, source = 0;
    uint32_t count = 0, handle = 0;
    if (layout.views == ViewTable::Array) {
        if (!read(views + 0x18, count) || count != 1) return {};
        source = node = pointer(views + 8);
        if (!node) return {};
    } else {
        // Alternate and composite views can be transitions, photo mode or cutscenes. Only turn the verified primary camera.
        uint8_t alternate = 0;
        if (!read(views + 0xB0, count) || count != 1 || !read(views + 0x106, alternate) || alternate) return {};
        source = node = pointer(pointer(views));
        uint32_t kind = 0;
        if (!node || !read(node + 8, kind)) return {};
        for (int depth = 0; layout.blend_target && kind == 2 && depth < 8; ++depth) {
            source = pointer(source + layout.blend_target);
            if (!source || !read(source + 8, kind)) return {};
        }
        if (kind != 1 || pointer(source) != image + layout.camera_node_vtable) return {};
    }
    if (!read(source + layout.node_handle, handle) || !handle) return {};

    const uint32_t index = handle & 0xFFFFF, generation = (handle >> 20) & 0x7FF;
    uint32_t limit = 0;
    const uintptr_t pool = pointer(image + layout.actor_pool_pointer);
    if (!pool || !generation || !read(image + layout.actor_pool_count, limit) || index >= limit) return {};
    const uintptr_t actor = pool + layout.actor_stride * index;
    uint16_t live_generation = 0, size = 0;
    if (!read(actor + layout.actor_generation, live_generation) || live_generation != generation || !read(actor + 0x88, size)) return {};

    const auto turned = [&](uintptr_t component) {
        const uintptr_t vtable = component ? pointer(component) : 0;
        return vtable && std::ranges::any_of(layout.mover_vtables, [&](uintptr_t accepted) {
            return accepted && vtable == image + accepted;
        });
    };
    // The camera actor's descriptor-to-component table uses linear probing. Small actors can use a flat list, which has
    // each component once, under its own class: there a mover derived from the descriptor's class is found by its vtable.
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
            const uintptr_t component = pointer(slot + 8);
            if (pointer(slot) != descriptor && !turned(component)) continue;
            mover = component;
            break;
        }
    }
    if (turned(mover)) return {node, mover, handle, actor};
    if (other_mover) *other_mover = mover;
    return {};
}

// Keeps the game's automatic turns off for kRecentreHold after a gyro turn, as the player's stick does, through the times
// those components wait for anyway; a longer wait of the game's own stays. They are only in the actor's flat list: its
// table gives the first component of each base class, and TargetFacing is Follower's. Returns the TargetFacing held, if any.
inline constexpr double kRecentreHold = 0.5;

template <typename Read, typename Write>
uintptr_t hold_recentring(uintptr_t image, const CameraLayout& layout, uintptr_t actor, const Read& read, const Write& write) {
    if (!layout.follower_vtable || !actor) return 0;
    uintptr_t entries = 0, facing = 0;
    uint16_t count = 0;
    double now = 0;
    if (!read(actor + 0x68, entries) || !mem::plausible(entries) || !read(actor + 0x70, count) || count > 512 ||
        !read(image + layout.game_ticks, now) || !std::isfinite(now) || now < 0)
        return 0;
    for (uintptr_t i = 0; i < count; ++i) {
        uintptr_t component = 0, vtable = 0;
        if (!read(entries + 16 * i + 8, component) || !mem::plausible(component) || !read(component, vtable)) continue;
        if (vtable == image + layout.follower_vtable) {
            // It counts kRecentreHold (its own setting) from this time on, once its next update has seen it pending.
            const auto until = static_cast<float>(now + 0.05);
            float wait = 0;
            if (read(component + 0x10C, wait) && wait < until) write(component + 0x10C, until);
        } else if (vtable == image + layout.target_facing_vtable) {
            uint8_t stick_ends_it = 0, runs_with_stick = 0;
            if (!read(component + 0xC1, stick_ends_it) || !read(component + 0xC2, runs_with_stick) ||
                (!stick_ends_it && runs_with_stick))
                continue;  // the stick wouldn't stop this one either
            struct Start { float delay, since; } start{};
            if (!read(component + 0x98, start)) continue;
            if (double(start.since) + start.delay < now + kRecentreHold)
                write(component + 0x98, Start{static_cast<float>(kRecentreHold), static_cast<float>(now)});
            write(component + 0x7C, uint64_t{0});  // its turn speed (yaw, pitch): it starts from rest again
            facing = component;
        }
    }
    return facing;
}

}  // namespace gyro4all::insomniac
