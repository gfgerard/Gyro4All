#pragma once
// The RAGE module (engines/rage/): engine() for src/engine_registry.cpp (x64), mp3_engine() (Max Payne 3) for
// src/engine_registry_x86.cpp.
namespace gyro4all {
class Engine;
namespace rage {
Engine& engine();
Engine& mp3_engine();
}  // namespace rage
}  // namespace gyro4all
