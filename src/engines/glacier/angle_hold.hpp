// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// The gyro's turn on an orbit camera whose angles the game sets itself, every frame, for a while (007 First Light: a
// change of framing while hanging from a ledge puts them back for about 4 s to what the last frame left, which undid each
// gyro turn). An angle put back gets the gyro's again; one the game is turning, or a cut, is left to it. No game access,
// unit-tested.
#pragma once

#include <cmath>

namespace gyro4all::glacier {

struct OrbitAngles {
    float yaw = 0, pitch = 0;  // radians
};

class AngleHold {
public:
    // After the game's orbit update: the angles it ended with.
    void updated(OrbitAngles a) { left_ = written_ = a; }
    // After a gyro turn: the angles written.
    void turned(OrbitAngles a) { written_ = a; }

    // Right before the orbit update, with the angles found there. True: the game had undone the gyro's turn, and they
    // now have it again, to be written.
    bool before_update(OrbitAngles& a) {
        held_ = !same(a.yaw, written_.yaw) || !same(a.pitch, written_.pitch);
        if (!held_) return false;
        const bool yaw = restore(a.yaw, left_.yaw, written_.yaw), pitch = restore(a.pitch, left_.pitch, written_.pitch);
        return yaw || pitch;
    }

    bool held() const { return held_; }  // the game had set the angles on the last update

private:
    static bool same(double a, double b) {  // but for rounding
        return std::fabs(std::remainder(a - b, 2 * 3.14159265358979323846)) <= 1e-5;
    }
    static bool restore(float& found, float left, float written) {
        if (!same(found, left) || found == written) return false;
        found = written;
        return true;
    }

    OrbitAngles left_, written_;
    bool held_ = false;
};

}  // namespace gyro4all::glacier
