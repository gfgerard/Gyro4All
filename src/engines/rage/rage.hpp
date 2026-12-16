// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The RAGE module (engines/rage/): engine() (Red Dead Redemption 2), gta5_engine() (GTA V Enhanced) and rdr_engine()
// (Red Dead Redemption) for src/engine_registry.cpp (x64), mp3_engine() (Max Payne 3) and gta4_engine() (GTA IV) for
// src/engine_registry_x86.cpp.
namespace gyro4all {
class Engine;
namespace rage {
Engine& engine();
Engine& gta5_engine();
Engine& rdr_engine();
Engine& mp3_engine();
Engine& gta4_engine();
}  // namespace rage
}  // namespace gyro4all
