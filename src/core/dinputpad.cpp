// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "dinputpad.hpp"

#include "hid_path.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "menu_chord_filter.hpp"
#include "mem.hpp"
#include "thread_value.hpp"
#include "vtable_hook.hpp"
#include "xinput.hpp"

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <intrin.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace gyro4all::dinputpad {
namespace {

using Create_t = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
using CreateDevice_t = HRESULT(STDMETHODCALLTYPE*)(void*, REFGUID, void**, LPUNKNOWN);
using GetCapabilities_t = HRESULT(STDMETHODCALLTYPE*)(void*, LPDIDEVCAPS);
using GetProperty_t = HRESULT(STDMETHODCALLTYPE*)(void*, REFGUID, LPDIPROPHEADER);
using GetDeviceState_t = HRESULT(STDMETHODCALLTYPE*)(void*, DWORD, LPVOID);
using GetDeviceData_t = HRESULT(STDMETHODCALLTYPE*)(void*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
using Acquire_t = HRESULT(STDMETHODCALLTYPE*)(void*);
using SetCooperativeLevel_t = HRESULT(STDMETHODCALLTYPE*)(void*, HWND, DWORD);

// COM vtable slots: IDirectInput8 CreateDevice; IDirectInputDevice8 (A and W alike) GetCapabilities, GetProperty,
// Acquire, Unacquire, GetDeviceState, GetDeviceData, SetCooperativeLevel.
constexpr int kCreateDevice = 3, kGetCapabilities = 3, kGetProperty = 5, kAcquire = 7, kUnacquire = 8,
              kGetDeviceState = 9, kGetDeviceData = 10, kSetCooperativeLevel = 13;

Create_t g_create = nullptr;
VtableHook g_create_device, g_get_property, g_get_state, g_get_data, g_acquire, g_cooperative;
std::atomic<ReadFn> g_on_read{nullptr};
std::atomic<CreateFn> g_on_create{nullptr};

// The game's game-controller devices, each with the state it read last while the controller was at rest.
struct Pad {
    std::atomic<void*> device{nullptr};
    uint32_t id = 0;  // vendor << 16 | product, 0 unknown
    std::atomic<bool> read{false};
    std::mutex mutex;
    DWORD rest_size = 0;
    uint8_t rest[512] = {};
    bool fallback_logged = false;
    bool ranges_read = false;  // the game's Z/Rz ranges, read on the first stick fallback
    LONG z_min = 0, z_max = 65535, rz_min = 0, rz_max = 65535;
    // GyroLib's Start + Back panel shortcut kept from the game's reads (chord_buttons, under mutex).
    MenuChordFilter chord;
    uint32_t data_down = 0;   // GetDeviceData: Start/Back as the events have them (MenuChordFilter bits)
    uint32_t data_shown = 0;  // and as the game was given them
};
constexpr int kMaxPads = 16;
Pad g_pads[kMaxPads];

// The game's DirectInput mice and keyboards: idle while the settings panel captures them (DOOM 2016 reads both this
// way, so the panel's clicks and the mouse's motion also turned and fired in the game behind it). An exclusive one is
// also let go (Unacquire) while captured: Windows neither moves the cursor nor sends mouse messages while a game holds
// the mouse exclusively, so the panel saw no motion (DOOM 2016 on AMD, in game); it is acquired again on the game's
// first read after the panel lets go. Only on the game's own thread, inside its reads and Acquire calls.
struct Desktop {
    std::atomic<void*> device{nullptr};
    bool mouse = false;
    std::atomic<DWORD> level{0};          // the game's SetCooperativeLevel flags (0 = not set yet)
    std::atomic<bool> released{false};    // unacquired by us while captured
};
constexpr int kMaxDesktop = 8;
Desktop g_desktop[kMaxDesktop];
std::atomic<bool> g_capture_mouse{false}, g_capture_keyboard{false};
std::atomic<uint32_t> g_desktop_idled{0};

std::atomic<bool> g_neutral{false};
std::atomic<float> g_stick_x{0}, g_stick_y{0};
std::atomic<bool> g_rest{false};  // GyroLib's selected controller has been at rest for a few frames
int g_rest_frames = 0;
std::atomic<uint32_t> g_idled{0};

void* method(void* object, int slot) { return (*static_cast<void***>(object))[slot]; }

// The module is an overlay injected into the game that reads the controllers for its own menus: Rockstar's Social Club
// (Max Payne 3 reads its pad through XInput while socialclub.dll polls a DirectInput one), Steam's and Discord's.
// Their reads are not the game's: no "the game reads controllers itself", no stick fallback added to them.
bool overlay(const void* address) {
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(address), &m))
        return false;
    for (const wchar_t* name : {L"socialclub.dll", L"gameoverlayrenderer.dll", L"gameoverlayrenderer64.dll",
                                L"DiscordHook.dll", L"DiscordHook64.dll"})
        if (m == GetModuleHandleW(name)) return true;
    return false;
}

// The module is Gyro4All, GyroLib or GyroLib's SDL3.dll.
bool ours(const void* address) {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<LPCWSTR>(address), &m);
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ours), &self);
    return m && (m == self || m == GetModuleHandleW(L"gyrolib.dll") || m == GetModuleHandleW(L"SDL3.dll"));
}

std::atomic<uint32_t> g_mouse_acquires{0};  // see mouse_acquires()
std::atomic<uint32_t> g_mouse_input{0}, g_keyboard_input{0};  // see desktop_input()

// A read of the game's mouse or keyboard that reached it with motion or something held (see desktop_input()).
void note_input(const Desktop& d, uint32_t n = 1) {
    (d.mouse ? g_mouse_input : g_keyboard_input).fetch_add(n, std::memory_order_relaxed);
}

Desktop* find_desktop(void* device) {
    for (Desktop& d : g_desktop)
        if (d.device.load(std::memory_order_acquire) == device) return &d;
    return nullptr;
}

bool captured(const Desktop& d) {
    return (d.mouse ? g_capture_mouse : g_capture_keyboard).load(std::memory_order_relaxed);
}

const char* desktop_name(const Desktop& d) { return d.mouse ? "mouse" : "keyboard"; }

// On the game's read of a mouse or keyboard: true while an exclusive one is let go for the panel (the read returns
// idle without reaching DirectInput). The first read after the panel lets go acquires it again.
bool let_go(void* device, Desktop& d) {
    const bool exclusive = (d.level.load(std::memory_order_relaxed) & DISCL_EXCLUSIVE) != 0;
    if (exclusive && captured(d)) {
        if (!d.released.exchange(true)) {
            const HRESULT hr = reinterpret_cast<Acquire_t>(method(device, kUnacquire))(device);
            log("dinputpad: the game's exclusive DirectInput %s let go while the settings panel captures it (0x%08lX)",
                desktop_name(d), static_cast<unsigned long>(hr));
        }
        return true;
    }
    if (d.released.exchange(false)) {
        auto acquire = reinterpret_cast<Acquire_t>(g_acquire.original_for(device));
        if (!acquire) acquire = reinterpret_cast<Acquire_t>(method(device, kAcquire));
        const HRESULT hr = acquire(device);
        if (d.mouse && hr == DI_OK) g_mouse_acquires.fetch_add(1);
        log("dinputpad: the game's exclusive DirectInput %s acquired again (0x%08lX)", desktop_name(d),
            static_cast<unsigned long>(hr));
    }
    return false;
}

// Buffered events of a captured mouse or keyboard: only releases go through (a button or key held when the panel
// opened is let go in the game too); presses and motion are dropped. Both formats start with dwOfs, dwData.
void keep_releases(const Desktop& d, DWORD object_size, LPDIDEVICEOBJECTDATA data, LPDWORD count) {
    auto* bytes = reinterpret_cast<uint8_t*>(data);
    DWORD kept = 0;
    for (DWORD i = 0; i < *count; ++i) {
        const auto* e = reinterpret_cast<const DIDEVICEOBJECTDATA*>(bytes + size_t(i) * object_size);
        const bool button = !d.mouse || (e->dwOfs >= DIMOFS_BUTTON0 && e->dwOfs <= DIMOFS_BUTTON7);
        if (!button || (e->dwData & 0x80)) continue;
        if (kept != i) std::memmove(bytes + size_t(kept) * object_size, e, object_size);
        ++kept;
    }
    g_desktop_idled.fetch_add(*count - kept, std::memory_order_relaxed);
    *count = kept;
}

Pad* find_pad(void* device) {
    for (Pad& p : g_pads)
        if (p.device.load(std::memory_order_acquire) == device) return &p;
    return nullptr;
}

void note_read(Pad& pad, const char* how) {
    if (pad.read.exchange(true)) return;
    if (ReadFn fn = g_on_read.load()) fn(pad.id, how);
}

// Where the game reads its controllers: each new call site and buffer is logged (up to kReadsLogged), and the last
// GetDeviceState buffer is kept for WriteWatch's "di" address (following the stick into the game's code).
struct Read {
    const void* caller;
    const void* buffer;
};
constexpr int kReadsLogged = 8;
std::mutex g_reads_mutex;
Read g_reads[kReadsLogged];
int g_read_count = 0;
std::atomic<uintptr_t> g_state_buffer{0};
std::atomic<uint32_t> g_state_size{0};

void note_call(const Pad& pad, bool state, const void* caller, const void* buffer, DWORD size) {
    if (state && buffer) {
        g_state_buffer.store(reinterpret_cast<uintptr_t>(buffer), std::memory_order_relaxed);
        g_state_size.store(size, std::memory_order_relaxed);
    }
    std::lock_guard lock(g_reads_mutex);
    for (int i = 0; i < g_read_count; ++i)
        if (g_reads[i].caller == caller && g_reads[i].buffer == buffer) return;
    if (g_read_count == kReadsLogged) return;
    g_reads[g_read_count++] = {caller, buffer};
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    const auto at = reinterpret_cast<uintptr_t>(buffer);
    const char* format = !state                        ? " per event"
                         : size == sizeof(DIJOYSTATE)  ? ", DIJOYSTATE: right stick lZ +0x8, lRz +0x14"
                         : size == sizeof(DIJOYSTATE2) ? ", DIJOYSTATE2: right stick lZ +0x8, lRz +0x14"
                                                       : ", a custom data format";
    log("dinputpad: the game reads controller %04X:%04X with %s (%lu bytes%s) into 0x%llX (%s), called from %s "
        "(thread %lu)%s",
        pad.id >> 16, pad.id & 0xFFFF, state ? "GetDeviceState" : "GetDeviceData", size, format, (unsigned long long)at,
        at >= low && at < high ? "on the caller's stack" : mem::module_offset(at).c_str(),
        mem::module_offset(reinterpret_cast<uintptr_t>(caller)).c_str(), GetCurrentThreadId(),
        g_read_count == kReadsLogged ? "; further call sites not logged" : "");
}

// An overlay's read of a controller: logged once, otherwise left alone (see overlay()).
std::atomic<bool> g_overlay_logged{false};
void note_overlay(const Pad& pad, const void* caller) {
    if (g_overlay_logged.exchange(true)) return;
    log("dinputpad: controller %04X:%04X read by an overlay (%s): not the game's reads, left alone", pad.id >> 16,
        pad.id & 0xFFFF, mem::module_offset(reinterpret_cast<uintptr_t>(caller)).c_str());
}

// Adds the stick fallback's deflection to the right stick (Z right, Rz down), within the ranges the game set.
void add_stick(void* device, Pad& pad, DWORD size, DIJOYSTATE* js, float x, float y) {
    if (!pad.ranges_read) {
        pad.ranges_read = true;
        const auto get = reinterpret_cast<GetProperty_t>(method(device, kGetProperty));
        const struct { DWORD offset; LONG *lo, *hi; } axes[] = {{DIJOFS_Z, &pad.z_min, &pad.z_max},
                                                                 {DIJOFS_RZ, &pad.rz_min, &pad.rz_max}};
        for (const auto& a : axes) {
            DIPROPRANGE range{};
            range.diph.dwSize = sizeof(range);
            range.diph.dwHeaderSize = sizeof(range.diph);
            range.diph.dwObj = a.offset;
            range.diph.dwHow = DIPH_BYOFFSET;
            if (SUCCEEDED(get(device, DIPROP_RANGE, &range.diph))) *a.lo = range.lMin, *a.hi = range.lMax;
        }
        log("dinputpad: stick fallback on the game's right stick (%lu-byte state, Z %ld..%ld, Rz %ld..%ld)", size,
            pad.z_min, pad.z_max, pad.rz_min, pad.rz_max);
    }
    const auto add = [](LONG& v, LONG lo, LONG hi, float d) {
        v = LONG(std::clamp(v + d * (double(hi) - lo) / 2, double(lo), double(hi)));
    };
    add(js->lZ, pad.z_min, pad.z_max, x);
    add(js->lRz, pad.rz_min, pad.rz_max, -y);
}

// GyroLib's Start + Back panel shortcut (menu_chord_filter.hpp), on the game's own reads.
std::atomic<bool> g_chord_enabled{false};

// The DirectInput button numbers of Back and Start: a PlayStation pad's HID order (Create/Share 8, Options 9), an Xbox
// pad's or Steam Input's virtual one's (Back 6, Start 7). False for other controllers: their numbering is unknown.
bool chord_buttons(uint32_t id, int& back, int& start) {
    const uint16_t vendor = uint16_t(id >> 16), product = uint16_t(id);
    if (vendor == 0x054C) return back = 8, start = 9, true;
    if (vendor == 0x045E || (vendor == 0x28DE && product == 0x11FF)) return back = 6, start = 7, true;
    return false;
}

// A standard joystick state's Start and Back, filtered (pad->mutex held).
void filter_chord_state(Pad& pad, DWORD size, void* data) {
    int back = 0, start = 0;
    const bool enabled = g_chord_enabled.load(std::memory_order_relaxed);
    if ((size != sizeof(DIJOYSTATE) && size != sizeof(DIJOYSTATE2)) || !chord_buttons(pad.id, back, start)) return;
    BYTE* buttons = static_cast<DIJOYSTATE*>(data)->rgbButtons;
    const uint32_t down = (buttons[start] & 0x80 ? MenuChordFilter::kStart : 0) | (buttons[back] & 0x80 ? MenuChordFilter::kBack : 0);
    const MenuChordFilter::Result r = pad.chord.update(down, enabled, MenuChordFilter::now_ms());
    const auto set = [&](BYTE& b, uint32_t bit) {
        if (r.hide & bit) b = 0;
        if (r.tap & bit) b = 0x80;
    };
    set(buttons[start], MenuChordFilter::kStart);
    set(buttons[back], MenuChordFilter::kBack);
}

// Buffered events: the real Start/Back events taken out, and the filtered state's changes added after the others, as far
// as the game's buffer has room (pad->mutex held). Standard formats only (button n at DIJOFS_BUTTON(n)).
void filter_chord_data(Pad& pad, DWORD object_size, LPDIDEVICEOBJECTDATA data, DWORD& count, DWORD capacity) {
    int back = 0, start = 0;
    if (!chord_buttons(pad.id, back, start) || object_size < sizeof(DIDEVICEOBJECTDATA_DX3)) return;
    const bool enabled = g_chord_enabled.load(std::memory_order_relaxed);
    const DWORD start_ofs = DIJOFS_BUTTON(start), back_ofs = DIJOFS_BUTTON(back);
    auto* bytes = reinterpret_cast<uint8_t*>(data);
    auto at = [&](DWORD i) { return reinterpret_cast<DIDEVICEOBJECTDATA_DX3*>(bytes + size_t(i) * object_size); };
    DWORD kept = 0, time = 0, sequence = 0;
    for (DWORD i = 0; i < count; ++i) {
        const DIDEVICEOBJECTDATA_DX3 e = *at(i);
        time = e.dwTimeStamp, sequence = e.dwSequence;
        const uint32_t bit = e.dwOfs == start_ofs ? MenuChordFilter::kStart : e.dwOfs == back_ofs ? MenuChordFilter::kBack : 0;
        if (bit && enabled) {
            pad.data_down = (e.dwData & 0x80) ? pad.data_down | bit : pad.data_down & ~bit;
            continue;
        }
        if (kept != i) std::memmove(bytes + size_t(kept) * object_size, bytes + size_t(i) * object_size, object_size);
        ++kept;
    }
    count = kept;
    if (!enabled) {
        pad.chord.update(0, false, 0);
        pad.data_down = pad.data_shown = 0;
        return;
    }
    const MenuChordFilter::Result r = pad.chord.update(pad.data_down, true, MenuChordFilter::now_ms());
    const uint32_t shown = (pad.data_down & ~r.hide) | r.tap;
    for (uint32_t bit : {MenuChordFilter::kBack, MenuChordFilter::kStart}) {
        if ((shown & bit) == (pad.data_shown & bit) || count >= capacity) continue;
        std::memset(bytes + size_t(count) * object_size, 0, object_size);
        DIDEVICEOBJECTDATA_DX3* e = at(count++);
        e->dwOfs = bit == MenuChordFilter::kStart ? start_ofs : back_ofs;
        e->dwData = (shown & bit) ? 0x80 : 0;
        e->dwTimeStamp = time ? time : GetTickCount();
        e->dwSequence = sequence;
        pad.data_shown = (pad.data_shown & ~bit) | (shown & bit);
    }
}

HRESULT STDMETHODCALLTYPE hk_get_state(void* device, DWORD size, LPVOID data) {
    const void* caller = _ReturnAddress();
    auto real = reinterpret_cast<GetDeviceState_t>(g_get_state.original_for(device));
    Desktop* desktop = find_desktop(device);
    if (desktop && let_go(device, *desktop)) {
        if (data) std::memset(data, 0, size);
        g_desktop_idled.fetch_add(1, std::memory_order_relaxed);
        return DI_OK;
    }
    const HRESULT hr = real ? real(device, size, data) : E_FAIL;
    if (const Desktop* d = desktop) {
        // Immediate state: nothing pressed, no motion (both formats are all relative axes and buttons).
        if (SUCCEEDED(hr) && data && captured(*d)) {
            std::memset(data, 0, size);
            g_desktop_idled.fetch_add(1, std::memory_order_relaxed);
        } else if (SUCCEEDED(hr) && data) {
            const auto* bytes = static_cast<const uint8_t*>(data);
            const bool any = d->mouse ? std::any_of(bytes, bytes + size, [](uint8_t b) { return b != 0; })
                                      : std::any_of(bytes, bytes + size, [](uint8_t b) { return (b & 0x80) != 0; });
            if (any) note_input(*d);
        }
        return hr;
    }
    Pad* pad = find_pad(device);
    if (!pad) return hr;
    if (overlay(caller)) {
        note_overlay(*pad, caller);
        return hr;
    }
    note_read(*pad, "GetDeviceState");
    if (FAILED(hr) || !data) return hr;
    note_call(*pad, true, caller, data, size);
    std::lock_guard lock(pad->mutex);
    if (!g_neutral.load(std::memory_order_relaxed)) {
        if (g_rest.load(std::memory_order_relaxed) && size <= sizeof(pad->rest)) {
            std::memcpy(pad->rest, data, size);
            pad->rest_size = size;
        }
        const float x = g_stick_x.load(std::memory_order_relaxed), y = g_stick_y.load(std::memory_order_relaxed);
        if ((x != 0 || y != 0) && (size == sizeof(DIJOYSTATE) || size == sizeof(DIJOYSTATE2)))
            add_stick(device, *pad, size, static_cast<DIJOYSTATE*>(data), x, y);
        filter_chord_state(*pad, size, data);
        return hr;
    }
    ++g_idled;
    if (pad->rest_size == size) {
        std::memcpy(data, pad->rest, size);
        return hr;
    }
    // No rest state yet: the standard joystick formats without buttons and with the hats centred (sticks unchanged).
    if (size == sizeof(DIJOYSTATE) || size == sizeof(DIJOYSTATE2)) {
        auto* js = static_cast<DIJOYSTATE*>(data);
        std::fill(std::begin(js->rgdwPOV), std::end(js->rgdwPOV), DWORD(-1));
        std::memset(js->rgbButtons, 0, sizeof(js->rgbButtons));
        if (size == sizeof(DIJOYSTATE2)) std::memset(static_cast<DIJOYSTATE2*>(data)->rgbButtons, 0, 128);
    }
    if (!pad->fallback_logged) {
        pad->fallback_logged = true;
        log("dinputpad: no rest state of the game's DirectInput controller yet (%lu-byte state): only its buttons cleared",
            size);
    }
    return hr;
}

// Buffered input: none while the panel has the controller (the events are read and dropped).
HRESULT STDMETHODCALLTYPE hk_get_data(void* device, DWORD object_size, LPDIDEVICEOBJECTDATA data, LPDWORD count,
                                      DWORD flags) {
    const void* caller = _ReturnAddress();
    auto real = reinterpret_cast<GetDeviceData_t>(g_get_data.original_for(device));
    Desktop* desktop = find_desktop(device);
    if (desktop && let_go(device, *desktop)) {
        if (count) *count = 0;
        return DI_OK;
    }
    const DWORD capacity = count ? *count : 0;
    const HRESULT hr = real ? real(device, object_size, data, count, flags) : E_FAIL;
    if (const Desktop* d = desktop) {
        if (SUCCEEDED(hr) && data && count && object_size >= 2 * sizeof(DWORD) && captured(*d))
            keep_releases(*d, object_size, data, count);
        else if (SUCCEEDED(hr) && data && count && *count && !(flags & DIGDD_PEEK))
            note_input(*d, *count);
        return hr;
    }
    Pad* pad = find_pad(device);
    if (!pad) return hr;
    if (overlay(caller)) {
        note_overlay(*pad, caller);
        return hr;
    }
    note_read(*pad, "GetDeviceData");
    if (SUCCEEDED(hr) && data) note_call(*pad, false, caller, data, object_size);
    if (SUCCEEDED(hr) && count && !(flags & DIGDD_PEEK) && g_neutral.load(std::memory_order_relaxed)) {
        *count = 0;
        // The releases of Start and Back are dropped with the rest: the filter starts again with both up. data_shown stays:
        // a press the game was given gets its release on the first read after the panel.
        std::lock_guard lock(pad->mutex);
        pad->chord = {};
        pad->data_down = 0;
    } else if (SUCCEEDED(hr) && data && count && !(flags & DIGDD_PEEK)) {
        std::lock_guard lock(pad->mutex);
        filter_chord_data(*pad, object_size, data, *count, capacity);
    }
    return hr;
}

// The game acquiring a mouse or keyboard we let go for the panel: left unacquired, reported done.
HRESULT STDMETHODCALLTYPE hk_acquire(void* device) {
    auto real = reinterpret_cast<Acquire_t>(g_acquire.original_for(device));
    const Desktop* d = find_desktop(device);
    if (d && d->released.load() && captured(*d)) return DI_OK;
    const HRESULT hr = real ? real(device) : E_FAIL;
    if (d && d->mouse && hr == DI_OK) g_mouse_acquires.fetch_add(1);  // S_FALSE: already acquired
    return hr;
}

HRESULT STDMETHODCALLTYPE hk_cooperative(void* device, HWND window, DWORD flags) {
    auto real = reinterpret_cast<SetCooperativeLevel_t>(g_cooperative.original_for(device));
    const HRESULT hr = real ? real(device, window, flags) : E_FAIL;
    if (Desktop* d = find_desktop(device); d && SUCCEEDED(hr) && d->level.exchange(flags) != flags)
        log("dinputpad: the game's DirectInput %s: cooperative level 0x%lX (%s, %s)", desktop_name(*d),
            static_cast<unsigned long>(flags), flags & DISCL_EXCLUSIVE ? "exclusive" : "non-exclusive",
            flags & DISCL_BACKGROUND ? "background" : "foreground");
    return hr;
}

std::atomic<bool> g_refuse{false};  // XInput=2
std::atomic<int> g_refused{0};
std::atomic<bool> g_xinput_paths{false};  // show_paths_as_xinput()

bool translated_vendor(int vendor) { return vendor == 0x054C || vendor == 0x057E; }  // Sony, Nintendo

// The path of a controller Gyro4All shows as XInput (show_paths_as_xinput). By the path alone, not by device: Far Cry 4
// opens a new device each time it lists them.
HRESULT STDMETHODCALLTYPE hk_get_property(void* device, REFGUID property, LPDIPROPHEADER header) {
    const void* caller = _ReturnAddress();
    auto real = reinterpret_cast<GetProperty_t>(g_get_property.original_for(device));
    const HRESULT hr = real ? real(device, property, header) : E_FAIL;
    if (FAILED(hr) || !header || &property != &DIPROP_GUIDANDPATH || header->dwSize < sizeof(DIPROPGUIDANDPATH) ||
        ours(caller) || overlay(caller) || !xinput::translates())
        return hr;
    auto* value = reinterpret_cast<DIPROPGUIDANDPATH*>(header);
    int vendor = 0, product = 0;
    const std::wstring shown =
        hid::as_xinput_path(std::wstring(value->wszPath, wcsnlen(value->wszPath, MAX_PATH)), vendor, product);
    if (shown.empty() || shown.size() >= MAX_PATH || !translated_vendor(vendor)) return hr;
    std::wmemcpy(value->wszPath, shown.c_str(), shown.size() + 1);
    static std::atomic<int> logged{0};
    if (logged++ < 4)
        log("dinputpad: the game asks for controller %04X:%04X's path: shown as an XInput one (\"IG_\")", vendor, product);
    xinput::listed_as_xinput(uint16_t(vendor), uint16_t(product), false);
    return hr;
}

HRESULT STDMETHODCALLTYPE hk_create_device(void* input, REFGUID guid, void** out, LPUNKNOWN outer) {
    const void* caller = _ReturnAddress();
    auto real = reinterpret_cast<CreateDevice_t>(g_create_device.original_for(input));
    const HRESULT hr = real ? real(input, guid, out, outer) : E_FAIL;
    void* device = SUCCEEDED(hr) && out ? *out : nullptr;
    if (!device || ours(caller)) return hr;
    DIDEVCAPS caps{};
    caps.dwSize = sizeof(caps);
    if (FAILED(reinterpret_cast<GetCapabilities_t>(method(device, kGetCapabilities))(device, &caps))) return hr;
    const BYTE type = GET_DIDEVICE_TYPE(caps.dwDevType);
    if (type == DI8DEVTYPE_MOUSE || type == DI8DEVTYPE_KEYBOARD) {
        g_get_state.patch(device, kGetDeviceState, reinterpret_cast<void*>(&hk_get_state));
        g_get_data.patch(device, kGetDeviceData, reinterpret_cast<void*>(&hk_get_data));
        g_acquire.patch(device, kAcquire, reinterpret_cast<void*>(&hk_acquire));
        g_cooperative.patch(device, kSetCooperativeLevel, reinterpret_cast<void*>(&hk_cooperative));
        for (Desktop& d : g_desktop) {
            if (d.device.load() == device) return hr;
            void* expected = nullptr;
            if (d.device.compare_exchange_strong(expected, device)) {
                d.mouse = type == DI8DEVTYPE_MOUSE;
                log("dinputpad: the game opens a DirectInput %s: idle while the settings panel captures it",
                    d.mouse ? "mouse" : "keyboard");
                return hr;
            }
        }
        return hr;
    }
    if (type < DI8DEVTYPE_JOYSTICK || type > DI8DEVTYPE_1STPERSON) return hr;  // other devices
    DIPROPDWORD vidpid{};
    vidpid.diph.dwSize = sizeof(vidpid);
    vidpid.diph.dwHeaderSize = sizeof(vidpid.diph);
    vidpid.diph.dwHow = DIPH_DEVICE;
    const uint32_t id =
        SUCCEEDED(reinterpret_cast<GetProperty_t>(method(device, kGetProperty))(device, DIPROP_VIDPID, &vidpid.diph))
            ? (vidpid.dwData & 0xFFFF) << 16 | vidpid.dwData >> 16
            : 0;
    if (g_xinput_paths) g_get_property.patch(device, kGetProperty, reinterpret_cast<void*>(&hk_get_property));
    if (g_refuse && !g_xinput_paths && translated_vendor(int(id >> 16))) {
        static_cast<IUnknown*>(device)->Release();
        *out = nullptr;
        if (g_refused++ < 4)
            log("dinputpad: XInput=2: the game's DirectInput open of controller %04X:%04X refused (it gets the Xbox "
                "controller)", id >> 16, id & 0xFFFF);
        return DIERR_DEVICENOTREG;
    }
    g_get_state.patch(device, kGetDeviceState, reinterpret_cast<void*>(&hk_get_state));
    g_get_data.patch(device, kGetDeviceData, reinterpret_cast<void*>(&hk_get_data));
    for (Pad& p : g_pads) {
        if (p.device.load() == device) return hr;
        void* expected = nullptr;
        if (p.device.compare_exchange_strong(expected, device)) {
            p.id = id;
            static std::atomic<int> logged{0};
            if (logged++ < 4)
                log("dinputpad: the game opens a DirectInput game controller (%04X:%04X, type 0x%02X, %lu axes, %lu "
                    "buttons): idle while GyroLib's panel has the controller",
                    id >> 16, id & 0xFFFF, unsigned(type), caps.dwAxes, caps.dwButtons);
            return hr;
        }
    }
    return hr;
}

// The inline hook on dinput8.dll's export, for games that find it with GetProcAddress (Horizon Zero Dawn): no import
// slot to patch. Its trampoline; an import hook that lands later calls the hooked export, so a nested call goes straight
// through.
Create_t g_create_inline = nullptr;
ThreadValue<bool> t_in_create;

HRESULT WINAPI hk_create(HINSTANCE instance, DWORD version, REFIID iid, LPVOID* out, LPUNKNOWN outer) {
    if (t_in_create && g_create_inline) return g_create_inline(instance, version, iid, out, outer);
    struct Nest {
        Nest() { t_in_create = true; }
        ~Nest() { t_in_create = false; }
    } nest;
    if (CreateFn fn = g_on_create.load()) fn();
    // Import slots: the original as patched, else (a delay-load not resolved yet) from dinput8.dll itself.
    Create_t real = reinterpret_cast<Create_t>(InterlockedCompareExchangePointer(reinterpret_cast<void**>(&g_create), nullptr, nullptr));
    if (!real)
        if (HMODULE m = LoadLibraryW(L"dinput8.dll"))
            real = reinterpret_cast<Create_t>(GetProcAddress(m, "DirectInput8Create"));
    if (!real) real = g_create_inline;
    const HRESULT hr = real ? real(instance, version, iid, out, outer) : E_FAIL;
    if (SUCCEEDED(hr) && out && *out) g_create_device.patch(*out, kCreateDevice, reinterpret_cast<void*>(&hk_create_device));
    return hr;
}

}  // namespace

void install() {
    // Protected exes: inline on dinput8.dll's export (loaded first; it is a system DLL), else the game modules' imports.
    if (hooks::inline_mode()) LoadLibraryW(L"dinput8.dll");
    const bool ok = hooks::add(hooks::inline_mode() ? "dinput8.dll" : nullptr, "DirectInput8Create",
                               reinterpret_cast<void*>(&hk_create), reinterpret_cast<void**>(&g_create));
    log("dinputpad: DirectInput8Create hook %s", ok ? "installed" : "registered (no game module imports it yet)");
    if (!ok && !hooks::inline_mode())
        hooks::watch_dll(L"dinput8.dll", [](HMODULE m) {
            static std::atomic<bool> done{false};
            if (done.exchange(true)) return;
            void* f = reinterpret_cast<void*>(GetProcAddress(m, "DirectInput8Create"));
            const bool hooked = hooks::hook_function(f, reinterpret_cast<void*>(&hk_create),
                                                     reinterpret_cast<void**>(&g_create_inline));
            log("dinputpad: dinput8.dll's DirectInput8Create %s inline (for games that look it up themselves)",
                hooked ? "hooked" : "could not be hooked");
        });
}

void on_read(ReadFn fn) { g_on_read = fn; }

void on_create(CreateFn fn) { g_on_create = fn; }

void frame(bool neutral, SDL_Gamepad* pad) {
    bool rest = pad != nullptr;
    for (int b = 0; rest && b < SDL_GAMEPAD_BUTTON_COUNT; ++b) rest = !SDL_GetGamepadButton(pad, SDL_GamepadButton(b));
    for (int a = 0; rest && a < SDL_GAMEPAD_AXIS_COUNT; ++a) {
        const int v = SDL_GetGamepadAxis(pad, SDL_GamepadAxis(a));
        const bool trigger = a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        rest = trigger ? v < 2000 : std::abs(v) < 4000;
    }
    // A few frames at rest, so the game's read in between saw the controller at rest too.
    g_rest_frames = rest ? std::min(g_rest_frames + 1, 100) : 0;
    g_rest = g_rest_frames >= 5;
    const bool any = std::any_of(std::begin(g_pads), std::end(g_pads), [](const Pad& p) { return p.device.load() != nullptr; });
    if (g_neutral.exchange(neutral) != neutral && any)
        log("dinputpad: the game's DirectInput controller %s (%u states idled so far)",
            neutral ? "reads idle (GyroLib's panel has the controller)" : "passed through again", g_idled.load());
}

uint32_t mouse_acquires() { return g_mouse_acquires.load(); }

void desktop_input(uint32_t& mouse, uint32_t& keyboard) {
    mouse = g_mouse_input.load(std::memory_order_relaxed);
    keyboard = g_keyboard_input.load(std::memory_order_relaxed);
}

void set_menu_chord(bool enabled) { g_chord_enabled.store(enabled, std::memory_order_relaxed); }

void set_capture(bool mouse, bool keyboard) {
    const bool any = std::any_of(std::begin(g_desktop), std::end(g_desktop),
                                 [](const Desktop& d) { return d.device.load() != nullptr; });
    const bool was_mouse = g_capture_mouse.exchange(mouse), was_keyboard = g_capture_keyboard.exchange(keyboard);
    if (any && (was_mouse != mouse || was_keyboard != keyboard)) {
        std::string levels;  // what the game asked for each device (0 = not set yet)
        for (const Desktop& d : g_desktop)
            if (d.device.load()) {
                char one[48];
                std::snprintf(one, sizeof(one), "%s%s 0x%lX%s", levels.empty() ? "" : ", ", desktop_name(d),
                              static_cast<unsigned long>(d.level.load()), d.released.load() ? " let go" : "");
                levels += one;
            }
        log("dinputpad: the game's DirectInput mouse %s, keyboard %s (%u reads idled so far; cooperative levels: %s)",
            mouse ? "idle" : "passed through", keyboard ? "idle" : "passed through", g_desktop_idled.load(),
            levels.c_str());
    }
}

void refuse_pads(bool refuse) { g_refuse = refuse; }

void show_paths_as_xinput() { g_xinput_paths = true; }

void set_stick(float x, float y) {
    g_stick_x.store(x, std::memory_order_relaxed);
    g_stick_y.store(y, std::memory_order_relaxed);
}

bool last_state(uintptr_t& buffer, uint32_t& size) {
    buffer = g_state_buffer.load(std::memory_order_relaxed);
    size = g_state_size.load(std::memory_order_relaxed);
    return buffer != 0;
}

}  // namespace gyro4all::dinputpad
