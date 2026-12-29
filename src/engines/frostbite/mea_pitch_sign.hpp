#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Mass Effect: Andromeda: whether a camera shows its pitch upright or inverted (the scanner), learned from what the
// pitch put into it does to the view. The view trails the input (30 Hz input ticks, then the camera's spring), so while
// the pitch is shaken fast an upright camera moves against the input too: only a tilt held one way counts, and only the
// part after the lag. Header-only, no game access, unit-tested.
#include <cmath>
#include <cstdint>

namespace gyro4all::fb {

class PitchSign {
public:
    // +1: pitch up on the pair tilts the view up, -1: down, 0: not learned yet (taken as upright).
    int relation() const { return relation_; }

    // One camera update: the pitch put into the pair (degrees), the view's pitch before it shows (degrees, up positive,
    // NaN when unreadable) and the time. True when the relation changed.
    bool update(float input, float view, uint64_t now_ms) {
        // Back after a pause: the game may have reused the address for another camera, so one vote settles it again.
        if (now_ms - last_ms_ > kGoneMs) settled_ = false, against_ = 0, direction_ = 0;
        last_ms_ = now_ms;
        const float tilt = view - view_;
        view_ = view;
        if (std::isnan(tilt) || std::abs(tilt) > kCut) {
            direction_ = 0;
            return false;
        }
        const int direction = input > kStill ? 1 : input < -kStill ? -1 : 0;
        if (!direction || direction != direction_) {
            direction_ = direction;
            start_ms_ = now_ms;
            input_sum_ = tilt_sum_ = 0;
            return false;
        }
        if (now_ms - start_ms_ < kLagMs) return false;
        input_sum_ += input;
        tilt_sum_ += tilt;
        if (now_ms - start_ms_ < kLagMs + kVoteMs || std::abs(input_sum_) < kVoteInput) return false;
        const float gain = tilt_sum_ / input_sum_;
        start_ms_ = now_ms - kLagMs;  // the next vote of the same tilt
        input_sum_ = tilt_sum_ = 0;
        if (std::abs(gain) < kMinGain) return false;  // at the camera's pitch limit, or something else moves the view
        const int vote = gain > 0 ? 1 : -1;
        if (vote == relation_) {
            settled_ = true;
            against_ = 0;
            return false;
        }
        if (settled_ && ++against_ < kVotesToChange) return false;
        relation_ = vote;
        settled_ = true;
        against_ = 0;
        return true;
    }

private:
    static constexpr float kCut = 10;          // a view tilt this big in one update is a camera cut (degrees)
    static constexpr float kStill = 0.01f;     // less pitch input than this ends a tilt (degrees)
    static constexpr uint64_t kLagMs = 200;    // the start of a tilt the view may still spend on the one before
    static constexpr uint64_t kVoteMs = 100;   // measured after it, per vote
    static constexpr float kVoteInput = 1;     // pitch input a vote needs (degrees)
    static constexpr float kMinGain = 0.3f;    // view tilt per pitch input a vote needs
    static constexpr int kVotesToChange = 3;   // votes in a row against a relation already settled
    static constexpr uint64_t kGoneMs = 1000;

    int relation_ = 0, direction_ = 0, against_ = 0;
    bool settled_ = false;
    float view_ = NAN, input_sum_ = 0, tilt_sum_ = 0;
    uint64_t last_ms_ = 0, start_ms_ = 0;
};

}  // namespace gyro4all::fb
