// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Steam Input's mouse (gyro to mouse, touchpad or stick as mouse) blocked or converted, per GyroLib's own option
// (input.steam_mouse), in every game: GyroLib's mouse bridge comes only with the DX12 panel, and even attached it
// confirms Steam's stream from WM_INPUT messages at the game window, which DirectInput games (DOOM 2016) and games that
// read Raw Input themselves (RDR2, HITMAN 3) never get (MODLOG 2026-10-31, 2026-12-06).
// Same route as GyroLib's: a low-level mouse hook on a thread of its own drops injected mouse motion (LLMHF_INJECTED)
// before Windows applies it to the cursor and legacy mouse messages. Raw Input still carries it (DirectInput 8 reads its
// mouse that way), so GetRawInputData/GetRawInputBuffer (inline, every caller) also empty device-less relative mouse
// packets while blocking. Physical mice, buttons and the wheel pass. Unlike GyroLib, any injected motion counts as
// Steam's while the controller is under Steam Input, without waiting for Raw Input to confirm it.
// Under Wine/Proton Steam's mouse arrives as hardware motion from Wine's one mouse device, with a physical mouse's: there
// every relative motion counts as Steam's (a physical mouse's too) while Block or Convert acts, except while a panel has
// the mouse.

#include <cstdint>

struct SDL_Gamepad;
struct gl_context;
struct tagMSG;

namespace gyro4all::steammouse {

struct Frame {
    gl_context* ctx = nullptr;
    SDL_Gamepad* pad = nullptr;  // GyroLib's selected controller (Steam's mouse is only taken while it's under Steam Input)
    uint32_t view = 0;           // the view GyroLib was given this frame (0: none; the last one's setting applies)
    bool focused = false;        // the game window is in front (Steam's in-game overlay closed: host::game_has_focus)
    bool camera = false;         // the camera may turn (Convert's turn is dropped otherwise)
    // A controller read through Gyro4All's reader for old Steamworks DLLs (host.cpp, legacy_steam): under Steam Input, with
    // no SDL pad to show it (Horizon Zero Dawn).
    bool legacy_steam = false;
    // The selected controller is under Steam Input whatever `pad` is: read through the game's own Steam Input (its official
    // layout, often with no SDL pad), or another pad of its group is Steam's virtual one while `pad` is the physical
    // controller (the Steam Deck's own through hidraw under Wine, joined with Steam's virtual pad: host.cpp).
    bool group_steam = false;
    bool panel_mouse = false;    // a panel has the mouse (its Raw Input filter then hooks every caller's reads)
};

// Game thread, every frame, after gl_update. The setting is GyroLib's per-view input.steam_mouse (Pass through, Block,
// Convert movement). Block and Convert take Steam's mouse everywhere in the game (menus and the settings panel too)
// while it is focused; blocking lapses 150 ms after the last frame that allows it. pitch/yaw: Convert's turn
// this frame, in degrees (0 otherwise).
void frame(const Frame& f, double& pitch, double& yaw);

// PeekMessage hooks (dllmain.cpp), the message the game just took (remove: its PM_ flags): while Block or Convert acts, a
// WM_INPUT carrying only Steam's motion (relative, no device, no buttons or wheel) becomes WM_NULL, so the game never
// sees a mouse used. Taken from the queue (PM_REMOVE): counted for Convert and cleaned up as a handled WM_INPUT.
void filter_message(tagMSG* msg, unsigned remove);

// Game thread: installs the Raw Input hooks a panel needs (frame() does too, once a panel has the mouse).
void prepare_panel_mouse();

}  // namespace gyro4all::steammouse
