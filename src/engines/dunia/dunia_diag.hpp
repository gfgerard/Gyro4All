#pragma once
// Far Cry 3 diagnostic build only (CMake option GYRO4ALL_FC3_DIAG, x86): finds, on a player's PC, what turns the view
// where the on-foot camera integrator doesn't run (vehicles, ladders, mounted weapons, scripted sequences). The steps
// and the log lines ("fc3diag:") are described in dunia_diag.cpp. Never in a release.
#include <cstdint>
#include <vector>

namespace gyro4all::dunia::diag {

// A class's input listener: its vtable (4 slots: destructor, input event, reset, per-frame update), found by the class
// name in the game DLL.
struct Listener {
    const char* name = nullptr;
    uintptr_t vtable = 0;
    uintptr_t event = 0, update = 0;      // slots 1 and 3
    int event_ret = -1, update_ret = -1;  // the argument bytes each pops (both 8 in the builds read), -1: unknown
    bool by_constructor = false;          // the name doesn't follow the vtable: found through the constructor
};
std::vector<Listener> find_listeners(uintptr_t module);

// What the engine module gives: the last on-foot input object, the main view's camera object, whether the integrator
// runs, and the queued gyro turn added to the angles (pitch, roll, yaw radians) at an address.
struct Game {
    uintptr_t (*input)();
    uintptr_t (*camera)();
    bool (*on_foot)();
    void (*turn)(uintptr_t angles);
};

// Game thread, once, after the integrator is hooked.
void start(uintptr_t module, const Game& game);

// Off foot, the gyro's turn was taken in the last moments: by the player's mounted weapon or by the free look.
bool off_foot();
const char* turning();  // what takes it now, for the log

}  // namespace gyro4all::dunia::diag
