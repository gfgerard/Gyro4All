// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The Halo module (engines/halo/), for src/engine_registry.cpp.
namespace gyro4all {
class Engine;
namespace halo {
Engine& engine();          // The Master Chief Collection
Engine& evolved_engine();  // Campaign Evolved
}  // namespace halo
}  // namespace gyro4all
