// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// UE3's list of connected controllers (ue3_xinput.cpp).
namespace gyro4all::unreal3 {

// Game thread: the game builds its controller list again (XInput slots that answer now), as when its viewport was
// created. Found on the first call; does nothing if it wasn't found.
void recheck_controllers();

}  // namespace gyro4all::unreal3
