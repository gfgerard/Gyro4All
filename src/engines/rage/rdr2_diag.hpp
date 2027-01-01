// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// RDR2: what the log says when the game undoes the gyro's camera writes ("rage: undone writes: ..." lines), to turn the
// gyro off in that situation (which camera class, which flag of the camera or the director) or to write what the game
// rebuilds the view from. Reads only, all on the module's frame thread.
//
// - Start: the active camera's class, the camera blended from and the switches before; each undone write's heading in the
//   camera's front, its frame and the rendered view (before it, right after it, after the game's next update); the
//   director's requests and the orientation update's other inputs.
// - About a second later: the fields of the camera and the director that have one value while writes last and another now,
//   and the camera's and director's fields that hold the view.
// - Afterwards: which of those fields went back to their first value once writes last again.
// - With WriteWatch=on: a write watch on the camera's front (or its frame, without one) for a few seconds.
// - Apart from that: a camera whose front keeps the gyro's turn while the rendered view stays still.
#include "engine.hpp"
#include "state_diff.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace gyro4all::rage {

// The build's camera offsets (rage_engine.cpp), from the exe, the director and the camera.
struct Rdr2Offsets {
    uintptr_t rendered_forward;             // exe+: the rendered view's forward row
    uintptr_t blend_from;                   // director+
    uintptr_t front, frame_forward;         // camera+
};

class Rdr2Diag {
public:
    explicit Rdr2Diag(const Rdr2Offsets& offsets) : at_(offsets) {}

    // DllMain: the "cam" name for WriteWatch.
    static void provide_watch();
    // Every millisecond: whether a script's request to the director is pending (the camera's next update takes it).
    void poll(uintptr_t director, uintptr_t camera);
    // Every gyro frame, before anything else.
    void frame(uintptr_t director, uintptr_t camera, double fov);
    // Around a write to the active camera.
    void before_write();
    void after_write();
    void judged(WriteVerdict verdict);

private:
    // Headings and pitches in degrees (GyroLib's sense: yaw right, pitch up).
    struct Angles {
        bool ok = false;
        double yaw = 0, pitch = 0;
    };
    struct Views {
        Angles front, frame, rendered;
        long long time = 0;  // QueryPerformanceCounter
    };
    struct Step {
        Views before, after, found;
    };
    // Copies of one camera of a class while the gyro's writes last, the newest last. The game makes a new camera on each
    // switch: the last one's copies stay until the new one has enough.
    struct Kept {
        uintptr_t vtable = 0, camera = 0, last_camera = 0;
        std::deque<Bytes> copies, last_copies;
    };
    struct Switch {
        unsigned long long tick = 0;
        uintptr_t camera = 0, vtable = 0;
    };
    struct Polls {
        int all = 0, heading = 0, pitch = 0;
        uint32_t camera_flags = 0;
    };

    Views views() const;
    Angles angles(uintptr_t at) const;
    std::string camera_name(uintptr_t vtable) const;
    std::string fields(const Bytes& camera, const Bytes& director) const;
    Kept* kept_of(uintptr_t vtable);
    void keep_copy();
    void note_still_view(const Views& now);
    void start();
    void sample();
    void report();
    void after_end(bool same_camera);
    void check_back();

    Rdr2Offsets at_;
    uintptr_t base_ = 0, director_ = 0, camera_ = 0, vtable_ = 0;
    double fov_ = 0;
    std::vector<uintptr_t> logged_classes_;
    std::deque<Switch> switches_;
    Views before_{}, after_{};
    std::vector<Step> steps_;  // the writes undone in a row
    std::vector<Kept> kept_;
    std::deque<Bytes> kept_director_;
    unsigned long long last_copy_ = 0;
    Polls polls_, kept_polls_;

    // The episode logged in detail.
    enum class Phase { None, Undone, Back } phase_ = Phase::None;
    std::map<uintptr_t, int> episodes_;  // detailed dumps so far, by camera vtable
    uintptr_t episode_camera_ = 0, episode_vtable_ = 0;
    unsigned long long phase_since_ = 0, last_sample_ = 0;
    std::vector<Bytes> undone_camera_, undone_director_;
    std::vector<ViewField> view_camera_, view_director_;
    std::vector<Change> camera_changes_, director_changes_;
    std::vector<Bytes> back_camera_, back_director_;

    // The rendered view against the angles the gyro turns, over about a second of kept writes.
    uintptr_t follow_camera_ = 0, still_logged_ = 0;
    unsigned long long follow_since_ = 0;
    double turned_ = 0, rendered_ = 0;
    Views follow_last_{};
    int still_logs_ = 0;
};

}  // namespace gyro4all::rage
