// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The settings panel in OpenGL games (panel_gl.cpp): import hooks on the game's buffer swaps that find its window and
// hand each swap to gyro4all.dll.

namespace gyro4all::panel_gl {

// DllMain, with the panel's other hooks (panel_host::install).
void install();

// A buffer swap a game module looks up at run time (gdi32's SwapBuffers, opengl32's wglSwapBuffers; classic UE2's
// OpenGLDrv.dll gets SwapBuffers through Core.dll's GetProcAddress): the hook to hand out, nullptr for other functions.
void* runtime_export(const char* function, void* real);

}  // namespace gyro4all::panel_gl
