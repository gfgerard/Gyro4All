// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// The settings panel in OpenGL games: the game's buffer swaps (import hooks on gdi32's SwapBuffers, which DOOM 2016's
// OpenGL exe imports, and opengl32's wglSwapBuffers) name the window the game presents to, which becomes the panel's
// window (panel_host::set_gl_target), and each swap is handed to gyro4all.dll (g4a_api::gl_present) before the
// original: it draws the panel's last frame into the back buffer with the game's current GL context.
#include "panel_gl.hpp"

#include "hooks.hpp"
#include "log.hpp"
#include "panel_host.hpp"
#include "thread_value.hpp"

#include <gyro4all_panel.h>

#include <atomic>
#include <cstring>

namespace gyro4all::panel_gl {
namespace {

using SwapBuffers_t = BOOL(WINAPI*)(HDC);

SwapBuffers_t g_swap_buffers = nullptr;      // gdi32.dll!SwapBuffers
SwapBuffers_t g_wgl_swap_buffers = nullptr;  // opengl32.dll!wglSwapBuffers
std::atomic<HWND> g_window{nullptr};
// Inside one of these hooks: a swap nested in it (SwapBuffers calling wglSwapBuffers through a hooked module) draws
// nothing, so the panel is drawn once per frame.
ThreadValue<int> t_swapping;

// The original, loading the DLL when a delay-load slot was patched before its first call.
template <class T>
T original(T& hooked, const char* dll, const char* name) {
    return hooks::resolve_original(hooked, name, dll);
}

void before_swap(HDC hdc) {
    if (t_swapping || !hdc) return;
    const HWND window = WindowFromDC(hdc);
    if (!window) return;
    if (g_window.exchange(window) != window) panel_host::set_gl_target(window);
    if (const g4a_api* a = panel_host::api()) a->gl_present(hdc);
}

BOOL WINAPI hk_swap_buffers(HDC hdc) {
    before_swap(hdc);
    const auto real = original(g_swap_buffers, "gdi32.dll", "SwapBuffers");
    ++t_swapping;
    const BOOL r = real ? real(hdc) : FALSE;
    --t_swapping;
    return r;
}

BOOL WINAPI hk_wgl_swap_buffers(HDC hdc) {
    before_swap(hdc);
    const auto real = original(g_wgl_swap_buffers, "opengl32.dll", "wglSwapBuffers");
    ++t_swapping;
    const BOOL r = real ? real(hdc) : FALSE;
    --t_swapping;
    return r;
}

}  // namespace

void* runtime_export(const char* function, void* real) {
    if (std::strcmp(function, "SwapBuffers") == 0) {
        if (!g_swap_buffers) g_swap_buffers = reinterpret_cast<SwapBuffers_t>(real);
        return reinterpret_cast<void*>(&hk_swap_buffers);
    }
    if (std::strcmp(function, "wglSwapBuffers") == 0) {
        if (!g_wgl_swap_buffers) g_wgl_swap_buffers = reinterpret_cast<SwapBuffers_t>(real);
        return reinterpret_cast<void*>(&hk_wgl_swap_buffers);
    }
    return nullptr;
}

void install() {
    hooks::add("gdi32.dll", "SwapBuffers", reinterpret_cast<void*>(&hk_swap_buffers),
               reinterpret_cast<void**>(&g_swap_buffers));
    hooks::add("opengl32.dll", "wglSwapBuffers", reinterpret_cast<void*>(&hk_wgl_swap_buffers),
               reinterpret_cast<void**>(&g_wgl_swap_buffers));
}

}  // namespace gyro4all::panel_gl
