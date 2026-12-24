// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "steammouse.hpp"

#include "dinputpad.hpp"
#include "hooks.hpp"
#include "host.hpp"
#include "log.hpp"
#include "overlay.hpp"
#include "settings.hpp"

#include <windows.h>

#include <SDL3/SDL.h>
#include <gyrolib/gyrolib.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <iterator>
#include <string>
#include <utility>

namespace gyro4all::steammouse {

namespace {

// Read by the hook thread, never locked: the game thread renews the lease every frame, so a stalled game (or a lost
// focus the frame hasn't seen yet) stops the blocking within kLeaseMs.
constexpr ULONGLONG kLeaseMs = 150;
std::atomic<ULONGLONG> g_block_until{0};
std::atomic<unsigned> g_blocked{0};
const DWORD g_pid = GetCurrentProcessId();

// Under Wine/Proton Steam Input's mouse is a Linux device: Wine gets it from X11 like any other pointer and hands it to
// the game as hardware motion (no LLMHF_INJECTED) from its single mouse device (Raw Input VID_845E&PID_0001), where a
// physical mouse arrives too (MODLOG 2026-12-11). Nothing tells them apart there, so while Block or Convert acts every
// relative mouse motion counts as Steam's. Only inside Wine: Linux programs outside it never see these hooks.
const bool g_wine = host::under_wine();

// MouseLog=1 in Gyro4All.ini (diagnostics, read when the game starts): where the mouse motion and buttons the game gets
// come from, every 10 s while any came. The low-level hook sees each event before Windows applies it (injected or
// hardware, and the injector's dwExtraInfo); the Raw Input reads (every caller, before Block or Convert empties them)
// show each packet's device (0: no device, injected) and whether the game window's WM_INPUT reached a panel. Counts only:
// nothing is blocked because of it.
std::atomic<bool> g_diag{false};
std::atomic<unsigned> g_ll_moves[2]{}, g_ll_presses[2]{};  // [injected]
std::atomic<ULONG_PTR> g_ll_extra{0};                      // the last injected motion's dwExtraInfo
std::atomic<unsigned> g_buffer_packets{0};                 // mouse packets read through GetRawInputBuffer

struct RawDevice {
    HANDLE device = nullptr;
    unsigned motion = 0, presses = 0, absolute = 0;
    long long dx = 0, dy = 0;
};
constexpr int kRawDevices = 8;
std::mutex g_raw_mutex;
RawDevice g_raw[kRawDevices];
unsigned g_raw_other = 0;  // packets of devices past kRawDevices

bool foreground_is_game() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == g_pid;
}

void diag_low_level(WPARAM wp, const MSLLHOOKSTRUCT* event) {
    const bool press = wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN || wp == WM_XBUTTONDOWN;
    if ((wp != WM_MOUSEMOVE && !press) || !foreground_is_game()) return;
    const int injected = (event->flags & LLMHF_INJECTED) ? 1 : 0;
    (press ? g_ll_presses : g_ll_moves)[injected].fetch_add(1, std::memory_order_relaxed);
    if (injected && !press) g_ll_extra.store(event->dwExtraInfo, std::memory_order_relaxed);
}

constexpr USHORT kPressFlags = RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN | RI_MOUSE_MIDDLE_BUTTON_DOWN |
                               RI_MOUSE_BUTTON_4_DOWN | RI_MOUSE_BUTTON_5_DOWN;

void diag_raw(const RAWINPUT* raw) {
    if (raw->header.dwType != RIM_TYPEMOUSE) return;
    const RAWMOUSE& m = raw->data.mouse;
    const bool motion = m.lLastX || m.lLastY, press = (m.usButtonFlags & kPressFlags) != 0;
    if (!motion && !press) return;
    std::lock_guard lock(g_raw_mutex);
    for (RawDevice& d : g_raw) {
        if (d.device != raw->header.hDevice && (d.device || d.motion || d.presses)) continue;
        d.device = raw->header.hDevice;
        if (motion) {
            ++d.motion;
            if (m.usFlags & MOUSE_MOVE_ABSOLUTE) ++d.absolute;
            else d.dx += m.lLastX, d.dy += m.lLastY;
        }
        if (press) ++d.presses;
        return;
    }
    ++g_raw_other;
}

// "VID_28DE&PID_1302&MI_01" from a Raw Input device's name (the hardware ID between its first two '#'), else "?".
std::string device_id(HANDLE device) {
    if (!device) return "0 (no device: injected)";
    wchar_t name[512];
    UINT size = UINT(std::size(name));
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, name, &size) == UINT(-1)) return "? (gone)";
    std::wstring w(name);
    const size_t a = w.find(L'#'), b = a == std::wstring::npos ? a : w.find(L'#', a + 1);
    if (b == std::wstring::npos) return "?";
    std::string id;
    for (wchar_t c : w.substr(a + 1, b - a - 1)) id += c < 128 ? char(c) : '?';
    return id;
}

void diag_report() {
    const unsigned moves_hw = g_ll_moves[0].exchange(0), moves_inj = g_ll_moves[1].exchange(0);
    const unsigned presses_hw = g_ll_presses[0].exchange(0), presses_inj = g_ll_presses[1].exchange(0);
    unsigned wm_seen = 0, wm_kept = 0;
    overlay::take_wm_input(wm_seen, wm_kept);
    const unsigned buffered = g_buffer_packets.exchange(0);
    RawDevice raw[kRawDevices];
    unsigned other = 0;
    {
        std::lock_guard lock(g_raw_mutex);
        std::copy(std::begin(g_raw), std::end(g_raw), raw);
        std::fill(std::begin(g_raw), std::end(g_raw), RawDevice{});
        other = std::exchange(g_raw_other, 0);
    }
    std::string devices;
    for (const RawDevice& d : raw) {
        if (!d.motion && !d.presses) continue;
        char line[256];
        std::snprintf(line, sizeof(line), "; device %s: %u motion (%u absolute, sum %lld, %lld), %u presses",
                      device_id(d.device).c_str(), d.motion, d.absolute, d.dx, d.dy, d.presses);
        devices += line;
    }
    if (other) devices += "; " + std::to_string(other) + " more from other devices";
    if (!moves_hw && !moves_inj && !presses_hw && !presses_inj && devices.empty() && !wm_seen) return;
    log("mouse log: last 10 s in front: low-level %u injected moves (last dwExtraInfo 0x%llx), %u hardware moves, "
        "%u injected presses, %u hardware presses | WM_INPUT at the game window %u (%u kept by a panel) | Raw Input "
        "read (%u mouse packets through GetRawInputBuffer)%s",
        moves_inj, (unsigned long long)g_ll_extra.load(), moves_hw, presses_inj, presses_hw, wm_seen, wm_kept, buffered,
        devices.empty() ? ": no mouse packets" : devices.c_str());
}

LRESULT CALLBACK hook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_diag.load(std::memory_order_relaxed))
        diag_low_level(wp, reinterpret_cast<const MSLLHOOKSTRUCT*>(lp));
    if (code == HC_ACTION && wp == WM_MOUSEMOVE &&
        (g_wine || (reinterpret_cast<const MSLLHOOKSTRUCT*>(lp)->flags & LLMHF_INJECTED)) &&
        GetTickCount64() <= g_block_until.load(std::memory_order_relaxed)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid == g_pid) {
            g_blocked.fetch_add(1, std::memory_order_relaxed);
            return 1;  // dropped before Windows applies it
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// The low-level hook keeps Steam's motion from the cursor and legacy mouse messages, but Windows still delivers it as
// Raw Input (GyroLib's docs say so too), and DirectInput 8 reads its mouse through Raw Input (dinput8.dll resolves
// RegisterRawInputDevices and GetRawInputData at run time): DOOM 2016 still turned with it. So every caller's
// GetRawInputData and GetRawInputBuffer (inline hooks: dinput8's own reads included) also get device-less relative
// mouse packets, the injected ones, with no motion while blocking (buttons and wheel kept).
std::atomic<unsigned> g_zeroed{0};

bool blocking_now() {
    if (GetTickCount64() > g_block_until.load(std::memory_order_relaxed)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == g_pid;
}

// Convert: the emptied packets' counts, taken by the game thread each frame (GyroLib's mouse_route.hpp does the same
// with the packets its bridge sees).
std::atomic<bool> g_convert{false};
std::atomic<long long> g_count_x{0}, g_count_y{0};

void zero_injected(RAWINPUT* raw, bool count = true) {
    if (raw->header.dwType != RIM_TYPEMOUSE || (raw->header.hDevice && !g_wine) ||
        (raw->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) ||
        (!raw->data.mouse.lLastX && !raw->data.mouse.lLastY))
        return;
    if (count && g_convert.load(std::memory_order_relaxed)) {
        g_count_x.fetch_add(raw->data.mouse.lLastX, std::memory_order_relaxed);
        g_count_y.fetch_add(raw->data.mouse.lLastY, std::memory_order_relaxed);
    }
    raw->data.mouse.lLastX = raw->data.mouse.lLastY = 0;
    g_zeroed.fetch_add(1, std::memory_order_relaxed);
}

using GetRawInputData_t = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using GetRawInputBuffer_t = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
GetRawInputData_t g_get_data = nullptr;
GetRawInputBuffer_t g_get_buffer = nullptr;

// The same packet may be read more than once (Gyro4All's own PeekMessage hook reads each WM_INPUT before the game
// does): Convert counts each handle once.
std::atomic<HRAWINPUT> g_counted{nullptr};

UINT WINAPI hk_get_data(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header_size) {
    const UINT n = g_get_data(input, command, data, size, header_size);
    if (command == RID_INPUT && data && n != UINT(-1) && n >= sizeof(RAWINPUTHEADER)) overlay::filter_raw_input(data);
    if (g_diag.load(std::memory_order_relaxed) && command == RID_INPUT && data && n != UINT(-1) &&
        n >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) {
        static thread_local HRAWINPUT last = nullptr;  // a packet read twice (Gyro4All's pump, then the game) counts once
        if (std::exchange(last, input) != input) diag_raw(static_cast<const RAWINPUT*>(data));
    }
    if (command == RID_INPUT && data && n != UINT(-1) && n >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE) && blocking_now()) {
        zero_injected(static_cast<RAWINPUT*>(data), g_counted.exchange(input) != input);
    }
    return n;
}

UINT WINAPI hk_get_buffer(PRAWINPUT data, PUINT size, UINT header_size) {
    const UINT n = g_get_buffer(data, size, header_size);
    if (data && n != UINT(-1) && n) {
        const bool blocking = blocking_now();
        PRAWINPUT block = data;
        for (UINT i = 0; i < n; ++i) {  // NEXTRAWINPUTBLOCK: each block starts 8-byte aligned after the previous one
            overlay::filter_raw_input(block);
            if (g_diag.load(std::memory_order_relaxed) && block->header.dwType == RIM_TYPEMOUSE) {
                g_buffer_packets.fetch_add(1, std::memory_order_relaxed);
                diag_raw(block);
            }
            if (blocking) zero_injected(block);
            block = reinterpret_cast<PRAWINPUT>((reinterpret_cast<uintptr_t>(block) + block->header.dwSize + 7) & ~uintptr_t(7));
        }
    }
    return n;
}

// An emptied packet still tells the game a mouse was used: RDR2 switches its glyphs to keyboard and mouse on WM_INPUT
// messages with no motion. GyroLib's bridge consumes the whole message; so does this, when the game takes it from its
// queue (dllmain.cpp's PeekMessage hooks), before the game or a window procedure reads it.
std::atomic<unsigned> g_dropped{0};

bool steam_motion_only(const RAWINPUT& raw) {
    const RAWMOUSE& m = raw.data.mouse;
    return raw.header.dwType == RIM_TYPEMOUSE && (!raw.header.hDevice || g_wine) && !(m.usFlags & MOUSE_MOVE_ABSOLUTE) &&
           !m.usButtonFlags && (m.lLastX || m.lLastY);
}

// win32u's NtUserGetRawInputData/NtUserGetRawInputBuffer, which user32's functions only wrap: every caller still goes
// through them, and they stay free when user32's exports are already hooked inline (protected exes: xinput.cpp and
// nativepad.cpp hook user32's GetRawInputData there, and MinHook hooks a function once; Mass Effect 3 LE). user32's
// exports when win32u lacks them.
void* raw_function(const char* nt_name, const char* name, const char*& from) {
    if (HMODULE win32u = GetModuleHandleW(L"win32u.dll"))
        if (void* f = reinterpret_cast<void*>(GetProcAddress(win32u, nt_name))) {
            from = "win32u";
            return f;
        }
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    from = "user32";
    return user32 ? reinterpret_cast<void*>(GetProcAddress(user32, name)) : nullptr;
}

bool g_raw_hooked = false;
void hook_raw_input() {
    if (g_raw_hooked) return;
    g_raw_hooked = true;
    const char *data_from = "", *buffer_from = "";
    void* data = raw_function("NtUserGetRawInputData", "GetRawInputData", data_from);
    void* buffer = raw_function("NtUserGetRawInputBuffer", "GetRawInputBuffer", buffer_from);
    const bool ok_data = data && hooks::hook_function(data, reinterpret_cast<void*>(&hk_get_data), reinterpret_cast<void**>(&g_get_data));
    const bool ok_buffer =
        buffer && hooks::hook_function(buffer, reinterpret_cast<void*>(&hk_get_buffer), reinterpret_cast<void**>(&g_get_buffer));
    log("steam mouse: Raw Input reads hooked (%s GetRawInputData %s, %s GetRawInputBuffer %s)", data_from,
        ok_data ? "ok" : "failed", buffer_from, ok_buffer ? "ok" : "failed");
}

// Windows calls the most recently installed low-level hook first. DirectInput's exclusive mouse installs its own on every
// Acquire (DOOM 2016 acquires it when gameplay starts), and it took Steam's motion before ours dropped it: ours is
// installed again after each acquisition (and each time blocking starts).
constexpr UINT kReinstall = WM_APP + 1;
DWORD g_hook_thread = 0;

DWORD WINAPI hook_thread(void* param) {
    auto* ready = static_cast<std::atomic<DWORD>*>(param);
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // this thread's message queue
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&hook), &self);
    HHOOK h = SetWindowsHookExW(WH_MOUSE_LL, &hook, self, 0);
    ready->store(h ? 1 : 2 + GetLastError());
    if (!h) return 0;
    // Low-level hooks run in this loop. kReinstall: unhook and hook again, so ours is called first again.
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == kReinstall && !msg.hwnd) {
            UnhookWindowsHookEx(h);
            h = SetWindowsHookExW(WH_MOUSE_LL, &hook, self, 0);
            if (!h) {
                log("steam mouse: low-level mouse hook lost on re-install (%lu)", GetLastError());
                return 0;
            }
            continue;
        }
        DispatchMessageW(&msg);
    }
    return 0;
}

bool g_hooked = false, g_hook_failed = false;
void set_state(const char* state, uint32_t view) {
    static std::string last;
    static uint32_t last_view = 0;
    if (last == state && last_view == view) return;
    last = state;
    last_view = view;
    log("steam mouse: %s (view %u)", state, view);
}

bool start_hook() {
    if (g_hooked || g_hook_failed) return g_hooked;
    static std::atomic<DWORD> ready{0};
    HANDLE thread = CreateThread(nullptr, 0, &hook_thread, &ready, 0, &g_hook_thread);
    if (thread) {
        while (!ready && WaitForSingleObject(thread, 1) == WAIT_TIMEOUT) {}
        CloseHandle(thread);
    }
    g_hooked = ready == 1;
    g_hook_failed = !g_hooked;
    if (g_hooked) hook_raw_input();
    if (g_hook_failed)
        log("steam mouse: low-level mouse hook not installed (%lu); Steam Input's mouse passes through",
            ready > 1 ? ready - 2 : DWORD(GetLastError()));
    return g_hooked;
}

}  // namespace

void filter_message(MSG* msg, unsigned remove) {
    if (!msg || msg->message != WM_INPUT || !blocking_now()) return;
    const auto input = reinterpret_cast<HRAWINPUT>(msg->lParam);
    RAWINPUT raw{};
    UINT size = sizeof(raw);  // a HID report doesn't fit: that read fails and the message is left alone
    if ((g_get_data ? g_get_data : &GetRawInputData)(input, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == UINT(-1) ||
        !steam_motion_only(raw))
        return;
    if (remove & PM_REMOVE) {
        if (g_diag.load(std::memory_order_relaxed)) diag_raw(&raw);
        zero_injected(&raw, g_counted.exchange(input) != input);  // Convert's counts
        if (msg->hwnd) DefWindowProcW(msg->hwnd, WM_INPUT, msg->wParam, msg->lParam);  // the cleanup WM_INPUT needs
        g_dropped.fetch_add(1, std::memory_order_relaxed);
    }
    msg->message = WM_NULL;
    msg->wParam = 0;
    msg->lParam = 0;
}

void prepare_panel_mouse() { hook_raw_input(); }

void frame(const Frame& f, double& pitch, double& yaw) {
    pitch = yaw = 0;
    // The panel's mouse filter on every Raw Input read too (inline): Horizon Zero Dawn's reads miss the import hooks, so
    // its clicks went through the open panel.
    if (f.panel_mouse) hook_raw_input();
    static const bool diag = [] {
        if (settings::get(L"MouseLog", 0) == 0) return false;
        g_diag = true;
        if (!start_hook()) hook_raw_input();
        log("mouse log: on (MouseLog=1): mouse sources logged every 10 s while the game is in front");
        return true;
    }();
    // GyroLib's own row (input.steam_mouse, per view) is the setting: GyroLib shows it while its mouse bridge exists
    // (its DX12 overlay's, or the one overlay.cpp keeps, never fed, next to gyro4all.dll's panel). The view in front, else
    // the last one seen. Applied here with GyroLib's DX12 panel too: its bridge only sees the WM_INPUT that reach the
    // game window, and games that read Raw Input themselves (RDR2, HITMAN 3) or through DirectInput send it none. The
    // packets this empties are empty when GyroLib's bridge reads them too, so it never confirms Steam's mouse and never
    // converts it a second time.
    static uint32_t view = 1;
    if (f.view) view = f.view;
    char id[48];
    std::snprintf(id, sizeof(id), "context.%u.input.steam_mouse", view);
    double value = GL_STEAM_MOUSE_BLOCK;
    if (f.ctx && gl_setting_get(f.ctx, id, &value) != GL_OK) value = GL_STEAM_MOUSE_BLOCK;
    const int mode = int(value);
    const bool steam = f.legacy_steam || f.group_steam || (f.pad && SDL_GetGamepadSteamHandle(f.pad) != 0);
    // Under Wine an open panel lets every mouse through (its own filter keeps it from the game): the physical one is
    // Steam's there too, and the panel needs it.
    const bool wine_panel = g_wine && f.panel_mouse;
    const bool block = mode != GL_STEAM_MOUSE_PASSTHROUGH && f.focused && steam && !wine_panel;
    static bool blocking = false;
    static uint32_t acquires = 0;
    if (block && start_hook()) {
        const uint32_t n = dinputpad::mouse_acquires();
        if (!blocking || n != acquires) PostThreadMessageW(g_hook_thread, kReinstall, 0, 0);
        acquires = n;
        blocking = true;
        g_block_until.store(GetTickCount64() + kLeaseMs, std::memory_order_relaxed);
    } else {
        blocking = false;
        g_block_until.store(0, std::memory_order_relaxed);
    }
    // Convert: GyroLib's 0.05 degrees per count, right-positive yaw, up-positive pitch; only while the camera may turn
    // (menus and pause still block, and drop what was counted).
    g_convert.store(blocking && mode == GL_STEAM_MOUSE_CONVERT, std::memory_order_relaxed);
    const long long x = g_count_x.exchange(0), y = g_count_y.exchange(0);
    if (blocking && mode == GL_STEAM_MOUSE_CONVERT && f.camera) {
        yaw = double(x) * 0.05;
        pitch = -double(y) * 0.05;
    }
    char state[96];
    std::snprintf(state, sizeof(state), "%s",
                  !steam          ? "passes through (the controller isn't under Steam Input)"
                  : g_hook_failed ? "passes through (no low-level mouse hook)"
                  : mode == GL_STEAM_MOUSE_PASSTHROUGH ? "passes through (Pass through)"
                  : wine_panel ? "passes through (Wine: a panel has the mouse)"
                  : !block ? "passes through (no focus, or the Steam overlay is open)"
                  : mode == GL_STEAM_MOUSE_CONVERT
                      ? (g_wine ? "converted (Convert movement; Wine: every relative mouse motion)" : "converted (Convert movement)")
                      : (g_wine ? "blocked (Block; Wine: every relative mouse motion)" : "blocked (Block)"));
    set_state(state, view);
    // How much was dropped, every 10 s while anything was.
    static ULONGLONG next = 0;
    if (const ULONGLONG now = GetTickCount64(); now >= next) {
        next = now + 10000;
        const unsigned n = g_blocked.exchange(0), raw = g_zeroed.exchange(0);
        if (n || raw)
            log("steam mouse: in the last 10 s, %u injected mouse motions blocked, %u injected Raw Input packets emptied", n, raw);
        if (const unsigned dropped = g_dropped.exchange(0))
            log("steam mouse: in the last 10 s, %u injected WM_INPUT messages kept from the game", dropped);
        if (diag) diag_report();
    }
}

}  // namespace gyro4all::steammouse
