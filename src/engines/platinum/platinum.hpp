// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The PlatinumGames module (engines/platinum/): engine() (NieR:Automata) for src/engine_registry.cpp (x64),
// vanquish_engine() (Vanquish) for src/engine_registry_x86.cpp.
namespace gyro4all {
class Engine;
namespace platinum {
Engine& engine();
Engine& vanquish_engine();
}  // namespace platinum
}  // namespace gyro4all
