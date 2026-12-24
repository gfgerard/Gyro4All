// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "xinput.hpp"
#include "thread_value.hpp"
#include "xinput_wmi.hpp"

#include "dinputpad.hpp"
#include "hooks.hpp"
#include "host.hpp"
#include "log.hpp"
#include "menu_chord_filter.hpp"
#include "mem.hpp"
#include "nativepad.hpp"
#include "notice_text.hpp"
#include "notify.hpp"
#include "overlay.hpp"

#include <windows.h>
#include <psapi.h>
#include <Xinput.h>

#include <SDL3/SDL.h>
#include <gyrolib/gyrolib.h>
#include <gyrolib/runtime.h>
#include <gyrolib/sdl.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cwctype>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace gyro4all::xinput {
namespace {

using GetState_t = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using SetState_t = DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*);
using GetCaps_t = DWORD(WINAPI*)(DWORD, DWORD, XINPUT_CAPABILITIES*);
using Enable_t = void(WINAPI*)(BOOL);
using GetKeystroke_t = DWORD(WINAPI*)(DWORD, DWORD, XINPUT_KEYSTROKE*);
using RegisterRawInputDevices_t = BOOL(WINAPI*)(PCRAWINPUTDEVICE, UINT, UINT);
using GetRawInputData_t = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);

Settings g_settings;

// Originals, filled by hooks::add (regular imports) or resolved on first use (delay-load imports of a DLL that
// wasn't loaded yet when the hook was registered in DllMain).
GetState_t g_get_state = nullptr;
GetState_t g_get_state_ex = nullptr;  // XInputGetStateEx: ordinal 100 only (adds the Guide button, 0x0400)
SetState_t g_set_state = nullptr;
GetCaps_t g_get_caps = nullptr;
Enable_t g_enable = nullptr;
GetKeystroke_t g_get_keystroke = nullptr;  // xinput1_3/1_4 only (ordinal 8); xinput9_1_0 has none
RegisterRawInputDevices_t g_register_raw = nullptr;
GetRawInputData_t g_get_raw_data = nullptr;
using GetRawInputBuffer_t = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
GetRawInputBuffer_t g_get_raw_buffer = nullptr;

// The original of an import: from the hook, else from the DLL the game imports it from (loaded on demand; never
// called from DllMain: the game only calls these once it runs).
template <typename F>
F original(F& slot, const char* function, const char* fallback_dll, WORD ordinal = 0) {
    return hooks::resolve_original(slot, function, fallback_dll, ordinal);
}

// ------------------------------------------------------------------ state shown to the game

std::mutex g_mutex;          // guards g_exposed, g_slot, g_state
bool g_exposed = false;      // the pad is shown to the game as XInput controller g_slot
DWORD g_slot = 0;
XINPUT_STATE g_state{};      // last state built on the game thread (neutral while the GyroLib panel is open); includes
                             // the Guide bit, which only XInputGetStateEx reports
std::atomic<bool> g_enabled{true};            // XInputEnable(FALSE) from the game: neutral state, no rumble
std::atomic<bool> g_neutral{false};           // GyroLib's panel has the controller: every slot reads idle
std::atomic<HMODULE> g_our_sdl{nullptr};      // GyroLib's SDL (inside gyrolib.dll), known from the first frame
std::atomic<uint32_t> g_hide{0}, g_tap{0};    // long-press blocking (longpress.cpp), SDL button bits, set per frame
std::atomic<bool> g_real_filter{false};       // ... also applied to real XInput slots: the selected pad is one of them
std::atomic<bool> g_real_stick_hide{false};   // ... and their right stick centred (GyroLib's flick stick owns it)
std::atomic<uint32_t> g_mask_changes{0};     // added to packet numbers, so a changed button or stick fallback reads as new input
std::atomic<uint32_t> g_rumble{0};            // last XInputSetState for our slot: left (low) << 16 | right (high)
std::atomic<bool> g_game_polls{false};        // the game called XInputGetState at least once
std::atomic<uint32_t> g_polls[4] = {};        // XInputGetState(Ex) calls per slot (diagnostics, reset every 10 s)
std::atomic<uint32_t> g_polls_ours{0};        // ... of those, answered with the translated controller
std::atomic<uint32_t> g_listed{0};            // vendor << 16 | product the game lists as XInput (listed_as_xinput)
std::atomic<bool> g_listed_pending{false};    // ... and the frame hasn't decided about it yet
std::atomic<bool> g_hid_pad{false};           // Settings::xinput_only: a HID controller is plugged in (refresh_hid_pad)
std::atomic<bool> g_pad_refused{false};       // ... and the frame decided not to show it (Xbox pad, Steam Input...), or found none
std::atomic<uint32_t> g_real_mask{0};         // real XInput controllers connected (the watcher thread), bit per slot
std::atomic<uintptr_t> g_state_buffer{0};     // the game's last XInputGetState(Ex) buffer (WriteWatch's xi)
std::atomic<uintptr_t> g_raw_buffer{0};       // ... and GetRawInputBuffer/GetRawInputData one (WriteWatch's ri)
std::atomic<bool> g_state_on_stack{false}, g_raw_on_stack{false};  // ... each on the calling thread's stack

void note_buffer(std::atomic<uintptr_t>& buffer, std::atomic<bool>& on_stack, const void* data) {
    const auto at = reinterpret_cast<uintptr_t>(data);
    if (!at || buffer.load(std::memory_order_relaxed) == at) return;
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    on_stack.store(at >= low && at < high, std::memory_order_relaxed);
    buffer.store(at, std::memory_order_relaxed);
}

// ------------------------------------------------------------------ native pad support (Auto mode)

// Two kinds of signs. A Sony pad library (libScePad, linked in or not; hid.dll among the imports means the same in
// these games) only reads PlayStation controllers: an Xbox-less DirectInput pad or a Switch Pro controller still needs
// the translation there. An own SDL, Raw Input for game controllers or DirectInput read any controller.
enum Sign { Sony = 0, Any = 1 };
std::mutex g_native_mutex;
std::string g_native_reason[2];               // first sign of each kind ("" = none)
std::atomic<bool> g_native[2] = {false, false};
std::atomic<bool> g_sony_library{false};      // Sony's pad library itself (libScePad), not only hid.dll among the imports

void native_sign(const std::string& reason, Sign kind = Any) {
    std::lock_guard lock(g_native_mutex);
    if (!g_native_reason[kind].empty()) return;
    g_native_reason[kind] = reason;
    g_native[kind] = true;
    log("xinput: the game reads %s itself: %s", kind == Sony ? "PlayStation controllers" : "controllers", reason.c_str());
}

std::string native_reason(Sign kind) {
    std::lock_guard lock(g_native_mutex);
    return g_native_reason[kind];
}

// Why the controller isn't shown as XInput: logged as is; the fixed ones have a translated notice.
constexpr const char* kNoController = "no controller";
constexpr const char* kAlreadyXbox = "the controller is already an Xbox (XInput) controller";
constexpr const char* kSteamInput = "Steam Input handles the controller";
constexpr const char* kRealPad =
    "a real XInput controller is connected (Xbox pad, Steam Input or a remapper such as DS4Windows/DSX)";
constexpr const char* kNoSlot = "no free XInput slot";

// ------------------------------------------------------------------ hooks (any game thread)

constexpr WORD kGuide = 0x0400;

std::atomic<float> g_stick_x{0}, g_stick_y{0};  // stick fallback

// Adds the stick fallback's deflection to a state's right stick.
void add_stick(XINPUT_GAMEPAD& g) {
    const float x = g_stick_x.load(std::memory_order_relaxed), y = g_stick_y.load(std::memory_order_relaxed);
    if (x == 0 && y == 0) return;
    const auto add = [](SHORT& v, float d) { v = SHORT(std::clamp(v + double(d) * 32767, -32768.0, 32767.0)); };
    add(g.sThumbRX, x);
    add(g.sThumbRY, y);
}

// The watcher thread: its XInput calls always get the real controllers. Whatever chain the system XInput DLLs take
// (one export calling another, each hooked), an answer with the translated controller would count it as a real one
// and hide it again every other second (Mass Effect 3 LE on some systems).
ThreadValue<bool> t_watcher;

// A controller the game listed as XInput (its own device check), not shown yet: connected in the first free slot, where
// it will be. Some games look for its slot right after the check, once (Battlefield 4: XInputGetCapabilities; NieR
// Replicant: XInputGetState on slots 0-3, keeping the first connected one). Called with g_mutex held.
// Settings::xinput_only games (DOOM Eternal) look at the slots at start, before the first frames, and not again for our
// WM_DEVICECHANGE: there any HID controller plugged in counts, until the frame shows or refuses it.
bool pending_slot(DWORD user) {
    DWORD first_free = 0;
    while (first_free < 4 && (g_real_mask.load() & (1u << first_free))) ++first_free;
    const bool pending = g_listed_pending.load() || (g_settings.xinput_only && g_hid_pad.load() && !g_pad_refused.load());
    return !g_exposed && pending && user == first_free;
}

// Any game thread, without g_mutex: g_hid_pad, read again at most every 500 ms while the game asks and no controller is
// shown.
void refresh_hid_pad() {
    static std::atomic<ULONGLONG> next{0};
    if (!g_settings.xinput_only || t_watcher || g_pad_refused) return;
    {
        std::lock_guard lock(g_mutex);
        if (g_exposed) return;
    }
    const ULONGLONG now = GetTickCount64();
    ULONGLONG due = next.load();
    if (now < due || !next.compare_exchange_strong(due, now + 500)) return;
    const bool present = hid_pad_present();
    if (g_hid_pad.exchange(present) != present)
        log("xinput: the game looks for XInput controllers before one is shown: %s", present
            ? "a HID controller is plugged in, its slot reads as connected" : "no HID controller plugged in");
}

// Under Wine/Proton with PROTON_ENABLE_HIDRAW the real Valve controller is a second XInput controller next to Steam's
// virtual pad (28DE:11FF) that already stands for it: a game that takes every connected slot (UE3: Dishonored) got each
// press twice, once without Steam's layout. Its slot reads as not connected to the game. Looked at once a second.
struct CapabilitiesEx {  // XInputGetCapabilitiesEx (xinput1_4 ordinal 108)
    XINPUT_CAPABILITIES caps;
    WORD vendor, product, version, reserved;
    DWORD reserved2;
};
bool hidden_slot(DWORD user) {
    static const bool wine = host::under_wine();
    if (!wine || user >= XUSER_MAX_COUNT) return false;
    static std::atomic<ULONGLONG> next{0};
    static std::atomic<uint32_t> hidden{0};
    const ULONGLONG now = GetTickCount64();
    ULONGLONG due = next.load();
    if (now >= due && next.compare_exchange_strong(due, now + 1000)) {
        using CapsEx_t = DWORD(WINAPI*)(DWORD, DWORD, DWORD, CapabilitiesEx*);
        static const CapsEx_t caps_ex = [] {
            HMODULE x14 = LoadLibraryW(L"xinput1_4.dll");
            return x14 ? reinterpret_cast<CapsEx_t>(GetProcAddress(x14, MAKEINTRESOURCEA(108))) : nullptr;
        }();
        uint32_t real_valve = 0;
        bool virtual_pad = false;
        for (DWORD i = 0; caps_ex && i < XUSER_MAX_COUNT; ++i) {
            CapabilitiesEx c{};
            if (caps_ex(1, i, 0, &c) != ERROR_SUCCESS || c.vendor != 0x28DE) continue;
            if (c.product == 0x11FF) virtual_pad = true;
            else real_valve |= 1u << i;
        }
        const uint32_t mask = virtual_pad ? real_valve : 0;
        if (hidden.exchange(mask) != mask)
            log("xinput: Wine: slots 0x%X (bit per slot) hidden from the game: a Valve controller read through hidraw, "
                "already there as Steam's virtual pad", mask);
    }
    return (hidden.load() >> user) & 1;
}

// GyroLib's Start + Back panel shortcut kept from the game on each of its polls, per slot (menu_chord_filter.hpp): the
// game polls on its own thread, ahead of Gyro4All's frame.
std::atomic<bool> g_chord_enabled{false};
std::mutex g_chord_mutex;
MenuChordFilter g_chord[4];
uint32_t g_chord_last[4] = {}, g_chord_changes[4] = {};  // the filter's last answer, and how often it changed

// Returns what to add to the state's packet number: the filter changes the buttons as time passes, with no new packet, and
// games skip a state whose number they have seen (SDL's XInput reader).
uint32_t filter_chord(DWORD user, XINPUT_GAMEPAD& g) {
    if (user >= 4) return 0;
    const uint32_t down = (g.wButtons & XINPUT_GAMEPAD_START ? MenuChordFilter::kStart : 0) |
                          (g.wButtons & XINPUT_GAMEPAD_BACK ? MenuChordFilter::kBack : 0);
    MenuChordFilter::Result r;
    uint32_t changes = 0;
    {
        std::lock_guard lock(g_chord_mutex);
        r = g_chord[user].update(down, g_chord_enabled.load(std::memory_order_relaxed), MenuChordFilter::now_ms());
        const uint32_t answer = r.hide | r.tap << 2;
        if (std::exchange(g_chord_last[user], answer) != answer) ++g_chord_changes[user];
        changes = g_chord_changes[user];
    }
    const auto bits = [](uint32_t m) {
        return WORD((m & MenuChordFilter::kStart ? XINPUT_GAMEPAD_START : 0) | (m & MenuChordFilter::kBack ? XINPUT_GAMEPAD_BACK : 0));
    };
    g.wButtons = WORD((g.wButtons & ~bits(r.hide)) | bits(r.tap));
    return changes;
}

// Our slot's state, or false for the real XInput.
bool our_state(DWORD user, XINPUT_STATE* state, bool guide) {
    if (t_watcher) return false;
    if (user < 4) g_polls[user].fetch_add(1, std::memory_order_relaxed);
    refresh_hid_pad();
    std::lock_guard lock(g_mutex);
    if (state && pending_slot(user)) {
        *state = {};  // connected, at rest
        return true;
    }
    if (!g_exposed || user != g_slot || !state) return false;
    *state = g_state;
    if (!guide) state->Gamepad.wButtons &= ~kGuide;
    if (!g_enabled) std::memset(&state->Gamepad, 0, sizeof(state->Gamepad));
    else {
        add_stick(state->Gamepad);
        state->dwPacketNumber += filter_chord(user, state->Gamepad);
    }
    state->dwPacketNumber += g_mask_changes.load(std::memory_order_relaxed);
    g_polls_ours.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// XInput buttons by SDL_GamepadButton ordinal (position, as SDL names an Xbox pad's buttons).
constexpr WORD kXInputOf[] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
                              XINPUT_GAMEPAD_BACK, kGuide, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB,
                              XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
                              XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT,
                              XINPUT_GAMEPAD_DPAD_RIGHT};

// A real XInput controller (Xbox pad, Steam Input, a remapper) as the game reads it: idle while GyroLib's panel has
// the controller (GyroLib may be reading that same pad through SDL; still connected, so the game doesn't pause), and
// with long-press blocking applied while the selected controller is a real XInput one.
DWORD real_state(DWORD user, DWORD result, XINPUT_STATE* state) {
    if (result != ERROR_SUCCESS || !state) return result;
    if (g_neutral.load(std::memory_order_relaxed)) {
        std::memset(&state->Gamepad, 0, sizeof(state->Gamepad));
        return result;
    }
    const WORD buttons = state->Gamepad.wButtons;
    filter_chord(user, state->Gamepad);
    if (state->Gamepad.wButtons != buttons) ++state->dwPacketNumber;  // a changed press reads as new input
    if (g_real_filter.load(std::memory_order_relaxed)) {
        const uint32_t hide = g_hide.load(std::memory_order_relaxed), tap = g_tap.load(std::memory_order_relaxed);
        for (unsigned n = 0; n < std::size(kXInputOf); ++n) {
            if (hide & (1u << n)) state->Gamepad.wButtons &= ~kXInputOf[n];
            if (tap & (1u << n)) state->Gamepad.wButtons |= kXInputOf[n];
        }
        state->dwPacketNumber += g_mask_changes.load(std::memory_order_relaxed);
        if (g_real_stick_hide.load(std::memory_order_relaxed)) state->Gamepad.sThumbRX = state->Gamepad.sThumbRY = 0;
        add_stick(state->Gamepad);
    }
    return result;
}

// A translated call is on this thread's stack: an XInput call nested in it (another hook on the same export calling
// through, e.g. the Steam overlay's, or xinput9_1_0 forwarding to xinput1_4) passes straight on.
ThreadValue<bool> t_inside;
struct Inside {
    bool was = t_inside;
    Inside() { t_inside = true; }
    ~Inside() { t_inside = was; }
};

DWORD get_state(GetState_t real, DWORD user, XINPUT_STATE* state) {
    Inside inside;
    if (!g_game_polls.exchange(true)) log("xinput: the game polls XInputGetState");
    note_buffer(g_state_buffer, g_state_on_stack, state);
    if (our_state(user, state, false)) return ERROR_SUCCESS;
    if (hidden_slot(user)) return ERROR_DEVICE_NOT_CONNECTED;
    return real_state(user, real ? real(user, state) : ERROR_DEVICE_NOT_CONNECTED, state);
}

// XInputTrace=1: the game's first calls through Gyro4All's hooks, with their slot, answer and caller (the trace's own
// hooks can't go on exports Gyro4All already hooks inline: protected exes).
DWORD traced(const char* function, DWORD user, DWORD result, void* caller) {
    static std::atomic<int> calls{0};
    if (g_settings.trace && !t_watcher && calls.fetch_add(1, std::memory_order_relaxed) < 32)
        log("xinput trace: %s(%lu) -> %lu, called from %s", function, user, result,
            mem::module_offset(reinterpret_cast<uintptr_t>(caller)).c_str());
    return result;
}

DWORD WINAPI hk_get_state(DWORD user, XINPUT_STATE* state) {
    return traced("XInputGetState", user, get_state(original(g_get_state, "XInputGetState", "xinput1_4.dll"), user, state),
                  _ReturnAddress());
}

DWORD get_state_ex(GetState_t real, DWORD user, XINPUT_STATE* state) {
    Inside inside;
    if (!g_game_polls.exchange(true)) log("xinput: the game polls XInputGetStateEx");
    note_buffer(g_state_buffer, g_state_on_stack, state);
    if (our_state(user, state, true)) return ERROR_SUCCESS;
    if (hidden_slot(user)) return ERROR_DEVICE_NOT_CONNECTED;
    return real_state(user, real ? real(user, state) : ERROR_DEVICE_NOT_CONNECTED, state);
}

DWORD WINAPI hk_get_state_ex(DWORD user, XINPUT_STATE* state) {
    return get_state_ex(original(g_get_state_ex, "XInputGetStateEx", "xinput1_4.dll", 100), user, state);
}

DWORD set_state(SetState_t real, DWORD user, XINPUT_VIBRATION* vibration) {
    Inside inside;
    {
        std::lock_guard lock(g_mutex);
        if (g_exposed && user == g_slot) {
            if (!vibration) return ERROR_BAD_ARGUMENTS;
            g_rumble = uint32_t(vibration->wLeftMotorSpeed) << 16 | vibration->wRightMotorSpeed;
            return ERROR_SUCCESS;
        }
    }
    if (hidden_slot(user)) return ERROR_DEVICE_NOT_CONNECTED;
    return real ? real(user, vibration) : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD WINAPI hk_set_state(DWORD user, XINPUT_VIBRATION* vibration) {
    return set_state(original(g_set_state, "XInputSetState", "xinput1_4.dll"), user, vibration);
}

DWORD get_caps(GetCaps_t real, DWORD user, DWORD flags, XINPUT_CAPABILITIES* caps) {
    Inside inside;
    refresh_hid_pad();
    {
        std::lock_guard lock(g_mutex);
        if ((g_exposed && user == g_slot) || pending_slot(user)) {
            if (!caps) return ERROR_BAD_ARGUMENTS;
            *caps = {};
            caps->Type = XINPUT_DEVTYPE_GAMEPAD;
            caps->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
            caps->Gamepad.wButtons = 0xF3FF;  // every button XInputGetState reports
            caps->Gamepad.bLeftTrigger = caps->Gamepad.bRightTrigger = 0xFF;
            caps->Gamepad.sThumbLX = caps->Gamepad.sThumbLY = caps->Gamepad.sThumbRX = caps->Gamepad.sThumbRY = SHORT(-64);  // 0xFFC0
            caps->Vibration.wLeftMotorSpeed = caps->Vibration.wRightMotorSpeed = 0xFFFF;
            return ERROR_SUCCESS;
        }
    }
    if (hidden_slot(user)) return ERROR_DEVICE_NOT_CONNECTED;
    return real ? real(user, flags, caps) : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD WINAPI hk_get_caps(DWORD user, DWORD flags, XINPUT_CAPABILITIES* caps) {
    return traced("XInputGetCapabilities", user,
                  get_caps(original(g_get_caps, "XInputGetCapabilities", "xinput1_4.dll"), user, flags, caps), _ReturnAddress());
}

void WINAPI hk_enable(BOOL enable) {
    g_enabled = enable != FALSE;
    if (Enable_t real = original(g_enable, "XInputEnable", "xinput1_4.dll")) real(enable);
}

// ------------------------------------------------------------------ XInputGetKeystroke

// The translated controller's key events, made from changes of the state XInputGetState shows: buttons (not Guide),
// triggers past XINPUT_GAMEPAD_TRIGGER_THRESHOLD and each stick's direction outside its dead zone, with key repeat for
// the key pressed last. Games that read their buttons only this way see the sticks and no button otherwise (ELEX:
// sticks with XInputGetState, every button with XInputGetKeystroke, MODLOG 2026-11-24).
constexpr ULONGLONG kRepeatDelayMs = 400, kRepeatMs = 100;

struct ButtonKey {
    WORD button, vk;
};
constexpr ButtonKey kButtonKeys[] = {
    {XINPUT_GAMEPAD_A, VK_PAD_A},
    {XINPUT_GAMEPAD_B, VK_PAD_B},
    {XINPUT_GAMEPAD_X, VK_PAD_X},
    {XINPUT_GAMEPAD_Y, VK_PAD_Y},
    {XINPUT_GAMEPAD_RIGHT_SHOULDER, VK_PAD_RSHOULDER},
    {XINPUT_GAMEPAD_LEFT_SHOULDER, VK_PAD_LSHOULDER},
    {XINPUT_GAMEPAD_DPAD_UP, VK_PAD_DPAD_UP},
    {XINPUT_GAMEPAD_DPAD_DOWN, VK_PAD_DPAD_DOWN},
    {XINPUT_GAMEPAD_DPAD_LEFT, VK_PAD_DPAD_LEFT},
    {XINPUT_GAMEPAD_DPAD_RIGHT, VK_PAD_DPAD_RIGHT},
    {XINPUT_GAMEPAD_START, VK_PAD_START},
    {XINPUT_GAMEPAD_BACK, VK_PAD_BACK},
    {XINPUT_GAMEPAD_LEFT_THUMB, VK_PAD_LTHUMB_PRESS},
    {XINPUT_GAMEPAD_RIGHT_THUMB, VK_PAD_RTHUMB_PRESS},
};

// A stick's direction key, 0 inside its dead zone. keys: UP, DOWN, RIGHT, LEFT, UPLEFT, UPRIGHT, DOWNRIGHT, DOWNLEFT.
WORD stick_key(SHORT x, SHORT y, int dead, const WORD (&keys)[8]) {
    const bool up = y > dead, down = y < -dead, right = x > dead, left = x < -dead;
    if (up) return left ? keys[4] : right ? keys[5] : keys[0];
    if (down) return right ? keys[6] : left ? keys[7] : keys[1];
    return right ? keys[2] : left ? keys[3] : 0;
}

constexpr WORD kLeftStickKeys[8] = {VK_PAD_LTHUMB_UP,     VK_PAD_LTHUMB_DOWN,    VK_PAD_LTHUMB_RIGHT,     VK_PAD_LTHUMB_LEFT,
                                    VK_PAD_LTHUMB_UPLEFT, VK_PAD_LTHUMB_UPRIGHT, VK_PAD_LTHUMB_DOWNRIGHT, VK_PAD_LTHUMB_DOWNLEFT};
constexpr WORD kRightStickKeys[8] = {VK_PAD_RTHUMB_UP,     VK_PAD_RTHUMB_DOWN,    VK_PAD_RTHUMB_RIGHT,     VK_PAD_RTHUMB_LEFT,
                                     VK_PAD_RTHUMB_UPLEFT, VK_PAD_RTHUMB_UPRIGHT, VK_PAD_RTHUMB_DOWNRIGHT, VK_PAD_RTHUMB_DOWNLEFT};

struct KeyEvents {
    bool started = false;           // the first call only records what is held (no events for it)
    std::vector<WORD> down;         // keys down at the last call
    std::deque<XINPUT_KEYSTROKE> queue;
    WORD repeat = 0;                // the key that repeats (pressed last, still down)
    ULONGLONG repeat_at = 0;
};
std::mutex g_key_mutex;  // guards g_keys
KeyEvents g_keys;        // the translated controller's

void queue_keys(KeyEvents& k, const XINPUT_GAMEPAD& g, BYTE user) {
    std::vector<WORD> now;
    for (const ButtonKey& b : kButtonKeys)
        if (g.wButtons & b.button) now.push_back(b.vk);
    if (g.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) now.push_back(VK_PAD_LTRIGGER);
    if (g.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) now.push_back(VK_PAD_RTRIGGER);
    if (WORD vk = stick_key(g.sThumbLX, g.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE, kLeftStickKeys)) now.push_back(vk);
    if (WORD vk = stick_key(g.sThumbRX, g.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, kRightStickKeys)) now.push_back(vk);
    const ULONGLONG t = GetTickCount64();
    const auto event = [&](WORD vk, WORD flags) {
        XINPUT_KEYSTROKE e{};
        e.VirtualKey = vk;
        e.Flags = flags;
        e.UserIndex = user;
        k.queue.push_back(e);
    };
    const auto has = [](const std::vector<WORD>& keys, WORD vk) { return std::find(keys.begin(), keys.end(), vk) != keys.end(); };
    if (k.started) {
        for (WORD vk : k.down)
            if (!has(now, vk)) {
                event(vk, XINPUT_KEYSTROKE_KEYUP);
                if (k.repeat == vk) k.repeat = 0;
            }
        for (WORD vk : now)
            if (!has(k.down, vk)) {
                event(vk, XINPUT_KEYSTROKE_KEYDOWN);
                k.repeat = vk;
                k.repeat_at = t + kRepeatDelayMs;
            }
    }
    k.started = true;
    k.down = std::move(now);
    if (k.repeat && k.queue.empty() && t >= k.repeat_at) {
        event(k.repeat, XINPUT_KEYSTROKE_KEYDOWN | XINPUT_KEYSTROKE_REPEAT);
        k.repeat_at = t + kRepeatMs;
    }
    while (k.queue.size() > 64) k.queue.pop_front();  // a game that stopped reading them
}

DWORD get_keystroke(GetKeystroke_t real, DWORD user, DWORD reserved, XINPUT_KEYSTROKE* key) {
    Inside inside;
    if (!key) return ERROR_BAD_ARGUMENTS;
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true)) log("xinput: the game reads buttons with XInputGetKeystroke");
    bool ours = false;
    DWORD slot = 0;
    XINPUT_GAMEPAD g{};
    if (!t_watcher) {
        std::lock_guard lock(g_mutex);
        if (g_exposed && (user == g_slot || user == XUSER_INDEX_ANY)) {
            ours = true;
            slot = g_slot;
            if (g_enabled) g = g_state.Gamepad;
        } else if (user < 4 && pending_slot(user)) {
            return ERROR_EMPTY;  // connected, at rest
        }
    }
    if (ours) {
        filter_chord(slot, g);  // the panel shortcut, as XInputGetState gives it
        std::lock_guard lock(g_key_mutex);
        queue_keys(g_keys, g, BYTE(slot));
        if (!g_keys.queue.empty()) {
            *key = g_keys.queue.front();
            g_keys.queue.pop_front();
            return ERROR_SUCCESS;
        }
        if (user != XUSER_INDEX_ANY) return ERROR_EMPTY;
    }
    if (hidden_slot(user)) return ERROR_DEVICE_NOT_CONNECTED;
    DWORD result = real ? real(user, reserved, key) : ERROR_DEVICE_NOT_CONNECTED;
    // A real controller's keys while GyroLib's panel has the controller: dropped (its buttons are the panel's).
    if (g_neutral.load(std::memory_order_relaxed))
        for (int i = 0; result == ERROR_SUCCESS && i < 64; ++i) result = real(user, reserved, key);
    if (result == ERROR_SUCCESS && (g_neutral.load(std::memory_order_relaxed) || hidden_slot(key->UserIndex)))
        result = ERROR_EMPTY;  // XUSER_INDEX_ANY answers with a hidden slot's key too
    return ours && result == ERROR_DEVICE_NOT_CONNECTED ? ERROR_EMPTY : result;
}

DWORD WINAPI hk_get_keystroke(DWORD user, DWORD reserved, XINPUT_KEYSTROKE* key) {
    return get_keystroke(original(g_get_keystroke, "XInputGetKeystroke", "xinput1_4.dll"), user, reserved, key);
}

// xinput1_4 on protected exes (Mass Effect LE imports it): inline hooks on its exports, with their own originals.
// GyroLib's SDL reads the real controllers through the same exports, so its calls pass straight through, as do
// Gyro4All's own (the watcher) and xinput9_1_0's and xinput1_3's (they may forward to xinput1_4, and their own exports
// are hooked already).
GetState_t g14_get_state = nullptr;
SetState_t g14_set_state = nullptr;
GetCaps_t g14_get_caps = nullptr;
Enable_t g14_enable = nullptr;

bool passes_through(const void* return_address) {
    if (t_inside || t_watcher) return true;
    HMODULE caller = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(return_address), &caller))
        return false;
    static HMODULE self = [] {
        HMODULE m = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&passes_through), &m);
        return m;
    }();
    // gyrolib.dll by name too: SDL polls during gl_create, before g_our_sdl is known. gyro4all.dll: the settings panel.
    // xinput1_3.dll: GameInput's redistributable replaces it with a forwarder to xinput1_4 (its own exports are hooked
    // already); the watcher's real calls through it otherwise saw the translated controller as a real one, and hid it
    // again every other second (Mass Effect: Andromeda).
    return caller == self || caller == g_our_sdl.load() || caller == GetModuleHandleW(L"gyrolib.dll") ||
           caller == GetModuleHandleW(L"gyro4all.dll") || caller == GetModuleHandleW(L"xinput9_1_0.dll") ||
           caller == GetModuleHandleW(L"xinput1_3.dll");
}

DWORD WINAPI hk14_get_state(DWORD user, XINPUT_STATE* state) {
    if (passes_through(_ReturnAddress())) return g14_get_state(user, state);
    return traced("XInputGetState (1_4)", user, get_state(g14_get_state, user, state), _ReturnAddress());
}

DWORD WINAPI hk14_set_state(DWORD user, XINPUT_VIBRATION* vibration) {
    if (passes_through(_ReturnAddress())) return g14_set_state(user, vibration);
    return set_state(g14_set_state, user, vibration);
}

DWORD WINAPI hk14_get_caps(DWORD user, DWORD flags, XINPUT_CAPABILITIES* caps) {
    if (passes_through(_ReturnAddress())) return g14_get_caps(user, flags, caps);
    return traced("XInputGetCapabilities (1_4)", user, get_caps(g14_get_caps, user, flags, caps), _ReturnAddress());
}

void WINAPI hk14_enable(BOOL enable) {
    if (!passes_through(_ReturnAddress())) g_enabled = enable != FALSE;
    g14_enable(enable);
}

// The protector's own import slots for xinput1_4 (Mass Effect LE), found once the game runs (redirect_imports): the
// game's calls reach these before any inline hook on the export. Another hook can sit in front of Gyro4All's inline
// one and answer without calling through: the Steam overlay's (gameoverlayrenderer64.dll) answers XInputGetState
// itself, so the game never saw the translated controller. The real function is the export, through whatever hooks it
// (Steam Input keeps its own controllers).
struct ImportSlot {
    const char* function;
    void* hook;
    void* export_address = nullptr;  // the slot's previous value: the export
};
DWORD WINAPI hk_imp14_get_state(DWORD user, XINPUT_STATE* state);
DWORD WINAPI hk_imp14_set_state(DWORD user, XINPUT_VIBRATION* vibration);
DWORD WINAPI hk_imp14_get_caps(DWORD user, DWORD flags, XINPUT_CAPABILITIES* caps);
void WINAPI hk_imp14_enable(BOOL enable);
ImportSlot g_imp14[] = {{"XInputGetState", reinterpret_cast<void*>(&hk_imp14_get_state)},
                        {"XInputSetState", reinterpret_cast<void*>(&hk_imp14_set_state)},
                        {"XInputGetCapabilities", reinterpret_cast<void*>(&hk_imp14_get_caps)},
                        {"XInputEnable", reinterpret_cast<void*>(&hk_imp14_enable)}};

DWORD WINAPI hk_imp14_get_state(DWORD user, XINPUT_STATE* state) {
    return get_state(reinterpret_cast<GetState_t>(g_imp14[0].export_address), user, state);
}

DWORD WINAPI hk_imp14_set_state(DWORD user, XINPUT_VIBRATION* vibration) {
    return set_state(reinterpret_cast<SetState_t>(g_imp14[1].export_address), user, vibration);
}

DWORD WINAPI hk_imp14_get_caps(DWORD user, DWORD flags, XINPUT_CAPABILITIES* caps) {
    return get_caps(reinterpret_cast<GetCaps_t>(g_imp14[2].export_address), user, flags, caps);
}

void WINAPI hk_imp14_enable(BOOL enable) {
    Inside inside;
    g_enabled = enable != FALSE;
    reinterpret_cast<Enable_t>(g_imp14[3].export_address)(enable);
}

// Watcher thread, protected exes: points the protector's xinput1_4 import slots at Gyro4All. True once any was found
// (the exe imports the rest from the same table, filled at once).
bool redirect_imports() {
    HMODULE m = GetModuleHandleW(L"xinput1_4.dll");
    if (!m) return false;
    std::vector<hooks::Redirect> redirects;
    for (ImportSlot& s : g_imp14) {
        s.export_address = reinterpret_cast<void*>(GetProcAddress(m, s.function));
        if (s.export_address) redirects.push_back({s.function, s.export_address, s.hook});
    }
    return hooks::redirect_slots("xinput1_4.dll", redirects) > 0;
}

// Raw Input for joysticks (usage 4), gamepads (5) or multi-axis controllers (8): the game reads HID pads itself
// (UE's RawInput plugin does this). Mouse/keyboard registrations are ordinary. XInput=2 drops these registrations so
// the game only gets the Xbox controller.
BOOL WINAPI hk_register_raw(PCRAWINPUTDEVICE devices, UINT count, UINT size) {
    RegisterRawInputDevices_t real = original(g_register_raw, "RegisterRawInputDevices", "user32.dll");
    if (!real) return FALSE;
    if (!devices || size < sizeof(RAWINPUTDEVICE)) return real(devices, count, size);
    auto pad = [](const RAWINPUTDEVICE& d) {
        return d.usUsagePage == 1 && (d.usUsage == 4 || d.usUsage == 5 || d.usUsage == 8) && !(d.dwFlags & RIDEV_REMOVE);
    };
    std::vector<RAWINPUTDEVICE> kept;
    for (UINT i = 0; i < count; ++i) {
        log("input: the game registers Raw Input usage page 0x%X usage 0x%X flags 0x%lX", unsigned(devices[i].usUsagePage),
            unsigned(devices[i].usUsage), devices[i].dwFlags);
        if (!pad(devices[i])) {
            kept.push_back(devices[i]);
        } else if (g_settings.mode == Auto) {
            native_sign("it registers Raw Input for game controllers (usage page 1, usage " + std::to_string(devices[i].usUsage) + ")");
        } else {
            log("xinput: XInput=2: the game's Raw Input registration for game controllers (usage %u) dropped",
                unsigned(devices[i].usUsage));
        }
    }
    if (g_settings.mode != Always || kept.size() == count) return real(devices, count, size);
    return kept.empty() ? TRUE : real(kept.data(), UINT(kept.size()), sizeof(RAWINPUTDEVICE));
}

// Diagnostics: each HID device (not mouse/keyboard) the game receives Raw Input reports from, once.
UINT WINAPI hk_get_raw_data(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header_size) {
    GetRawInputData_t real = original(g_get_raw_data, "GetRawInputData", "user32.dll");
    const UINT result = real ? real(input, command, data, size, header_size) : UINT(-1);
    if (data && command == RID_INPUT && result != UINT(-1) && result >= sizeof(RAWINPUTHEADER)) {
        overlay::filter_raw_input(data);
        note_buffer(g_raw_buffer, g_raw_on_stack, data);
    }
    if (data && command == RID_INPUT && result != UINT(-1) && result >= sizeof(RAWINPUTHEADER) &&
        static_cast<const RAWINPUT*>(data)->header.dwType == RIM_TYPEHID) {
        const DWORD error = GetLastError();
        static std::mutex mutex;
        static HANDLE seen[8];
        static int count = 0;
        const HANDLE device = static_cast<const RAWINPUT*>(data)->header.hDevice;
        bool fresh = true;
        {
            std::lock_guard lock(mutex);
            for (int i = 0; i < count; ++i) fresh = fresh && seen[i] != device;
            if (fresh && count < 8) seen[count++] = device;
        }
        if (fresh) {
            wchar_t name[512] = {};
            UINT length = 512;
            GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, name, &length);
            log("input: the game reads Raw Input reports from HID device %04X:%04X", nativepad::hid_path_id(name, L"vid"),
                nativepad::hid_path_id(name, L"pid"));
        }
        SetLastError(error);
    }
    return result;
}

// Buffered Raw Input (Zombie Army 4 reads its mouse this way): only the panel's mouse filter.
UINT WINAPI hk_get_raw_buffer(PRAWINPUT data, PUINT size, UINT header_size) {
    GetRawInputBuffer_t real = original(g_get_raw_buffer, "GetRawInputBuffer", "user32.dll");
    const UINT n = real ? real(data, size, header_size) : UINT(-1);
    if (data && n != UINT(-1)) {
        if (n) note_buffer(g_raw_buffer, g_raw_on_stack, data);
        PRAWINPUT block = data;
        // NEXTRAWINPUTBLOCK: the next block starts 8-byte aligned after this one.
        for (UINT i = 0; i < n; ++i) {
            overlay::filter_raw_input(block);
            block = reinterpret_cast<PRAWINPUT>((reinterpret_cast<uintptr_t>(block) + block->header.dwSize + 7) & ~uintptr_t(7));
        }
    }
    return n;
}

// DirectInput (dinputpad.cpp): creating it is no sign (RE7, RE8 and Monster Hunter Wilds create it, and devices, only
// to identify controllers), reading a game controller through it is.
void di_read(uint32_t id, const char* how) {
    if (g_native[Any]) return;
    char text[96];
    std::snprintf(text, sizeof(text), "it reads a DirectInput game controller (%04X:%04X, %s)", id >> 16, id & 0xFFFF, how);
    native_sign(text);
}

// ------------------------------------------------------------------ watcher thread

// Polls the real XInput slots and the loaded modules once per second, off the game thread (XInputGetState on an
// empty slot can be slow, and a module scan is a few hundred calls).
std::atomic<bool> g_watch_ready{false}; // at least one full pass done

// Native pad libraries among the game modules' imports: a delay-loaded libScePad.dll (The Outer Worlds: Spacer's
// Choice) only loads on the game's first scePad call, possibly after the grace period, so the import itself counts.
// Same for hid.dll: Hogwarts Legacy opened the DualSense's HID device 15 s after the pad was shown as XInput.
void check_imports() {
    if (g_native[Sony] && g_native[Any]) return;
    for (const hooks::ImportedDll& dll : hooks::imported_dlls()) {
        std::string name = dll.name;
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        const char* how = dll.delay ? ", delay-load" : "";
        if (name.rfind("libscepad", 0) == 0) {
            g_sony_library = true;
            native_sign("it imports Sony's pad library (" + dll.name + how + ", native DualSense support)", Sony);
        }
        if (name == "sdl2.dll" || name == "sdl3.dll") {
            native_sign("it imports its own SDL (" + dll.name + how + ")");
        }
        // Stock Unreal doesn't import hid.dll; the games that do link Sony's pad library (Hogwarts Legacy, Cronos,
        // Mortal Shell, Jedi: Fallen Order: the same HidD_* set as libScePad.dll). UE's RawInput plugin imports it too,
        // but it also registers Raw Input for game controllers, a sign for any controller.
        if (name == "hid.dll")
            native_sign("it imports the HID library (" + dll.name + how + ", maybe Sony's pad library)", Sony);
    }
}

void scan_modules() {
    check_imports();  // modules loaded since the last pass
    if (g_native[Sony] && g_native[Any]) return;
    HMODULE mods[2048];
    DWORD needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) return;
    const size_t n = std::min<size_t>(needed / sizeof(HMODULE), 2048);
    for (size_t i = 0; i < n; ++i) {
        wchar_t name[MAX_PATH];
        if (!GetModuleBaseNameW(GetCurrentProcess(), mods[i], name, MAX_PATH)) continue;
        for (wchar_t* c = name; *c; ++c) *c = wchar_t(std::towlower(*c));
        const std::wstring n2 = name;
        if (n2.rfind(L"libscepad", 0) == 0) {
            g_sony_library = true;
            native_sign("it loads Sony's pad library (" + narrow(n2) + ", native DualSense support)", Sony);
        }
        if ((n2 == L"sdl2.dll" || n2 == L"sdl3.dll") && mods[i] != g_our_sdl.load()) {
            native_sign("it loads its own SDL (" + narrow(n2) + ")");
        }
    }
}

// ------------------------------------------------------------------ XInputTrace (diagnostics)

// Every XInput DLL in the process gets inline hooks on XInputGetState (and XInputGetStateEx where it exists), so calls
// that don't go through a game module's import table (another module, GetProcAddress) show up too. Each calling module
// is logged once, with the first call's return address. Gyro4All's own calls (the watcher) and GyroLib's are marked.
const char* const kTraceDlls[] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll", "xinputuap.dll"};
constexpr int kTraceSlots = 8;  // dll * 2 (GetState, GetStateEx)
GetState_t g_trace_original[kTraceSlots] = {};
bool g_trace_hooked[kTraceSlots] = {};

void note_caller(int slot, void* return_address) {
    static std::mutex mutex;
    static std::pair<int, HMODULE> seen[48];
    static int count = 0;
    HMODULE caller = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<LPCWSTR>(return_address), &caller);
    {
        std::lock_guard lock(mutex);
        for (int i = 0; i < count; ++i)
            if (seen[i].first == slot && seen[i].second == caller) return;
        if (count < 48) seen[count++] = {slot, caller};
    }
    wchar_t path[MAX_PATH] = L"(no module: generated code)";
    if (caller) GetModuleFileNameW(caller, path, MAX_PATH);
    std::wstring name = path;
    name = name.substr(name.find_last_of(L"\\/") + 1);
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&note_caller), &self);
    log("xinput trace: %s!%s called from %s+0x%llx%s", kTraceDlls[slot / 2], slot % 2 ? "XInputGetStateEx" : "XInputGetState",
        narrow(name).c_str(),
        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(return_address) - reinterpret_cast<uintptr_t>(caller)),
        caller == self ? " (Gyro4All itself)" : "");
}

template <int Slot>
DWORD WINAPI trace_get_state(DWORD user, XINPUT_STATE* state) {
    note_caller(Slot, _ReturnAddress());
    return g_trace_original[Slot](user, state);
}

GetState_t trace_detour(int slot) {
    static const GetState_t detours[kTraceSlots] = {&trace_get_state<0>, &trace_get_state<1>, &trace_get_state<2>, &trace_get_state<3>,
                                                    &trace_get_state<4>, &trace_get_state<5>, &trace_get_state<6>, &trace_get_state<7>};
    return detours[slot];
}

// Watcher thread: hook XInput DLLs as they appear; also note the other controller APIs a game can use.
void trace_pass() {
    for (int d = 0; d < 4; ++d) {
        HMODULE m = GetModuleHandleA(kTraceDlls[d]);
        if (!m) continue;
        for (int k = 0; k < 2; ++k) {
            const int slot = d * 2 + k;
            if (g_trace_hooked[slot]) continue;
            g_trace_hooked[slot] = true;
            void* target = reinterpret_cast<void*>(GetProcAddress(m, k ? MAKEINTRESOURCEA(100) : "XInputGetState"));
            if (!target) continue;
            const bool ok = hooks::hook_function(target, reinterpret_cast<void*>(trace_detour(slot)),
                                                 reinterpret_cast<void**>(&g_trace_original[slot]));
            log("xinput trace: %s!%s %s", kTraceDlls[d], k ? "XInputGetStateEx" : "XInputGetState", ok ? "hooked" : "could not be hooked");
        }
    }
    static bool seen[3] = {};
    const char* apis[] = {"Windows.Gaming.Input.dll", "GameInput.dll", "dinput8.dll"};
    for (int i = 0; i < 3; ++i)
        if (!seen[i] && GetModuleHandleA(apis[i])) {
            seen[i] = true;
            log("xinput trace: %s is loaded in the game", apis[i]);
        }
}

// ------------------------------------------------------------------ calls no import table sees

// Managed code reaches XInput through a P/Invoke stub in generated code (The Forest's Rewired; Settings::export_hooks),
// and games without an XInput import load the DLL and take its functions with GetProcAddress (Deus Ex: Mankind Divided,
// Rise of the Tomb Raider; resolves_xinput_itself), so no import slot sees them: inline hooks on the exports of every
// XInput DLL, as they appear. GyroLib, the watcher and calls already translated (an import hook calls the export from
// Gyro4All) pass straight through (passes_through).
template <int Dll>
struct ExportHooks {
    static inline GetState_t real_get = nullptr;
    static inline GetState_t real_get_ex = nullptr;
    static inline SetState_t real_set = nullptr;
    static inline GetCaps_t real_caps = nullptr;
    static inline Enable_t real_enable = nullptr;

    static DWORD WINAPI on_get_state(DWORD user, XINPUT_STATE* state) {
        return passes_through(_ReturnAddress()) ? real_get(user, state) : get_state(real_get, user, state);
    }
    static DWORD WINAPI on_get_state_ex(DWORD user, XINPUT_STATE* state) {
        return passes_through(_ReturnAddress()) ? real_get_ex(user, state) : get_state_ex(real_get_ex, user, state);
    }
    static DWORD WINAPI on_set_state(DWORD user, XINPUT_VIBRATION* vibration) {
        return passes_through(_ReturnAddress()) ? real_set(user, vibration) : set_state(real_set, user, vibration);
    }
    static DWORD WINAPI on_get_caps(DWORD user, DWORD flags, XINPUT_CAPABILITIES* caps) {
        return passes_through(_ReturnAddress()) ? real_caps(user, flags, caps) : get_caps(real_caps, user, flags, caps);
    }
    static void WINAPI on_enable(BOOL enable) {
        if (!passes_through(_ReturnAddress())) g_enabled = enable != FALSE;
        real_enable(enable);
    }
    static bool install(HMODULE m) {
        auto target = [m](const char* name) { return reinterpret_cast<void*>(GetProcAddress(m, name)); };
        const bool ok = hooks::hook_function(target("XInputGetState"), reinterpret_cast<void*>(&on_get_state),
                                             reinterpret_cast<void**>(&real_get));
        // A DLL without one of the others just doesn't get that hook; a call can only arrive through its export.
        // XInputGetStateEx: ordinal 100, xinput1_3/1_4 only (SDL reads it: MOLDRISE's Steam Input virtual pad).
        hooks::hook_function(reinterpret_cast<void*>(GetProcAddress(m, MAKEINTRESOURCEA(100))),
                             reinterpret_cast<void*>(&on_get_state_ex), reinterpret_cast<void**>(&real_get_ex));
        hooks::hook_function(target("XInputSetState"), reinterpret_cast<void*>(&on_set_state), reinterpret_cast<void**>(&real_set));
        hooks::hook_function(target("XInputGetCapabilities"), reinterpret_cast<void*>(&on_get_caps), reinterpret_cast<void**>(&real_caps));
        hooks::hook_function(target("XInputEnable"), reinterpret_cast<void*>(&on_enable), reinterpret_cast<void**>(&real_enable));
        return ok;
    }
};

// Watcher thread.
void export_hooks_pass() {
    static bool done[3] = {};
    static const struct {
        const char* dll;
        bool (*install)(HMODULE);
    } dlls[] = {{"xinput1_4.dll", &ExportHooks<0>::install},
                {"xinput1_3.dll", &ExportHooks<1>::install},
                {"xinput9_1_0.dll", &ExportHooks<2>::install}};
    for (int i = 0; i < 3; ++i) {
        HMODULE m = done[i] ? nullptr : GetModuleHandleA(dlls[i].dll);
        if (!m) continue;
        done[i] = true;
        log("xinput: %s exports %s (for calls no import table sees)", dlls[i].dll, dlls[i].install(m) ? "hooked" : "could not be hooked");
    }
}

// No game module imports XInputGetState (by name or ordinal) or XInputGetStateEx: a game that reads XInput then loaded it
// and resolved the functions itself. A module that imports it later is still fine: its translated calls pass through.
// An import from XInputUap only counts as none: Death Stranding imports it (delay-load) but never calls it, and reads
// xinput1_4 through GetProcAddress, which only the export hooks see.
bool resolves_xinput_itself() {
    auto none = [](const char* function) {
        const std::string dll = hooks::source_dll(function);
        return dll.empty() || _stricmp(dll.c_str(), "XINPUTUAP.dll") == 0;
    };
    return none("XInputGetState") && none("XInputGetStateEx");
}

void watch() {
    t_watcher = true;
    // Real controllers are counted through xinput1_4 (the Xbox controller driver), not the DLL the game imports:
    // XInputUap (Windows.Gaming.Input) reported a controller in slot 0 that xinput1_4 didn't (Death Stranding, a
    // Bluetooth Switch Pro controller and no other pad), and the controller was never shown. Its export hooks, if any,
    // pass the watcher's calls straight through.
    GetState_t real = nullptr;
    if (HMODULE x14 = LoadLibraryW(L"xinput1_4.dll")) real = reinterpret_cast<GetState_t>(GetProcAddress(x14, "XInputGetState"));
    if (!real) real = original(g_get_state, "XInputGetState", "xinput1_4.dll");
    if (!real) log("xinput: the real XInputGetState could not be resolved; real controllers count as absent");
    // Protected exes: the protector's import table is filled before the game's first frame; a few passes are enough.
    int import_passes = hooks::inline_mode() ? 5 : 0;
    for (;;) {
        if (import_passes > 0) {
            if (redirect_imports()) import_passes = 0;
            else if (--import_passes == 0) log("xinput: protected exe: no xinput1_4 import slot in the game modules (they import XInput elsewhere)");
        }
        uint32_t mask = 0;
        for (DWORD i = 0; real && i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE s{};
            if (real(i, &s) == ERROR_SUCCESS) mask |= 1u << i;
        }
        if (g_real_mask.exchange(mask) != mask) log("xinput: real XInput controllers in slots 0x%X (bit per slot)", mask);
        if (g_settings.mode == Auto) scan_modules();
        if (!hooks::inline_mode() && (g_settings.export_hooks || resolves_xinput_itself())) export_hooks_pass();
        if (g_settings.trace) trace_pass();
        hooks::verify();  // an overlay may rewrite the game's XInput imports after Gyro4All patched them (Mortal Shell: EOS)
        g_watch_ready = true;
        Sleep(1000);
    }
}

// ------------------------------------------------------------------ game thread

struct Pad {
    SDL_JoystickID id = 0;
    uint64_t physical = 0;
    ULONGLONG next_lookup = 0;
};
Pad g_pad;
ULONGLONG g_seen_since = 0;          // the current pad was first found (grace period before showing it)
std::string g_last_decision;
uint32_t g_rumble_sent = 0;
ULONGLONG g_rumble_refresh = 0;
bool g_watch_started = false;
constexpr ULONGLONG kGraceMs = 2000;
// hid.dll among the imports (no libScePad) only counts while the game may still open the controller: Hogwarts Legacy
// opened the DualSense 15 s after it appeared; Monster Hunter Wilds never opens it and doesn't read it either.
constexpr ULONGLONG kHidImportWaitMs = 30000;
bool g_hid_import_expired = false;

// The SDL gamepad of GyroLib's selected controller (GyroLib opened it; SDL_GetGamepadFromID adds no reference). On Windows
// a Steam Controller can be two, the real one and Steam's virtual pad (host.cpp, join_with_virtual_pad): the virtual one,
// which is what the game reads (long-press blocking and the flick stick's right stick act on it).
SDL_Gamepad* find_pad(gl_context* ctx, gl_sdl* reader, const gl_output& out) {
    static const bool wine = host::under_wine();
    const uint64_t physical = out.physical_id ? out.physical_id : gl_get_selected_device(ctx);
    const ULONGLONG now = GetTickCount64();
    if (g_pad.id && g_pad.physical == physical && now < g_pad.next_lookup)
        if (SDL_Gamepad* pad = SDL_GetGamepadFromID(g_pad.id)) return pad;
    g_pad = {};
    g_pad.next_lookup = now + 500;
    if (!physical) return nullptr;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return nullptr;
    for (int i = 0; i < count; ++i) {
        if (g_pad.id && (wine || !SDL_GetGamepadSteamHandle(SDL_GetGamepadFromID(ids[i])))) continue;
        const uint64_t endpoint = gl_sdl_endpoint_for_instance(reader, ids[i]);
        if (!endpoint) continue;
        for (uint32_t e = 0, n = gl_endpoint_count(ctx); e < n; ++e) {
            gl_endpoint info{};
            if (gl_get_endpoint(ctx, e, &info) == GL_OK && info.id == endpoint && info.physical_id == physical) {
                g_pad.id = ids[i];
                g_pad.physical = physical;
                break;
            }
        }
    }
    SDL_free(ids);
    return g_pad.id ? SDL_GetGamepadFromID(g_pad.id) : nullptr;
}

SHORT axis(SDL_Gamepad* pad, SDL_GamepadAxis a, bool invert) {
    int v = SDL_GetGamepadAxis(pad, a);
    if (invert) v = -v;  // SDL: down is positive; XInput: up is positive
    return SHORT(std::clamp(v, -32768, 32767));
}

BYTE trigger(SDL_Gamepad* pad, SDL_GamepadAxis a) {
    const int v = std::max(0, int(SDL_GetGamepadAxis(pad, a)));
    return BYTE(std::min(255, (v * 255 + 16383) / 32767));
}

// A button as the game gets it: long-press blocking can hold a press back or add a short one (longpress.cpp).
bool button(SDL_Gamepad* pad, SDL_GamepadButton b) {
    const uint32_t bit = 1u << b;
    return (SDL_GetGamepadButton(pad, b) && !(g_hide.load() & bit)) || (g_tap.load() & bit);
}

XINPUT_GAMEPAD read_pad(SDL_Gamepad* pad, bool suppress_right_stick) {
    XINPUT_GAMEPAD g{};
    auto set = [&](bool on, WORD bit) {
        if (on) g.wButtons |= bit;
    };
    // Face buttons: by position (SDL3's south/east/west/north, like an Xbox pad), or swapped A<->B and X<->Y when
    // asked (Nintendo layout: the printed A is the right button). The swap doesn't depend on SDL's button labels, so
    // it also works for DirectInput pads SDL can't identify.
    const SDL_GamepadButton face[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
                                      SDL_GAMEPAD_BUTTON_NORTH};
    const WORD by_position[] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y};
    const WORD swapped[] = {XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_X};
    for (int i = 0; i < 4; ++i)
        set(button(pad, face[i]), g_settings.nintendo_labels ? swapped[i] : by_position[i]);
    set(button(pad, SDL_GAMEPAD_BUTTON_BACK), XINPUT_GAMEPAD_BACK);
    if (g_settings.touchpad_back) set(button(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD), XINPUT_GAMEPAD_BACK);
    set(button(pad, SDL_GAMEPAD_BUTTON_START), XINPUT_GAMEPAD_START);
    set(button(pad, SDL_GAMEPAD_BUTTON_GUIDE), kGuide);
    set(button(pad, SDL_GAMEPAD_BUTTON_LEFT_STICK), XINPUT_GAMEPAD_LEFT_THUMB);
    set(button(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK), XINPUT_GAMEPAD_RIGHT_THUMB);
    set(button(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), XINPUT_GAMEPAD_LEFT_SHOULDER);
    set(button(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), XINPUT_GAMEPAD_RIGHT_SHOULDER);
    set(button(pad, SDL_GAMEPAD_BUTTON_DPAD_UP), XINPUT_GAMEPAD_DPAD_UP);
    set(button(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN), XINPUT_GAMEPAD_DPAD_DOWN);
    set(button(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT), XINPUT_GAMEPAD_DPAD_LEFT);
    set(button(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT), XINPUT_GAMEPAD_DPAD_RIGHT);
    g.bLeftTrigger = trigger(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    g.bRightTrigger = trigger(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    g.sThumbLX = axis(pad, SDL_GAMEPAD_AXIS_LEFTX, false);
    g.sThumbLY = axis(pad, SDL_GAMEPAD_AXIS_LEFTY, true);
    if (!suppress_right_stick) {  // GyroLib's flick stick or the stick camera owns the right stick (not its click)
        g.sThumbRX = axis(pad, SDL_GAMEPAD_AXIS_RIGHTX, false);
        g.sThumbRY = axis(pad, SDL_GAMEPAD_AXIS_RIGHTY, true);
    }
    return g;
}

std::wstring widen(const std::string& text) {
    std::wstring out(text.size(), L' ');
    out.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()))));
    return out;
}

std::wstring stopped_notice(const std::string& reason) {
    if (reason == kAlreadyXbox) return notice::text<notice::Id::XInputStoppedXbox>();
    if (reason == kSteamInput) return notice::text<notice::Id::XInputStoppedSteam>();
    if (reason == kRealPad) return notice::text<notice::Id::XInputStoppedRealPad>();
    if (reason == kNoSlot) return notice::text<notice::Id::XInputStoppedNoSlot>();
    return notice::text<notice::Id::XInputStopped>(widen(reason));  // the game's own controller access (native_sign)
}

void stop_rumble(SDL_Gamepad* pad) {
    if (g_rumble_sent && pad) SDL_RumbleGamepad(pad, 0, 0, 0);
    g_rumble_sent = 0;
}

}  // namespace

bool sony_library() { return g_native[Sony]; }

bool sony_hid_import_only() { return g_native[Sony] && !g_sony_library; }

bool translates() { return g_settings.mode != Off; }

bool right_stick_pushed() {
    std::lock_guard lock(g_mutex);
    const int quarter = 32767 / 4;
    return g_exposed && (std::abs(g_state.Gamepad.sThumbRX) > quarter || std::abs(g_state.Gamepad.sThumbRY) > quarter);
}

bool shown_slot(uint32_t& slot) {
    std::lock_guard lock(g_mutex);
    if (!g_exposed) return false;
    slot = g_slot;
    return true;
}

bool shown_buttons(uint16_t& buttons) {
    std::lock_guard lock(g_mutex);
    if (!g_exposed || !g_enabled) return false;
    buttons = g_state.Gamepad.wButtons;
    return true;
}

void listed_as_xinput(uint16_t vendor, uint16_t product, bool wait) {
    if (g_listed.exchange(uint32_t(vendor) << 16 | product) != (uint32_t(vendor) << 16 | product))
        log("xinput: the game lists controller %04X:%04X as an XInput device itself", vendor, product);
    {
        std::lock_guard lock(g_mutex);
        if (!g_exposed) g_listed_pending = true;
    }
    if (!wait) return;
    // The game asks XInputGetCapabilities right after its check, once (Battlefield 4's device constructor): wait for
    // the frame (on another thread, Frostbite) to show the controller, so that answer is "connected".
    const ULONGLONG until = GetTickCount64() + 1000;
    for (;;) {
        {
            std::lock_guard lock(g_mutex);
            if (g_exposed) break;
        }
        if (GetTickCount64() > until) {
            log("xinput: controller %04X:%04X not shown within 1 s of the game listing it", vendor, product);
            break;
        }
        Sleep(5);
    }
}

// Engines may only check empty XInput slots again after WM_DEVICECHANGE (UE: XInputInterface's
// bNeedsControllerStateUpdate), so tell the game's windows when our controller appears or goes: this thread's (the game
// thread), else every visible top-level window of the process (Frostbite runs the frame on Gyro4All's own thread, which
// owns none; hidden ones such as SDL's are left out there).
BOOL CALLBACK post_device_change(HWND hwnd, LPARAM param) {
    auto* posted = reinterpret_cast<std::pair<int, bool>*>(param);  // count, whole process
    if (posted->second) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd)) return TRUE;
    }
    wchar_t cls[64];
    const wchar_t* wanted = g_settings.window_class;
    if ((!wanted || (GetClassNameW(hwnd, cls, 64) && std::wcscmp(cls, wanted) == 0)) &&
        PostMessageW(hwnd, WM_DEVICECHANGE, 0x0007 /* DBT_DEVNODES_CHANGED */, 0))
        ++posted->first;
    return TRUE;
}

void announce_device_change() {
    std::pair<int, bool> posted{0, false};
    EnumThreadWindows(GetCurrentThreadId(), &post_device_change, reinterpret_cast<LPARAM>(&posted));
    if (!posted.first) {
        posted.second = true;
        EnumWindows(&post_device_change, reinterpret_cast<LPARAM>(&posted));
    }
    log("xinput: WM_DEVICECHANGE posted to %d game window(s)%s", posted.first, posted.second ? " of the process" : "");
}

// XInput=2 for games that read gamepads through Windows.Gaming.Input first (Settings::refuse_wgi, Unity 6's player):
// activating one of its classes fails as if the API weren't there, so the game falls back to XInput and reads the Xbox
// controller shown to it (MODLOG 2026-11-11). Only the game modules' imports are patched; other Windows Runtime classes
// pass.
using RoGetActivationFactory_t = HRESULT(WINAPI*)(void* class_id, REFIID iid, void** factory);
using RoActivateInstance_t = HRESULT(WINAPI*)(void* class_id, void** instance);
using WindowsGetStringRawBuffer_t = PCWSTR(WINAPI*)(void* string, UINT32* length);
RoGetActivationFactory_t g_ro_get_factory = nullptr;
RoActivateInstance_t g_ro_activate = nullptr;
constexpr HRESULT kClassNotRegistered = HRESULT(0x80040154);  // REGDB_E_CLASSNOTREG

bool refused_class(void* class_id) {
    // combase.dll is loaded by then: the game is activating a Windows Runtime class through it.
    static const auto raw = [] {
        HMODULE combase = GetModuleHandleW(L"combase.dll");
        return combase ? reinterpret_cast<WindowsGetStringRawBuffer_t>(GetProcAddress(combase, "WindowsGetStringRawBuffer")) : nullptr;
    }();
    if (!raw || !class_id) return false;
    UINT32 length = 0;
    const PCWSTR text = raw(class_id, &length);
    constexpr wchar_t kPrefix[] = L"Windows.Gaming.Input.";
    constexpr UINT32 kLength = UINT32(std::size(kPrefix) - 1);
    if (!text || length < kLength || wcsncmp(text, kPrefix, kLength) != 0) return false;
    static std::atomic<int> logs{0};
    if (logs.fetch_add(1) < 4) log("xinput: XInput=2: the game's Windows.Gaming.Input class %ls refused (it falls back to XInput)", text);
    return true;
}

HRESULT WINAPI hk_ro_get_factory(void* class_id, REFIID iid, void** factory) {
    if (refused_class(class_id)) {
        if (factory) *factory = nullptr;
        return kClassNotRegistered;
    }
    return g_ro_get_factory ? g_ro_get_factory(class_id, iid, factory) : kClassNotRegistered;
}

HRESULT WINAPI hk_ro_activate(void* class_id, void** instance) {
    if (refused_class(class_id)) {
        if (instance) *instance = nullptr;
        return kClassNotRegistered;
    }
    return g_ro_activate ? g_ro_activate(class_id, instance) : kClassNotRegistered;
}

void install(const Settings& settings) {
    g_settings = settings;
    const char* modes[] = {"off", "auto", "always"};
    g_settings.mode = std::clamp(g_settings.mode, 0, 2);
    log("settings: XInput=%d (%s) XInputNintendoLabels=%d XInputTouchpadBack=%d", g_settings.mode, modes[g_settings.mode],
        g_settings.nintendo_labels ? 1 : 0, g_settings.touchpad_back ? 1 : 0);
    if (g_settings.mode == Off) return;
    // Games that take XInput controllers from DirectInput's list and WMI (IsXInputDevice): every HID game controller
    // passes their check (xinput_wmi.cpp).
    install_wmi(g_settings.mode == Always);
    if (hooks::inline_mode()) {
        // Protected exe: no import slots, so inline hooks on the exports of the XInput DLLs games link against. All
        // three are loaded here, so a later load returns the hooked module: xinput9_1_0 (Battlefield 4 imports it; its
        // imports are resolved by the protector, possibly after Gyro4All), xinput1_3 if the system has it (DirectX
        // redistributable; Titanfall 2's inputsystem.dll loads it at run time) and xinput1_4 (Mass Effect LE), whose
        // hooks let GyroLib's SDL through to the real controllers (hk14_*).
        // XInputGetStateEx is exported by ordinal only, and only by xinput1_3/1_4: not hooked here.
        LoadLibraryW(L"xinput9_1_0.dll");
        LoadLibraryW(L"xinput1_3.dll");
        LoadLibraryW(L"xinput1_4.dll");
        bool any = false;
        for (const char* dll : {"xinput9_1_0.dll", "xinput1_3.dll"}) {
            if (!GetModuleHandleA(dll)) continue;
            any = hooks::add(dll, "XInputGetState", reinterpret_cast<void*>(&hk_get_state), reinterpret_cast<void**>(&g_get_state)) || any;
            hooks::add(dll, "XInputSetState", reinterpret_cast<void*>(&hk_set_state), reinterpret_cast<void**>(&g_set_state));
            hooks::add(dll, "XInputGetCapabilities", reinterpret_cast<void*>(&hk_get_caps), reinterpret_cast<void**>(&g_get_caps));
            hooks::add(dll, "XInputEnable", reinterpret_cast<void*>(&hk_enable), reinterpret_cast<void**>(&g_enable));
            if (GetProcAddress(GetModuleHandleA(dll), "XInputGetKeystroke"))  // not in xinput9_1_0
                hooks::add(dll, "XInputGetKeystroke", reinterpret_cast<void*>(&hk_get_keystroke),
                           reinterpret_cast<void**>(&g_get_keystroke));
        }
        bool any14 = false;
        if (GetModuleHandleA("xinput1_4.dll")) {
            any14 = hooks::add("xinput1_4.dll", "XInputGetState", reinterpret_cast<void*>(&hk14_get_state),
                               reinterpret_cast<void**>(&g14_get_state));
            hooks::add("xinput1_4.dll", "XInputSetState", reinterpret_cast<void*>(&hk14_set_state), reinterpret_cast<void**>(&g14_set_state));
            hooks::add("xinput1_4.dll", "XInputGetCapabilities", reinterpret_cast<void*>(&hk14_get_caps),
                       reinterpret_cast<void**>(&g14_get_caps));
            hooks::add("xinput1_4.dll", "XInputEnable", reinterpret_cast<void*>(&hk14_enable), reinterpret_cast<void**>(&g14_enable));
        }
        if (!any && !any14) {
            log("xinput: not available for this game (protected exe, no XInput DLL could be hooked); XInput translation off");
            g_settings.mode = Off;
            return;
        }
        log("xinput: protected exe: XInputGetState hooked inline (%s%s%s)", any ? "xinput9_1_0/xinput1_3" : "",
            any && any14 ? ", " : "", any14 ? "xinput1_4 with GyroLib's calls passed through" : "");
        nativepad::refuse_pads(g_settings.mode == Always);
        dinputpad::refuse_pads(g_settings.mode == Always);
        if (g_settings.mode == Always)
            log("xinput: XInput=2: the game's own access to PlayStation/Nintendo controllers is refused; it only gets the Xbox controller");
        if (g_settings.mode == Auto) dinputpad::on_read(&di_read);
        return;
    }
    bool any = hooks::add(nullptr, "XInputGetState", reinterpret_cast<void*>(&hk_get_state), reinterpret_cast<void**>(&g_get_state));
    hooks::add(nullptr, "XInputSetState", reinterpret_cast<void*>(&hk_set_state), reinterpret_cast<void**>(&g_set_state));
    hooks::add(nullptr, "XInputGetCapabilities", reinterpret_cast<void*>(&hk_get_caps), reinterpret_cast<void**>(&g_get_caps));
    hooks::add(nullptr, "XInputEnable", reinterpret_cast<void*>(&hk_enable), reinterpret_cast<void**>(&g_enable));
    hooks::add(nullptr, "XInputGetKeystroke", reinterpret_cast<void*>(&hk_get_keystroke), reinterpret_cast<void**>(&g_get_keystroke));
    // The Windows SDK's xinput.lib imports by ordinal; xinput1_3 and xinput1_4 share these ordinals (xinput9_1_0 has
    // other ones, but exports everything by name and has no XInputGetStateEx or XInputGetKeystroke).
    for (const char* dll : {"xinput1_4.dll", "xinput1_3.dll"}) {
        any = hooks::add_ordinal(dll, 2, "XInputGetState", reinterpret_cast<void*>(&hk_get_state), reinterpret_cast<void**>(&g_get_state)) || any;
        hooks::add_ordinal(dll, 3, "XInputSetState", reinterpret_cast<void*>(&hk_set_state), reinterpret_cast<void**>(&g_set_state));
        hooks::add_ordinal(dll, 4, "XInputGetCapabilities", reinterpret_cast<void*>(&hk_get_caps), reinterpret_cast<void**>(&g_get_caps));
        hooks::add_ordinal(dll, 5, "XInputEnable", reinterpret_cast<void*>(&hk_enable), reinterpret_cast<void**>(&g_enable));
        hooks::add_ordinal(dll, 8, "XInputGetKeystroke", reinterpret_cast<void*>(&hk_get_keystroke),
                           reinterpret_cast<void**>(&g_get_keystroke));
        hooks::add_ordinal(dll, 100, "XInputGetStateEx", reinterpret_cast<void*>(&hk_get_state_ex), reinterpret_cast<void**>(&g_get_state_ex));
    }
    log("xinput: XInputGetState hook %s (%s)", any ? "installed" : "registered, no game module imports it yet",
        any ? hooks::source_dll("XInputGetState").c_str() : "patched when a module that imports it loads");
    // Auto watches how the game reads controllers; XInput=2 keeps it from reading them itself (HID devices, also
    // through Sony's pad library DLL: nativepad.cpp; and Raw Input for game controllers).
    hooks::add(nullptr, "RegisterRawInputDevices", reinterpret_cast<void*>(&hk_register_raw), reinterpret_cast<void**>(&g_register_raw));
    hooks::add(nullptr, "GetRawInputData", reinterpret_cast<void*>(&hk_get_raw_data), reinterpret_cast<void**>(&g_get_raw_data));
    hooks::add(nullptr, "GetRawInputBuffer", reinterpret_cast<void*>(&hk_get_raw_buffer), reinterpret_cast<void**>(&g_get_raw_buffer));
    nativepad::refuse_pads(g_settings.mode == Always);
    dinputpad::refuse_pads(g_settings.mode == Always);
    if (g_settings.mode == Always)
        log("xinput: XInput=2: the game's own access to PlayStation/Nintendo controllers is refused; it only gets the Xbox controller");
    if (g_settings.mode == Always && g_settings.refuse_wgi) {
        hooks::add(nullptr, "RoGetActivationFactory", reinterpret_cast<void*>(&hk_ro_get_factory),
                   reinterpret_cast<void**>(&g_ro_get_factory));
        hooks::add(nullptr, "RoActivateInstance", reinterpret_cast<void*>(&hk_ro_activate), reinterpret_cast<void**>(&g_ro_activate));
        log("xinput: XInput=2: the game's Windows.Gaming.Input classes will be refused (it falls back to XInput)");
    }
    if (g_settings.mode == Auto) {
        dinputpad::on_read(&di_read);
        check_imports();
    }
}

SDL_Gamepad* selected_gamepad(gl_context* ctx, gl_sdl* reader, const gl_output& out) { return find_pad(ctx, reader, out); }

void set_neutral(bool neutral) { g_neutral = neutral; }

// A changed deflection must come with a new packet number: games that skip a state whose packet number didn't change
// (id Tech 5) otherwise keep turning with the last deflection they took (MODLOG 2026-10-19).
void set_stick(float x, float y) {
    const bool changed = g_stick_x.exchange(x, std::memory_order_relaxed) != x;
    if (g_stick_y.exchange(y, std::memory_order_relaxed) != y || changed) ++g_mask_changes;
}

void set_menu_chord(bool enabled) { g_chord_enabled.store(enabled, std::memory_order_relaxed); }

bool set_buttons(SDL_Gamepad* pad, uint32_t hide, uint32_t tap) {
    if (g_hide.exchange(hide) != hide) ++g_mask_changes;
    if (g_tap.exchange(tap) != tap) ++g_mask_changes;
    // The selected pad is itself a real XInput controller (an Xbox pad, or Steam Input's virtual one) that the game
    // polls: the same filter works on what XInputGetState returns.
    bool real = false;
    if (g_settings.mode != Off && pad && g_game_polls && g_real_mask) {
        const SDL_GamepadType type = SDL_GetGamepadType(pad);
        real = type == SDL_GAMEPAD_TYPE_XBOX360 || type == SDL_GAMEPAD_TYPE_XBOXONE || SDL_GetGamepadSteamHandle(pad);
    }
    {
        std::lock_guard lock(g_mutex);
        if (real && g_exposed) real = false;
    }
    if (g_real_filter.exchange(real) != real)
        log("xinput: long-press blocking %s the real XInput controller", real ? "available for" : "no longer applied to");
    return real;
}

void set_real_stick_hidden(bool hidden) {
    if (g_real_stick_hide.exchange(hidden) == hidden) return;
    ++g_mask_changes;
    log("xinput: right stick %s the real XInput controller (flick stick)", hidden ? "hidden from" : "given back to");
}

// The Sony sign for a PlayStation controller: Sony's pad library itself, the game having opened a PlayStation HID
// device (also as part of an enumeration: the library is at work), or hid.dll imported and the wait not over.
bool sony_sign_holds(ULONGLONG now) {
    if (g_sony_library || nativepad::opened_vendor(0x054C)) {
        if (g_hid_import_expired) {
            g_hid_import_expired = false;
            log("xinput: the game opened a PlayStation controller's HID device: its own PlayStation support is back");
        }
        return true;
    }
    if (now - g_seen_since < kHidImportWaitMs) return true;
    if (!g_hid_import_expired) {
        g_hid_import_expired = true;
        log("xinput: the game imports the HID library but hasn't opened a PlayStation controller in %llu s: it doesn't "
            "read it itself",
            kHidImportWaitMs / 1000);
    }
    return false;
}

bool frame(gl_context* ctx, gl_sdl* reader, const gl_output& out, bool suppress_right, bool steam_input) {
    if (g_settings.mode == Off) return false;
    if (!g_watch_started) {
        g_watch_started = true;
        g_our_sdl = static_cast<HMODULE>(gl_runtime_sdl_handle());
        std::thread(watch).detach();
    }
    const ULONGLONG now = GetTickCount64();
    SDL_Gamepad* pad = find_pad(ctx, reader, out);
    if (!pad) g_seen_since = 0;
    else if (!g_seen_since) g_seen_since = now;
    static uint64_t steam_physical = 0;  // the controller Steam Input had this session
    if (steam_input && g_pad.physical) steam_physical = g_pad.physical;
    steam_input = steam_input || (steam_physical && g_pad.physical == steam_physical);

    // Why the pad is not shown to the game ("" = it is).
    std::string reason;
    uint32_t free_slots = ~g_real_mask.load() & 0xF;
    // The DualShock 4 identity Gyro4All learned was rejected too: the game has no use for the DualSense, whatever else
    // it reads controllers with (RE7: DirectInput).
    const bool rejected = nativepad::learned_ds4_rejected();
    // A DualSense the game's Sony library closed unread: the game doesn't read it, whatever else it creates (RE8:
    // DirectInput too), so it is translated this session, as learn_dualsense's notice says.
    const bool ignored = pad && SDL_GetGamepadVendor(pad) == 0x054C && nativepad::dualsense_ignored();
    // The game lists this controller as XInput itself (an engine module made its device check say so): what it opened
    // through DirectInput or HID was only that check, it reads the controller through XInput.
    // Or the engine module knows that the game reads controllers through XInput only.
    const bool listed = pad && (g_settings.xinput_only ||
                                g_listed.load() == (uint32_t(SDL_GetGamepadVendor(pad)) << 16 | SDL_GetGamepadProduct(pad)));
    if (!pad) {
        reason = kNoController;
    } else if (const SDL_GamepadType type = SDL_GetGamepadType(pad);
               type == SDL_GAMEPAD_TYPE_XBOX360 || type == SDL_GAMEPAD_TYPE_XBOXONE) {
        reason = kAlreadyXbox;
    } else if (steam_input || SDL_GetGamepadSteamHandle(pad)) {
        reason = kSteamInput;
    } else if (!g_watch_ready) {
        reason = "waiting for the first XInput check";
    } else if (g_real_mask) {  // also with XInput=2: the same pad through a remapper would act twice
        reason = kRealPad;
    } else if (g_settings.mode == Auto && g_native[Any] && !rejected && !ignored && !listed) {
        reason = native_reason(Any);
    } else if (g_settings.mode == Auto && g_native[Sony] && SDL_GetGamepadVendor(pad) == 0x054C &&
               !nativepad::dualsense_ignored() && !rejected && !listed && sony_sign_holds(now)) {
        // A PlayStation controller; other controllers are translated, and so is a DualSense the game's Sony library
        // closed unread (it only knows the DualShock 4: from the next start the DualSense is shown to it as one).
        reason = native_reason(Sony);
    } else if (!free_slots) {
        reason = kNoSlot;
    } else if (g_settings.mode == Auto && !g_native[Sony] && !listed && !ignored && !rejected) {
        // The game opening the controller's HID device: not with a Sony library, whose enumeration opens every HID
        // device (Mortal Shell opens keyboards and lighting controllers for reading too), and not when it closed the
        // DualSense again unread (DirectInput's enumeration in a game that only reads XInput: Titanfall 2).
        if (const uint16_t vendor = SDL_GetGamepadVendor(pad); nativepad::opened_vendor(vendor)) {
            native_sign("it opens the controller's HID device itself (vendor " + std::to_string(vendor) + ")");
            reason = native_reason(Any);
        }
    }
    if (reason.empty() && !listed && now - g_seen_since < kGraceMs)
        reason = "waiting for the game to start reading controllers";
    const bool show = reason.empty();
    // No controller for a while: the HID device plugged in is none that GyroLib uses (a flight stick, pedals).
    constexpr ULONGLONG kNoPadMs = 5000;
    static ULONGLONG no_pad_since = 0;
    if (pad) no_pad_since = 0;
    else if (!no_pad_since) no_pad_since = now;
    g_pad_refused = pad ? !show && reason.rfind("waiting", 0) != 0 : now - no_pad_since >= kNoPadMs;

    // State for the game: neutral while GyroLib's panel has the controller (set_neutral).
    XINPUT_GAMEPAD g{};
    if (show && !g_neutral) g = read_pad(pad, out.suppress_native_right_stick != 0 || suppress_right);

    // Diagnostics: every 10 s while shown, the range of each stick axis given to the game (before the gyro's stick)
    // and the largest gyro stick added, to tell a stick that doesn't rest at 0 from the gyro's share; the buttons
    // pressed and the game's XInputGetState calls per slot, to tell a game that never asks for our slot (it keeps its
    // own list of connected pads) from one that gets the controller and ignores it.
    if (show) {
        constexpr int kQuietRange = 1000;  // a stick axis's range in 10 s that still counts as at rest
        constexpr ULONGLONG kActiveEveryMs = 60000;  // a report while playing at most this often
        static SHORT lo[4] = {}, hi[4] = {};
        static float gyro_max = 0;
        static WORD buttons = 0;
        static ULONGLONG next = 0;
        const SHORT v[4] = {g.sThumbLX, g.sThumbLY, g.sThumbRX, g.sThumbRY};
        for (int i = 0; i < 4; ++i) {
            lo[i] = std::min(lo[i], v[i]);
            hi[i] = std::max(hi[i], v[i]);
        }
        gyro_max = std::max({gyro_max, std::abs(g_stick_x.load()), std::abs(g_stick_y.load())});
        buttons |= g.wButtons;
        if (now >= next) {
            uint32_t polls[4];
            for (int i = 0; i < 4; ++i) polls[i] = g_polls[i].exchange(0);
            const uint32_t ours = g_polls_ours.exchange(0);
            // The first report, the game starting or stopping to ask for our slot (at once), and otherwise at most one
            // a minute, only when something happened: a stick out of rest, a button or the gyro's stick (a line every
            // 10 s, quiet or in play, filled the log).
            static bool logged = false, asked = false;
            static ULONGLONG last = 0;
            bool moved = buttons != 0 || gyro_max > 0;
            for (int i = 0; i < 4; ++i) moved = moved || hi[i] - lo[i] > kQuietRange;
            const bool asks = ours > 0;
            if (next && (!logged || asks != asked || (moved && now - last >= kActiveEveryMs))) {
                logged = true;
                asked = asks;
                last = now;
                log("xinput: sticks in the last 10 s LX %d..%d LY %d..%d RX %d..%d RY %d..%d (now RX %d RY %d), gyro "
                    "stick up to %.2f, buttons 0x%04X; game polls per slot %u/%u/%u/%u (%u answered with controller %lu)",
                    lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], lo[3], hi[3], g.sThumbRX, g.sThumbRY, gyro_max, buttons,
                    polls[0], polls[1], polls[2], polls[3], ours, g_slot);
            }
            next = now + 10000;
            for (int i = 0; i < 4; ++i) lo[i] = hi[i] = v[i];
            gyro_max = 0;
            buttons = 0;
        }
    }

    bool was_shown = false;
    DWORD slot = 0;
    {
        std::lock_guard lock(g_mutex);
        was_shown = g_exposed;
        if (show && (!g_exposed || !(free_slots & (1u << g_slot)))) {
            DWORD first = 0;
            while (!(free_slots & (1u << first))) ++first;
            g_slot = first;
        }
        g_exposed = show;
        if (listed && (show || reason.rfind("waiting", 0) != 0)) g_listed_pending = false;  // decided
        if (show && std::memcmp(&g, &g_state.Gamepad, sizeof g) != 0) {
            g_state.Gamepad = g;
            ++g_state.dwPacketNumber;
        }
        if (!show) g_rumble = 0;
        slot = g_slot;
    }

    // Rumble: XInput keeps a motor speed until changed, SDL rumbles for a duration: refresh while nonzero.
    const uint32_t want = show && g_enabled ? g_rumble.load() : 0;
    if (show && (want != g_rumble_sent || (want && now >= g_rumble_refresh))) {
        SDL_RumbleGamepad(pad, Uint16(want >> 16), Uint16(want & 0xFFFF), want ? 1000 : 0);
        g_rumble_sent = want;
        g_rumble_refresh = now + 500;
    } else if (!show) {
        stop_rumble(pad);
    }

    // Log every decision change; notices only when the game gains or loses the controller.
    const std::string decision = show ? "shown as XInput controller " + std::to_string(slot) : "not shown: " + reason;
    if (decision != g_last_decision && reason.rfind("waiting", 0) != 0) {
        g_last_decision = decision;
        log("xinput: %s%s%s", pad ? SDL_GetGamepadName(pad) : "", pad ? " " : "", decision.c_str());
    }
    if (show != was_shown) {
        announce_device_change();
        if (g_settings.controllers_changed) g_settings.controllers_changed();
        if (show)
            notify::show(notice::text<notice::Id::XInputShown>(), 6);
        else if (pad && reason != kNoController)
            notify::show(stopped_notice(reason), 10);
    }
    return show;
}

uintptr_t last_state_buffer(bool& on_stack) {
    on_stack = g_state_on_stack.load(std::memory_order_relaxed);
    return g_state_buffer.load(std::memory_order_relaxed);
}

uintptr_t last_raw_input_buffer(bool& on_stack) {
    on_stack = g_raw_on_stack.load(std::memory_order_relaxed);
    return g_raw_buffer.load(std::memory_order_relaxed);
}

}  // namespace gyro4all::xinput
