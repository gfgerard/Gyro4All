// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The game's Windows.Gaming.Input reads (Gamepad and RawGameController GetCurrentReading): GyroLib's Start + Back panel
// shortcut kept from them (menu_chord_filter.hpp), and an idle controller while the panel has it. Unity 6 reads its gamepads this way, and SDL's WGI driver. Only once
// the game has loaded Windows.Gaming.Input.dll; the classes' vtables are found on a worker thread of Gyro4All's own (its
// own Windows Runtime apartment, never the game thread's) as soon as a controller is connected.

namespace gyro4all::wgipad {

// Game thread, once per frame: whether the shortcut can open the panel, and whether the panel has the controller.
void frame(bool menu_chord, bool neutral);

}  // namespace gyro4all::wgipad
