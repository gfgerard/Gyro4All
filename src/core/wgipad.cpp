// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "wgipad.hpp"

#include "log.hpp"
#include "menu_chord_filter.hpp"
#include "vtable_hook.hpp"

#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.gaming.input.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <thread>

namespace gyro4all::wgipad {
namespace {

namespace wgi = ABI::Windows::Gaming::Input;
using Collections = ABI::Windows::Foundation::Collections::IVectorView<wgi::Gamepad*>;
using RawCollections = ABI::Windows::Foundation::Collections::IVectorView<wgi::RawGameController*>;

// Vtable slots (IInspectable's 6 first): IGamepad GetCurrentReading 8; IRawGameController get_HardwareVendorId 10,
// GetCurrentReading 13.
constexpr int kGamepadReading = 8, kRawVendor = 10, kRawReading = 13;

using GamepadReading_t = HRESULT(STDMETHODCALLTYPE*)(void*, wgi::GamepadReading*);
using RawReading_t = HRESULT(STDMETHODCALLTYPE*)(void*, UINT32, boolean*, UINT32, wgi::GameControllerSwitchPosition*, UINT32,
                                                 DOUBLE*, UINT64*);
using RawVendor_t = HRESULT(STDMETHODCALLTYPE*)(void*, UINT16*);

VtableHook g_gamepad_hook, g_raw_hook;
std::atomic<bool> g_enabled{false}, g_neutral{false}, g_started{false};

// Calls from Gyro4All's folder (Gyro4All, GyroLib, GyroLib's SDL) pass: GyroLib must see the shortcut.
bool ours(const void* address) {
    static const std::wstring folder = [] {
        wchar_t path[MAX_PATH] = {};
        HMODULE gyrolib = GetModuleHandleW(L"gyrolib.dll");
        if (!gyrolib || !GetModuleFileNameW(gyrolib, path, MAX_PATH)) return std::wstring();
        std::wstring p = path;
        return p.substr(0, p.find_last_of(L'\\') + 1);
    }();
    HMODULE m = nullptr, self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ours), &self);
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(address), &m))
        return false;
    if (m == self) return true;
    wchar_t path[MAX_PATH] = {};
    return !folder.empty() && GetModuleFileNameW(m, path, MAX_PATH) && _wcsnicmp(path, folder.c_str(), folder.size()) == 0;
}

// One filter per controller object the game reads.
struct Pad {
    const void* object = nullptr;
    MenuChordFilter filter;
    DOUBLE rest[16] = {};  // RawGameController: the axes as last read at rest
    UINT32 rest_count = 0;
};
std::mutex g_mutex;
Pad g_pads[16];

// With g_mutex held; null when all are taken.
Pad* pad_of(const void* object) {
    Pad* pad = nullptr;
    for (Pad& p : g_pads)
        if (p.object == object) pad = &p;
    for (Pad& p : g_pads)
        if (!pad && !p.object) pad = &p, p.object = object;
    return pad;
}

MenuChordFilter::Result filter(const void* object, uint32_t down) {
    std::lock_guard lock(g_mutex);
    Pad* pad = pad_of(object);
    if (!pad) return {};
    return pad->filter.update(down, g_enabled.load(std::memory_order_relaxed), MenuChordFilter::now_ms());
}

HRESULT STDMETHODCALLTYPE hk_gamepad_reading(void* self, wgi::GamepadReading* out) {
    const void* caller = _ReturnAddress();
    auto real = reinterpret_cast<GamepadReading_t>(g_gamepad_hook.original_for(self));
    const HRESULT hr = real ? real(self, out) : E_FAIL;
    if (FAILED(hr) || !out || ours(caller)) return hr;
    if (g_neutral.load(std::memory_order_relaxed)) {
        filter(self, 0);
        const UINT64 timestamp = out->Timestamp;
        *out = {};
        out->Timestamp = timestamp;
        return hr;
    }
    auto buttons = static_cast<uint32_t>(out->Buttons);
    const uint32_t down = (buttons & wgi::GamepadButtons_Menu ? MenuChordFilter::kStart : 0) |
                          (buttons & wgi::GamepadButtons_View ? MenuChordFilter::kBack : 0);
    const MenuChordFilter::Result r = filter(self, down);
    const auto bits = [](uint32_t m) {
        return (m & MenuChordFilter::kStart ? uint32_t(wgi::GamepadButtons_Menu) : 0u) |
               (m & MenuChordFilter::kBack ? uint32_t(wgi::GamepadButtons_View) : 0u);
    };
    buttons = (buttons & ~bits(r.hide)) | bits(r.tap);
    out->Buttons = static_cast<wgi::GamepadButtons>(buttons);
    return hr;
}

// A raw reading as the controller at rest: nothing pressed, the hats centred, the axes as last read at rest. Their layout
// isn't known, so until one was read they stay as they are.
void idle_raw(const void* object, UINT32 button_count, boolean* buttons, UINT32 switch_count,
              wgi::GameControllerSwitchPosition* switches, UINT32 axis_count, DOUBLE* axes) {
    if (buttons) std::fill_n(buttons, button_count, boolean(false));
    if (switches) std::fill_n(switches, switch_count, wgi::GameControllerSwitchPosition_Center);
    std::lock_guard lock(g_mutex);
    Pad* pad = pad_of(object);
    if (!pad) return;
    pad->filter = {};
    if (axes && pad->rest_count == axis_count) std::copy_n(pad->rest, axis_count, axes);
}

// Keeps the axes when they are at rest: each near its middle (a stick) or its low end (a trigger), nothing pressed.
void note_rest(const void* object, UINT32 button_count, const boolean* buttons, UINT32 axis_count, const DOUBLE* axes) {
    if (!axes || !axis_count || axis_count > std::size(Pad{}.rest)) return;
    if (buttons && std::any_of(buttons, buttons + button_count, [](boolean b) { return b != 0; })) return;
    if (!std::all_of(axes, axes + axis_count, [](DOUBLE v) { return std::abs(v - 0.5) < 0.06 || v < 0.03; })) return;
    std::lock_guard lock(g_mutex);
    if (Pad* pad = pad_of(object)) std::copy_n(axes, axis_count, pad->rest), pad->rest_count = axis_count;
}

HRESULT STDMETHODCALLTYPE hk_raw_reading(void* self, UINT32 button_count, boolean* buttons, UINT32 switch_count,
                                         wgi::GameControllerSwitchPosition* switches, UINT32 axis_count, DOUBLE* axes,
                                         UINT64* timestamp) {
    const void* caller = _ReturnAddress();
    auto real = reinterpret_cast<RawReading_t>(g_raw_hook.original_for(self));
    const HRESULT hr = real ? real(self, button_count, buttons, switch_count, switches, axis_count, axes, timestamp) : E_FAIL;
    if (FAILED(hr) || ours(caller)) return hr;
    if (g_neutral.load(std::memory_order_relaxed)) {
        idle_raw(self, button_count, buttons, switch_count, switches, axis_count, axes);
        return hr;
    }
    note_rest(self, button_count, buttons, axis_count, axes);
    if (!buttons) return hr;
    // Back and Start in HID button order: a PlayStation pad's Create/Share 8 and Options 9, an Xbox pad's or Steam
    // Input's virtual one's View 6 and Menu 7. Other controllers: unknown, left alone.
    UINT16 vendor = 0;
    auto get_vendor = reinterpret_cast<RawVendor_t>((*static_cast<void***>(self))[kRawVendor]);
    if (FAILED(get_vendor(self, &vendor))) return hr;
    UINT32 back = 0, start = 0;
    if (vendor == 0x054C) back = 8, start = 9;
    else if (vendor == 0x045E || vendor == 0x28DE) back = 6, start = 7;
    else return hr;
    if (start >= button_count) return hr;
    const uint32_t down = (buttons[start] ? MenuChordFilter::kStart : 0) | (buttons[back] ? MenuChordFilter::kBack : 0);
    const MenuChordFilter::Result r = filter(self, down);
    if (r.hide & MenuChordFilter::kStart) buttons[start] = false;
    if (r.hide & MenuChordFilter::kBack) buttons[back] = false;
    if (r.tap & MenuChordFilter::kStart) buttons[start] = true;
    if (r.tap & MenuChordFilter::kBack) buttons[back] = true;
    return hr;
}

using RoInitialize_t = HRESULT(WINAPI*)(RO_INIT_TYPE);
using RoGetActivationFactory_t = HRESULT(WINAPI*)(HSTRING, REFIID, void**);
using CreateStringReference_t = HRESULT(WINAPI*)(PCWSTR, UINT32, HSTRING_HEADER*, HSTRING*);

template <class Statics>
Statics* statics(RoGetActivationFactory_t get, CreateStringReference_t ref, const wchar_t* name) {
    HSTRING_HEADER header{};
    HSTRING id = nullptr;
    Statics* s = nullptr;
    if (FAILED(ref(name, UINT32(wcslen(name)), &header, &id)) || FAILED(get(id, __uuidof(Statics), reinterpret_cast<void**>(&s))))
        return nullptr;
    return s;
}

// The first object of a collection, or null.
template <class View, class Item>
Item* first(View* view) {
    unsigned size = 0;
    Item* item = nullptr;
    if (view && SUCCEEDED(view->get_Size(&size)) && size) view->GetAt(0, &item);
    return item;
}

// Worker thread: once a Gamepad and a RawGameController exist, their GetCurrentReading slots are patched (each class's
// vtable is shared by every object, the game's included). Tried once a second until both are.
void find_vtables() {
    HMODULE combase = LoadLibraryW(L"combase.dll");
    auto init = reinterpret_cast<RoInitialize_t>(GetProcAddress(combase, "RoInitialize"));
    auto get = reinterpret_cast<RoGetActivationFactory_t>(GetProcAddress(combase, "RoGetActivationFactory"));
    auto ref = reinterpret_cast<CreateStringReference_t>(GetProcAddress(combase, "WindowsCreateStringReference"));
    if (!init || !get || !ref || FAILED(init(RO_INIT_MULTITHREADED))) {
        log("wgipad: Windows Runtime not available: the game's Windows.Gaming.Input reads are left alone");
        return;
    }
    auto* gamepads = statics<wgi::IGamepadStatics>(get, ref, RuntimeClass_Windows_Gaming_Input_Gamepad);
    auto* raws = statics<wgi::IRawGameControllerStatics>(get, ref, RuntimeClass_Windows_Gaming_Input_RawGameController);
    bool gamepad_done = !gamepads, raw_done = !raws;
    while (!gamepad_done || !raw_done) {
        if (!gamepad_done) {
            Collections* view = nullptr;
            if (SUCCEEDED(gamepads->get_Gamepads(&view)) && view) {
                if (wgi::IGamepad* pad = first<Collections, wgi::IGamepad>(view)) {
                    g_gamepad_hook.patch(pad, kGamepadReading, reinterpret_cast<void*>(&hk_gamepad_reading));
                    gamepad_done = true;
                    log("wgipad: the game's Windows.Gaming.Input Gamepad reads: panel shortcut kept from them");
                    pad->Release();
                }
                view->Release();
            }
        }
        if (!raw_done) {
            RawCollections* view = nullptr;
            if (SUCCEEDED(raws->get_RawGameControllers(&view)) && view) {
                if (wgi::IRawGameController* raw = first<RawCollections, wgi::IRawGameController>(view)) {
                    g_raw_hook.patch(raw, kRawReading, reinterpret_cast<void*>(&hk_raw_reading));
                    raw_done = true;
                    log("wgipad: the game's Windows.Gaming.Input RawGameController reads: panel shortcut kept from them");
                    raw->Release();
                }
                view->Release();
            }
        }
        if (!gamepad_done || !raw_done) Sleep(1000);
    }
    if (gamepads) gamepads->Release();
    if (raws) raws->Release();
}

}  // namespace

void frame(bool menu_chord, bool neutral) {
    g_neutral.store(neutral, std::memory_order_relaxed);
    g_enabled.store(menu_chord, std::memory_order_relaxed);
    if (g_started.load(std::memory_order_relaxed)) return;
    static ULONGLONG next = 0;
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 1000;
    if (!GetModuleHandleW(L"Windows.Gaming.Input.dll")) return;
    g_started = true;
    std::thread(find_vtables).detach();
}

}  // namespace gyro4all::wgipad
