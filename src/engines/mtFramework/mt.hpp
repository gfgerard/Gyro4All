// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The MT Framework module (engines/mtFramework/), for src/engine_registry_x86.cpp.
namespace gyro4all {
class Engine;
namespace mt {
Engine& engine();      // Resident Evil 5 (mt_engine.cpp)
Engine& re6_engine();  // Resident Evil 6 (re6_engine.cpp)
}  // namespace mt
}  // namespace gyro4all
