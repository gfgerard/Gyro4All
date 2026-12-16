// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Generic engine: for games no engine module knows (today: every 32-bit game, while the x86 build has no engine modules
// of its own). It finds no camera, so it reports the default view with no_camera every frame: the core gives the gyro to
// the game as right-stick input (the blind stick fallback) through its XInput translation, with the gyro's gate (focus)
// still applied. It sees no menus or pauses (sees_menus false), so GyroLib's automatic calibration runs at any time.
// Engine=Generic in Gyro4All.ini selects it; it never detects a game itself.
#include "generic.hpp"

#include "engine.hpp"

namespace gyro4all::generic {

namespace {

class GenericEngine final : public Engine {
public:
    const char* name() const override { return "Generic"; }
    bool detect(const std::wstring& /*exe_path*/) const override { return false; }
    void configure() override {}
    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, false}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        f.in_game = true;
        f.view_id = 1;
        f.no_camera = true;
        f.target = "no engine module (gyro as right stick)";
        return f;
    }

    bool apply(double /*pitch*/, double /*yaw*/) override { return false; }
    bool sees_menus() const override { return false; }
    std::string status_scene() const override { return "view=default (no engine module: gyro as right stick)"; }
};

}  // namespace

Engine& engine() {
    static GenericEngine e;
    return e;
}

}  // namespace gyro4all::generic
