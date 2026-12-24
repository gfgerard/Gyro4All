// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The game's own "can look" state: the conditions of a profile's Look=, and GodotStates=1, which finds them.
#include "godot_api.hpp"

#include <string>
#include <vector>

namespace gyro4all::godot {

// "node|member|value", or "!node|member|value" for any other value. The node as in Yaw=; the member is a script variable
// ("state:locked" = a variable of the object in `state`) or a method without arguments ("is_processing_input()"); the value
// as Godot prints it ("true", "0", "<null>" for no object).
struct Condition {
    bool negated = false;
    std::string path, member, value;
};
std::vector<Condition> parse_conditions(const std::string& text);
// The first condition that doesn't hold, empty when all do. One that can't be read (a node not in this scene) holds.
std::string failed_condition(Object* camera, const std::vector<Condition>& conditions);

// GodotStates=1: F6 in a moment where the game doesn't let the player look, F8 in normal play: each writes every script
// variable and processing flag of the scene to Gyro4All\godot-states-<n>-<state|play>.txt. Once per frame.
void states_frame(Object* camera, Object* root);

}  // namespace gyro4all::godot
