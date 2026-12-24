// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Call of Juarez (2006), Chrome Engine 3, x86: the game's logic is Java (code.pak), run by a JVM inside the game. The
// view is turned through the game's own objects with JNI: LawmanGame.sm_cActiveGameModule.MainPlayer's wanted look
// direction, set with the game's setter (which applies its limits). Game thread only.
#pragma once

#include <string>

namespace gyro4all::chrome {

class JavaView {
public:
    enum class State {
        None,     // no JVM yet, menus, loading: no player
        Waiting,  // the game turns the view by itself (a look-at), or a duel
        Play,
    };
    State read();
    // Degrees, the gyro's senses: yaw right, pitch up. True when written.
    bool turn(double yaw, double pitch);
    std::string status() const;

private:
    bool start();
    void release();

    void* env_ = nullptr;
    // Global class references and member ids, found once.
    void* game_class_ = nullptr;
    void* single_class_ = nullptr;
    void* module_field_ = nullptr;
    void* player_field_ = nullptr;
    void* wanted_field_ = nullptr;
    void* look_at_field_ = nullptr;
    void* zoom_field_ = nullptr;
    void* duel_method_ = nullptr;
    void* set_method_ = nullptr;
    void* axis_fields_[3] = {};
    bool ready_ = false, failed_ = false;
    int errors_ = 0;  // lines logged
    float look_[3] = {};
    State state_ = State::None;
};

}  // namespace gyro4all::chrome
