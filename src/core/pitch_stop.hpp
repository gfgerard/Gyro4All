// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Where the game stops the view's pitch, learnt from what it does (for Engine::limit_turn): engines whose games clamp a
// rotation the gyro writes (Unreal 2 and 3's Controller.Rotation) without the limit being readable everywhere
// (Camera.ViewPitchMin/Max aren't what every UE3 game clamps to). A pitch past kMinLimit that stays put for kStuckMs
// while every turn asks for more is the limit there, and the turn stops at it from then on (forgotten if the pitch ever
// goes past it, which a push tries once a second). While it's being learnt, the turn already stops wherever the pitch is
// stuck: the stick fallback's 8 undone frames come before kStuckMs at 165 frames/s (Mass Effect LE 3: it started each
// time, a few ms before the limit was learnt; MODLOG 2026-10-31). Game thread.
#include "log.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace gyro4all {

class PitchStop {
public:
    // tag: the log lines' prefix ("ue3").
    explicit PitchStop(const char* tag) : tag_(tag) {}

    // Another camera or controller (a level load): its limits are learnt again.
    void reset() { top_ = 90, bottom_ = -90, stuck_dir_ = 0; }

    // up: the view's pitch now (degrees, up positive); pitch: the turn asked for (degrees, up positive), trimmed to
    // what the view can still take.
    void trim(double up, double& pitch) {
        const uint64_t now = steady_ms();
        const bool recent = now - asked_at_ < 100;
        const bool still = std::abs(up - last_up_) < 0.02;
        const int pushing = !recent || !still                          ? 0
                            : asked_up_ > up + 0.03 && up > kMinLimit  ? 1
                            : asked_up_ < up - 0.03 && up < -kMinLimit ? -1
                                                                       : 0;
        if (!pushing || pushing != stuck_dir_) {
            stuck_dir_ = pushing;
            stuck_since_ = now;
        } else if (now - stuck_since_ >= kStuckMs) {
            if (pushing > 0 && up < top_) {
                top_ = up;
                log("%s: the view stops at %.1f degrees up: the gyro's pitch stops there", tag_, top_);
            } else if (pushing < 0 && up > bottom_) {
                bottom_ = up;
                log("%s: the view stops at %.1f degrees down: the gyro's pitch stops there", tag_, -bottom_);
            }
        }
        // The pitch past a learnt limit: it wasn't the game's (a scripted hold, cover, a hitch), forgotten.
        if (top_ < 90 && up > top_ + 0.05) {
            log("%s: the view went past %.1f degrees up: not the game's limit, forgotten", tag_, top_);
            top_ = 90;
        }
        if (bottom_ > -90 && up < bottom_ - 0.05) {
            log("%s: the view went past %.1f degrees down: not the game's limit, forgotten", tag_, -bottom_);
            bottom_ = -90;
        }
        // What the turn asks for, before any trim: a push stays a push on the next frames.
        asked_up_ = up + pitch;
        const double asked = pitch;
        pitch = std::clamp(pitch, bottom_ - up, top_ - up);
        if (pushing > 0) pitch = std::min(pitch, 0.0);
        if (pushing < 0) pitch = std::max(pitch, 0.0);
        // Once every kProbeMs, a push against a stop gets one frame's turn: where the game no longer holds the view, it
        // moves past the stop and the stop is forgotten (above); at the game's real limit one undone frame a second is far
        // below the stick fallback's 8.
        if (pitch != asked && now - probe_at_ >= kProbeMs) {
            probe_at_ = now;
            pitch = asked;
        }
        asked_at_ = now;
        last_up_ = up;
    }

private:
    // How long the pitch must stay put while turns ask for more to count as the game's limit, and how far from level it
    // must be (a scene holding the camera near level isn't a limit).
    static constexpr uint64_t kStuckMs = 40, kProbeMs = 1000;
    static constexpr double kMinLimit = 30;

    static uint64_t steady_ms() {
        return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count());
    }

    const char* tag_;
    // The pitch limits as seen (degrees, up positive) and the pitch the last turn asked for.
    double top_ = 90, bottom_ = -90, asked_up_ = 0, last_up_ = 0;
    uint64_t asked_at_ = 0, stuck_since_ = 0, probe_at_ = 0;
    int stuck_dir_ = 0;
};

}  // namespace gyro4all
