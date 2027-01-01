// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Every engine module linked into the DLL, in detection order, and the fallback when none detects the game. Adding an engine: its engines/<engine>/ module, add_subdirectory and link in src/CMakeLists.txt,
// and one line here.
#include "engine.hpp"
#include "foura.hpp"
#include "fb.hpp"
#include "idtech.hpp"
#include "re.hpp"
#include "source.hpp"
#include "swarm.hpp"
#include "unreal.hpp"
#include "unreal3.hpp"
#include "cryengine.hpp"
#include "glacier.hpp"
#include "halo.hpp"
#include "northlight.hpp"
#include "asura.hpp"
#include "rage.hpp"
#include "red.hpp"
#include "mgsv.hpp"
#include "unity.hpp"
#include "godot.hpp"
#include "platinum.hpp"
#include "dawn.hpp"
#include "decima.hpp"
#include "toylogic.hpp"
#include "foundation.hpp"
#include "genome.hpp"
#include "dunia.hpp"
#include "illusion.hpp"
#include "fusion.hpp"
#include "insomniac.hpp"
#include "naughty_dog.hpp"
#include "kinetica.hpp"
#include "mgs4.hpp"
#include "nms.hpp"
#include "creation.hpp"

namespace gyro4all {

std::span<Engine* const> all_engines() {
    static Engine* const engines[] = {&halo::engine(), &halo::evolved_engine(), &insomniac::engine(), &naughtyDog::engine(), &kinetica::engine(), &nms::engine(), &unreal::engine(), &unreal3::engine(), &unity::engine(), &godot::engine(), &re::engine(), &fb::engine(), &idtech::engine(), &source::engine(), &foura::engine(), &swarm::engine(), &cryengine::engine(), &glacier::engine(), &northlight::engine(), &asura::engine(), &rage::gta5_engine(), &rage::rdr_engine(), &rage::engine(), &red::engine(), &platinum::engine(), &dawn::engine(), &decima::engine(), &toylogic::engine(), &foundation::engine(), &genome::engine(), &dunia::engine(), &illusion::engine(), &fusion::engine(), &mgs4::engine(), &mgsv::engine(), &creation::engine()};
    return engines;
}

// Unreal: most games; Halo goes first only because its games' shells are Unreal exes.
Engine& fallback_engine() { return unreal::engine(); }

}  // namespace gyro4all
