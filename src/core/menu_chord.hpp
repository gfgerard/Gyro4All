// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once

namespace gyro4all {

class MenuChord {
public:
    bool update(bool available, bool any_pressed, bool both_pressed) {
        if (!available) armed_ = false;
        else if (!any_pressed) armed_ = true;
        else if (both_pressed && armed_) {
            armed_ = false;
            return true;
        }
        return false;
    }

private:
    bool armed_ = false;
};

}  // namespace gyro4all
