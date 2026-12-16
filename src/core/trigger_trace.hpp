// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// TriggerTrace=1 in Gyro4All.ini: how much a held trigger moves on its own (adaptive trigger effects, vibration, the
// finger), to check GyroLib's trigger damping "while the trigger moves" mode. Uses that mode's numbers: a hold starts
// past 10% and ends under 7.5%, and a move is 3% of travel from the last one. The first 200 ms of a hold are the pull
// itself (and the mode's 160 ms tail); what follows is what a held trigger does. Header-only, unit-tested.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

namespace gyro4all {

class TriggerTrace {
public:
    static constexpr float press = .10f, release = .075f, travel = .03f;
    static constexpr uint64_t settle_ns = 200'000'000;

    // Once per frame for one trigger. Returns a log line when a hold ends ("" otherwise).
    std::string update(uint64_t now, bool available, float value, const char* name) {
        if (!available) value = 0;
        if (!held_) {
            if (value > press) { *this = TriggerTrace{}; held_ = true; start_ = now; }
            return {};
        }
        if (now - start_ >= settle_ns && value >= release) {
            if (!settled_) { settled_ = true; low_ = high_ = anchor_ = value; }
            low_ = std::min(low_, value);
            high_ = std::max(high_, value);
            if (value - anchor_ >= travel || anchor_ - value >= travel) { anchor_ = value; ++moves_; }
        }
        if (value >= release) return {};
        held_ = false;
        char line[200];
        const double seconds = (now - start_) * 1e-9;
        if (!settled_)
            std::snprintf(line, sizeof(line), "trigger trace: %s held %.2f s (shorter than 200 ms: only the pull)", name,
                          seconds);
        else
            std::snprintf(line, sizeof(line),
                          "trigger trace: %s held %.2f s; after the first 200 ms %.3f-%.3f (range %.1f%%), %d moves of 3%% "
                          "or more",
                          name, seconds, low_, high_, (high_ - low_) * 100, moves_);
        return line;
    }

private:
    bool held_{}, settled_{};
    uint64_t start_{};
    float low_{}, high_{}, anchor_{};
    int moves_{};
};

}  // namespace gyro4all
