// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The camera search (see godot_search.cpp): which node rotations or script variables turn the active Camera3D.
#include "godot_api.hpp"
#include "godot_match.hpp"

#include <windows.h>

#include <string>
#include <vector>

namespace gyro4all::godot {

// A value in the running game.
struct Value {
    ObjectId object = 0;
    Variant property;
    int component = -1;

    bool read(double& value) const;
    bool add(double change) const;
};

struct BoundTarget {
    Target target;
    Value value;
    ObjectId node = 0;  // the node target.path leads to
};

// The values a camera's view is turned through. Either may be empty (not found yet).
struct View {
    std::vector<BoundTarget> axis[2];
    bool turn(int which, double degrees) const;  // every value of that axis
};

// The object a target names, seen from a camera. False when it isn't in the scene.
bool bind(Object* camera, const Target& target, BoundTarget& out);

class Search {
public:
    void start(Object* camera, const View& known);  // a new camera, or one whose view stopped working
    void stop() { *this = {}; }
    bool running() const { return phase_ != Phase::Off; }
    bool holds_gyro() const { return hold_; }
    // Once per frame. angles: the camera's, its yaw not wrapped. look: the player's stick or mouse moves. True when an axis
    // was found (view() has it).
    bool frame(Object* camera, const Angles& angles, bool gameplay, bool look);
    const View& view() const { return view_; }

private:
    struct Slot {
        ObjectId object = 0;
        Variant property;
        std::string member, label;
        ObjectId node = 0;       // the node a path leads to (object, or the one whose script holds it)
        bool script = false;     // a script's variable, else a node's rotation
        int chain = -1;          // levels above the camera, -1 off its parents
        bool vector = false;
        double last[2]{};
        bool valid = false;
        Follower follower[2][2];  // component, axis
        bool failed[2][2]{};
    };
    struct Pick {
        size_t slot = 0;
        int component = 0;
    };
    enum class Phase { Off, Watch, Test };

    void collect(Object* camera);
    void add_node(Object* node, int chain);
    void add_script_values(Object* holder, ObjectId node, const std::string& prefix, const std::string& label, int chain);
    void snapshot(const Angles& angles, bool compare);
    bool any_follower() const;
    bool begin_tests();
    void begin_test();
    void end_test(bool undo);
    bool test_frame(Object* camera, const Angles& angles, bool look);
    void hold_for_rest(ULONGLONG now);
    void give_up(const char* why);
    BoundTarget bound(Object* camera, const Pick& pick, int axis) const;
    Value value(const Pick& pick) const;

    Phase phase_ = Phase::Off;
    bool hold_ = false;
    View view_;
    std::vector<Slot> slots_;
    bool have_snapshot_ = false;
    Angles snapshot_, still_at_;
    ULONGLONG still_since_ = 0, hold_until_ = 0, collected_at_ = 0;
    // The live test.
    int axis_ = 0;
    std::vector<Pick> picks_;
    size_t pick_ = 0;
    bool writing_ = false;
    double written_ = 0, change_ = 0, turn_ = 0;
    Angles test_from_;
    ULONGLONG test_start_ = 0, good_since_ = 0;
    int reverted_ = 0, retries_ = 0, rounds_[2]{};
    int holds_ = 0, scans_ = 0;  // since the last value that followed the camera, and of this search
};

}  // namespace gyro4all::godot
