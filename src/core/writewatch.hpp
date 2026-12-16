// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Diagnostics for finding a camera in a new game: which code writes a given address. WriteWatch=<hex address> in
// Gyro4All.ini (re-read every 500 ms while the game runs, so an address found with an external tool can be set
// without a restart) arms a hardware write breakpoint (DR0, 4 bytes) on every thread of the game for
// WriteWatchSeconds (default 10). Each instruction that writes there is logged once with its count, registers, its
// callers (stack unwind, with their non-volatile registers) and the code bytes around it ("writewatch:" lines).
// WriteWatch=x:<hex address> is an execute breakpoint instead (a function's entry): it also samples rcx (the method's
// this) and the floats at WriteWatchFields=<hex offset>,... from it on every call, logged every 200 ms when time is up.
// WriteWatch=r:<hex address> logs the instructions that read or write it (x86 has no read-only breakpoint), to follow
// an input value forward into the code that uses it.
// Instead of a hex address: exe+<hex offset> (an offset in the game's exe, as camtrace prints them), or one of the
// game's input buffers plus a hex offset, to follow the input forward: di is the buffer of its last DirectInput
// GetDeviceState (dinputpad; r:di+8 watches lZ of a DIJOYSTATE, the right stick's X on PlayStation controllers), xi its
// last XInputGetState XINPUT_STATE (r:xi+c: sThumbRX), ri its last GetRawInputBuffer/GetRawInputData buffer (r:ri+24:
// the first mouse report's lLastX). No debugger is attached, so it also works on games with anti-debugging (Denuvo:
// Dead Space, Zombie Army 4). Engine modules can provide more
// names (provide()); those are resolved again every 500 ms while armed and the breakpoint follows when the object moves
// (Frostbite's cam: the active camera's rotation interface, which the game replaces every few seconds).
// Not for playing: the game stops for an exception on every hit (the watch disarms itself after 100,000 hits).
// Off unless WriteWatch has a value when the game starts: WriteWatch=on starts the watcher with nothing to watch yet.
#include <cstdint>

namespace gyro4all::writewatch {

// DllMain (host_configure), when WriteWatch is set: starts the watcher thread. module: an engine's diagnostic build starts
// it itself: its requests are served without WriteWatch=on, and the stack scan looks for that module's code (a game
// whose code is in a DLL) instead of the exe's.
void start(uintptr_t module = 0);

// An engine's named address for WriteWatch (e.g. "cam"), any thread, before or after start(). fn runs on the watcher
// thread and returns the object's current address, 0 = none now. Up to 4 names.
using AddressFn = uintptr_t (*)();
void provide(const char* name, AddressFn fn);

// An engine asks to watch setting (as WriteWatch takes it, e.g. "player+5a0") for seconds, any thread: armed within
// 500 ms when WriteWatch=on and nothing is armed (else dropped), so a watch can start at the moment something happens.
void request(const char* setting, int seconds, const char* why);

}  // namespace gyro4all::writewatch
