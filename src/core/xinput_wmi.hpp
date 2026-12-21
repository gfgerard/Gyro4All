// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The XInput device check of Microsoft's IsXInputDevice sample (WMI DeviceID with "IG_"), passed by every HID game
// controller the XInput translation may show (xinput_wmi.cpp).
namespace gyro4all::xinput {

// DllMain, from xinput::install (XInput=1 or 2): hooks the game's CoCreateInstance. sony_too: PlayStation controllers
// too (XInput=2; with XInput=1 they are left out when the game reads them itself).
void install_wmi(bool sony_too);

// Any thread: a HID game controller that isn't an XInput one already is plugged in (opens each HID device for a moment:
// a few milliseconds).
bool hid_pad_present();

}  // namespace gyro4all::xinput
