#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Mass Effect: Andromeda: the gyro's turn the view doesn't show yet. The camera takes its input on the game's 30 Hz tick,
// and each rendered frame shows the view between the last two ticks (start + fraction * (end - start), the angles go in 1:1
// with no spring), so a turn shows 33 ms late and in 30 Hz steps of speed. Knowing the turn each tick took, the frame's own
// view can be turned by the rest: ViewLead tells how much, turn_view does it. No game access, unit-tested.
// With a weapon out the camera follows the body, which takes the yaw one tick later while walking and two later standing (the
// pitch isn't late). So each tick's own view is compared with the one before, to tell which updates' yaw it has (ViewLead::seen).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace gyro4all::fb {

struct Turn {
    double yaw = 0, pitch = 0;  // degrees on screen: yaw right, pitch up positive
};

// A tick's own view, without the lead: whose it is, its heading (degrees, right positive) and the point it goes round.
struct TickView {
    uintptr_t camera = 0;
    double yaw = 0;
    std::optional<std::array<float, 3>> pivot;
};

// The gyro's total turn each tick's camera has taken.
class ViewLead {
public:
    // A camera update whose result is tick `id`: the gyro's total turn in it, and the stick's own yaw in this update.
    void tick(uint32_t id, Turn total, double stick_yaw = 0) {
        if (count_ == 0 || ticks_[last_].id != id) {
            last_ = (last_ + 1) % kTicks;
            if (count_ < kTicks) ++count_;
        }
        stick_yaw_ += stick_yaw;
        ticks_[last_] = {id, total, total.yaw + stick_yaw_};
    }

    // Tick `id`'s view, once it is the newest one: finds which update's yaw it shows, up to `most` ticks late (0 = this
    // camera is never late). The pitch never is: it doesn't go through the body. What no delay explains (the game's own turns,
    // or a wrong pick) is carried to the next ticks and fades: a wrong pick is put right while the turn goes on. Without a view,
    // or with another camera's, it is as late as the tick before. Only the first call for a tick counts.
    void seen(uint32_t id, const std::optional<TickView>& view, uint32_t most) {
        if (saw(id)) return;
        const Shown before = shown_[(id - 1) % kTicks];
        uint32_t late = 0;
        double rest = 0;
        if (most && before.known && before.id == id - 1) {
            late = std::min(before.late, most);
            const Tick* had = at(before.id - before.late);
            if (view && before.view && view->camera == before.view->camera && had) {
                const double turned = std::remainder(view->yaw - before.view->yaw, 360.0) + rest_;
                double best = std::numeric_limits<double>::infinity();
                const uint32_t same = late;
                for (uint32_t d = 0; d <= most && d <= before.late + 1; ++d) {
                    const Tick* has = at(id - d);
                    if (!has) continue;
                    const double left = turned - (has->input_yaw - had->input_yaw);
                    const double off = std::abs(left) + (d == same ? 0 : kSame);
                    if (off < best) best = off, late = d, rest = left * kCarried;
                }
            }
        }
        shown_[id % kTicks] = {true, id, late, view};
        late_ = late;
        rest_ = rest;
    }
    bool saw(uint32_t id) const { return shown_[id % kTicks].known && shown_[id % kTicks].id == id; }
    uint32_t late() const { return late_; }  // ticks, of the newest view seen

    // What a frame between tick `from` and tick `to` (fraction 0..1) lacks of the total turn now. Empty when the ticks aren't
    // known (the camera takes no input).
    std::optional<Turn> lead(uint32_t from, uint32_t to, float fraction, Turn now) const {
        const Tick *a = at(from), *b = at(to);
        const Tick *yaw_a = at(from - late_in(from)), *yaw_b = at(to - late_in(to));
        if (!b || !yaw_b || !(fraction >= 0 && fraction <= 1.5f)) return std::nullopt;
        if (!a || fraction == 0) a = b;  // at exactly 0 the game skips the interpolation: the newest tick as it is
        if (!yaw_a || fraction == 0) yaw_a = yaw_b;
        return Turn{now.yaw - std::lerp(yaw_a->total.yaw, yaw_b->total.yaw, fraction),
                    now.pitch - std::lerp(a->total.pitch, b->total.pitch, fraction)};
    }

    // The point the view of a frame between tick `from` and tick `to` goes round. It moves with the character, so it is taken
    // between the two ticks like the view: one held for a whole tick shakes the character while it walks. Empty when tick
    // `to`'s isn't known.
    std::optional<std::array<float, 3>> pivot(uint32_t from, uint32_t to, float fraction) const {
        const Shown &a = shown_[from % kTicks], &b = shown_[to % kTicks];
        if (!saw(to) || !b.view || !b.view->pivot) return std::nullopt;
        std::array<float, 3> p = *b.view->pivot;
        if (fraction != 0 && saw(from) && a.view && a.view->pivot && a.view->camera == b.view->camera)
            for (int k = 0; k < 3; ++k) p[k] = std::lerp((*a.view->pivot)[k], p[k], fraction);
        return p;
    }

    // The total turn given to tick `id`'s camera. A camera that starts in the tick after begins from that one's view; what the
    // body still owes it comes with the body.
    std::optional<Turn> taken(uint32_t id) const {
        const Tick* t = at(id);
        return t ? std::optional(t->total) : std::nullopt;
    }

private:
    static constexpr int kTicks = 16;
    static constexpr uint32_t kHeld = 4;  // ticks without an update keep the turn of the one before
    static constexpr double kSame = 0.3;  // a view fits another delay better only by more than this (degrees)
    static constexpr double kCarried = 0.8;  // of the unexplained turn, per tick

    struct Tick {
        uint32_t id = 0;
        Turn total;            // the gyro's
        double input_yaw = 0;  // with the stick's
    };
    struct Shown {
        bool known = false;
        uint32_t id = 0, late = 0;
        std::optional<TickView> view;
    };

    uint32_t late_in(uint32_t id) const { return saw(id) ? shown_[id % kTicks].late : late_; }

    const Tick* at(uint32_t id) const {
        const Tick* best = nullptr;
        for (int i = 0; i < count_; ++i) {
            const Tick& t = ticks_[(last_ + kTicks - i) % kTicks];
            if (id - t.id <= kHeld && (!best || id - t.id < id - best->id)) best = &t;
        }
        return best;
    }

    Tick ticks_[kTicks];
    Shown shown_[kTicks];  // by id
    double stick_yaw_ = 0;  // the stick's turn so far
    double rest_ = 0;       // the views' turn that no update explains yet
    uint32_t late_ = 0;
    int last_ = 0, count_ = 0;
};

// Whether a menu is open, from the player camera's updates: it keeps running behind the menus, but there it updates twice in
// each game tick, in play once. A few ticks in a row decide, so an uneven one doesn't.
class MenuPace {
public:
    // An update of the camera during tick `id`.
    bool update(uint32_t id) {
        if (id == id_) {
            ++updates_;
            return menu_;
        }
        const bool twice = updates_ >= 2 && id - id_ == 1;
        run_ = twice == menu_ ? 0 : run_ + 1;
        if (run_ >= kTicks) menu_ = twice, run_ = 0;
        id_ = id;
        updates_ = 1;
        return menu_;
    }

private:
    static constexpr int kTicks = 5;  // in play up to two in a row were seen, when a camera starts
    uint32_t id_ = 0;
    int updates_ = 0, run_ = 0;
    bool menu_ = false;
};

// How much of a pitch turn a view at `pitch` can take before the game's own limits (degrees up). The game clamps the camera
// only on its next tick, so past them the view would fall back. A view already outside isn't pulled in.
inline double pitch_within(double turn, double pitch, double lowest, double highest) {
    return turn > 0 ? std::min(turn, std::max(highest - pitch, 0.0)) : std::max(turn, std::min(lowest - pitch, 0.0));
}

// Turns a view (rows right, up, back, position; four floats each) in place: pitch about its own right axis, yaw about the
// world's up axis. With a pivot (world position) the camera goes round it, like the game's own turn, and the same shift comes
// back in `shift`.
inline void turn_view(float* m, Turn turn, const float* pivot, float shift[3]) {
    constexpr double kRadians = 3.14159265358979323846 / 180;
    const double cp = std::cos(turn.pitch * kRadians), sp = std::sin(turn.pitch * kRadians);
    const double cy = std::cos(turn.yaw * kRadians), sy = std::sin(turn.yaw * kRadians);
    float* row[3] = {m, m + 4, m + 8};
    double arm[3] = {};  // the camera from the pivot, on its own axes
    if (pivot)
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 3; ++k) arm[r] += double(m[12 + k] - pivot[k]) * row[r][k];
    for (int k = 0; k < 3; ++k) {
        const double up = row[1][k], back = row[2][k];
        row[1][k] = float(up * cp + back * sp);
        row[2][k] = float(back * cp - up * sp);
    }
    for (float* v : row) {
        const double x = v[0], z = v[2];
        v[0] = float(x * cy - z * sy);
        v[2] = float(x * sy + z * cy);
    }
    for (int k = 0; k < 3; ++k) {
        shift[k] = 0;
        if (!pivot) continue;
        const float to = float(pivot[k] + arm[0] * row[0][k] + arm[1] * row[1][k] + arm[2] * row[2][k]);
        shift[k] = to - m[12 + k];
        m[12 + k] = to;
    }
}

}  // namespace gyro4all::fb
