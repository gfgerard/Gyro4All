#pragma once

#include "mem.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gyro4all::insomniac {

struct CameraLayout {
    uintptr_t view_table;
    uintptr_t actor_pool_pointer;
    uintptr_t actor_pool_count;
    uintptr_t mover_descriptor;
    uintptr_t camera_node_vtable;
    uintptr_t follow_mover_vtable;
};

// Steam 4.0630.0.0 in both games. The engine verifies the PE before using either layout.
inline constexpr CameraLayout kRemasteredCamera{0x60444D0, 0x7A44380, 0x7A4439C, 0x6D04170, 0x3CF3730, 0x3871FD8};
inline constexpr CameraLayout kMilesMoralesCamera{0x6A4B920, 0x83FA000, 0x83FA01C, 0x7763C20, 0x43E9A00, 0x3DC8708};

constexpr uintptr_t kViewTransform = 0x0C;
constexpr uintptr_t kMoverAngles = 0x2B4;
constexpr double kRad = std::numbers::pi / 180.0;
constexpr double kPitchLimit = 85.0;

struct Camera {
    uintptr_t node = 0;
    uintptr_t mover = 0;
    uint32_t actor_handle = 0;
};

struct Angles {
    float yaw;
    float pitch;
};

// Negative angles correspond to gyro right/up. Leave any out-of-range pitch set by the game alone until it moves inward.
inline double limit_pitch(float old_pitch, double delta) {
    const double pitch = -old_pitch / kRad;
    return std::clamp(delta, std::min(0.0, -kPitchLimit - pitch), std::max(0.0, kPitchLimit - pitch));
}

inline Angles turn(Angles old, double pitch, double yaw) {
    return {static_cast<float>(std::remainder(old.yaw - yaw * kRad, 2 * std::numbers::pi)),
            static_cast<float>(old.pitch - limit_pitch(old.pitch, pitch) * kRad)};
}

template <typename Read>
Camera active_camera(uintptr_t image, const CameraLayout& layout, const Read& read) {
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
    uint32_t kind = 0, handle = 0;
    if (!node || pointer(node) != image + layout.camera_node_vtable || !read(node + 8, kind) || kind != 1 ||
        !read(node + 0xB8, handle) || !handle) return {};

    const uint32_t index = handle & 0xFFFFF, generation = (handle >> 20) & 0x7FF;
    uint32_t limit = 0;
    const uintptr_t pool = pointer(image + layout.actor_pool_pointer);
    if (!pool || !generation || !read(image + layout.actor_pool_count, limit) || index >= limit) return {};
    const uintptr_t actor = pool + 0xC0 * index;
    uint16_t live_generation = 0, size = 0;
    if (!read(actor + 0x10, live_generation) || live_generation != generation || !read(actor + 0x88, size)) return {};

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
    if (!mover || pointer(mover) != image + layout.follow_mover_vtable) return {};
    return {node, mover, handle};
}

}  // namespace gyro4all::insomniac
