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
