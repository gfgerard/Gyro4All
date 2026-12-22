// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "overlay.hpp"

#include "com.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "panel_host.hpp"
#include "perf.hpp"
#include "settings.hpp"
#include "steammouse.hpp"
#include "thread_value.hpp"

#include <intrin.h>
#include <windows.h>

#include <d3d10_1.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <gyro4all_panel.h>
#include <gyrolib/gyrolib.h>
#include <gyrolib/overlay.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gyro4all::overlay {
namespace {

// ---------------------------------------------------------------- hook plumbing (com.hpp)

bool patch_vtable(void** vtable, int index, void* replacement, void** original) {
    return com::patch_slot(vtable, index, replacement, original);
}

template <class T>
T original_of(void* object, int index, T fallback) {
    return com::original_of(object, index, fallback);
}

// ---------------------------------------------------------------- state

using CreateFactory_t = HRESULT(WINAPI*)(REFIID, void**);
using CreateSwapChain_t = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using CreateSwapChainForHwnd_t = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*,
                                                             const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*,
                                                             IDXGISwapChain1**);
using Present_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using ResizeBuffers_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ResizeBuffers1_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*,
                                                     IUnknown* const*);

using CreateFactory2_t = HRESULT(WINAPI*)(UINT, REFIID, void**);
CreateFactory_t g_create_factory = nullptr, g_create_factory1 = nullptr;
CreateFactory2_t g_create_factory2 = nullptr;
CreateSwapChain_t g_create_swapchain = nullptr;
CreateSwapChainForHwnd_t g_create_swapchain_hwnd = nullptr;
Present_t g_present = nullptr;
Present1_t g_present1 = nullptr;
ResizeBuffers_t g_resize = nullptr;
ResizeBuffers1_t g_resize1 = nullptr;
WNDPROC g_wndproc = nullptr;

std::mutex g_mutex;                       // guards swapchain/queue handoff
IDXGISwapChain3* g_swapchain = nullptr;   // captured game swapchain (AddRef'd), the one its Present is called on
ID3D12CommandQueue* g_queue = nullptr;    // its DIRECT queue (AddRef'd)
// What GyroLib renders with (AddRef'd): the same as above, unless wrappers make their devices differ (then a matching
// pair of their native objects, see on_swapchain).
IDXGISwapChain3* g_render_swapchain = nullptr;
ID3D12CommandQueue* g_render_queue = nullptr;
// References on g_swapchain that are ours or GyroLib's (on Streamline's factory: when its count falls to this, the
// game has let go of it, and so do we; see hk_release).
ULONG g_held_refs = 0;

ULONG refs_of(IUnknown* object) {
    object->AddRef();
    return object->Release();
}
HWND g_hwnd = nullptr;
std::atomic<gl_overlay*> g_overlay{nullptr};
// The DX12 swapchain's colour space (what the game last passed to SetColorSpace1), for the panel's HDR handling.
std::atomic<uint32_t> g_dx12_color_space{G4A_COLOR_SPACE_UNKNOWN};
// Without a seen SetColorSpace1 (ReShade with RenoDX sets it on the real swapchain under ReShade's proxy: Resident Evil
// Village), GyroLib's own GL_OVERLAY_COLOR_SPACE_AUTO rule (RGB10A2 on an HDR output is HDR10), so the Gyro4All window
// matches GyroLib's panel. Set at each renderer init.
uint32_t g_auto_color_space = G4A_COLOR_SPACE_UNKNOWN;
uint32_t dx12_color_space() {
    const uint32_t set = g_dx12_color_space.load();
    return set != G4A_COLOR_SPACE_UNKNOWN ? set : g_auto_color_space;
}

// HDR10 (12) when an RGB10A2 swapchain is on an output the desktop shows in HDR, else unknown.
uint32_t guess_color_space(IDXGISwapChain3* sc, DXGI_FORMAT format) {
    if (format != DXGI_FORMAT_R10G10B10A2_UNORM) return G4A_COLOR_SPACE_UNKNOWN;
    IDXGIOutput* output = nullptr;
    if (FAILED(sc->GetContainingOutput(&output)) || !output) return G4A_COLOR_SPACE_UNKNOWN;
    IDXGIOutput6* output6 = nullptr;
    DXGI_OUTPUT_DESC1 od{};
    const bool hdr = SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(&output6))) && SUCCEEDED(output6->GetDesc1(&od)) &&
                     od.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    if (output6) output6->Release();
    output->Release();
    return hdr ? 12u : G4A_COLOR_SPACE_UNKNOWN;
}
// Next to gyro4all.dll's static panel: a gl_overlay that never renders and is never fed window messages. GyroLib shows
// its per-view "Steam Input mouse" row (input.steam_mouse) only while one of its mouse bridges exists; this one gives
// that row to the static panel. GyroLib's bridge confirms Steam's mouse from Raw Input messages it never gets here, so
// it never intercepts anything itself: steammouse.cpp applies the row's choice (MODLOG 2026-10-31).
gl_overlay* g_bridge = nullptr;
bool g_bridge_tried = false;
std::atomic<bool> g_renderer_ready{false}, g_renderer_failed{false}, g_reinit{false};
bool g_subclassed = false;
HWND g_subclassed_hwnd = nullptr;  // the window hk_wndproc is on
std::atomic<UINT> g_menu_vk{0};  // virtual key of the panel shortcut (handled by polling)
bool g_menu_key_down = false;
LARGE_INTEGER g_freq{}, g_last_present{};
UINT g_buffer_count = 0;
DXGI_FORMAT g_buffer_format = DXGI_FORMAT_UNKNOWN;
DWORD g_render_thread = 0;
std::atomic<bool> g_buffers_held{false};  // GyroLib holds backbuffer references
// Diagnostics: panel visibility and render results are logged on change.
int32_t g_last_render_result = GL_OK;
uint32_t g_last_capture = 0;
bool g_last_panel_open = false;
void* g_foreign_swapchain = nullptr;

// A captured DX12 swapchain with its command queue, window, colour space and the number of references we hold on it.
struct SwapchainCapture {
    IDXGISwapChain3* swapchain = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    IDXGISwapChain3* render_swapchain = nullptr;
    ID3D12CommandQueue* render_queue = nullptr;
    HWND hwnd = nullptr;
    ULONG held_refs = 0;
    uint32_t color_space = G4A_COLOR_SPACE_UNKNOWN;
};

// We keep the previously captured swapchain and its references, because a second swapchain can be created while the
// game keeps presenting the first one.
SwapchainCapture g_previous_capture;

// The time of the last Present on the captured DX12 swapchain, in milliseconds.
std::atomic<ULONGLONG> g_captured_present_ms{0};

// We wait this many milliseconds without a Present on the captured swapchain before capturing the swapchain the game
// presents instead.
constexpr ULONGLONG kAdoptIdleMs = 500;

// Only call this while holding g_mutex.
SwapchainCapture current_capture() {
    return {g_swapchain, g_queue, g_render_swapchain, g_render_queue, g_hwnd, g_held_refs, g_dx12_color_space.load()};
}

void release_capture(SwapchainCapture& capture) {
    const std::array<IUnknown*, 4> objects = {capture.render_swapchain, capture.render_queue, capture.queue,
                                              capture.swapchain};

    for (IUnknown* object : objects) {
        if (object) {
            object->Release();
        }
    }

    capture = {};
}

// ---------------------------------------------------------------- render worker
//
// GyroLib binds its DX12 renderer to ONE thread (init/render/before_resize/shutdown), but UE may move
// Present between threads (Cronos: after a ResizeBuffers, Present moved from one thread to another and
// every render failed with "render requires initialized render thread"), and resize from yet another
// thread (Returnal). So every GyroLib render call runs on our own worker thread: the presenting/resizing
// thread hands the job over and waits, which keeps the order (panel drawn before the game's Present).
// GyroLib must see a render every frame even while the panel is closed: it refuses/closes the panel when the
// render side is older than 250 ms (0.4.4 skipped closed frames and F10 stopped working).

std::mutex g_job_mutex;  // one job at a time (Present and ResizeBuffers may come from different threads)
HANDLE g_job_event = nullptr, g_done_event = nullptr;
void (*g_job)() = nullptr;

DWORD WINAPI worker_main(void*) {
    for (;;) {
        WaitForSingleObject(g_job_event, INFINITE);
        g_job();
        SetEvent(g_done_event);
    }
}

// Runs job on the render worker and waits for it. False if the worker is unavailable or stuck.
bool on_worker(void (*job)()) {
    std::lock_guard lock(g_job_mutex);
    if (g_renderer_failed) return false;
    if (!g_job_event) {
        g_job_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        g_done_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        HANDLE thread = g_job_event && g_done_event ? CreateThread(nullptr, 0, &worker_main, nullptr, 0, &g_render_thread) : nullptr;
        if (!thread) {
            log("overlay: cannot start the render worker (error %lu); panel disabled", GetLastError());
            g_renderer_failed = true;
            return false;
        }
        CloseHandle(thread);
        log("overlay: render worker thread %lu", g_render_thread);
    }
    g_job = job;
    SetEvent(g_job_event);
    if (WaitForSingleObject(g_done_event, 5000) != WAIT_OBJECT_0) {
        log("overlay: render worker stuck for 5 s; panel disabled");
        g_renderer_failed = true;
        return false;
    }
    return true;
}

// GyroLib also closes the panel when the window's thread has published nothing for 250 ms, and a game's message loop can
// wait until a message comes (GTA V Enhanced: the panel only stayed open while the mouse moved). While the panel is
// open, an empty message wakes it: one at a time (process() takes it as arrived), so a blocked thread's queue doesn't
// fill, and again after kWakeRetryMs in case one was lost.
constexpr ULONGLONG kWakeIntervalMs = 8, kWakeRetryMs = 100;
std::atomic<bool> g_wake_pending{false};

void keep_window_thread_awake(HWND hwnd) {
    static ULONGLONG last = 0;  // render worker only
    const ULONGLONG now = GetTickCount64();
    if (now - last < (g_wake_pending ? kWakeRetryMs : kWakeIntervalMs)) return;
    last = now;
    g_wake_pending = true;
    if (!PostMessageW(hwnd, WM_NULL, 0, 0)) g_wake_pending = false;
}

// Worker jobs read the captured swapchain under g_mutex.
void render_job() {
    gl_overlay* overlay = g_overlay.load();
    if (!overlay || g_renderer_failed) return;
    IDXGISwapChain3* swapchain = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    HWND hwnd = nullptr;
    {
        std::lock_guard lock(g_mutex);
        swapchain = g_render_swapchain, queue = g_render_queue, hwnd = g_hwnd;
    }
    if (g_reinit.exchange(false) && g_renderer_ready) {
        const int32_t r = gl_overlay_dx12_shutdown(overlay);
        log("overlay: renderer shutdown for re-init (%d)%s%s", r, r != GL_OK ? ": " : "", r != GL_OK ? gl_overlay_error() : "");
        g_renderer_ready = false;
        g_buffers_held = false;
    }
    if (!g_renderer_ready) {
        const gl_overlay_dx12_desc desc{sizeof(desc), GL_OVERLAY_ABI_VERSION, GL_OVERLAY_COLOR_SPACE_AUTO, 0, hwnd, swapchain, queue};
        const ULONG before = refs_of(swapchain);
        const int32_t r = gl_overlay_dx12_init(overlay, &desc);
        const ULONG after = refs_of(swapchain);
        if (r != GL_OK) {
            log("overlay: DX12 init failed (%d): %s; panel disabled", r, gl_overlay_error());
            g_renderer_failed = true;
            return;
        }
        g_renderer_ready = true;
        {
            std::lock_guard lock(g_mutex);
            if (swapchain == g_swapchain && after > before) g_held_refs += after - before;
        }
        DXGI_SWAP_CHAIN_DESC1 d{};
        swapchain->GetDesc1(&d);
        g_buffer_count = d.BufferCount;
        g_buffer_format = d.Format;
        g_auto_color_space = guess_color_space(swapchain, d.Format);
        if (g_auto_color_space != G4A_COLOR_SPACE_UNKNOWN && g_dx12_color_space.load() == G4A_COLOR_SPACE_UNKNOWN)
            log("overlay: RGB10A2 on an HDR output and no colour space seen: the Gyro4All window drawn as HDR10, as "
                "GyroLib's panel");
        log("overlay: DX12 panel ready (render worker %lu, %u buffers, format %d; GyroLib holds %ld swapchain references)",
            g_render_thread, d.BufferCount, int(d.Format), long(after) - long(before));
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    double dt = g_last_present.QuadPart ? double(now.QuadPart - g_last_present.QuadPart) / double(g_freq.QuadPart) : 1.0 / 60;
    g_last_present = now;
    if (dt <= 0 || dt > 1) dt = 1.0 / 60;
    const UINT dpi = GetDpiForWindow(hwnd);
    const int32_t r = gl_overlay_dx12_render(overlay, dt, dpi ? dpi / 96.0f : 1.0f);
    if (r == GL_IO_ERROR) {
        log("overlay: render device error: %s; panel disabled", gl_overlay_error());
        g_renderer_failed = true;
        return;
    }
    if (r != g_last_render_result) {
        log("overlay: render returned %d%s%s", r, r != GL_OK ? ": " : "", r != GL_OK ? gl_overlay_error() : "");
        g_last_render_result = r;
    }
    const uint32_t cap = gl_overlay_capture(overlay);
    if ((cap != 0) != (g_last_capture != 0)) log("overlay: panel %s (capture %u)", cap ? "drawn" : "hidden", cap);
    g_last_capture = cap;
    if (cap) keep_window_thread_awake(hwnd);
    g_buffers_held = true;
    // Closed: nothing is drawn, so release the backbuffer references now; a resize then never has to
    // wait for GyroLib.
    if (cap == 0 && gl_overlay_dx12_before_resize(overlay) == GL_OK) g_buffers_held = false;
    // The Gyro4All window, after GyroLib's panel, on the same queue (gyro4all.dll's DX12 renderer; no-op when the
    // panel DLL isn't there or the window has no frame).
    panel_host::dx12_present(swapchain, queue, dx12_color_space());
}

void before_resize_job() {
    IDXGISwapChain3* swapchain = nullptr;
    {
        std::lock_guard lock(g_mutex);
        swapchain = g_render_swapchain;
    }
    panel_host::dx12_before_resize(swapchain);
    gl_overlay* overlay = g_overlay.load();
    if (!overlay || !g_renderer_ready || !g_buffers_held) return;
    const int32_t r = gl_overlay_dx12_before_resize(overlay);
    if (r == GL_OK) g_buffers_held = false;
    log("overlay: before resize (%d)%s%s", r, r != GL_OK ? ": " : "", r != GL_OK ? gl_overlay_error() : "");
}

bool is_captured(IDXGISwapChain* sc) {
    std::lock_guard lock(g_mutex);
    return static_cast<IUnknown*>(sc) == static_cast<IUnknown*>(g_swapchain);
}

// A Present nested in one of our Present hooks (a wrapper's Present calling the real one through a hooked vtable) draws
// nothing more: the non-DX12 panel is drawn once per frame.
ThreadValue<int> t_presenting;
std::atomic<PresentFn> g_on_present{nullptr};

void note_present() {
    if (t_presenting) return;
    if (PresentFn fn = g_on_present.load(std::memory_order_relaxed)) fn();
}

bool adopt_presented(IDXGISwapChain* sc);
std::string describe(const void* object);

// We capture the previous swapchain again when the game presents it and the captured swapchain has stopped presenting,
// because the overlay only renders on the captured swapchain.
bool recapture_previous_swapchain(IDXGISwapChain* swapchain) {
    const ULONGLONG idle_ms = GetTickCount64() - g_captured_present_ms.load();

    if (idle_ms < kAdoptIdleMs) {
        return false;
    }

    {
        std::lock_guard lock(g_mutex);

        const bool is_previous = g_previous_capture.swapchain &&
                                 static_cast<IUnknown*>(swapchain) == static_cast<IUnknown*>(g_previous_capture.swapchain);

        if (!is_previous) {
            return false;
        }

        const SwapchainCapture previous = std::exchange(g_previous_capture, current_capture());

        g_swapchain = previous.swapchain;
        g_queue = previous.queue;
        g_render_swapchain = previous.render_swapchain;
        g_render_queue = previous.render_queue;
        g_hwnd = previous.hwnd;
        g_held_refs = previous.held_refs;
        g_dx12_color_space = previous.color_space;
        g_reinit = true;
    }

    log("overlay: the game presents swapchain %s while the captured swapchain has not presented for %llu ms, so the "
        "previous swapchain is captured again",
        describe(swapchain).c_str(), idle_ms);

    return true;
}

void render(IDXGISwapChain* sc) {
    if (panel_host::is_dxgi_target(sc) || adopt_presented(sc)) {  // D3D10/D3D11: gyro4all.dll draws the static panel
        if (!t_presenting) panel_host::dxgi_present(sc);
        return;
    }
    if (!g_overlay.load() || g_renderer_failed) return;
    if (!is_captured(sc) && !recapture_previous_swapchain(sc)) {
        if (g_foreign_swapchain != sc) {
            g_foreign_swapchain = sc;
            log("overlay: Present on a swapchain that wasn't captured (%p); panel not drawn there", static_cast<void*>(sc));
        }
        return;
    }

    g_captured_present_ms = GetTickCount64();

    on_worker(&render_job);
}

// The captured swapchain got a private vtable (hook_dx12_swapchain), and another module pointed it to a vtable of its own,
// a copy of ours (our hooks still run through it): logged once, with the module the copy's Present slot points to.
std::atomic<bool> g_dx12_private{false};
std::atomic<bool> g_vtable_swap_logged{false};
std::string module_of(const void* address);

void check_vtable(IDXGISwapChain* sc) {
    if (!g_dx12_private || g_vtable_swap_logged || !is_captured(sc)) return;
    void** const vtable = com::vtable_of(sc);
    if (com::is_private_vtable(vtable) || g_vtable_swap_logged.exchange(true)) return;
    log("overlay: another module replaced the captured swapchain's vtable (now at %s, its Present in %s); our hooks still "
        "call through dxgi's shared vtable", module_of(vtable).c_str(), module_of(vtable[8]).c_str());
}

// A function for the Present chain report: its module+offset, and where a jump at its start leads (an inline hook,
// e.g. an overlay's on dxgi's Present: jmp rel32, jmp [rip+disp32], mov rax,imm64 / jmp rax; x86: jmp [abs32],
// mov eax,imm32 / jmp eax).
std::string describe_function(const void* fn) {
    if (!fn) return "null";
    const auto at = reinterpret_cast<uintptr_t>(fn);
    std::string text = mem::module_offset(at);
    uint8_t b[12] = {};
    if (!mem::guarded_copy(b, at, sizeof b)) return text;
    uintptr_t target = 0;
    if (b[0] == 0xE9) {
        int32_t rel = 0;
        std::memcpy(&rel, b + 1, 4);
        target = at + 5 + rel;
    } else if (b[0] == 0xFF && b[1] == 0x25) {
        int32_t disp = 0;
        std::memcpy(&disp, b + 2, 4);
#if defined(_M_X64)
        mem::rd(at + 6 + disp, target);  // jmp [rip+disp32]
#else
        mem::rd(uintptr_t(uint32_t(disp)), target);  // x86: jmp [abs32]
#endif
    }
#if defined(_M_X64)
    else if (b[0] == 0x48 && b[1] == 0xB8 && b[10] == 0xFF && b[11] == 0xE0) {
        std::memcpy(&target, b + 2, 8);
    }
#else
    else if (b[0] == 0xB8 && b[5] == 0xFF && b[6] == 0xE0) {  // mov eax,imm32 / jmp eax
        std::memcpy(&target, b + 1, 4);
    }
#endif
    if (target) text += " (starts with a jump to " + mem::module_offset(target) + ")";
    return text;
}

// The D3D10/D3D11 Present chain, logged a few times (other overlays: RTSS, Steam, ReShade): who calls our hook, where
// the slot and our original point. Our hook missing from the slot later means another module rewrote it.
std::atomic<int> g_chain_reports{0};
constexpr int kChainReportAt[] = {1, 600, 3000};
HRESULT STDMETHODCALLTYPE hk_present(IDXGISwapChain* sc, UINT sync, UINT flags);

void report_present_chain(IDXGISwapChain* sc, void* caller) {
    if (g_chain_reports.load(std::memory_order_relaxed) >= kChainReportAt[std::size(kChainReportAt) - 1]) return;
    const int n = g_chain_reports.fetch_add(1) + 1;
    if (std::find(std::begin(kChainReportAt), std::end(kChainReportAt), n) == std::end(kChainReportAt)) return;
    void** const vtable = com::vtable_of(sc);
    log("overlay: Present chain (call %d): called from %s; slot 8 %s; our original %s", n,
        mem::module_offset(reinterpret_cast<uintptr_t>(caller)).c_str(),
        vtable[8] == reinterpret_cast<void*>(&hk_present) ? "holds our hook" : describe_function(vtable[8]).c_str(),
        describe_function(reinterpret_cast<void*>(original_of(sc, 8, g_present))).c_str());
}

HRESULT STDMETHODCALLTYPE hk_present(IDXGISwapChain* sc, UINT sync, UINT flags) {
    check_vtable(sc);
    if (panel_host::is_dxgi_target(sc)) report_present_chain(sc, _ReturnAddress());
    if (!(flags & DXGI_PRESENT_TEST)) {
        note_present();
        const int64_t start = perf::now();
        render(sc);
        perf::record(perf::Present, start);
    }
    ++t_presenting;
    const HRESULT hr = original_of(sc, 8, g_present)(sc, sync, flags);
    --t_presenting;
    return hr;
}

HRESULT STDMETHODCALLTYPE hk_present1(IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
    if (!(flags & DXGI_PRESENT_TEST)) {
        note_present();
        const int64_t start = perf::now();
        render(sc);
        perf::record(perf::Present, start);
    }
    ++t_presenting;
    const HRESULT hr = original_of(sc, 22, g_present1)(sc, sync, flags, params);
    --t_presenting;
    return hr;
}

// GyroLib's documented resize path: release backbuffer references before ResizeBuffers (on the worker,
// whatever thread resizes); the next render reacquires them. A changed count/format needs a re-init.
void before_resize(IDXGISwapChain* sc, UINT count, DXGI_FORMAT format) {
    panel_host::dxgi_before_resize(sc);  // D3D10/D3D11 target only (it holds no backbuffer, only size-dependent textures)
    if (!g_overlay.load() || !is_captured(sc) || !g_renderer_ready) return;
    // The panel's DX12 renderer holds references too (its RTVs): run on the worker also when GyroLib holds none.
    if (g_buffers_held || panel_host::api()) on_worker(&before_resize_job);
    const bool changed = (count != 0 && count != g_buffer_count) || (format != DXGI_FORMAT_UNKNOWN && format != g_buffer_format);
    if (changed) {
        g_reinit = true;
        log("overlay: resize changes buffer count/format: re-init on next Present");
    }
}

// ReShade add-ons such as RenoDX can change the real buffer format behind the game's back (e.g. the game asks
// for RGB10A2 and gets RGBA16F). GyroLib needs a full re-init when count/format change, so compare against
// what the swapchain really has after the resize, not against the arguments.
void after_resize(IDXGISwapChain* sc, HRESULT hr, const char* what, UINT count, UINT w, UINT h, DXGI_FORMAT format) {
    DXGI_SWAP_CHAIN_DESC d{};
    const bool have = SUCCEEDED(hr) && SUCCEEDED(sc->GetDesc(&d));
    bool ours = false;
    {
        std::lock_guard lock(g_mutex);
        ours = static_cast<IUnknown*>(sc) == static_cast<IUnknown*>(g_swapchain);
    }
    const bool changed = have && ours && g_renderer_ready &&
                         (d.BufferCount != g_buffer_count || d.BufferDesc.Format != g_buffer_format);
    if (changed) g_reinit = true;
    log("overlay: %s(%u, %ux%u, format %d) on thread %lu -> 0x%08lX; real buffers %u, format %d%s", what, count, w, h,
        int(format), GetCurrentThreadId(), static_cast<unsigned long>(hr), have ? d.BufferCount : 0,
        have ? int(d.BufferDesc.Format) : -1, changed ? ": changed, panel re-init on next Present" : "");
}

HRESULT STDMETHODCALLTYPE hk_resize(IDXGISwapChain* sc, UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags) {
    before_resize(sc, count, format);
    const HRESULT hr = original_of(sc, 13, g_resize)(sc, count, w, h, format, flags);
    after_resize(sc, hr, "ResizeBuffers", count, w, h, format);
    return hr;
}

HRESULT STDMETHODCALLTYPE hk_resize1(IDXGISwapChain3* sc, UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags,
                                     const UINT* masks, IUnknown* const* queues) {
    before_resize(sc, count, format);
    const HRESULT hr = original_of(sc, 39, g_resize1)(sc, count, w, h, format, flags, masks, queues);
    after_resize(sc, hr, "ResizeBuffers1", count, w, h, format);
    return hr;
}

// D3D10/D3D11 HDR: DXGI can't be asked which colour space a swapchain shows, so the panel remembers what the game sets.
using SetColorSpace1_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE);
SetColorSpace1_t g_set_color_space1 = nullptr;

HRESULT STDMETHODCALLTYPE hk_set_color_space1(IDXGISwapChain3* sc, DXGI_COLOR_SPACE_TYPE space) {
    const HRESULT hr = original_of(sc, 38, g_set_color_space1)(sc, space);
    if (SUCCEEDED(hr)) {
        {
            std::lock_guard lock(g_mutex);
            if (static_cast<IUnknown*>(sc) == static_cast<IUnknown*>(g_swapchain)) {
                if (g_dx12_color_space.exchange(uint32_t(space)) != uint32_t(space))
                    log("overlay: the game sets colour space %u on the captured DX12 swapchain", uint32_t(space));
                return hr;
            }
        }
        panel_host::set_color_space(sc, uint32_t(space));
    }
    return hr;
}

// ---------------------------------------------------------------- swapchain capture

// On Streamline's factory, the panel must not keep the game's swapchain alive. Toggling frame generation in RE
// Requiem makes the game release its swapchain, unload frame generation and create a new swapchain for the same window.
// While the panel (Gyro4All and GyroLib) still held the old one, Streamline's proxy outlived frame generation: the new
// creation crashed in sl.dlss_g/sl.common, or (released just before it) failed with E_ACCESSDENIED forever. So the
// panel lets go when the game does (hk_release), and before a new swapchain for the window as a fallback.
using Release_t = ULONG(STDMETHODCALLTYPE*)(IUnknown*);
Release_t g_release = nullptr;
bool g_release_with_game = false;
bool g_off_worker = false;  // release_job called without the worker: GyroLib's renderer is left alone
const char* g_release_reason = "";
ThreadValue<bool> t_releasing;
ULONG STDMETHODCALLTYPE hk_release(IUnknown* self);

std::string module_of(const void* address) {
    HMODULE m = nullptr;
    wchar_t path[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCWSTR>(address), &m))
        GetModuleFileNameW(m, path, MAX_PATH);
    const wchar_t* name = wcsrchr(path, L'\\');
    return narrow(name ? name + 1 : path);
}

std::string describe(const void* object) {
    char text[64];
    snprintf(text, sizeof(text), "%p", object);
    return object ? std::string(text) + " (" + module_of(*static_cast<void* const*>(object)) + ")" : "none";
}

// ---------------------------------------------------------------- swapchain slots during a creation
//
// Steam's overlay (gameoverlayrenderer64.dll, injected even with its overlay off) hooks the code of the function a new
// swapchain's Present slot points to, each time the game creates a swapchain, and keeps one saved original for it. With
// our hook in the slot, the second swapchain made it hook our hook: its original became our hook, also for its first
// hook on dxgi's Present, and the two called each other until the stack overflowed (Metro 2033 Redux, MODLOG
// 2026-10-23). So while the game creates a swapchain, the swapchain slots we patched hold their originals again and
// another hooker sees the same functions as at the first creation; our hooks go back in once it returns.

struct SwapchainSlot {
    void** slot;
    void* hook;
    bool unhooked = false;
};
std::mutex g_sc_slots_mutex;  // before com::slot_mutex when both are taken
std::vector<SwapchainSlot> g_sc_slots;
int g_sc_creating = 0;  // swapchain creations in progress (nested ones count once)

bool patch_swapchain_slot(void** vtable, int index, void* replacement, void** original) {
    std::lock_guard lock(g_sc_slots_mutex);
    if (!patch_vtable(vtable, index, replacement, original)) return false;
    void** const slot = &vtable[index];
    auto it = std::find_if(g_sc_slots.begin(), g_sc_slots.end(), [slot](const SwapchainSlot& s) { return s.slot == slot; });
    if (it == g_sc_slots.end()) it = g_sc_slots.insert(it, {slot, replacement});
    // Patched inside a creation still in progress (a wrapper's real swapchain, captured before the game's creation
    // returns): the hook waits for that creation's end too. NVIDIA's NvPresent64 makes two real swapchains inside one
    // D3D11 creation; with our hook in the slot after the first, Steam detoured it at the second (Mafia II DE).
    if (g_sc_creating > 0 && com::unhook_slot(slot, replacement)) it->unhooked = true;
    return true;
}

void unhook_swapchain_slots() {
    std::lock_guard lock(g_sc_slots_mutex);
    if (g_sc_creating++ > 0) return;
    int n = 0;
    for (SwapchainSlot& s : g_sc_slots) n += s.unhooked = com::unhook_slot(s.slot, s.hook);
    if (n) log("overlay: %d swapchain hook(s) set aside while the game creates a swapchain", n);
}

void rehook_swapchain_slots() {
    std::lock_guard lock(g_sc_slots_mutex);
    if (g_sc_creating == 0 || --g_sc_creating > 0) return;
    for (SwapchainSlot& s : g_sc_slots) {
        if (!s.unhooked) continue;
        s.unhooked = false;
        if (void* foreign = com::rehook_slot(s.slot, s.hook))
            log("overlay: a swapchain slot was hooked by %s during the creation; it is our original now",
                module_of(foreign).c_str());
    }
}

// Streamline's slGetNativeInterface: the object a Streamline proxy wraps; fails on anything
// that isn't one of its proxies. Whether it AddRefs what it returns is measured on the first call (two calls, reference
// counts compared), so the native objects are never over-released.
using SlGetNativeInterface_t = int(__cdecl*)(void*, void**);
SlGetNativeInterface_t g_sl_native = nullptr;
int g_sl_native_addrefs = -1;  // -1 = not measured yet

// The native object under a Streamline proxy, AddRef'd once (ours to release), or null.
template <class T>
T* native_of(T* proxy) {
    void* base = nullptr;
    if (!g_sl_native || !proxy || g_sl_native(proxy, &base) != 0 || !base) return nullptr;
    IUnknown* const unknown = static_cast<IUnknown*>(base);
    if (g_sl_native_addrefs < 0) {
        const ULONG before = refs_of(unknown);
        void* again = nullptr;
        g_sl_native(proxy, &again);
        const ULONG after = refs_of(unknown);
        g_sl_native_addrefs = after > before ? 1 : 0;
        if (again && g_sl_native_addrefs) unknown->Release();  // the second call's reference
        log("overlay: slGetNativeInterface %s the native object (references %lu -> %lu)",
            g_sl_native_addrefs ? "AddRefs" : "does not AddRef", before, after);
    }
    T* native = nullptr;
    unknown->QueryInterface(IID_PPV_ARGS(&native));
    if (g_sl_native_addrefs) unknown->Release();
    return native == proxy ? (native->Release(), nullptr) : native;
}

// The D3D12 device an object reports (not AddRef'd: only compared).
template <class T>
void* device_of(T* object) {
    ID3D12Device* device = nullptr;
    if (!object || FAILED(object->GetDevice(IID_PPV_ARGS(&device))) || !device) return nullptr;
    device->Release();
    return device;
}

// The captured DX12 swapchain gets a private vtable with our hooks (com::make_private): dxgi's shared swapchain vtable
// stays as it is, so the swapchains other modules make (REFramework's dummy one, which our factory hooks don't see) show
// Steam's overlay dxgi's functions, never ours. The shared vtable is patched only if the copy can't be made.
void hook_dx12_swapchain(IDXGISwapChain3* sc) {
    void** const shared = com::vtable_of(sc);
    com::SlotHook hooks[] = {{8, reinterpret_cast<void*>(&hk_present)},
                             {13, reinterpret_cast<void*>(&hk_resize)},
                             {22, reinterpret_cast<void*>(&hk_present1)},
                             {38, reinterpret_cast<void*>(&hk_set_color_space1)},
                             {39, reinterpret_cast<void*>(&hk_resize1)},
                             {2, reinterpret_cast<void*>(&hk_release)}};
    const size_t count = g_release_with_game ? 6 : 5;
    if (com::make_private(sc, hooks, count)) {
        // Fallbacks of original_of, for an object it doesn't know (it knows this one, also under another module's vtable).
        if (!g_present) g_present = reinterpret_cast<Present_t>(shared[8]);
        if (!g_present1) g_present1 = reinterpret_cast<Present1_t>(shared[22]);
        if (!g_resize) g_resize = reinterpret_cast<ResizeBuffers_t>(shared[13]);
        if (!g_resize1) g_resize1 = reinterpret_cast<ResizeBuffers1_t>(shared[39]);
        if (!g_set_color_space1) g_set_color_space1 = reinterpret_cast<SetColorSpace1_t>(shared[38]);
        if (!g_release) g_release = reinterpret_cast<Release_t>(shared[2]);
        g_dx12_private = true;
        log("overlay: swapchain %s hooked through a private vtable (%s's shared one left as it is)", describe(sc).c_str(),
            module_of(shared).c_str());
        return;
    }
    log("overlay: no private vtable for swapchain %s: hooking %s's shared one", describe(sc).c_str(),
        module_of(shared).c_str());
    patch_swapchain_slot(shared, 8, reinterpret_cast<void*>(&hk_present), reinterpret_cast<void**>(&g_present));
    patch_swapchain_slot(shared, 13, reinterpret_cast<void*>(&hk_resize), reinterpret_cast<void**>(&g_resize));
    patch_swapchain_slot(shared, 22, reinterpret_cast<void*>(&hk_present1), reinterpret_cast<void**>(&g_present1));
    patch_swapchain_slot(shared, 38, reinterpret_cast<void*>(&hk_set_color_space1), reinterpret_cast<void**>(&g_set_color_space1));
    patch_swapchain_slot(shared, 39, reinterpret_cast<void*>(&hk_resize1), reinterpret_cast<void**>(&g_resize1));
    if (g_release_with_game) patch_swapchain_slot(shared, 2, reinterpret_cast<void*>(&hk_release), reinterpret_cast<void**>(&g_release));
}

void on_swapchain(IUnknown* device, HWND hwnd, IUnknown* created) {
    ID3D12CommandQueue* queue = nullptr;
    if (!device || FAILED(device->QueryInterface(IID_PPV_ARGS(&queue)))) {
        log("overlay: swapchain is not D3D12; panel unavailable");
        return;
    }
    D3D12_COMMAND_QUEUE_DESC qd = queue->GetDesc();
    IDXGISwapChain3* sc3 = nullptr;
    if (qd.Type != D3D12_COMMAND_LIST_TYPE_DIRECT || FAILED(created->QueryInterface(IID_PPV_ARGS(&sc3)))) {
        queue->Release();
        log("overlay: unsupported swapchain/queue; panel unavailable");
        return;
    }
    // GyroLib needs the queue and the swapchain on the same device. Wrappers (Streamline's proxies, ReShade) can make
    // them report different device objects: then try the native objects under Streamline's proxies.
    IDXGISwapChain3* render_sc = sc3;
    ID3D12CommandQueue* render_queue = queue;
    if (device_of(sc3) != device_of(queue)) {
        IDXGISwapChain3* native_sc = native_of(sc3);
        ID3D12CommandQueue* native_queue = native_of(queue);
        log("overlay: queue %s on device %s, swapchain %s on device %s; native swapchain %s on device %s, native queue %s "
            "on device %s",
            describe(queue).c_str(), describe(device_of(queue)).c_str(), describe(sc3).c_str(),
            describe(device_of(sc3)).c_str(), describe(native_sc).c_str(), describe(device_of(native_sc)).c_str(),
            describe(native_queue).c_str(), describe(device_of(native_queue)).c_str());
        IDXGISwapChain3* const scs[] = {sc3, native_sc};
        ID3D12CommandQueue* const queues[] = {queue, native_queue};
        bool found = false;
        for (IDXGISwapChain3* s : scs)
            for (ID3D12CommandQueue* q : queues)
                if (!found && s && q && device_of(s) && device_of(s) == device_of(q)) render_sc = s, render_queue = q, found = true;
        log("overlay: queue and swapchain devices differ: %s", !found ? "no matching pair, GyroLib will refuse it"
                                                              : render_sc == sc3 ? "rendering with the native queue"
                                                              : render_queue == queue ? "rendering on the native swapchain"
                                                                                      : "rendering on the native swapchain and queue");
        if (render_sc == sc3 && native_sc) native_sc->Release();
        if (render_queue == queue && native_queue) native_queue->Release();
    }
    if (render_sc == sc3) sc3->AddRef();
    if (render_queue == queue) queue->AddRef();
    hook_dx12_swapchain(sc3);
    const ULONG held = render_sc == sc3 ? 2 : 1;
    SwapchainCapture older_capture;
    {
        std::lock_guard lock(g_mutex);

        if (g_swapchain) {
            g_reinit = true;  // replaced swapchain: old buffers are released on the render worker
            older_capture = std::exchange(g_previous_capture, current_capture());
        }

        g_held_refs = held;
        g_dx12_color_space = G4A_COLOR_SPACE_UNKNOWN;
        std::swap(g_swapchain, sc3);
        std::swap(g_queue, queue);
        std::swap(g_render_swapchain, render_sc);
        std::swap(g_render_queue, render_queue);
        g_hwnd = hwnd;
    }
    // We release the capture before the previous one here, because GyroLib holds its own references to the swapchain it
    // still renders with.
    release_capture(older_capture);
    log("overlay: captured D3D12 swapchain for window %p", static_cast<void*>(hwnd));
}

// ---------------------------------------------------------------- D3D10 / D3D11 swapchains (gyro4all.dll)
//
// Wrappers (ReShade as dxgi.dll or d3d11.dll, Streamline) hand the game proxy swapchains whose Present runs their effects
// and overlays, then the real swapchain's. The panel belongs on the real one, after them, so its UI isn't post-processed
// and isn't hidden under theirs: once the game creates a D3D10/D3D11 device, the real System32 factory's vtable is hooked
// too (ensure_native_factory), and a swapchain created inside another hooked creation (a wrapper creating the real one)
// wins over the proxy around it. DX12 keeps its own rules: lazily hooked native factories are ignored for it.

ThreadValue<int> t_create_depth;  // hooked swapchain creations on this thread's stack
ThreadValue<bool> t_inner_other;  // a D3D10/D3D11 swapchain was captured inside the current outer creation
std::atomic<bool> g_native_lazy{false};   // the System32 factory was hooked for D3D10/D3D11, not as the DX12 path
std::mutex g_factory_mutex;
std::vector<void*> g_game_factory_vtables;  // vtables of the factories the DX12 path hooked (the game's, Streamline's)
void ensure_native_factory();

bool is_d3d12(IUnknown* device) {
    ID3D12CommandQueue* queue = nullptr;
    if (!device || FAILED(device->QueryInterface(IID_PPV_ARGS(&queue)))) return false;
    queue->Release();
    return true;
}

// A factory the DX12 path never used: the System32 one, hooked only for D3D10/D3D11 under a wrapper.
bool lazy_native_factory(const void* factory) {
    if (!factory || !g_native_lazy) return false;
    std::lock_guard lock(g_factory_mutex);
    return std::find(g_game_factory_vtables.begin(), g_game_factory_vtables.end(), com::vtable_of(factory)) ==
           g_game_factory_vtables.end();
}

// A presenting thread: the static panel's swapchain stopped presenting (kAdoptIdleMs) and the game presents to another
// D3D10/D3D11 one, made where the factory hooks didn't see it: the panel moves to it (and its input to its window).
// Also before the panel DLL is in: attach() waits for a target that presents, so a swapchain made after the game's and
// never presented (a throwaway one on a hidden window) would otherwise keep the panel out for good.
std::atomic<IDXGISwapChain*> g_not_adopted{nullptr};  // the last one found not to be D3D10/D3D11 or windowless

bool adopt_presented(IDXGISwapChain* sc) {
    if (g_overlay.load() || (!panel_host::api() && !panel_host::target()) || sc == g_not_adopted.load()) return false;
    const ULONGLONG idle = panel_host::target_idle_ms();
    if (idle < kAdoptIdleMs) return false;
    DXGI_SWAP_CHAIN_DESC desc{};
    ID3D11Device* d3d11 = nullptr;
    ID3D10Device* d3d10 = nullptr;
    const char* api = nullptr;
    if (SUCCEEDED(sc->GetDesc(&desc)) && desc.OutputWindow)
        api = SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&d3d10))) ? "D3D10"  // first: see panel_main.cpp
              : SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&d3d11))) ? "D3D11"
                                                               : nullptr;
    if (d3d11) d3d11->Release();
    if (d3d10) d3d10->Release();
    if (!api) {
        g_not_adopted = sc;
        return false;
    }
    log("overlay: the game presents to %s swapchain %s, not the panel's (%p, idle %llu ms): the panel moves to it", api,
        describe(sc).c_str(), panel_host::target(), idle);
    panel_host::set_dxgi_target(sc, desc.OutputWindow, api);
    return true;
}

void on_other_swapchain(IUnknown* created, HWND hwnd) {
    IDXGISwapChain* sc = nullptr;
    if (!created || FAILED(created->QueryInterface(IID_PPV_ARGS(&sc)))) return;
    ID3D11Device* d3d11 = nullptr;
    ID3D10Device* d3d10 = nullptr;
    const char* api = SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&d3d10))) ? "D3D10"  // first: see panel_main.cpp
                      : SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&d3d11))) ? "D3D11"
                                                                       : nullptr;
    if (d3d11) d3d11->Release();
    if (d3d10) d3d10->Release();
    if (!api) {
        log("overlay: swapchain %s is neither D3D12, D3D11 nor D3D10; panel unavailable", describe(sc).c_str());
        sc->Release();
        return;
    }
    void** vtable = com::vtable_of(sc);
    patch_swapchain_slot(vtable, 8, reinterpret_cast<void*>(&hk_present), reinterpret_cast<void**>(&g_present));
    patch_swapchain_slot(vtable, 13, reinterpret_cast<void*>(&hk_resize), reinterpret_cast<void**>(&g_resize));
    IDXGISwapChain3* sc3 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&sc3)))) {
        void** vtable3 = com::vtable_of(sc3);
        patch_swapchain_slot(vtable3, 22, reinterpret_cast<void*>(&hk_present1), reinterpret_cast<void**>(&g_present1));
        patch_swapchain_slot(vtable3, 38, reinterpret_cast<void*>(&hk_set_color_space1), reinterpret_cast<void**>(&g_set_color_space1));
        patch_swapchain_slot(vtable3, 39, reinterpret_cast<void*>(&hk_resize1), reinterpret_cast<void**>(&g_resize1));
        sc3->Release();
    }
    log("overlay: %s swapchain %s: the panel is GyroLib's static one, drawn by gyro4all.dll", api, describe(sc).c_str());
    panel_host::set_dxgi_target(sc, hwnd, api);
    sc->Release();
    ensure_native_factory();  // the next swapchain (resolution change, device reset) is caught under any wrapper
}

// Every swapchain made through a hooked factory (or D3D1x CreateDeviceAndSwapChain): DX12 goes to on_swapchain as it
// always did; D3D10/D3D11 to gyro4all.dll, innermost first.
void swapchain_created(const void* factory, IUnknown* device, HWND hwnd, IUnknown* created) {
    const bool nested = t_create_depth > 0;
    if (is_d3d12(device)) {
        if (!lazy_native_factory(factory)) on_swapchain(device, hwnd, created);
        return;
    }
    if (!nested && t_inner_other) {
        if (!panel_host::is_dxgi_target(created))
            log("overlay: swapchain %s not used: the panel draws on the real swapchain inside it", describe(created).c_str());
        return;
    }
    if (nested) t_inner_other = true;
    on_other_swapchain(created, hwnd);
}

void release_job() {
    t_releasing = true;  // our own Releases below go through hk_release
    gl_overlay* overlay = g_overlay.load();
    if (overlay && g_renderer_ready && !g_off_worker) {
        const int32_t r = gl_overlay_dx12_shutdown(overlay);
        log("overlay: renderer shutdown (%d)%s%s", r, r != GL_OK ? ": " : "", r != GL_OK ? gl_overlay_error() : "");
    }
    g_renderer_ready = false;
    g_buffers_held = false;
    g_reinit = false;
    panel_host::dx12_lost();  // the panel's RTVs hold references to this swapchain's buffers: release them first
    IUnknown* objects[4];
    IUnknown* released = nullptr;
    IDXGISwapChain3* native = nullptr;  // under Streamline's proxy: its references left are logged
    SwapchainCapture previous_capture;
    {
        std::lock_guard lock(g_mutex);
        std::swap(previous_capture, g_previous_capture);
        native = native_of(g_swapchain);
        released = g_swapchain;
        objects[0] = g_render_swapchain, objects[1] = g_render_queue, objects[2] = g_queue, objects[3] = g_swapchain;
        g_render_swapchain = nullptr, g_render_queue = nullptr, g_queue = nullptr, g_swapchain = nullptr;
        g_held_refs = 0;
    }
    ULONG left = 0;
    for (IUnknown* o : objects)
        if (o) left = o->Release();  // the captured swapchain last: what is left of it is the game's or a wrapper's
    const ULONG native_left = native ? native->Release() : 0;
    release_capture(previous_capture);
    log("overlay: %s: released swapchain %p (%lu references left; native swapchain %p: %lu)", g_release_reason,
        static_cast<void*>(released), left, static_cast<void*>(native), native_left);
    t_releasing = false;
}

void release_captured(const char* reason) {
    g_release_reason = reason;
    if (GetCurrentThreadId() != g_render_thread && on_worker(&release_job)) return;
    g_off_worker = true;  // renderer failed or worker stuck: release only our own references
    release_job();
    g_off_worker = false;
}

// The game released the captured swapchain: when only our and GyroLib's references are left, let go right away, as if
// the panel weren't there.
ULONG STDMETHODCALLTYPE hk_release(IUnknown* self) {
    const ULONG r = original_of(self, 2, g_release)(self);
    if (t_releasing || r == 0) return r;
    ULONG held = 0;
    {
        std::lock_guard lock(g_mutex);
        if (self != static_cast<IUnknown*>(g_swapchain)) return r;
        held = g_held_refs;
    }
    if (r <= held + 2) log("overlay: captured swapchain released: %lu references left (ours and GyroLib's: %lu)", r, held);
    if (r == held) release_captured("the game released its swapchain");
    return r;
}

// Fallback: before the game creates a swapchain for the captured window, let go of the old one (a window has one
// swapchain at a time).
void release_before_create(HWND hwnd) {
    if (!g_release_with_game) return;
    {
        std::lock_guard lock(g_mutex);
        if (!g_swapchain || g_hwnd != hwnd) return;
    }
    release_captured("the game creates a new swapchain for this window");
}

// A window has one flip-model swapchain at a time: creating another fails with E_ACCESSDENIED while any reference keeps the
// old one alive, ours and GyroLib's included (GTA V Enhanced with DLSS frame generation, as a save loads: the game
// closed). Then the panel lets go of that window's swapchain. True: try the creation again.
bool release_after_denied(HRESULT hr, HWND hwnd) {
    if (hr != E_ACCESSDENIED) return false;
    {
        std::lock_guard lock(g_mutex);
        const bool ours = (g_swapchain && g_hwnd == hwnd) ||
                          (g_previous_capture.swapchain && g_previous_capture.hwnd == hwnd);
        if (!ours) return false;
    }
    log("overlay: the game's new swapchain for window %p was refused (E_ACCESSDENIED): the panel lets go of the old one and "
        "the creation is tried again", static_cast<void*>(hwnd));
    release_captured("the game creates a new swapchain for this window");
    return true;
}

HRESULT create_swapchain(const char* whose, IDXGIFactory* f, IUnknown* device, DXGI_SWAP_CHAIN_DESC* desc,
                         IDXGISwapChain** out) {
    if (desc && !lazy_native_factory(f)) release_before_create(desc->OutputWindow);
    if (t_create_depth == 0) t_inner_other = false;
    ++t_create_depth;
    unhook_swapchain_slots();
    HRESULT hr = original_of(f, 10, g_create_swapchain)(f, device, desc, out);
    if (desc && !lazy_native_factory(f) && release_after_denied(hr, desc->OutputWindow))
        hr = original_of(f, 10, g_create_swapchain)(f, device, desc, out);
    rehook_swapchain_slots();
    --t_create_depth;
    if (FAILED(hr)) log("overlay: %s CreateSwapChain failed (0x%08lX)", whose, static_cast<unsigned long>(hr));
    if (SUCCEEDED(hr) && out && *out && desc) swapchain_created(f, device, desc->OutputWindow, *out);
    return hr;
}

HRESULT create_swapchain_hwnd(const char* whose, IDXGIFactory2* f, IUnknown* device, HWND hwnd,
                              const DXGI_SWAP_CHAIN_DESC1* desc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs,
                              IDXGIOutput* output, IDXGISwapChain1** out) {
    if (!lazy_native_factory(f)) release_before_create(hwnd);
    if (t_create_depth == 0) t_inner_other = false;
    ++t_create_depth;
    unhook_swapchain_slots();
    HRESULT hr = original_of(f, 15, g_create_swapchain_hwnd)(f, device, hwnd, desc, fs, output, out);
    if (!lazy_native_factory(f) && release_after_denied(hr, hwnd))
        hr = original_of(f, 15, g_create_swapchain_hwnd)(f, device, hwnd, desc, fs, output, out);
    rehook_swapchain_slots();
    --t_create_depth;
    if (FAILED(hr)) log("overlay: %s CreateSwapChainForHwnd failed (0x%08lX)", whose, static_cast<unsigned long>(hr));
    if (SUCCEEDED(hr) && out && *out) swapchain_created(f, device, hwnd, *out);
    return hr;
}

// Two functions per slot, by vtable: the game's factory (hk_*) and the System32 factory hooked under a wrapper
// (hk_native_*). NVIDIA's NvPresent64 (Smooth Motion) detours the code of the function it finds in the System32
// factory's slot and makes its second swapchain there. With one function of ours in both vtables its detour also ran
// around ReShade's proxy factory: every swapchain made twice, ReShade wrapping NvPresent's own, a crash in nvcuda64 at
// the first ResizeBuffers (Mafia II DE). The different text keeps the linker from folding the pairs into one function.
HRESULT STDMETHODCALLTYPE hk_create_swapchain(IDXGIFactory* f, IUnknown* device, DXGI_SWAP_CHAIN_DESC* desc,
                                              IDXGISwapChain** out) {
    return create_swapchain("the game's", f, device, desc, out);
}

HRESULT STDMETHODCALLTYPE hk_native_create_swapchain(IDXGIFactory* f, IUnknown* device, DXGI_SWAP_CHAIN_DESC* desc,
                                                     IDXGISwapChain** out) {
    return create_swapchain("the System32 factory's", f, device, desc, out);
}

HRESULT STDMETHODCALLTYPE hk_create_swapchain_hwnd(IDXGIFactory2* f, IUnknown* device, HWND hwnd,
                                                   const DXGI_SWAP_CHAIN_DESC1* desc,
                                                   const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs, IDXGIOutput* output,
                                                   IDXGISwapChain1** out) {
    return create_swapchain_hwnd("the game's", f, device, hwnd, desc, fs, output, out);
}

HRESULT STDMETHODCALLTYPE hk_native_create_swapchain_hwnd(IDXGIFactory2* f, IUnknown* device, HWND hwnd,
                                                          const DXGI_SWAP_CHAIN_DESC1* desc,
                                                          const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs,
                                                          IDXGIOutput* output, IDXGISwapChain1** out) {
    return create_swapchain_hwnd("the System32 factory's", f, device, hwnd, desc, fs, output, out);
}

// game_path: a factory of the DX12 path (the game's, Streamline's, or the System32 one in system mode), as opposed to the
// System32 factory hooked only for D3D10/D3D11 (ensure_native_factory).
void hook_factory(void* factory, bool game_path = true) {
    if (!factory) return;
    IDXGIFactory2* f2 = nullptr;
    if (FAILED(static_cast<IUnknown*>(factory)->QueryInterface(IID_PPV_ARGS(&f2)))) return;
    void** vtable = *reinterpret_cast<void***>(f2);
    if (game_path) {
        std::lock_guard lock(g_factory_mutex);
        for (void* v : {static_cast<void*>(vtable), static_cast<void*>(com::vtable_of(factory))})
            if (std::find(g_game_factory_vtables.begin(), g_game_factory_vtables.end(), v) == g_game_factory_vtables.end())
                g_game_factory_vtables.push_back(v);
    }
    patch_vtable(vtable, 10, reinterpret_cast<void*>(game_path ? &hk_create_swapchain : &hk_native_create_swapchain),
                 reinterpret_cast<void**>(&g_create_swapchain));
    patch_vtable(vtable, 15, reinterpret_cast<void*>(game_path ? &hk_create_swapchain_hwnd : &hk_native_create_swapchain_hwnd),
                 reinterpret_cast<void**>(&g_create_swapchain_hwnd));
    f2->Release();
}

// The game called its own dxgi factory import (the default path): Streamline's factory is then left alone.
std::atomic<bool> g_import_factory_seen{false};

HRESULT WINAPI hk_create_factory(REFIID riid, void** out) {
    g_import_factory_seen = true;  // before the call: a factory made through Streamline inside it is the import's
    const auto fn = hooks::resolve_original(g_create_factory, "CreateDXGIFactory", "dxgi.dll");
    const HRESULT hr = fn ? fn(riid, out) : E_FAIL;
    if (SUCCEEDED(hr) && out) hook_factory(*out);
    return hr;
}

HRESULT WINAPI hk_create_factory1(REFIID riid, void** out) {
    g_import_factory_seen = true;  // before the call: a factory made through Streamline inside it is the import's
    const auto fn = hooks::resolve_original(g_create_factory1, "CreateDXGIFactory1", "dxgi.dll");
    const HRESULT hr = fn ? fn(riid, out) : E_FAIL;
    if (SUCCEEDED(hr) && out) hook_factory(*out);
    return hr;
}

HRESULT WINAPI hk_create_factory2(UINT flags, REFIID riid, void** out) {
    g_import_factory_seen = true;  // before the call: a factory made through Streamline inside it is the import's
    const auto fn = hooks::resolve_original(g_create_factory2, "CreateDXGIFactory2", "dxgi.dll");
    const HRESULT hr = fn ? fn(flags, riid, out) : E_FAIL;
    if (SUCCEEDED(hr) && out) hook_factory(*out);
    return hr;
}

// ---------------------------------------------------------------- D3D10 / D3D11 device creation
//
// Import hooks: a D3D10/D3D11 device is the moment to hook the real factory under any wrapper (before the game's swapchain
// exists), and D3D1xCreateDeviceAndSwapChain makes its swapchain through a factory of its own that the game never saw.

using D3D11CreateDevice_t = HRESULT(WINAPI*)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT,
                                             UINT, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
using D3D11CreateDeviceAndSwapChain_t = HRESULT(WINAPI*)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT,
                                                         const D3D_FEATURE_LEVEL*, UINT, UINT, const DXGI_SWAP_CHAIN_DESC*,
                                                         IDXGISwapChain**, ID3D11Device**, D3D_FEATURE_LEVEL*,
                                                         ID3D11DeviceContext**);
using D3D10CreateDevice_t = HRESULT(WINAPI*)(IDXGIAdapter*, D3D10_DRIVER_TYPE, HMODULE, UINT, UINT, ID3D10Device**);
using D3D10CreateDeviceAndSwapChain_t = HRESULT(WINAPI*)(IDXGIAdapter*, D3D10_DRIVER_TYPE, HMODULE, UINT, UINT,
                                                         DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**, ID3D10Device**);
using D3D10CreateDevice1_t = HRESULT(WINAPI*)(IDXGIAdapter*, D3D10_DRIVER_TYPE, HMODULE, UINT, D3D10_FEATURE_LEVEL1, UINT,
                                              ID3D10Device1**);
using D3D10CreateDeviceAndSwapChain1_t = HRESULT(WINAPI*)(IDXGIAdapter*, D3D10_DRIVER_TYPE, HMODULE, UINT,
                                                          D3D10_FEATURE_LEVEL1, UINT, DXGI_SWAP_CHAIN_DESC*,
                                                          IDXGISwapChain**, ID3D10Device1**);
D3D11CreateDevice_t g_d3d11_create = nullptr;
D3D11CreateDeviceAndSwapChain_t g_d3d11_create_sc = nullptr;
D3D10CreateDevice_t g_d3d10_create = nullptr;
D3D10CreateDeviceAndSwapChain_t g_d3d10_create_sc = nullptr;
D3D10CreateDevice1_t g_d3d10_create1 = nullptr;
D3D10CreateDeviceAndSwapChain1_t g_d3d10_create_sc1 = nullptr;

// The original, loading the DLL when a delay-load slot was patched before the game called it (returning E_FAIL there
// made UE games fail with "A D3D11-compatible GPU ... is required").
template <class T>
T real(T& original, const char* dll, const char* function) {
    return hooks::resolve_original(original, function, dll);
}

void begin_create() {
    ensure_native_factory();
    if (t_create_depth == 0) t_inner_other = false;
    ++t_create_depth;
    unhook_swapchain_slots();
}

void end_create(HRESULT hr, const DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** out) {
    rehook_swapchain_slots();
    --t_create_depth;
    if (SUCCEEDED(hr) && desc && out && *out) swapchain_created(nullptr, nullptr, desc->OutputWindow, *out);
}

HRESULT WINAPI hk_d3d11_create(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE s, UINT f, const D3D_FEATURE_LEVEL* l, UINT n,
                               UINT v, ID3D11Device** d, D3D_FEATURE_LEVEL* o, ID3D11DeviceContext** c) {
    ensure_native_factory();
    auto fn = real(g_d3d11_create, "d3d11.dll", "D3D11CreateDevice");
    return fn ? fn(a, t, s, f, l, n, v, d, o, c) : E_FAIL;
}

HRESULT WINAPI hk_d3d11_create_sc(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE s, UINT f, const D3D_FEATURE_LEVEL* l,
                                  UINT n, UINT v, const DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** sc, ID3D11Device** d,
                                  D3D_FEATURE_LEVEL* o, ID3D11DeviceContext** c) {
    auto fn = real(g_d3d11_create_sc, "d3d11.dll", "D3D11CreateDeviceAndSwapChain");
    begin_create();
    const HRESULT hr = fn ? fn(a, t, s, f, l, n, v, desc, sc, d, o, c) : E_FAIL;
    end_create(hr, desc, sc);
    return hr;
}

HRESULT WINAPI hk_d3d10_create(IDXGIAdapter* a, D3D10_DRIVER_TYPE t, HMODULE s, UINT f, UINT v, ID3D10Device** d) {
    ensure_native_factory();
    auto fn = real(g_d3d10_create, "d3d10.dll", "D3D10CreateDevice");
    return fn ? fn(a, t, s, f, v, d) : E_FAIL;
}

HRESULT WINAPI hk_d3d10_create_sc(IDXGIAdapter* a, D3D10_DRIVER_TYPE t, HMODULE s, UINT f, UINT v,
                                  DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** sc, ID3D10Device** d) {
    auto fn = real(g_d3d10_create_sc, "d3d10.dll", "D3D10CreateDeviceAndSwapChain");
    begin_create();
    const HRESULT hr = fn ? fn(a, t, s, f, v, desc, sc, d) : E_FAIL;
    end_create(hr, desc, sc);
    return hr;
}

HRESULT WINAPI hk_d3d10_create1(IDXGIAdapter* a, D3D10_DRIVER_TYPE t, HMODULE s, UINT f, D3D10_FEATURE_LEVEL1 l, UINT v,
                                ID3D10Device1** d) {
    ensure_native_factory();
    auto fn = real(g_d3d10_create1, "d3d10_1.dll", "D3D10CreateDevice1");
    return fn ? fn(a, t, s, f, l, v, d) : E_FAIL;
}

HRESULT WINAPI hk_d3d10_create_sc1(IDXGIAdapter* a, D3D10_DRIVER_TYPE t, HMODULE s, UINT f, D3D10_FEATURE_LEVEL1 l,
                                   UINT v, DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** sc, ID3D10Device1** d) {
    auto fn = real(g_d3d10_create_sc1, "d3d10_1.dll", "D3D10CreateDeviceAndSwapChain1");
    begin_create();
    const HRESULT hr = fn ? fn(a, t, s, f, l, v, desc, sc, d) : E_FAIL;
    end_create(hr, desc, sc);
    return hr;
}

// ---------------------------------------------------------------- window messages

// While the panel has the mouse, the game's GetCursorPos keeps returning the position from when it took it: Unreal's
// menus (Slate) poll the cursor every frame instead of waiting for WM_MOUSEMOVE, so its pointer moved behind the panel.
// Only the game modules' imports are patched; the panel reads the real position.
using GetCursorPos_t = BOOL(WINAPI*)(LPPOINT);
GetCursorPos_t g_get_cursor_pos = nullptr;
std::atomic<bool> g_mouse_captured{false};

BOOL WINAPI hk_get_cursor_pos(LPPOINT point) {
    static std::atomic<bool> frozen{false};
    static POINT held{};
    GetCursorPos_t real = g_get_cursor_pos ? g_get_cursor_pos : &GetCursorPos;
    if (!g_mouse_captured.load(std::memory_order_relaxed)) {
        frozen = false;
        return real(point);
    }
    if (!frozen.exchange(true) && !real(&held)) frozen = false;
    if (point) *point = held;
    return TRUE;
}

// Games that turn the camera with the mouse keep the cursor in the middle of the window (SetCursorPos every frame) and
// clipped to it (Zombie Army 4): while the panel has the mouse, the game's SetCursorPos moves nothing and its ClipCursor
// is only remembered (the cursor is unclipped), and the last clip it asked for is put back when the panel lets go.
// Inline hooks on user32's exports, installed the first time the panel takes the mouse: import hooks miss callers that
// hook the imports themselves (ZA4's Epic overlay, EOSOVH, writes its own over ours), and nothing is added at load.
using SetCursorPos_t = BOOL(WINAPI*)(int, int);
using ClipCursor_t = BOOL(WINAPI*)(const RECT*);
SetCursorPos_t g_set_cursor_pos = nullptr;
ClipCursor_t g_clip_cursor = nullptr;
std::mutex g_clip_mutex;
bool g_game_clips = false;  // the game's last ClipCursor had a rectangle (g_game_clip)
RECT g_game_clip{};
std::atomic<int> g_blocked_moves{0}, g_blocked_clips{0};

BOOL WINAPI hk_set_cursor_pos(int x, int y) {
    if (g_mouse_captured.load(std::memory_order_relaxed)) {
        g_blocked_moves.fetch_add(1, std::memory_order_relaxed);
        return TRUE;
    }
    return g_set_cursor_pos(x, y);
}

BOOL WINAPI hk_clip_cursor(const RECT* rect) {
    {
        std::lock_guard lock(g_clip_mutex);
        g_game_clips = rect != nullptr;
        if (rect) g_game_clip = *rect;
    }
    if (g_mouse_captured.load(std::memory_order_relaxed)) {
        g_blocked_clips.fetch_add(1, std::memory_order_relaxed);
        return TRUE;
    }
    return g_clip_cursor(rect);
}

// Games that poll the mouse buttons (Horizon Zero Dawn: GetAsyncKeyState/GetKeyState) clicked behind the panel: while it
// has the mouse, the mouse buttons read as up. Inline, with the cursor hooks; the panels take clicks from messages.
using KeyState_t = SHORT(WINAPI*)(int);
KeyState_t g_get_async_key_state = nullptr, g_get_key_state = nullptr;
bool is_mouse_button(int vk) {
    return vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2;
}
std::atomic<int> g_held_async{0}, g_held_state{0}, g_held_raw{0}, g_click_messages{0}, g_held_hook{0};
std::atomic<unsigned> g_wm_input{0}, g_wm_input_kept{0};  // MouseLog: WM_INPUT at the subclassed window, kept by a panel
SHORT WINAPI hk_get_async_key_state(int vk) {
    const SHORT v = g_get_async_key_state(vk);
    if (!g_mouse_captured.load(std::memory_order_relaxed) || !is_mouse_button(vk)) return v;
    if (v & 0x8001) g_held_async.fetch_add(1, std::memory_order_relaxed);
    return 0;
}
SHORT WINAPI hk_get_key_state(int vk) {
    const SHORT v = g_get_key_state(vk);
    if (!g_mouse_captured.load(std::memory_order_relaxed) || !is_mouse_button(vk)) return v;
    if (v & 0x8000) g_held_state.fetch_add(1, std::memory_order_relaxed);
    return SHORT(v & 1);  // toggle bit kept
}

// First capture: hook both exports; the clip already in place counts as the game's.
bool hook_cursor_moves() {
    static const bool ok = [] {
        RECT clip{};
        const RECT screen{GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                          GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                          GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
        if (GetClipCursor(&clip) && !EqualRect(&clip, &screen)) {
            std::lock_guard lock(g_clip_mutex);
            g_game_clips = true;
            g_game_clip = clip;
        }
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        void* set = user32 ? reinterpret_cast<void*>(GetProcAddress(user32, "SetCursorPos")) : nullptr;
        void* clip_fn = user32 ? reinterpret_cast<void*>(GetProcAddress(user32, "ClipCursor")) : nullptr;
        const bool hooked = hooks::hook_function(set, reinterpret_cast<void*>(&hk_set_cursor_pos),
                                                 reinterpret_cast<void**>(&g_set_cursor_pos)) &&
                            hooks::hook_function(clip_fn, reinterpret_cast<void*>(&hk_clip_cursor),
                                                 reinterpret_cast<void**>(&g_clip_cursor));
        void* async_fn = user32 ? reinterpret_cast<void*>(GetProcAddress(user32, "GetAsyncKeyState")) : nullptr;
        void* state_fn = user32 ? reinterpret_cast<void*>(GetProcAddress(user32, "GetKeyState")) : nullptr;
        const bool keys = hooks::hook_function(async_fn, reinterpret_cast<void*>(&hk_get_async_key_state),
                                               reinterpret_cast<void**>(&g_get_async_key_state)) &&
                          hooks::hook_function(state_fn, reinterpret_cast<void*>(&hk_get_key_state),
                                               reinterpret_cast<void**>(&g_get_key_state));
        log("panel: GetAsyncKeyState/GetKeyState %s: mouse buttons read as up while the panel has the mouse",
            keys ? "hooked" : "hook failed");
        log(hooked ? "panel: SetCursorPos/ClipCursor hooked: the game can't recentre or clip the cursor while the panel has the mouse"
                   : "panel: SetCursorPos/ClipCursor hook failed: the game may keep recentring the cursor in the panel");
        return hooked;
    }();
    return ok;
}

// Keys already held when a panel takes the input: the game saw their press, so it must see their release too, or it keeps
// them pressed for good (The Last of Us Part II reads the keyboard from WM_INPUT, which a panel with the mouse consumes
// whole: the release of the key that opened the panel was lost, and the game kept switching to keyboard and mouse).
// One list per route, raw input and key messages: a game may read either. Written as the panel takes the input, cleared
// key by key in the window procedure.
std::atomic<bool> g_held_keys[2][256]{};
void remember_held_keys() {
    for (int vk = VK_XBUTTON2 + 1; vk < 256; ++vk) {
        const bool held = (GetAsyncKeyState(vk) & 0x8000) != 0;
        g_held_keys[0][vk] = held;
        g_held_keys[1][vk] = held;
    }
}
// Whether this message releases one of those keys. Before the panels see it: they may free a WM_INPUT's data.
bool releases_held_key(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYUP || msg == WM_SYSKEYUP) return wp < 256 && g_held_keys[1][wp].exchange(false);
    if (msg != WM_INPUT || !g_mouse_captured.load(std::memory_order_relaxed)) return false;
    RAWINPUT raw{};
    UINT size = sizeof raw;
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == UINT(-1) ||
        raw.header.dwType != RIM_TYPEKEYBOARD || !(raw.data.keyboard.Flags & RI_KEY_BREAK))
        return false;
    return raw.data.keyboard.VKey < 256 && g_held_keys[0][raw.data.keyboard.VKey].exchange(false);
}

// The panel took the mouse (unclip it) or let it go (the game's clip again).
void mouse_capture_changed(bool captured) {
    if (!hook_cursor_moves()) return;
    std::lock_guard lock(g_clip_mutex);
    if (captured) {
        g_clip_cursor(nullptr);
        return;
    }
    if (g_game_clips) g_clip_cursor(&g_game_clip);
    // Which route the game's clicks took while the panel had the mouse (each held back there).
    const int async = g_held_async.exchange(0), state = g_held_state.exchange(0), raw = g_held_raw.exchange(0),
              msgs = g_click_messages.exchange(0), hook = g_held_hook.exchange(0);
    log("panel: while it had the mouse, mouse buttons held back: %d GetAsyncKeyState, %d GetKeyState, %d Raw Input "
        "packets, %d window messages, %d mouse hook events", async, state, raw, msgs, hook);
    const int moves = g_blocked_moves.exchange(0), clips = g_blocked_clips.exchange(0);
    if (moves || clips) log("panel: while it had the mouse, the game's %d cursor moves and %d clips were held back", moves, clips);
}

// Games that read the mouse through Raw Input with RIDEV_NOLEGACY in gameplay (DOOM: The Dark Ages: flags 0x230, with
// RIDEV_CAPTUREMOUSE; its menus remove that registration): Windows then neither moves the cursor nor sends mouse
// messages, so the panel's cursor stood still and took no click (keyboard and pad worked). While the panel has the
// mouse, the game's mouse registration is made again without both flags (same target window; the game's Raw Input mouse
// packets are still emptied, raw_input_read), and the game's own is put back when the panel lets go, unless the game
// registered the mouse otherwise in between. Checked every frame the panel has the mouse, as the game may register
// it again then. Game thread (capture()); the registration is per process.
constexpr DWORD kNoLegacyFlags = RIDEV_NOLEGACY | RIDEV_CAPTUREMOUSE;
bool g_game_mouse_saved = false;
RAWINPUTDEVICE g_game_mouse{};  // the game's registration replaced while the panel has the mouse

bool registered_mouse(RAWINPUTDEVICE& out) {
    UINT count = 0;
    if (GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE)) == UINT(-1) || !count) return false;
    std::vector<RAWINPUTDEVICE> list(count);
    const UINT got = GetRegisteredRawInputDevices(list.data(), &count, sizeof(RAWINPUTDEVICE));
    if (got == UINT(-1)) return false;
    for (UINT i = 0; i < got; ++i) {
        if (list[i].usUsagePage == 1 && list[i].usUsage == 2) {
            out = list[i];
            return true;
        }
    }
    return false;
}

void legacy_mouse(bool captured) {
    RAWINPUTDEVICE now{};
    const bool registered = registered_mouse(now);
    if (captured) {
        if (!registered || (now.dwFlags & RIDEV_NOLEGACY) != RIDEV_NOLEGACY) return;
        RAWINPUTDEVICE legacy = now;
        legacy.dwFlags &= ~kNoLegacyFlags;
        if (!RegisterRawInputDevices(&legacy, 1, sizeof(legacy))) {
            static bool logged = false;
            if (!logged) {
                logged = true;
                log("panel: the game's Raw Input mouse (flags 0x%lX) couldn't be registered with legacy messages (error "
                    "%lu): the cursor may stay still in the panel", now.dwFlags, GetLastError());
            }
            return;
        }
        if (!g_game_mouse_saved)
            log("panel: the game's Raw Input mouse has no legacy messages (flags 0x%lX: the cursor doesn't move): "
                "registered with them while the panel has the mouse", now.dwFlags);
        g_game_mouse = now;
        g_game_mouse_saved = true;
        return;
    }
    if (!g_game_mouse_saved) return;
    g_game_mouse_saved = false;
    const RAWINPUTDEVICE& game = g_game_mouse;
    if (!registered || now.hwndTarget != game.hwndTarget || now.dwFlags != (game.dwFlags & ~kNoLegacyFlags)) {
        log("panel: the game registered its Raw Input mouse again while the panel had it: left as the game set it");
        return;
    }
    if (RegisterRawInputDevices(&game, 1, sizeof(game)))
        log("panel: the game's Raw Input mouse registration (flags 0x%lX) put back", game.dwFlags);
    else
        log("panel: the game's Raw Input mouse registration (flags 0x%lX) couldn't be put back (error %lu)",
            game.dwFlags, GetLastError());
}

bool is_mouse(UINT m) { return (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || m == WM_INPUT; }
bool is_keyboard(UINT m) { return (m >= WM_KEYFIRST && m <= WM_KEYLAST); }

LRESULT CALLBACK hk_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    const bool menu_key = (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) &&
                          g_menu_vk != 0 && wp == g_menu_vk;
    const bool alt_f4 = msg == WM_SYSKEYDOWN && wp == VK_F4;
    const bool game_release = releases_held_key(msg, wp, lp);
    if (game_release && msg == WM_INPUT) return CallWindowProcW(g_wndproc, hwnd, msg, wp, lp);
    // DX12 games have two frontends on this window (GyroLib's overlay and the panel DLL's Gyro4All window), each with
    // its own ImGui context. The panel DLL's claims are consulted first: a message it claims (the mouse over one of
    // its windows or holding one of its items, the keyboard while one of its windows is focused) never reaches
    // GyroLib's overlay, so the two panels don't react to the same click and GyroLib's tooltips don't show beneath
    // the Gyro4All window. A message the panel doesn't claim goes to both; it is kept from the game when either
    // consumes it.
    uint32_t cap = 0;
    if (!menu_key) {
        if (const g4a_api* panel = panel_host::api()) {
            cap |= panel->window_message(hwnd, msg, wp, lp);
            const bool ours = ((cap & G4A_CLAIM_MOUSE) && is_mouse(msg)) ||
                              ((cap & G4A_CLAIM_KEYBOARD) && is_keyboard(msg) && !alt_f4);
            if (!ours) {
                if (gl_overlay* overlay = g_overlay.load())
                    cap |= gl_overlay_win32_message(overlay, hwnd, msg, wp, lp);
            }
        } else if (gl_overlay* overlay = g_overlay.load()) {
            cap |= gl_overlay_win32_message(overlay, hwnd, msg, wp, lp);
        }
    }
    if ((cap & GL_OVERLAY_CAPTURE_MOUSE) && (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN))
        g_click_messages.fetch_add(1, std::memory_order_relaxed);
    if (msg == WM_INPUT) {
        g_wm_input.fetch_add(1, std::memory_order_relaxed);
        if (cap & GL_OVERLAY_CAPTURE_MOUSE) g_wm_input_kept.fetch_add(1, std::memory_order_relaxed);
    }
    if (((cap & GL_OVERLAY_CAPTURE_MOUSE) && is_mouse(msg)) || ((cap & GL_OVERLAY_CAPTURE_KEYBOARD) && is_keyboard(msg) && !alt_f4 && !game_release)) {
        if (msg == WM_INPUT) DefWindowProcW(hwnd, msg, wp, lp);  // a consumed WM_INPUT still needs its cleanup
        return 0;  // consumed by a panel (GyroLib already cleaned up WM_INPUT)
    }
    return CallWindowProcW(g_wndproc, hwnd, msg, wp, lp);
}

// Games that take mouse buttons from a Windows hook (Horizon Zero Dawn imports SetWindowsHookExA): while the panel has
// the mouse, mouse hooks see no button events (the chain still runs). Registered at start, before the game sets its hook.
using SetHook_t = HHOOK(WINAPI*)(int, HOOKPROC, HINSTANCE, DWORD);
SetHook_t g_set_hook_a = nullptr, g_set_hook_w = nullptr;
constexpr int kMaxMouseHooks = 4;
std::atomic<HOOKPROC> g_mouse_procs[2][kMaxMouseHooks]{};  // [low-level][slot]
bool is_button_event(WPARAM wp) {
    return wp == WM_LBUTTONDOWN || wp == WM_LBUTTONUP || wp == WM_RBUTTONDOWN || wp == WM_RBUTTONUP ||
           wp == WM_MBUTTONDOWN || wp == WM_MBUTTONUP || wp == WM_XBUTTONDOWN || wp == WM_XBUTTONUP ||
           wp == WM_LBUTTONDBLCLK || wp == WM_RBUTTONDBLCLK || wp == WM_MBUTTONDBLCLK || wp == WM_XBUTTONDBLCLK;
}
template <int LL, int I>
LRESULT CALLBACK mouse_proc(int code, WPARAM wp, LPARAM lp) {
    if (code >= 0 && g_mouse_captured.load(std::memory_order_relaxed) && is_button_event(wp)) {
        g_held_hook.fetch_add(1, std::memory_order_relaxed);
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    return g_mouse_procs[LL][I].load()(code, wp, lp);
}
template <int LL>
HOOKPROC wrap_mouse_proc(HOOKPROC proc) {
    static constexpr HOOKPROC wrappers[kMaxMouseHooks] = {&mouse_proc<LL, 0>, &mouse_proc<LL, 1>, &mouse_proc<LL, 2>,
                                                          &mouse_proc<LL, 3>};
    for (int i = 0; i < kMaxMouseHooks; ++i) {
        HOOKPROC expected = nullptr;
        if (g_mouse_procs[LL][i].compare_exchange_strong(expected, proc) || expected == proc) return wrappers[i];
    }
    return proc;
}
HHOOK set_hook(SetHook_t real, int id, HOOKPROC proc, HINSTANCE module, DWORD thread, const char* name) {
    if (proc && (id == WH_MOUSE || id == WH_MOUSE_LL)) {
        log("overlay: the game sets a %s Windows hook (%s): no mouse buttons reach it while the panel has the mouse",
            id == WH_MOUSE_LL ? "low-level mouse" : "mouse", name);
        proc = id == WH_MOUSE_LL ? wrap_mouse_proc<1>(proc) : wrap_mouse_proc<0>(proc);
    }
    return real ? real(id, proc, module, thread) : nullptr;
}
HHOOK WINAPI hk_set_hook_a(int id, HOOKPROC proc, HINSTANCE module, DWORD thread) {
    return set_hook(g_set_hook_a ? g_set_hook_a : &SetWindowsHookExA, id, proc, module, thread, "SetWindowsHookExA");
}
HHOOK WINAPI hk_set_hook_w(int id, HOOKPROC proc, HINSTANCE module, DWORD thread) {
    return set_hook(g_set_hook_w ? g_set_hook_w : &SetWindowsHookExW, id, proc, module, thread, "SetWindowsHookExW");
}

// ---------------------------------------------------------------- settings gate

bool panel_enabled_in_ini(const std::wstring& path, std::string& why) {
    std::ifstream in(path);
    if (!in) {
        why = "no gyrolib.ini yet (GyroLib defaults: F10 + Create/Options)";
        return true;
    }
    std::string line, key = "F10", pad = "1";
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("ui.menu_key=", 0) == 0) key = line.substr(12);
        else if (line.rfind("ui.gamepad_menu_shortcut=", 0) == 0) pad = line.substr(25);
    }
    why = "ui.menu_key=" + key + " ui.gamepad_menu_shortcut=" + pad;
    return !key.empty() || (pad != "0" && !pad.empty());
}

bool g_enabled = false;

// Protected exes (inline hook mode): hooking the dxgi.dll factory exports inline crashed Gears of War: E-Day,
// where Streamline, ReShade (as dxgi.dll) and RivaTuner already chain through those same exports. Instead,
// patch the vtable of the real System32 factory: every wrapper ends up calling it with the real queue and
// gets the real swapchain back, whose Present is hooked as usual. Runs on its own thread, which starts once
// the loader lock is released (no LoadLibrary/COM in DllMain) and well before the engine creates its RHI.
// lazy (non-null): hooked for D3D10/D3D11 under a wrapper (ensure_native_factory), not as the DX12 path.
bool g_late = false;  // install's late: Gyro4All was loaded after the game started
void hook_existing_swapchain(const char* why);

DWORD WINAPI hook_system_factory(void* lazy) {
    // A dxgi.dll wrapper next to the exe (ReShade) is loaded first, so it keeps its place: System32's loaded by full
    // path before the game's own dxgi import takes the name "dxgi.dll", the game then gets System32's and the wrapper
    // never loads (Mass Effect LE: no ReShade). The wrapper loads System32's itself.
    if (!GetModuleHandleW(L"dxgi.dll")) {
        wchar_t local[MAX_PATH];
        const DWORD len = GetModuleFileNameW(nullptr, local, MAX_PATH);
        wchar_t* slash = len ? wcsrchr(local, L'\\') : nullptr;
        if (slash && lstrcpynW(slash + 1, L"dxgi.dll", MAX_PATH - int(slash + 1 - local)) &&
            GetFileAttributesW(local) != INVALID_FILE_ATTRIBUTES)
            log("overlay: the game's own dxgi.dll (a wrapper, e.g. ReShade) %s first",
                LoadLibraryW(local) ? "loaded" : "could not be loaded");
    }
    wchar_t path[MAX_PATH];
    const UINT n = GetSystemDirectoryW(path, MAX_PATH);
    lstrcpynW(path + n, L"\\dxgi.dll", MAX_PATH - int(n));
    HMODULE dxgi = LoadLibraryW(path);
    using CreateFactory2_t = HRESULT(WINAPI*)(UINT, REFIID, void**);
    auto create = dxgi ? reinterpret_cast<CreateFactory2_t>(GetProcAddress(dxgi, "CreateDXGIFactory2")) : nullptr;
    IDXGIFactory2* factory = nullptr;
    const HRESULT hr = create ? create(0, IID_PPV_ARGS(&factory)) : E_NOINTERFACE;
    if (FAILED(hr) || !factory) {
        log("overlay: system DXGI factory not created (0x%08lx); panel unavailable", static_cast<unsigned long>(hr));
        return 0;
    }
    hook_factory(factory, lazy == nullptr);
    factory->Release();
    log("overlay: system DXGI factory vtable hooked%s (CreateSwapChain %s, CreateSwapChainForHwnd %s)",
        lazy ? " for D3D10/D3D11 under any wrapper" : "", g_create_swapchain ? "ok" : "failed",
        g_create_swapchain_hwnd ? "ok" : "failed");
    if (!lazy && g_late) hook_existing_swapchain("loaded late");
    return 0;
}

// Loaded late (overlay::install's late): the game's D3D10/D3D11 swapchain may exist already, made before the factory
// hooks. A throwaway D3D11 swapchain on a hidden window, made through the hooked System32 factory, hooks dxgi's shared
// swapchain vtable (on_other_swapchain), which the game's swapchain uses too. The panel's target is then that swapchain,
// gone once released, so the game's first Present moves the panel to the game's own (adopt_presented, after kAdoptIdleMs).
// D3D12 swapchains are captured only when created (on_swapchain): a late load doesn't get the DX12 panel.
void hook_existing_swapchain(const char* why) {
    wchar_t path[MAX_PATH];
    const UINT n = GetSystemDirectoryW(path, MAX_PATH);
    lstrcpynW(path + n, L"\\d3d11.dll", MAX_PATH - int(n));
    HMODULE d3d11 = LoadLibraryW(path);
    auto create = d3d11 ? reinterpret_cast<D3D11CreateDevice_t>(GetProcAddress(d3d11, "D3D11CreateDevice")) : nullptr;
    HWND hwnd = create ? CreateWindowExW(0, L"STATIC", L"Gyro4All", WS_OVERLAPPED, 0, 0, 64, 64, nullptr, nullptr,
                                         GetModuleHandleW(nullptr), nullptr)
                       : nullptr;
    ID3D11Device* device = nullptr;
    IDXGIDevice* dxgi_device = nullptr;
    IDXGIAdapter* adapter = nullptr;
    IDXGIFactory* factory = nullptr;
    IDXGISwapChain* sc = nullptr;
    HRESULT hr = hwnd ? create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                               nullptr, nullptr)
                      : E_HANDLE;
    if (SUCCEEDED(hr)) hr = device->QueryInterface(IID_PPV_ARGS(&dxgi_device));
    if (SUCCEEDED(hr)) hr = dxgi_device->GetAdapter(&adapter);
    if (SUCCEEDED(hr)) hr = adapter->GetParent(IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = 64;
        desc.BufferDesc.Height = 64;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 1;
        desc.OutputWindow = hwnd;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        hr = factory->CreateSwapChain(device, &desc, &sc);  // hooked: swapchain_created
    }
    if (SUCCEEDED(hr) && sc && !panel_host::is_dxgi_target(sc)) on_other_swapchain(sc, hwnd);  // not through the hook
    log("overlay: %s: throwaway D3D11 swapchain %s (0x%08lx)%s", why, SUCCEEDED(hr) ? "made" : "not made",
        static_cast<unsigned long>(hr),
        SUCCEEDED(hr) ? "; dxgi's swapchain Present hooked, the panel moves to the game's swapchain when it presents"
                      : "; no panel and no Present-timed frames for a swapchain the hooks didn't see");
    if (sc) sc->Release();
    if (factory) factory->Release();
    if (adapter) adapter->Release();
    if (dxgi_device) dxgi_device->Release();
    if (device) device->Release();
    if (hwnd) DestroyWindow(hwnd);
    if (d3d11) FreeLibrary(d3d11);  // the game's own reference keeps it loaded
}

// An overlay took the game's D3D1x CreateDeviceAndSwapChain import back before the game called it (The Evil Within: Epic's
// EOSOVH-Win64-Shipping.dll), and the game makes its swapchain there, with no factory import of its own: the hooks never
// see it. Found the same way as after a late load, once. Called every frame until then.
DWORD WINAPI hook_missed_swapchain(void*) {
    hook_existing_swapchain("another module took the game's D3D swapchain import");
    return 0;
}

void find_missed_swapchain() {
    static bool done = false;
    static ULONGLONG next = 0;
    const ULONGLONG now = GetTickCount64();
    if (done || now < next || hooks::inline_mode() || g_import_factory_seen || panel_host::target()) return;
    next = now + 1000;
    if (!hooks::taken(reinterpret_cast<void*>(&hk_d3d11_create_sc)) &&
        !hooks::taken(reinterpret_cast<void*>(&hk_d3d10_create_sc)) &&
        !hooks::taken(reinterpret_cast<void*>(&hk_d3d10_create_sc1)))
        return;
    done = true;
    if (HANDLE thread = CreateThread(nullptr, 0, &hook_missed_swapchain, nullptr, 0, nullptr)) CloseHandle(thread);
}

// Default (import-table) mode only: the game makes a D3D10/D3D11 device or swapchain. Synchronous, on the game's thread,
// before its swapchain exists.
bool g_native_allowed = false;
std::atomic<bool> g_native_requested{false};

void ensure_native_factory() {
    if (!g_native_allowed || g_native_requested.exchange(true)) return;
    g_native_lazy = true;
    hook_system_factory(reinterpret_cast<void*>(1));
}

// NVIDIA Streamline's sl.interposer.dll hands the game proxy DXGI objects (factory and swapchain) whose Present runs
// frame generation and then the real swapchain's. Exes whose protector resolves dxgi itself (RE Requiem: the factory
// import is never called) get no swapchain from the default path, and hooking the real System32 factory puts the panel
// below Streamline (crashes and hangs with DLSS-G and REFramework in RE Requiem). So, in import-table mode, the
// interposer's CreateDXGIFactory* exports and slUpgradeInterface are hooked inline as soon as it loads (loader
// notification), and the first Streamline factory decides: if the game's own factory import was called before, the
// panel stays there (the UE games, unchanged); else it hooks Streamline's proxy factory, the one the game uses.
// OverlayFactory=streamline forces this, OverlayFactory=game turns it off (diagnostic overrides).
CreateFactory_t g_sl_create_factory = nullptr, g_sl_create_factory1 = nullptr;
CreateFactory2_t g_sl_create_factory2 = nullptr;
using SlUpgradeInterface_t = int(__cdecl*)(void**);  // sl::Result (0 = eOk) slUpgradeInterface(void** baseInterface)
SlUpgradeInterface_t g_sl_upgrade = nullptr;
std::atomic<bool> g_sl_hooked{false};
std::atomic<int> g_sl_factories{0};
std::atomic<int> g_sl_mode{0};  // 0 = not decided yet, 1 = the panel uses Streamline's factory, -1 = it doesn't

bool use_streamline(const char* via) {
    int mode = g_sl_mode.load();
    if (mode == 0) {
        const int decided = g_import_factory_seen ? -1 : 1;
        if (g_sl_mode.compare_exchange_strong(mode, decided)) {
            if (decided > 0) {
                g_release_with_game = true;
                log("overlay: the game makes its DXGI factory through Streamline (%s), not its own dxgi import: the panel "
                    "uses Streamline's factory", via);
            } else {
                log("overlay: Streamline's %s after the game's own dxgi factory import: the panel stays on the import", via);
            }
        }
        mode = g_sl_mode.load();
    }
    return mode > 0;
}

void hook_sl_factory(void* factory, const char* via) {
    if (!factory || !use_streamline(via)) return;
    // The first few are logged with the module that owns the vtable: it must be sl.interposer's (a proxy), else
    // the hook would sit on the real factory again.
    if (g_sl_factories.fetch_add(1) < 4)
        log("overlay: Streamline factory from %s (vtable in %s)", via, module_of(*static_cast<void**>(factory)).c_str());
    hook_factory(factory);
}

HRESULT WINAPI hk_sl_create_factory(REFIID riid, void** out) {
    const HRESULT hr = g_sl_create_factory(riid, out);
    if (SUCCEEDED(hr) && out) hook_sl_factory(*out, "CreateDXGIFactory");
    return hr;
}

HRESULT WINAPI hk_sl_create_factory1(REFIID riid, void** out) {
    const HRESULT hr = g_sl_create_factory1(riid, out);
    if (SUCCEEDED(hr) && out) hook_sl_factory(*out, "CreateDXGIFactory1");
    return hr;
}

HRESULT WINAPI hk_sl_create_factory2(UINT flags, REFIID riid, void** out) {
    const HRESULT hr = g_sl_create_factory2(flags, riid, out);
    if (SUCCEEDED(hr) && out) hook_sl_factory(*out, "CreateDXGIFactory2");
    return hr;
}

int __cdecl hk_sl_upgrade(void** base) {
    const int r = g_sl_upgrade(base);
    if (r != 0 || !base || !*base) return r;
    IUnknown* object = static_cast<IUnknown*>(*base);
    IDXGIFactory* factory = nullptr;
    if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&factory)))) {
        hook_sl_factory(factory, "slUpgradeInterface");
        factory->Release();
        return r;
    }
    IDXGISwapChain* swapchain = nullptr;
    if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&swapchain)))) {
        swapchain->Release();
        log("overlay: Streamline upgraded a swapchain, not a factory: panel not attached to it");
    }
    return r;
}

void hook_streamline(HMODULE interposer) {
    if (g_sl_hooked.exchange(true)) return;
    struct Export {
        const char* name;
        void* replacement;
        void** original;
    };
    const Export exports[] = {
        {"CreateDXGIFactory", reinterpret_cast<void*>(&hk_sl_create_factory), reinterpret_cast<void**>(&g_sl_create_factory)},
        {"CreateDXGIFactory1", reinterpret_cast<void*>(&hk_sl_create_factory1), reinterpret_cast<void**>(&g_sl_create_factory1)},
        {"CreateDXGIFactory2", reinterpret_cast<void*>(&hk_sl_create_factory2), reinterpret_cast<void**>(&g_sl_create_factory2)},
        {"slUpgradeInterface", reinterpret_cast<void*>(&hk_sl_upgrade), reinterpret_cast<void**>(&g_sl_upgrade)},
    };
    std::string result;
    for (const Export& e : exports) {
        void* target = reinterpret_cast<void*>(GetProcAddress(interposer, e.name));
        const bool ok = target && hooks::hook_function(target, e.replacement, e.original);
        result += std::string(result.empty() ? "" : ", ") + e.name + (ok ? " ok" : target ? " failed" : " missing");
    }
    g_sl_native = reinterpret_cast<SlGetNativeInterface_t>(GetProcAddress(interposer, "slGetNativeInterface"));
    log("overlay: sl.interposer.dll loaded at %p: %s", static_cast<void*>(interposer), result.c_str());
}

bool watch_streamline() { return hooks::watch_dll(L"sl.interposer.dll", &hook_streamline); }

// D3D10, D3D11 and D3D9 games (gyro4all.dll draws their panel): device creation imports. native: also hook the real
// System32 factories under any wrapper (OverlayFactory=game turns that off).
void install_legacy(bool native) {
    g_native_allowed = native;
    hooks::add("d3d11.dll", "D3D11CreateDevice", reinterpret_cast<void*>(&hk_d3d11_create),
               reinterpret_cast<void**>(&g_d3d11_create));
    hooks::add("d3d11.dll", "D3D11CreateDeviceAndSwapChain", reinterpret_cast<void*>(&hk_d3d11_create_sc),
               reinterpret_cast<void**>(&g_d3d11_create_sc));
    hooks::add("d3d10.dll", "D3D10CreateDevice", reinterpret_cast<void*>(&hk_d3d10_create),
               reinterpret_cast<void**>(&g_d3d10_create));
    hooks::add("d3d10.dll", "D3D10CreateDeviceAndSwapChain", reinterpret_cast<void*>(&hk_d3d10_create_sc),
               reinterpret_cast<void**>(&g_d3d10_create_sc));
    hooks::add("d3d10_1.dll", "D3D10CreateDevice1", reinterpret_cast<void*>(&hk_d3d10_create1),
               reinterpret_cast<void**>(&g_d3d10_create1));
    hooks::add("d3d10_1.dll", "D3D10CreateDeviceAndSwapChain1", reinterpret_cast<void*>(&hk_d3d10_create_sc1),
               reinterpret_cast<void**>(&g_d3d10_create_sc1));
    panel_host::install();
}

// Graphics APIs looked up at run time (LoadLibrary + GetProcAddress) by a game module that also imports the API's DLL
// for other functions, so loads_graphics_api_itself doesn't apply: Crysis's CryRenderD3D10.dll imports d3d10.dll's
// shader helpers but gets D3D10CreateDevice and CreateDXGIFactory with GetProcAddress, and CryRenderD3D9.dll
// Direct3DCreate9; Postal 2's OpenGLDrv.dll gets gdi32's SwapBuffers through Core.dll. The game modules' GetProcAddress hands out the same hooks the import tables get.
using GetProcAddress_t = FARPROC(WINAPI*)(HMODULE, LPCSTR);
GetProcAddress_t g_get_proc = nullptr;
bool g_get_proc_d3d9_only = false;  // the DXGI factory comes from the system vtable hook: only D3D9's lookups are ours

struct RuntimeExport {
    const char* dll;
    const char* function;
    void* hook;
    void** original;
    std::atomic<bool> logged{false};
};
RuntimeExport g_runtime_exports[] = {
    {"dxgi.dll", "CreateDXGIFactory", reinterpret_cast<void*>(&hk_create_factory),
     reinterpret_cast<void**>(&g_create_factory)},
    {"dxgi.dll", "CreateDXGIFactory1", reinterpret_cast<void*>(&hk_create_factory1),
     reinterpret_cast<void**>(&g_create_factory1)},
    {"dxgi.dll", "CreateDXGIFactory2", reinterpret_cast<void*>(&hk_create_factory2),
     reinterpret_cast<void**>(&g_create_factory2)},
    {"d3d11.dll", "D3D11CreateDevice", reinterpret_cast<void*>(&hk_d3d11_create),
     reinterpret_cast<void**>(&g_d3d11_create)},
    {"d3d11.dll", "D3D11CreateDeviceAndSwapChain", reinterpret_cast<void*>(&hk_d3d11_create_sc),
     reinterpret_cast<void**>(&g_d3d11_create_sc)},
    {"d3d10.dll", "D3D10CreateDevice", reinterpret_cast<void*>(&hk_d3d10_create),
     reinterpret_cast<void**>(&g_d3d10_create)},
    {"d3d10.dll", "D3D10CreateDeviceAndSwapChain", reinterpret_cast<void*>(&hk_d3d10_create_sc),
     reinterpret_cast<void**>(&g_d3d10_create_sc)},
    {"d3d10_1.dll", "D3D10CreateDevice1", reinterpret_cast<void*>(&hk_d3d10_create1),
     reinterpret_cast<void**>(&g_d3d10_create1)},
    {"d3d10_1.dll", "D3D10CreateDeviceAndSwapChain1", reinterpret_cast<void*>(&hk_d3d10_create_sc1),
     reinterpret_cast<void**>(&g_d3d10_create_sc1)},
    {"d3d9.dll", "Direct3DCreate9", nullptr, nullptr},
    {"d3d9.dll", "Direct3DCreate9Ex", nullptr, nullptr},
    {"gdi32.dll", "SwapBuffers", nullptr, nullptr},  // OpenGL: panel_gl's swap hooks
    {"opengl32.dll", "wglSwapBuffers", nullptr, nullptr},
};

FARPROC WINAPI hk_get_proc_address(HMODULE module, LPCSTR name) {
    if (!g_get_proc) g_get_proc = &GetProcAddress;  // only a delay-load import was patched so far
    const FARPROC real = g_get_proc(module, name);
    if (!real || !module || IS_INTRESOURCE(name)) return real;
    for (RuntimeExport& e : g_runtime_exports) {
        if (std::strcmp(name, e.function) != 0 || module != GetModuleHandleA(e.dll)) continue;
        if (g_get_proc_d3d9_only && std::strcmp(e.dll, "d3d9.dll") != 0) continue;
        void* hook = e.hook;
        if (hook) {
            if (!*e.original) *e.original = reinterpret_cast<void*>(real);
        } else {
            hook = panel_host::runtime_export(e.function, reinterpret_cast<void*>(real));
        }
        if (!hook) return real;
        if (!e.logged.exchange(true))
            log("overlay: %s!%s looked up at run time by %s: hooked", e.dll, e.function,
                mem::module_offset(reinterpret_cast<uintptr_t>(_ReturnAddress())).c_str());
        return reinterpret_cast<FARPROC>(hook);
    }
    return real;
}

void subclass(HWND hwnd) {
    if (g_subclassed || !hwnd) return;
    g_wndproc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&hk_wndproc)));
    g_subclassed = g_wndproc != nullptr;
    if (g_subclassed) g_subclassed_hwnd = hwnd;
    log("overlay: window messages %s", g_subclassed ? "forwarded" : "NOT forwarded");
}

// The game thread (the windows' thread): give the subclassed window its own procedure back, if it still has ours.
void unsubclass() {
    if (!g_subclassed) return;
    if (IsWindow(g_subclassed_hwnd) &&
        GetWindowLongPtrW(g_subclassed_hwnd, GWLP_WNDPROC) == reinterpret_cast<LONG_PTR>(&hk_wndproc))
        SetWindowLongPtrW(g_subclassed_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_wndproc));
    g_subclassed = false;
    g_subclassed_hwnd = nullptr;
}

// No game module imports a graphics API (regular or delay-load), and no game DLL can load later: the game loads DXGI
// and its D3D DLL itself (LoadLibrary + GetProcAddress, Metro 2033 Redux), so the import-table factory hooks would never
// see its swapchain; the System32 factory's vtable is hooked instead, as with OverlayFactory=system. D3D9, OpenGL and
// Vulkan imports keep the import-table path (panel_host's hooks).
bool loads_graphics_api_itself() {
    if (hooks::modular()) return false;
    static const char* const apis[] = {"dxgi.dll",     "d3d9.dll",     "d3d10.dll",    "d3d10_1.dll",
                                       "d3d11.dll",    "d3d12.dll",    "opengl32.dll", "vulkan-1.dll"};
    for (const hooks::ImportedDll& dll : hooks::imported_dlls())
        for (const char* api : apis)
            if (_stricmp(dll.name.c_str(), api) == 0) return false;
    return true;
}

void hook_get_proc_address(bool after_startup) {
    void* hook = reinterpret_cast<void*>(&hk_get_proc_address);
    void** original = reinterpret_cast<void**>(&g_get_proc);
    if (after_startup) hooks::add_after_startup("kernel32.dll", "GetProcAddress", hook, original);
    else hooks::add("kernel32.dll", "GetProcAddress", hook, original);
}

}  // namespace

void install(const std::wstring& settings_path, bool late, bool get_proc_after_startup) {
    g_late = late;
    hooks::add("user32.dll", "SetWindowsHookExA", reinterpret_cast<void*>(&hk_set_hook_a),
               reinterpret_cast<void**>(&g_set_hook_a));
    hooks::add("user32.dll", "SetWindowsHookExW", reinterpret_cast<void*>(&hk_set_hook_w),
               reinterpret_cast<void**>(&g_set_hook_w));
    std::string why;
    g_enabled = panel_enabled_in_ini(settings_path, why);
    if (!g_enabled) {
        log("overlay: disabled by gyrolib.ini (%s); no graphics hooks installed", why.c_str());
        return;
    }
    QueryPerformanceFrequency(&g_freq);
    if (!hooks::inline_mode())  // inline, the export itself would be hooked: the panel's own reads too
        hooks::add("user32.dll", "GetCursorPos", reinterpret_cast<void*>(&hk_get_cursor_pos),
                   reinterpret_cast<void**>(&g_get_cursor_pos));
    // OverlayFactory= (diagnostic override, normally empty): "streamline" = only Streamline's factory, "game" = never
    // Streamline's, "system" = the real System32 factory (crashed/hung in RE Requiem with Streamline and REFramework).
    const std::string factory = settings::get_string(L"OverlayFactory");
    const bool force_streamline = _stricmp(factory.c_str(), "streamline") == 0;
    const bool system_factory = _stricmp(factory.c_str(), "system") == 0;
    const bool no_streamline = _stricmp(factory.c_str(), "game") == 0;
    if (!factory.empty() && !force_streamline && !system_factory && !no_streamline)
        log("overlay: OverlayFactory=%s not known (streamline, game, system); ignored", factory.c_str());
    if (force_streamline) {
        g_sl_mode = 1;
        g_release_with_game = true;
        const bool ok = watch_streamline();
        log("overlay: enabled (%s); OverlayFactory=streamline: %s", why.c_str(),
            ok ? "hooking Streamline's factory when sl.interposer.dll loads" : "cannot watch DLL loads; panel unavailable");
        return;
    }
    const bool loads_api = factory.empty() && !hooks::inline_mode() && loads_graphics_api_itself();
    if (hooks::inline_mode() || system_factory || loads_api) {
        if (HANDLE thread = CreateThread(nullptr, 0, &hook_system_factory, nullptr, 0, nullptr)) CloseHandle(thread);
        if (hooks::inline_mode()) panel_host::install();  // D3D9 games (RE5): System32 d3d9.dll's vtables
        log("overlay: enabled (%s); %s: hooking the system DXGI factory vtable", why.c_str(),
            system_factory ? "OverlayFactory=system"
            : loads_api    ? "the game imports no graphics API (it loads DXGI itself)"
                           : "protected exe");
        // The D3D DLL such a game loads may be d3d9.dll (Call of Juarez: Gunslinger): its Direct3DCreate9 lookup.
        if (loads_api) {
            g_get_proc_d3d9_only = true;
            hook_get_proc_address(get_proc_after_startup);
        }
        return;
    }
    // Registered for every game module; in modular builds the RHI module loads later and is patched then.
    install_legacy(!no_streamline);
    hooks::add("dxgi.dll", "CreateDXGIFactory", reinterpret_cast<void*>(&hk_create_factory),
               reinterpret_cast<void**>(&g_create_factory));
    hooks::add("dxgi.dll", "CreateDXGIFactory1", reinterpret_cast<void*>(&hk_create_factory1),
               reinterpret_cast<void**>(&g_create_factory1));
    hooks::add("dxgi.dll", "CreateDXGIFactory2", reinterpret_cast<void*>(&hk_create_factory2),
               reinterpret_cast<void**>(&g_create_factory2));
    // A mod loader that takes this import in its own DllMain (Unity Doorstop, BepInEx's loader) looks for the system
    // function's address in it: with our hook already there it found nothing and BepInEx never started (Tainted Grail).
    // Ours then goes in after the loader's, in front of it; the game's run-time lookups come later (Firewatch and Outer
    // Wilds get D3D11CreateDevice that way, and the panel with it).
    hook_get_proc_address(get_proc_after_startup);
    if (get_proc_after_startup)
        log("overlay: a mod loader next to the game takes GetProcAddress at start: our hook on it goes in after start-up");
    if (no_streamline) g_sl_mode = -1;
    else if (!watch_streamline()) log("overlay: cannot watch DLL loads: Streamline's factory not available to the panel");
    log("overlay: enabled (%s); DXGI factory hooks registered%s", why.c_str(),
        no_streamline ? " (OverlayFactory=game: not Streamline's)" : ", and Streamline's when sl.interposer.dll loads");
}

void on_present(PresentFn fn) { g_on_present = fn; }

void attach_bridge(gl_context* ctx) {
    if (g_bridge_tried) return;
    g_bridge_tried = true;
    g_bridge = gl_overlay_create(ctx, GL_OVERLAY_ABI_VERSION);
    if (!g_bridge) log("overlay: no Steam Input mouse row in the panel (GyroLib's bridge: %s)", gl_overlay_error());
    else log("overlay: GyroLib's Steam Input mouse row enabled in the gyro4all.dll panel (its bridge, without a renderer)");
}

bool attach(gl_context* ctx) {
    if (!g_enabled) return false;
    if (panel_host::api()) {  // the panel DLL is in (the static panel came first, or the DX12 window below)
        // A DX12 panel follows the captured swapchain's window: the game can destroy the first one and make another
        // (RDR2), and a panel left on the dead window has a client area of 0x0 and draws nothing.
        HWND dx12_window = nullptr;
        if (g_overlay.load()) {
            std::lock_guard lock(g_mutex);
            dx12_window = g_hwnd;
        }
        if (HWND moved = panel_host::follow_window(dx12_window)) {
            unsubclass();
            subclass(moved);
        }
        attach_bridge(ctx);
        return true;
    }
    HWND hwnd = nullptr;
    {
        std::lock_guard lock(g_mutex);
        hwnd = g_swapchain ? g_hwnd : nullptr;
    }
    if (hwnd) {  // a DX12 game: GyroLib's DX12 overlay draws its panel, gyro4all.dll the Gyro4All window
        if (!g_overlay.load()) {
            gl_overlay* overlay = gl_overlay_create(ctx, GL_OVERLAY_ABI_VERSION);
            if (!overlay) {
                log("overlay: gl_overlay_create failed: %s", gl_overlay_error());
                g_enabled = false;
                return false;
            }
            g_overlay = overlay;
            log("overlay: settings panel attached");
        }
        // One frontend per context used to keep the panel DLL from a not-yet-presented D3D11 swapchain (see below);
        // with a captured DX12 swapchain the game's API is decided.
        // GyroLib's panel needs the window's messages even when gyro4all.dll can't attach (subclass is idempotent).
        subclass(hwnd);
        if (panel_host::attach_dx12(ctx, hwnd)) attach_bridge(ctx);
        return true;
    }
    if (!g_overlay.load()) {  // no DX12 swapchain: a D3D10/D3D11/D3D9 game's panel, once it has a target
        find_missed_swapchain();
        // A D3D10/D3D11 swapchain the game doesn't present to (Alan Wake 2 makes a D3D11 one ~2 s before its D3D12 one,
        // MODLOG 2026-10-30) gets no panel yet: one frontend per context, so it would keep it from the DX12 swapchain.
        if (panel_host::target() && (!panel_host::target_has_presented() || panel_host::target_idle_ms() >= kAdoptIdleMs))
            return false;
        if (!panel_host::attach(ctx)) return false;
        subclass(panel_host::window());
        attach_bridge(ctx);
        return true;
    }
    return false;
}

void process() {
    g_wake_pending = false;
    if (gl_overlay* overlay = g_overlay.load()) gl_overlay_process(overlay);
    else if (g_bridge) gl_overlay_process(g_bridge);
}

bool available() {
    if (g_overlay.load()) return !g_renderer_failed;
    const g4a_api* panel = panel_host::api();
    return panel && panel->ready();
}

void draw(SDL_Gamepad* pad) { panel_host::frame(pad); }

void poll_menu_key(gl_context* ctx, bool focused) {
    gl_overlay* overlay = g_overlay.load();
    const g4a_api* panel = overlay ? nullptr : panel_host::api();
    const uint32_t key = ctx ? gl_get_menu_key(ctx) : 0;  // F1..F24 as 1..24, 0 = disabled
    g_menu_vk = (key >= 1 && key <= 24) ? UINT(VK_F1 + key - 1) : 0;
    if ((overlay || panel) && ctx && (gl_panel_open(ctx) != 0) != g_last_panel_open) {
        g_last_panel_open = gl_panel_open(ctx) != 0;
        log("overlay: panel state %s", g_last_panel_open ? "open" : "closed");
    }
    if ((!overlay && !panel) || !g_menu_vk) return;
    const bool down = focused && (GetAsyncKeyState(int(g_menu_vk.load())) & 0x8000) != 0;
    // The Gyro4All window expanded alone (GyroLib's panel closed for it): the key closes it, and its release is not
    // passed on either, so GyroLib's panel doesn't open.
    static bool closing = false;
    if (down && !g_menu_key_down && panel_host::settings_expanded() && !gl_panel_open(ctx)) {
        panel_host::close_settings();
        log("overlay: F%u pressed: Gyro4All settings closed", key);
        closing = true;
    }
    if (closing) {
        if (!down) closing = false;
        g_menu_key_down = down;
        return;
    }
    if (panel) {  // GyroLib's static panel toggles itself on the configured key's first press
        if (down != g_menu_key_down) {
            panel->function_key(key, down ? 1 : 0, 0);
            if (down)
                log("overlay: F%u pressed (gyro4all.dll panel, renderer %s)", key, panel->ready() ? "ready" : "not ready");
        }
        g_menu_key_down = down;
        return;
    }
    // The mouse hooks (inline) can block this thread longer than the 250 ms after which GyroLib closes the panel (GTA V
    // Enhanced: 286 ms), so the first press installs them, and the panel opens on the next frame, after a fresh gl_update.
    static bool hooks_ready = false, open_next = false;
    if (down && !g_menu_key_down && !hooks_ready && !gl_panel_open(ctx)) {
        hooks_ready = open_next = true;
        hook_cursor_moves();
        steammouse::prepare_panel_mouse();
        g_menu_key_down = down;
        return;
    }
    if (std::exchange(open_next, false) || (down && !g_menu_key_down)) {
        const uint32_t open = gl_panel_open(ctx) ? 0 : 1;
        const int32_t r = g_renderer_failed ? GL_UNAVAILABLE : gl_overlay_set_open(overlay, open);
        log("overlay: F%u pressed: request %s (%d)%s%s", gl_get_menu_key(ctx), open ? "open" : "close", r,
            g_renderer_failed ? ", renderer failed" : "", g_renderer_ready ? "" : ", renderer not ready");
    }
    g_menu_key_down = down;
}

void sync_settings_window(gl_context* ctx) {
    if (!ctx || !panel_host::api()) return;
    gl_overlay* overlay = g_overlay.load();
    // Both panels drove ImGui from the controller at once (DX12 games: GyroLib's own context reads it through SDL, and
    // its API has no way to stop that), so the d-pad moved through the settings of both.
    const auto set_gyrolib_open = [&](bool open) {
        if (overlay) {
            if (!g_renderer_failed) gl_overlay_set_open(overlay, open ? 1 : 0);
        } else {
            gl_set_panel_open(ctx, open ? 1 : 0);
        }
    };
    static bool was_open = false;
    const bool open = gl_panel_open(ctx) != 0;
    if (open && !was_open && panel_host::settings_expanded()) {
        log("overlay: GyroLib's panel opened: Gyro4All settings folded");
        panel_host::expand_toggle();
    }
    was_open = open;
    switch (panel_host::settings_event()) {
        case G4A_SETTINGS_EXPANDED:
            log("overlay: Gyro4All settings expanded: GyroLib's panel closed");
            set_gyrolib_open(false);
            break;
        case G4A_SETTINGS_FOLDED:
            log("overlay: Gyro4All settings folded: GyroLib's panel reopened");
            set_gyrolib_open(true);
            break;
        case G4A_SETTINGS_CLOSED:
            log("overlay: Gyro4All settings closed");
            set_gyrolib_open(false);
            break;
        default: break;
    }
}

bool settings_open() { return panel_host::settings_expanded(); }

void take_wm_input(unsigned& seen, unsigned& kept) {
    seen = g_wm_input.exchange(0, std::memory_order_relaxed);
    kept = g_wm_input_kept.exchange(0, std::memory_order_relaxed);
}

void filter_raw_input(void* raw_input) {
    auto* raw = static_cast<RAWINPUT*>(raw_input);
    if (!raw || raw->header.dwType != RIM_TYPEMOUSE || !g_mouse_captured.load(std::memory_order_relaxed)) return;
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true)) log("overlay: the game reads Raw Input mouse data itself: emptied while the panel has the mouse");
    if (raw->data.mouse.usButtonFlags & 0x3FF) g_held_raw.fetch_add(1, std::memory_order_relaxed);  // button downs/ups
    raw->data.mouse.lLastX = raw->data.mouse.lLastY = 0;
    raw->data.mouse.usButtonFlags = 0;
    raw->data.mouse.usButtonData = 0;
    raw->data.mouse.ulRawButtons = 0;
    // MOUSE_MOVE_ABSOLUTE blocks (remote desktop, tablets) would jump to (0,0): relative zero moves nothing.
    raw->data.mouse.usFlags = MOUSE_MOVE_RELATIVE;
}

// GyroLib's overlay navigates with the controller it acquired from SDL; a controller read only through the game's old
// Steam Input (Horizon Zero Dawn's reader) doesn't navigate it. Its d-pad, cross and circle are given to the overlay as
// the arrow keys, Enter and Escape while the overlay captures the controller, with key repeat while held.
void steam_pad_navigation(uint32_t sdl_buttons, uint64_t now_ns) {
    gl_overlay* overlay = g_overlay.load();
    const HWND hwnd = g_subclassed_hwnd ? g_subclassed_hwnd : g_hwnd;
    const bool open = overlay && hwnd && (gl_overlay_capture(overlay) & GL_OVERLAY_CAPTURE_GAMEPAD);
    static const struct {
        int button;
        UINT vk;
    } kKeys[] = {{11, VK_UP}, {12, VK_DOWN}, {13, VK_LEFT}, {14, VK_RIGHT}, {0, VK_RETURN}, {1, VK_ESCAPE}};
    static uint32_t held = 0;
    static uint64_t repeat_at[std::size(kKeys)] = {};
    static bool logged = false;
    auto send = [&](UINT vk, bool down, bool repeat) {
        const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        LPARAM lp = 1 | LPARAM(scan) << 16;
        if (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT) lp |= LPARAM(1) << 24;  // extended
        if (repeat) lp |= LPARAM(1) << 30;
        if (!down) lp |= LPARAM(3) << 30;
        gl_overlay_win32_message(overlay, hwnd, down ? WM_KEYDOWN : WM_KEYUP, vk, lp);
    };
    for (size_t i = 0; i < std::size(kKeys); ++i) {
        const uint32_t bit = 1u << kKeys[i].button;
        const bool now = open && (sdl_buttons & bit);
        const bool was = (held & bit) != 0;
        if (now && !was) {
            if (!logged) {
                logged = true;
                log("overlay: the Steam Input controller navigates GyroLib's panel as arrow keys, Enter and Escape");
            }
            send(kKeys[i].vk, true, false);
            repeat_at[i] = now_ns + 400000000ull;
        } else if (now && now_ns >= repeat_at[i]) {
            send(kKeys[i].vk, true, true);
            repeat_at[i] = now_ns + 80000000ull;
        } else if (!now && was && overlay && hwnd) {
            send(kKeys[i].vk, false, false);
        }
        held = now ? held | bit : held & ~bit;
    }
}

unsigned capture() {
    unsigned cap = 0;
    if (gl_overlay* overlay = g_overlay.load()) cap |= gl_overlay_capture(overlay);
    if (const g4a_api* panel = panel_host::api()) cap |= panel->capture();
    const bool captured = (cap & GL_OVERLAY_CAPTURE_MOUSE) != 0;
    if (captured && !g_mouse_captured.load(std::memory_order_relaxed)) remember_held_keys();  // before releases are looked up
    const bool was = g_mouse_captured.exchange(captured);
    if (was != captured) mouse_capture_changed(captured);
    if (captured || was) legacy_mouse(captured);
    return cap;
}

}  // namespace gyro4all::overlay
