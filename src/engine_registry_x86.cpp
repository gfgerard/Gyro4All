// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// The x86 build's engine modules (src/CMakeLists.txt): the engine modules of src/engine_registry.cpp read 64-bit games'
// memory layouts, so each one joins this list only once it is ported to and tested in 32-bit games. Until then, every
// other 32-bit game gets the generic module (the gyro as right-stick input). mtFramework: Resident Evil 5 and 6.
// unrealEngine2: BioShock Remastered (Unreal Engine 2.5). cathode: Alien: Isolation. rage: Max Payne 3, GTA IV. unrealEngine
// (32-bit UE4) and unity (32-bit Mono and IL2CPP players): ported with their camera probes, reflection layouts from the
// pointer size; not yet tested in a 32-bit game. unrealEngine3: BioShock Infinite (reflection layouts from the pointer
// size). platinum: Vanquish. foundation: Tomb Raider (2013) (its controllers' layout from the exe, MODLOG 2026-11-29).
// dunia: Far Cry 3 (the on-foot camera, through its angle integrator).
// chrome: Call of Juarez: Gunslinger (PlayerDI's angles). gamebryo: Fallout 3 and New Vegas (the player's angles).
#include "cathode.hpp"
#include "chrome.hpp"
#include "dunia.hpp"
#include "engine.hpp"
#include "foundation.hpp"
#include "gamebryo.hpp"
#include "generic.hpp"
#include "mt.hpp"
#include "platinum.hpp"
#include "rage.hpp"
#include "unity.hpp"
#include "unreal.hpp"
#include "unreal2.hpp"
#include "unreal3.hpp"

namespace gyro4all {

std::span<Engine* const> all_engines() {
    static Engine* const engines[] = {&mt::engine(),        &mt::re6_engine(),     &unreal2::engine(),
                                        &unreal3::engine(),    &cathode::engine(),    &rage::mp3_engine(),
                                        &rage::gta4_engine(),  &platinum::vanquish_engine(), &unreal::engine(),
                                        &unity::engine(),      &foundation::engine(), &dunia::engine(),
                                        &chrome::engine(),     &gamebryo::engine(),
                                        &generic::engine()};
    return engines;
}

Engine& fallback_engine() { return generic::engine(); }

}  // namespace gyro4all
