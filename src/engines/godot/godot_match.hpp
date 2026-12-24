// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The parts of the Godot camera search with no game access (unit-tested): which values moved as the camera did, and the
// profile text of the ones found.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <string>
#include <vector>

#include "util.hpp"

namespace gyro4all::godot {

enum Axis { Yaw = 0, Pitch = 1 };

struct Angles {
    double yaw = 0, pitch = 0;  // degrees: right, up
    double of(int axis) const { return axis == Yaw ? yaw : pitch; }
};

// The view direction from a Transform3D's basis rows: a Godot camera looks along its -Z; +X is right, +Y up.
inline Angles view_angles(double forward_x, double forward_y, double forward_z) {
    constexpr double kDeg = 180 / std::numbers::pi;
    return {std::atan2(forward_x, -forward_z) * kDeg, std::asin(std::clamp(forward_y, -1.0, 1.0)) * kDeg};
}

inline constexpr double kMinTurn = 4;  // degrees the camera must turn between two snapshots to say anything about a value

// A value's units per degree of camera turn (degrees or radians, either sense) when it changed by `change` while the camera
// turned by `turned` degrees, 0 when it didn't follow. A yaw may have wrapped on either side.
inline double follow_scale(int axis, double turned, double change) {
    if (std::abs(turned) < kMinTurn || !std::isfinite(change)) return 0;
    constexpr double kRad = std::numbers::pi / 180;
    for (const double scale : {1.0, -1.0, kRad, -kRad}) {
        double off = change / scale - turned;
        if (axis == Yaw) off = std::remainder(off, 360.0);
        if (std::abs(off) <= std::max(0.04 * std::abs(turned), 0.35) &&
            // A wrapped match must still be a change: a full turn leaves a constant where it was.
            std::abs(std::remainder(turned, 360.0)) >= kMinTurn)
            return scale;
    }
    return 0;
}

// A path without the numbers of Godot's automatic node names ("@Camera3D@23" -> "@Camera3D@*"): they count the nodes made
// before, so they change between levels and sessions.
inline std::string stable_path(const std::string& path) {
    std::string out;
    for (size_t i = 0; i < path.size();) {
        const bool starts = path[i] == '@' && (i == 0 || path[i - 1] == '/' || path[i - 1] == ':');
        const size_t end = std::min(path.find('/', i), path.size()), number = starts ? path.find('@', i + 1) : end;
        if (starts && number + 1 < end && path.find_first_not_of("0123456789", number + 1) >= end) {
            out.append(path, i, number + 1 - i).append("*");
            i = end;
        } else {
            out += path[i++];
        }
    }
    return out;
}

// Two snapshots in a row in the same scale: a value that follows the camera.
struct Follower {
    static constexpr int kHits = 2;
    int hits = 0;
    double scale = 0;

    bool follows() const { return hits >= kHits; }
    void add(int axis, double turned, double change) {
        if (std::abs(turned) < kMinTurn) {
            // The camera didn't turn on this axis: a value that moved anyway isn't it.
            if (scale != 0 && std::abs(turned) < 0.3 && std::abs(change / scale) > 2 &&
                (axis == Pitch || std::abs(std::remainder(change / scale, 360.0)) > 2))
                *this = {};
            return;
        }
        const double s = follow_scale(axis, turned, change);
        hits = s == 0 ? 0 : s == scale ? hits + 1 : 1;
        scale = s;
    }
};

// Whether a view's value is the player's look state, from frames with look input: when the player turns the camera, it turns
// too. A camera that stays still while the value moves is no evidence: a menu or a scripted moment.
struct LookCheck {
    static constexpr double kEnough = 20, kFollows = 0.25, kCut = 20;  // degrees; a bigger jump in a frame is a cut
    double camera = 0, value = 0;
    int ignored = 0;

    // True when the value stayed behind twice in a row: it is something else.
    bool add(double camera_turned, double value_turned) {
        if (std::abs(camera_turned) >= kCut) return false;
        camera += std::abs(camera_turned);
        value += std::abs(value_turned);
        if (camera < kEnough) return false;
        ignored = value < kFollows * camera ? ignored + 1 : 0;
        camera = value = 0;
        return ignored >= 2;
    }
};

// Where a value is: a node (a path from the camera, or an absolute one), its property ("state:yaw" = the property of an
// object the node's script holds), the component of a vector (-1 = a plain number), and its units per degree.
struct Target {
    std::string path, member;
    int component = -1;
    double scale = 0;

    std::string text() const {
        char number[32];
        std::snprintf(number, sizeof number, "%.9g", scale);
        return path + "|" + member + "|" + (component < 0 ? "-" : component == 0 ? "x" : "y") + "|" + number;
    }
};

inline bool parse_target(const std::string& text, Target& out) {
    const std::vector<std::string> parts = split(text, '|');
    if (parts.size() != 4) return false;
    out.path = parts[0], out.member = parts[1];
    if (parts[2] != "-" && parts[2] != "x" && parts[2] != "y") return false;
    out.component = parts[2] == "x" ? 0 : parts[2] == "y" ? 1 : -1;
    char* end = nullptr;
    out.scale = std::strtod(parts[3].c_str(), &end);
    return end && !*end && std::isfinite(out.scale) && out.scale != 0;
}

// "target;target": the value the gyro turns, then its copies in the scripts, turned with it.
inline std::vector<Target> parse_targets(const std::string& text) {
    std::vector<Target> out;
    for (const std::string& part : split(text, ';')) {
        Target target;
        if (!parse_target(part, target)) return {};
        out.push_back(target);
    }
    return out;
}

inline std::string targets_text(const std::vector<Target>& targets) {
    std::string text;
    for (const Target& target : targets) text += (text.empty() ? "" : ";") + target.text();
    return text;
}

}  // namespace gyro4all::godot
