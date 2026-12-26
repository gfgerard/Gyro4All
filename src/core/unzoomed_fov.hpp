// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The unzoomed FOV learnt from play, for games whose camera doesn't tell it (RE Engine models without an aiming flag) or
// that set the camera's FOV themselves (Unreal's LockedFOV): DefaultFOV then says
// nothing about their FOV option (Witchfire: 120 for an option of 90). It is the FOV the view stays at the longest: aiming
// narrows it and sprinting widens it, both for a while. The option changes in a menu, and the old FOV then never comes back,
// as it does after aiming or sprinting: when play after a menu settles on another FOV and never on the old one, that one
// takes over (kMenuMs). Old time fades too, for changes no menu was seen for. No game access, unit-tested
// (tests/profile_tests.cpp).
#include "fov.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace gyro4all::fov {

class UnzoomedFov {
public:
    static constexpr double kSame = 0.25;          // degrees: the same FOV
    static constexpr uint64_t kSettleMs = 300;     // a FOV held less than this is a transition
    static constexpr double kFirstMs = 1000;       // the first one is taken after this long (play starts unzoomed)
    static constexpr double kLead = 3;             // another FOV replaces it once held this many times as long...
    static constexpr double kLeastMs = 3000;       // ...as it was, and as this
    static constexpr double kHalfLifeMs = 120000;  // of play, not of time in menus
    static constexpr double kMenuMs = 12000;       // after a menu: another FOV held this long, the old one not seen
    static constexpr double kKeepMs = 30000;       // the old one can still come back until the new one was held this long

    // One frame of play (not paused, no menu, the camera on the player's pawn): the FOV on screen (vertical or horizontal, always the same). Frames in
    // between that aren't play are simply not reported.
    void observe(double fov, uint64_t now_ms) {
        const uint64_t elapsed = now_ms - last_ms_;
        last_ms_ = now_ms;
        if (!fov::is_valid(fov)) return;
        if (elapsed > kGapMs || !same(fov, settling_)) {
            settling_ = fov;
            since_ms_ = now_ms;
            return;
        }
        if (now_ms - since_ms_ < kSettleMs || elapsed == 0) return;
        const double held = double(elapsed);
        if (before_value_ != 0 && same(settling_, before_value_)) {
            // The FOV from before the menu is back: the option hadn't changed (a long aim right after the menu).
            held_ = std::move(before_);
            value_ = before_value_;
            before_value_ = 0;
        }
        const double fade = std::exp2(-held / kHalfLifeMs);
        for (Held& h : held_) h.ms *= fade;
        add(held_, settling_, held);
        if (after_menu_) watch_after_menu(held);
        if (before_value_ != 0 && held_ms(held_, value_) >= kKeepMs) before_value_ = 0;
        const auto best = std::ranges::max_element(held_, {}, &Held::ms);
        if (best->ms < kFirstMs || same(best->fov, value_)) return;
        if (value_ == 0 || best->ms >= kLead * std::max(held_ms(held_, value_), kLeastMs)) {
            value_ = best->fov;
            before_value_ = 0;
        }
    }

    // A frame in a menu (paused, or a cursor on screen), where the game's FOV option may change.
    void menu() {
        after_menu_ = value_ != 0;
        since_menu_.clear();
    }

    double value() const { return value_; }  // degrees, 0 = not known yet

private:
    static constexpr uint64_t kGapMs = 250;  // a longer gap between frames: a menu, a loading screen, a hitch
    static constexpr size_t kMost = 16;
    struct Held {
        double fov = 0, ms = 0;
    };

    static bool same(double a, double b) { return std::abs(a - b) <= kSame; }

    static double held_ms(const std::vector<Held>& list, double fov) {
        const auto it = std::ranges::find_if(list, [&](const Held& h) { return same(h.fov, fov); });
        return it == list.end() ? 0 : it->ms;
    }

    static void add(std::vector<Held>& list, double fov, double ms) {
        auto it = std::ranges::find_if(list, [&](const Held& h) { return same(h.fov, fov); });
        if (it == list.end()) {
            if (list.size() >= kMost) list.erase(std::ranges::min_element(list, {}, &Held::ms));
            it = list.insert(list.end(), {fov, 0});
        }
        it->ms += ms;
    }

    void watch_after_menu(double ms) {
        if (same(settling_, value_)) {  // still there: the option didn't change
            after_menu_ = false;
            return;
        }
        add(since_menu_, settling_, ms);
        if (held_ms(since_menu_, settling_) < kMenuMs) return;
        before_ = std::exchange(held_, std::move(since_menu_));
        before_value_ = std::exchange(value_, settling_);
        since_menu_.clear();
        after_menu_ = false;
    }

    std::vector<Held> held_;
    double settling_ = 0, value_ = 0;
    bool after_menu_ = false;         // play since the last menu hasn't shown value_ yet
    std::vector<Held> since_menu_;    // what it has shown
    std::vector<Held> before_;        // held_ and value_ from before the last menu's change, while they may come back
    double before_value_ = 0;
    uint64_t since_ms_ = 0, last_ms_ = 0;
};

}  // namespace gyro4all::fov
