// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Comparing copies of a game object taken in two states (the gyro's writes kept, or undone), for the RDR2 camera log
// (rdr2_diag.cpp): RAGE has no reflection, so what tells the states apart can only be found as offsets. No game access,
// unit-tested.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string>
#include <vector>

namespace gyro4all::rage {

using Bytes = std::vector<uint8_t>;  // an object's copy, from its start

template <class T>
T value_at(const Bytes& bytes, size_t offset) {
    T v{};
    if (offset + sizeof v <= bytes.size()) std::memcpy(&v, bytes.data() + offset, sizeof v);
    return v;
}

// One field that has one value in every copy of the first state and another in every copy of the second.
struct Change {
    enum class Kind { Flag, Pointer, Float };  // Flag: an integer, a bool or packed bytes
    Kind kind = Kind::Flag;
    uint32_t offset = 0;
    uint32_t size = 4;  // bytes: 1 (the rest of its 4 bytes varies), 4 or 8
    uint64_t before = 0, after = 0;
};

// A heap or module address (x64): never packed small numbers.
inline bool looks_like_pointer(uint64_t v) { return v >= 0x10'0000'0000ull && v < 0x7FFF'FFFF'0000ull && (v & 3) == 0; }

inline bool looks_like_float(uint32_t v) {
    float f;
    std::memcpy(&f, &v, sizeof f);
    return v != 0 && std::isfinite(f) && std::abs(f) >= 1e-6f && std::abs(f) <= 1e7f;
}

// The fields that tell the two states apart, flags first, then pointers, then floats (a place or an angle that only
// happened to stand still). Empty with a state without copies.
inline std::vector<Change> stable_changes(std::span<const Bytes> before, std::span<const Bytes> after) {
    std::vector<Change> out;
    if (before.empty() || after.empty()) return out;
    size_t size = before[0].size();
    for (const auto& group : {before, after})
        for (const Bytes& b : group) size = std::min(size, b.size());
    const auto steady = [](std::span<const Bytes> group, size_t at, size_t n) {
        return std::all_of(group.begin(), group.end(),
                           [&](const Bytes& b) { return std::memcmp(b.data() + at, group[0].data() + at, n) == 0; });
    };
    const auto changed = [&](size_t at, size_t n) {
        return std::memcmp(before[0].data() + at, after[0].data() + at, n) != 0 && steady(before, at, n) && steady(after, at, n);
    };
    for (size_t at = 0; at + 8 <= size; at += 8) {
        const auto a = value_at<uint64_t>(before[0], at), b = value_at<uint64_t>(after[0], at);
        if ((looks_like_pointer(a) || looks_like_pointer(b)) && (a == 0 || b == 0 || looks_like_pointer(a) == looks_like_pointer(b))) {
            if (changed(at, 8)) out.push_back({Change::Kind::Pointer, uint32_t(at), 8, a, b});
            continue;
        }
        for (size_t d = at; d < at + 8; d += 4) {
            const auto x = value_at<uint32_t>(before[0], d), y = value_at<uint32_t>(after[0], d);
            const bool number = (looks_like_float(x) || x == 0) && (looks_like_float(y) || y == 0) && (x || y);
            if (changed(d, 4)) {
                out.push_back({number ? Change::Kind::Float : Change::Kind::Flag, uint32_t(d), 4, x, y});
            } else if (!number) {
                for (size_t i = d; i < d + 4; ++i)
                    if (changed(i, 1)) out.push_back({Change::Kind::Flag, uint32_t(i), 1, before[0][i], after[0][i]});
            }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Change& l, const Change& r) { return l.kind < r.kind; });
    return out;
}

// Those of the changes whose first value is back in every one of these later copies.
inline std::vector<Change> came_back(const std::vector<Change>& changes, std::span<const Bytes> again) {
    std::vector<Change> out;
    if (again.empty()) return out;
    for (const Change& c : changes)
        if (std::all_of(again.begin(), again.end(), [&](const Bytes& b) {
                return c.offset + c.size <= b.size() && std::memcmp(b.data() + c.offset, &c.before, c.size) == 0;
            }))
            out.push_back(c);
    return out;
}

inline std::string text(const Change& c) {
    if (c.kind == Change::Kind::Float) {
        const uint32_t a = uint32_t(c.before), b = uint32_t(c.after);
        float x, y;
        std::memcpy(&x, &a, sizeof x);
        std::memcpy(&y, &b, sizeof y);
        return std::format("+0x{:x} {:.4g}->{:.4g}", c.offset, x, y);
    }
    return std::format("+0x{:x}{} 0x{:x}->0x{:x}", c.offset, c.size == 1 ? " (byte)" : "", c.before, c.after);
}

// A field that holds the view: a unit vector along it (or against it), or its heading as an angle.
struct ViewField {
    uint32_t offset = 0;
    std::string what;
    bool operator==(const ViewField&) const = default;
};

// heading, pitch: radians, as the RDR2 module reads them (heading = atan2(-x, y), pitch = asin(z)). A heading near a
// multiple of 90 degrees isn't searched as an angle: too many fields hold 0 or a quarter turn.
inline std::vector<ViewField> view_fields(const Bytes& bytes, double heading, double pitch) {
    constexpr double kPi = 3.14159265358979323846, kDeg = 180 / kPi;
    constexpr double kClose = 0.004;  // radians (0.23 deg)
    std::vector<ViewField> out;
    const double fx = -std::sin(heading) * std::cos(pitch), fy = std::cos(heading) * std::cos(pitch), fz = std::sin(pitch);
    const bool angle = std::abs(std::remainder(heading, kPi / 2)) > 0.05;
    for (size_t at = 0; at + 4 <= bytes.size(); at += 4) {
        if (at + 12 <= bytes.size()) {
            const double x = value_at<float>(bytes, at), y = value_at<float>(bytes, at + 4), z = value_at<float>(bytes, at + 8);
            const auto along = [&](double s) {
                return std::abs(x - s * fx) < kClose && std::abs(y - s * fy) < kClose && std::abs(z - s * fz) < kClose;
            };
            if (along(1) || along(-1)) {
                out.push_back({uint32_t(at), along(1) ? "direction" : "direction, reversed"});
                at += 8;
                continue;
            }
        }
        if (!angle) continue;
        const double v = value_at<float>(bytes, at);
        if (!std::isfinite(v)) continue;
        for (const double unit : {1.0, kDeg})
            for (const double sign : {1.0, -1.0})
                if (std::abs(v / unit) < 2 * kPi + kClose && std::abs(std::remainder(v / unit - sign * heading, 2 * kPi)) < kClose) {
                    std::string what = std::format("{}heading in {}", sign < 0 ? "-" : "", unit == 1 ? "radians" : "degrees");
                    // Its pitch, if it is next to it: what an angle pair looks like.
                    for (const int d : {-8, -4, 4, 8}) {
                        const auto next = ptrdiff_t(at) + d;
                        if (next < 0 || size_t(next) + 4 > bytes.size() || std::abs(pitch) < 0.05) continue;
                        if (std::abs(std::abs(value_at<float>(bytes, size_t(next)) / unit) - std::abs(pitch)) < kClose)
                            what += std::format(", pitch at +0x{:x}", next);
                    }
                    out.push_back({uint32_t(at), what});
                }
    }
    return out;
}

// The fields in both lists (the view held in one copy after another: not a chance match).
inline std::vector<ViewField> in_both(const std::vector<ViewField>& a, const std::vector<ViewField>& b) {
    std::vector<ViewField> out;
    for (const ViewField& f : a)
        if (std::any_of(b.begin(), b.end(), [&](const ViewField& g) { return g.offset == f.offset; })) out.push_back(f);
    return out;
}

}  // namespace gyro4all::rage
