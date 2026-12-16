// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Optional in-game settings panel, enabled only when gyrolib.ini has a menu key or the gamepad shortcut (otherwise no
// graphics hooks are installed at all). DX12 games: GyroLib's DX12 overlay inside gyrolib.dll. D3D11, D3D10 and D3D9
// games: GyroLib's static ImGui panel (the same widgets and settings), drawn by gyro4all.dll (panel_host.hpp).
#include <string>

struct gl_context;
struct SDL_Gamepad;

namespace gyro4all::overlay {

// DllMain (before the renderer starts): decide from gyrolib.ini and hook DXGI factory creation. late: Gyro4All was
// loaded after the game started (an ASI loader), so its swapchain may exist already: a throwaway D3D11 swapchain gives
// dxgi's shared swapchain vtable, whose Present is hooked, and the panel moves to the game's swapchain when it presents.
// get_proc_after_startup: Engine::loader_takes_get_proc_address.
void install(const std::wstring& settings_path, bool late = false, bool get_proc_after_startup = false);

// Game thread, after GyroLib's context exists. Returns true while a renderer is available.
bool attach(gl_context* ctx);
// Game thread, before every gl_update.
void process();
// True when the panel renderer is usable (DX12 swapchain captured and overlay created, or gyro4all.dll drawing).
bool available();
// Game thread, after gl_update: the static panel's frame (D3D11/D3D10/D3D9 games), navigated with GyroLib's selected
// controller. Nothing for DX12 games.
void draw(SDL_Gamepad* pad);
// Mask of GL_OVERLAY_CAPTURE_* bits while the panel is open.
unsigned capture();
// Any thread: a RAWINPUT block the game read. While the panel has the mouse, a mouse block is made empty (no motion,
// buttons or wheel): games that read Raw Input themselves (GetRawInputData in their own pump before any dispatch, or
// GetRawInputBuffer, Zombie Army 4) never reach the window procedure that keeps the mouse from them.
void filter_raw_input(void* raw_input);

// A controller read through the game's old Steam Input (SDL ordinals): its d-pad, cross and circle drive GyroLib's panel
// as keys while the panel captures the controller. Game thread (the window thread), once per frame.
void steam_pad_navigation(uint32_t sdl_buttons, uint64_t now_ns);
// MouseLog (steammouse.cpp): the WM_INPUT messages that reached the subclassed game window since the last call, and how
// many of them a panel kept from the game (GyroLib's mouse bridge routes Steam's motion that way).
void take_wm_input(unsigned& seen, unsigned& kept);
// Game thread: poll the configured F-key (gl_get_menu_key) and toggle the panel on its press.
// Window messages for that key are no longer forwarded to GyroLib, so it never toggles twice.
void poll_menu_key(gl_context* ctx, bool focused);
// Game thread, before process(): one panel reads the controller at a time. GyroLib's panel is closed while the Gyro4All
// window is expanded and reopened when it folds; GyroLib's panel opened meanwhile (its Back+Start shortcut) folds the
// window instead. settings_open(): the window is expanded (the gyro and the controller stay with the panel).
void sync_settings_window(gl_context* ctx);
bool settings_open();

// Any thread: fn is called at every Present of the game's swapchain (not test or nested ones), before the panel is drawn,
// for engines that time Gyro4All's frame on the game's frames (Frostbite: Engine::frame_source). Needs the panel's
// graphics hooks, which are only installed when gyrolib.ini enables the panel. Keep fn short.
using PresentFn = void (*)();
void on_present(PresentFn fn);

}  // namespace gyro4all::overlay
