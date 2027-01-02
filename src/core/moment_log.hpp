// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// MarkKey=: the player presses it where the gyro was lost or the stick fallback came in, and the log gets the last
// seconds of the gyro's turns, frame by frame summed in short steps: what the gyro asked, what went to the camera and
// to the stick, how far the camera turned, and how each frame's turn was given. No game access, unit-tested.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace gyro4all {

struct MomentFrame {
    uint64_t ns = 0;
    float gyro_yaw = 0, gyro_pitch = 0;    // the gyro's turn this frame (degrees)
    float wrote_yaw = 0, wrote_pitch = 0;  // written to the camera
    float stick_yaw = 0, stick_pitch = 0;  // given to the stick fallback
    float cam_yaw = 0, cam_pitch = 0;      // the camera's angles before this frame's turn
    bool known = false;                    // cam_* read
    // How this frame's turn went: '-' gyro off, 'D' written, 'S' stick fallback (undone writes), 'B' stick, blind (no
    // camera hook), 'Y' yaw to the stick and pitch written, 'P' pitch to the stick and yaw written.
    char mode = '-';
};

class MomentLog {
public:
    static constexpr size_t kFrames = 1024;  // ~8 s at 120 FPS

    void add(const MomentFrame& f) {
        frames_[next_ % kFrames] = f;
        ++next_;
    }

    // The last `seconds` before now_ns in steps of step_ms, oldest first: one line each.
    std::vector<std::string> summary(uint64_t now_ns, double seconds = 4, int step_ms = 100) const {
        std::vector<std::string> out;
        const size_t count = next_ < kFrames ? next_ : kFrames;
        const uint64_t span = uint64_t(seconds * 1e9), step = uint64_t(step_ms) * 1'000'000ull;
        const uint64_t from = now_ns > span ? now_ns - span : 0;
        struct Step {
            double gyro_yaw = 0, gyro_pitch = 0, wrote_yaw = 0, wrote_pitch = 0, stick_yaw = 0, stick_pitch = 0;
            double cam_yaw = 0, cam_pitch = 0;
            int frames = 0, cam_frames = 0;
            std::array<int, 6> modes{};
        };
        std::vector<Step> steps(size_t((span + step - 1) / step));
        const MomentFrame* last = nullptr;
        static constexpr char kModes[] = "-DSBYP";
        for (size_t i = next_ - count; i < next_; ++i) {
            const MomentFrame& f = frames_[i % kFrames];
            if (f.ns < from || f.ns > now_ns) {
                last = nullptr;
                continue;
            }
            Step& s = steps[std::min(steps.size() - 1, size_t((f.ns - from) / step))];
            ++s.frames;
            s.gyro_yaw += f.gyro_yaw, s.gyro_pitch += f.gyro_pitch;
            s.wrote_yaw += f.wrote_yaw, s.wrote_pitch += f.wrote_pitch;
            s.stick_yaw += f.stick_yaw, s.stick_pitch += f.stick_pitch;
            for (int m = 0; m < 6; ++m)
                if (kModes[m] == f.mode) ++s.modes[size_t(m)];
            if (f.known && last && last->known) {  // the camera's turn since the last frame, right and up
                s.cam_yaw += std::remainder(double(f.cam_yaw) - last->cam_yaw, 360.0);
                s.cam_pitch += double(f.cam_pitch) - last->cam_pitch;
                ++s.cam_frames;
            }
            last = &f;
        }
        for (size_t i = 0; i < steps.size(); ++i) {
            const Step& s = steps[i];
            if (!s.frames) continue;
            std::string modes;
            for (int m = 0; m < 6; ++m)
                if (s.modes[size_t(m)]) modes += std::format("{}{}{}", modes.empty() ? "" : " ", kModes[m], s.modes[size_t(m)]);
            const double t = -seconds + double(i) * step_ms / 1000.0;
            std::string cam = s.cam_frames ? std::format("{:+.2f} {:+.2f}", s.cam_yaw, s.cam_pitch) : "-";
            out.push_back(std::format("{:+.1f} s: gyro {:+.2f} {:+.2f}, written {:+.2f} {:+.2f}, stick {:+.2f} {:+.2f}, "
                                      "camera turned {}, frames {}",
                                      t, s.gyro_yaw, s.gyro_pitch, s.wrote_yaw, s.wrote_pitch, s.stick_yaw, s.stick_pitch,
                                      cam, modes));
        }
        return out;
    }

private:
    std::array<MomentFrame, kFrames> frames_{};
    size_t next_ = 0;
};

}  // namespace gyro4all
