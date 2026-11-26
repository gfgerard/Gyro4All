#pragma once
// The MT Framework module (engines/mtFramework/), for src/engine_registry_x86.cpp.
namespace gyro4all {
class Engine;
namespace mt {
Engine& engine();      // Resident Evil 5 (mt_engine.cpp)
Engine& re6_engine();  // Resident Evil 6 (re6_engine.cpp)
}  // namespace mt
}  // namespace gyro4all
