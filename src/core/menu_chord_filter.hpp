// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// GyroLib's Start + Back panel shortcut kept from the game, decided on each read the game makes (its controller reports,
// its XInput polls): games read on their own threads, ahead of Gyro4All's frame. A lone Start or Back is held back up
// to kWindowMs for its partner; both down: both hidden until both are up. A lone press released sooner is given as a
// kTapMs press; held longer, it goes through late. No game access; unit-tested.
#include <chrono>
#include <cstdint>

namespace gyro4all {

class MenuChordFilter {
public:
    // Measured on a DualSense (USB): two-finger presses land 6 ms apart (median), 21 ms at most; twice that.
    static constexpr int64_t kWindowMs = 40;
    static constexpr int64_t kTapMs = 50;
    static constexpr uint32_t kStart = 1, kBack = 2;

    static int64_t now_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }

    struct Result {
        uint32_t hide = 0;  // of kStart | kBack: read as released
        uint32_t tap = 0;   // of kStart | kBack: read as pressed
    };

    // down: kStart | kBack as the game's read has them; enabled: the shortcut can open the panel; now: ms.
    Result update(uint32_t down, bool enabled, int64_t now) {
        down &= kStart | kBack;
        if (!enabled) {
            *this = {};
            return {};
        }
        if (chord_) {
            if (!down) chord_ = false;
        } else if (down == (kStart | kBack) && !passed_) {
            chord_ = true, lone_ = 0, tap_until_ = 0;
        } else if (!down) {
            if (lone_ && !passed_) tap_ = lone_, tap_until_ = now + kTapMs;
            lone_ = 0, passed_ = false;
        } else if (!passed_) {
            if (!lone_) lone_ = down, since_ = now;
            if (now - since_ >= kWindowMs) passed_ = true;
        }
        Result r;
        if (chord_ || (lone_ && !passed_)) r.hide = kStart | kBack;
        else if (now < tap_until_) r.tap = tap_;
        return r;
    }

private:
    bool chord_ = false;   // both held as the shortcut
    bool passed_ = false;  // a lone press outlasted the window and goes to the game
    uint32_t lone_ = 0;    // the lone Start or Back waiting for its partner
    uint32_t tap_ = 0;     // a lone press released inside the window, given back
    int64_t since_ = 0, tap_until_ = 0;
};

}  // namespace gyro4all
