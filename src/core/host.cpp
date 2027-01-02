// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "host.hpp"

#include "deps.hpp"
#include "engine.hpp"
#include "fov.hpp"
#include "gyrolib_file.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "menu_chord_filter.hpp"
#include "menu_chord.hpp"
#include "longpress.hpp"
#include "com.hpp"
#include "dinputpad.hpp"
#include "steammouse.hpp"
#include "stick_camera.hpp"
#include "moment_log.hpp"
#include "probe_key.hpp"
#include "stick_fallback.hpp"
#include "nativepad.hpp"
#include "notice_text.hpp"
#include "notify.hpp"
#include "overlay.hpp"
#include "panel_host.hpp"
#include "perf.hpp"
#include "profile_trigger.hpp"
#include "sensor_pacer.hpp"
#include "settings.hpp"
#include "settings_text.hpp"
#include "thread_value.hpp"
#include "trigger_trace.hpp"
#include "util.hpp"
#include "crashlog.hpp"
#include "writewatch.hpp"
#include "wgipad.hpp"
#include "xinput.hpp"
#include "zoom.hpp"

#include <windows.h>

#include <SDL3/SDL.h>
#include <gyrolib/gyrolib.hpp>
#include <gyrolib/overlay.h>
#include <gyrolib/steam.h>
#include <gyrolib/version.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <exception>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The engine-neutral frame: GyroLib (settings, SDL reader, panel), the controller shown to the game (XInput, native
// pad), the gate that decides when the gyro may turn the camera, and the status line. The engine module (Engine, see
// engine.hpp) reads the scene and turns the view.
namespace gyro4all {
namespace {

Engine* g_engine = nullptr;

// Never destroyed: at exit their destructors ran in winmm.dll's unload, after gyrolib.dll and SDL3.dll had unloaded and
// the other threads were gone, and never returned, so the game's process stayed (Proton: Steam showed it running).
std::optional<gyrolib::Context>& g_gyro = *new std::optional<gyrolib::Context>;
std::optional<gyrolib::SdlInput>& g_input = *new std::optional<gyrolib::SdlInput>;
// GyroLib's bridge to the game's own Steam Input (steam_api64.dll, already initialized and updated by the game): the
// gyro of a controller Steam Input hides from SDL, when the game reads Steam Input itself and Steam makes no virtual
// pad for GyroLib's isolated reader (Monster Hunter Wilds). Created once the game has loaded steam_api64.dll.
gl_steam_runtime* g_steam = nullptr;
uint64_t g_steam_frame = 0;
// The game's Steam API DLL (x86 games: steam_api.dll).
#if defined(_M_X64)
#define G4A_STEAM_API "steam_api64.dll"
#else
#define G4A_STEAM_API "steam_api.dll"
#endif
ULONGLONG g_next_steam_check = 0;
bool g_failed = false;

ULONGLONG g_next_status = 0, g_next_ini_check = 0;
constexpr ULONGLONG kStatusMs = 30000;  // the status block's interval in the log
FILETIME g_ini_time{};
double g_applied_yaw = 0, g_applied_pitch = 0;
StickFallback g_stick_fallback;  // the gyro as right-stick input while the game undoes its camera writes
bool g_applied_this_frame = false;
bool g_stick_suppression = false;  // GL_HOST_NATIVE_STICK_SUPPRESSION declared (xinput.cpp or nativepad.cpp can do it)
bool g_fallback_test = false;      // StickFallbackTest=1: the stick fallback forced on every other minute
ProbeKey g_mark_key;               // MarkKey=: logs the last seconds of the gyro's turns (moment_log.hpp)
bool g_mark_down = false;
MomentLog g_moments;
bool g_fallback_off = false;       // StickFallback=0: the gyro never goes to the game as right-stick input
bool g_native_flick = false;       // NativeFlickStick=1: flick stick through the game's own PlayStation reports too
// Stick camera (StickCamera=1, stick_camera.hpp): the right stick's turn written like the gyro's, while the game reads a
// centred right stick. Its Stick* values are read again when Gyro4All.ini or the game's profile is saved.
bool g_stick_camera_on = false;
StickCamera g_stick_camera;
std::string g_stick_camera_state;  // this frame's state for the status line ("" = off)
// Sensor-time pacing (SensorPacing=1, sensor_pacer.hpp): each frame gets the motion of its own length, not whatever
// reports SDL read at gl_update. Read again when Gyro4All.ini or the game's profile is saved.
SensorPacer g_pacer;
// The endpoint GyroLib's output came from at the last update (0 = none yet). The sample observer sees every endpoint's
// samples: under Steam Input the same controller also comes through Steam (stamped on arrival, the host clock) beside
// SDL (the sensor's clock), one Steam sample per frame between SDL's. Mixed into the pacer, the two clocks broke its
// timeline and DOOM: The Dark Ages turned exactly 5 times too far (MODLOG 2026-12-02). Only this endpoint's samples are
// paced, counted and traced.
uint64_t g_motion_endpoint = 0;
// Zoom compensation (zoom.hpp, GyroLib's Adapt to Zoom): ZoomStrength= for every FOV source, and manual zoom levels for
// games whose FOV the engine can't report. Read again when Gyro4All.ini or the game's profile is saved.
struct ZoomSettings {
    double strength = 1;             // ZoomStrength= / 100
    bool manual_only = false;        // ZoomSource=Manual: the levels even where the engine reports the game's FOV
    double reference = 90;           // manual zoom's unzoomed horizontal FOV (ZoomReferenceFOV=, 90 when unset)
    std::vector<double> levels;      // ZoomLevelsFOV=, horizontal degrees
    int aim = -1, cycle = -1;        // ZoomAimButton=, ZoomCycleButton= (parse_button; -1 = none)
    std::vector<int> reset;          // ZoomResetButtons=
    uint64_t ramp_ns = 150'000'000;  // ZoomRampMs=
};
ZoomSettings g_zoom;
ZoomLevels g_zoom_levels;
ZoomRamp g_zoom_ramp;
// This frame's FOV report, for the status line (view 0 = none).
struct ZoomReport {
    const char* source = "";
    uint32_t view = 0;
    double current = 0, reference = 0, scale = 1;
    bool vertical = false;
} g_zoom_report;
ZoomHold g_zoom_hold;
uint64_t g_zoom_held = 0;  // frames since the last status block that took the FOVs of an earlier one
bool manual_zoom() { return g_zoom.aim >= 0 && !g_zoom.levels.empty(); }
FILETIME g_mod_ini_time{}, g_profile_ini_time{};
// StickCameraPassButtons: held longer than kPassMs, the right stick goes to the game (a weapon wheel on R1).
std::vector<int> g_pass_buttons;
constexpr uint64_t kPassMs = 200;
// GyroOffButtons: held for GyroOffHoldMs (0 = at once), the gyro doesn't turn the camera until they are released (a weapon wheel the
// game opens on a held button while it keeps the camera's writes: Zombie Army 4's triangle). Decided from last frame's
// buttons, like the sensitivity profiles.
std::vector<int> g_off_buttons;
int g_off_hold_ms = 200;
bool g_off_held = false;
bool g_long_press = false;         // GL_HOST_LONG_PRESS_BLOCKING declared (longpress.cpp, applied by xinput/nativepad)
std::vector<uint32_t> g_registered;  // engine view ids registered with GyroLib (tabs in the panel)
// Mouse look (Raw Input reaching the game's main thread): counts like the right stick for the engine's camera checks.
std::atomic<ULONGLONG> g_mouse_moved_at{0};

// Camera recenter (GyroLib's camera.recenter_button, Off until the player binds a button in the panel). Offered while
// the engine can level the active view (Engine::recenter_support); withdrawn while a view it can't level is active,
// which also hides the setting in the panel. GyroLib calls the step callback inside gl_update; the fractions are
// combined and applied after the gyro delta. Custom cameras are best effort (their level may not be 0).
bool g_recenter_supported = false;
bool g_panel_busy = false;    // Gyro4All's or GyroLib's panel is open (host::panel_open)
bool g_stick_hidden = false;  // the game doesn't see the right stick now (host::stick_hidden)
bool g_recenter_final = false;   // the engine said No for g_recenter_view: not asked again until the view changes
uint32_t g_recenter_view = 0;    // view the support was last decided for
double g_recenter_fraction = 0;  // fraction of the remaining pitch to remove this frame

void GL_CALL on_recenter_step(void*, double fraction) {
    g_recenter_fraction = 1 - (1 - g_recenter_fraction) * (1 - std::clamp(fraction, 0.0, 1.0));
}

// Sensitivity profiles (ADS, ALT_ADS, OTHER): extra GyroLib views (tabs in the panel, inheriting the default view's
// settings) that replace the default view's settings while their button is held (Hold) or after it is pressed (Toggle).
// Only in the default view (id 1): other camera views (vehicles) keep their own tab. The engine still turns the default
// view. A Toggle profile turns off when gameplay is interrupted (no default view, pause, cursor, panel, focus), since
// Gyro4All can't read the game's own aim state. All are off by default: a profile needs both its button and its mode in
// Gyro4All.ini; until then its tab is labelled "<label> - disabled" (in the panel's language) and says how to enable it.
struct Profile {
    uint32_t id = 0;
    const char* key;  // Gyro4All.ini prefix for this profile
    const char* label;
    uint32_t parent;  // settings inheritance (ALT_ADS from ADS)
    int button = -1;  // SDL_GamepadButton, or kLeftTrigger / kRightTrigger; -1 = disabled
    std::string button_name, mode_name;  // as written in the INI
    int trigger_threshold = kDefaultProfileTriggerThreshold;
    bool registered = false;  // has its tab in the panel
    bool toggle = false;
    bool down = false, on = false;
    uint64_t since = 0;  // activation order: the latest active profile wins
};
constexpr int kLeftTrigger = 100, kRightTrigger = 101;
// ALT_ADS: a second aim (e.g. a scope or an alternative weapon mode) in games that have two.
Profile g_profiles[] = {{1001, "Ads", "ADS", 1}, {1002, "AltAds", "ALT_ADS", 1001}, {1003, "Other", "OTHER", 1}};
uint32_t g_last_profile = 0;  // sensitivity profile reported last frame (0 = none)

// A profile button name: Xbox or PlayStation names (face buttons by position), case-insensitive. -1 = off/unknown.
int parse_button(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    static const struct {
        const char* name;
        int button;
    } names[] = {
        {"LT", kLeftTrigger}, {"L2", kLeftTrigger}, {"RT", kRightTrigger}, {"R2", kRightTrigger},
        {"LB", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}, {"L1", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {"RB", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}, {"R1", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {"LS", SDL_GAMEPAD_BUTTON_LEFT_STICK}, {"L3", SDL_GAMEPAD_BUTTON_LEFT_STICK},
        {"RS", SDL_GAMEPAD_BUTTON_RIGHT_STICK}, {"R3", SDL_GAMEPAD_BUTTON_RIGHT_STICK},
        {"A", SDL_GAMEPAD_BUTTON_SOUTH}, {"CROSS", SDL_GAMEPAD_BUTTON_SOUTH},
        {"B", SDL_GAMEPAD_BUTTON_EAST}, {"CIRCLE", SDL_GAMEPAD_BUTTON_EAST},
        {"X", SDL_GAMEPAD_BUTTON_WEST}, {"SQUARE", SDL_GAMEPAD_BUTTON_WEST},
        {"Y", SDL_GAMEPAD_BUTTON_NORTH}, {"TRIANGLE", SDL_GAMEPAD_BUTTON_NORTH},
        {"BACK", SDL_GAMEPAD_BUTTON_BACK}, {"VIEW", SDL_GAMEPAD_BUTTON_BACK}, {"CREATE", SDL_GAMEPAD_BUTTON_BACK},
        {"START", SDL_GAMEPAD_BUTTON_START}, {"MENU", SDL_GAMEPAD_BUTTON_START}, {"OPTIONS", SDL_GAMEPAD_BUTTON_START},
        {"UP", SDL_GAMEPAD_BUTTON_DPAD_UP}, {"DOWN", SDL_GAMEPAD_BUTTON_DPAD_DOWN},
        {"LEFT", SDL_GAMEPAD_BUTTON_DPAD_LEFT}, {"RIGHT", SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
        {"TOUCHPAD", SDL_GAMEPAD_BUTTON_TOUCHPAD}, {"MISC", SDL_GAMEPAD_BUTTON_MISC1},
        {"RP1", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1}, {"LP1", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1},
        {"RP2", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2}, {"LP2", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2},
    };
    for (const auto& n : names)
        if (name == n.name) return n.button;
    return -1;
}

static_assert(notice::kLanguageCount == g4a::settings_text::kLanguageCount, "notices: the panel's languages");
int g_profiles_language = -1;  // settings_text column of the profile tabs' texts; -1 = not written yet

// At start and when Gyro4All.ini or the game's profile is saved. A changed button or mode starts the profile over (off)
// and rewrites its tab's texts.
void load_sensitivity_profiles(bool start) {
    for (Profile& p : g_profiles) {
        if (!start && !p.registered) continue;  // its view id is the engine's: off (register_sensitivity_profiles)
        const std::wstring key(p.key, p.key + std::strlen(p.key));
        const std::string button = settings::get_string((key + L"ProfileButton").c_str());
        std::string mode = settings::get_string((key + L"ProfileMode").c_str());
        p.trigger_threshold = parse_profile_trigger_threshold(
            settings::get_string((key + L"ProfileTriggerThreshold").c_str()));
        if (!start && button == p.button_name && mode == p.mode_name) continue;
        p.mode_name = mode;
        p.down = p.on = false;
        g_profiles_language = -1;
        std::transform(mode.begin(), mode.end(), mode.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        const bool mode_ok = mode == "hold" || mode == "toggle";
        p.button = mode_ok ? parse_button(button) : -1;
        p.button_name = button;
        p.toggle = mode == "toggle";
        if (!button.empty() && parse_button(button) < 0)
            log("settings: %sProfileButton=%s not recognised", p.key, button.c_str());
        if (!mode.empty() && !mode_ok) log("settings: %sProfileMode=%s not recognised (Hold or Toggle)", p.key, mode.c_str());
        if (p.button < 0) log("settings: profile '%s' (view %u) disabled: needs %sProfileButton= and %sProfileMode=", p.label, p.id, p.key, p.key);
        else log("settings: profile '%s' (view %u) button=%s mode=%s", p.label, p.id, button.c_str(), p.toggle ? "Toggle" : "Hold");
    }
}

// The profile tabs' labels and descriptions in the language of GyroLib's panel: written once GyroLib's settings are read,
// and again when the player picks another language or changes a profile's button or mode (GyroLib keeps a view's
// settings when it is registered again).
void localize_sensitivity_profiles(gl_context* ctx) {
    const int language = g4a::settings_text::language_index(gl_get_language(ctx));
    if (language == g_profiles_language) return;
    g_profiles_language = language;
    namespace text = g4a::settings_text;
    for (const Profile& p : g_profiles) {
        if (!p.registered) continue;
        char label[64], description[256];
        if (p.button < 0) {
            std::snprintf(label, sizeof label, text::text(text::Text::ProfileTabLabelDisabled, language), p.label);
            std::snprintf(description, sizeof description, "%s", text::text(text::Text::ProfileTabDisabled, language));
        } else {
            std::snprintf(label, sizeof label, "%s", p.label);
            std::snprintf(description, sizeof description,
                          text::text(p.toggle ? text::Text::ProfileTabToggle : text::Text::ProfileTabHold, language),
                          p.button_name.c_str());
        }
        const gl_gameplay_context view{p.id, label, description, 0};
        if (gl_register_gameplay_context(ctx, &view) != GL_OK) log("profile: cannot update the '%s' tab's texts", p.label);
    }
}

// Every profile gets its tab, so the player sees it exists; a disabled one says how to enable it.
void register_sensitivity_profiles(gl_context* ctx, const std::vector<ViewInfo>& views) {
    for (Profile& p : g_profiles) {
        if (std::any_of(views.begin(), views.end(), [&](const ViewInfo& v) { return v.id == p.id; })) {
            log("profile: view Id=%u is reserved for the '%s' sensitivity profile, profile off", p.id, p.label);
            p.button = -1;
            continue;
        }
        g_gyro->register_view(p.id, p.label, GL_OUTPUT_CAMERA, 0);  // texts: localize_sensitivity_profiles
        p.registered = true;
        const bool parent_registered = std::any_of(std::begin(g_profiles), std::end(g_profiles),
                                                   [&](const Profile& o) { return o.id == p.parent && o.registered; });
        gl_set_context_parent(ctx, p.id, parent_registered ? p.parent : 1);
    }
    g_profiles_language = -1;
}

bool profile_button_down(SDL_Gamepad* pad, int button, int trigger_threshold = kDefaultProfileTriggerThreshold) {
    if (button == kLeftTrigger || button == kRightTrigger)
        return SDL_GetGamepadAxis(pad, button == kLeftTrigger ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >=
               trigger_threshold;
    return SDL_GetGamepadButton(pad, SDL_GamepadButton(button));
}

// Valve's controllers with a gyro (SDL's controller_list.h): the Steam Deck's own, the 2026 Steam Controller (wired,
// Bluetooth and its two dongles) and the 2015 one (wired, two Bluetooth IDs and its dongle).
constexpr std::uint16_t kValveVendorId = 0x28DE;
constexpr std::array<std::uint16_t, 1> kSteamDeckProducts = {0x1205};
constexpr std::array<std::uint16_t, 4> kSteamControllerProducts = {0x1302, 0x1303, 0x1304, 0x1305};
constexpr std::array<std::uint16_t, 4> kClassicSteamControllerProducts = {0x1102, 0x1105, 0x1106, 0x1142};

// We mark the Steam Controller's capacitive buttons on its SDL joystick: the stick touches (raw 19 left, 18 right)
// and the grips (raw 21 left, 20 right), so GyroLib offers its STICK TOUCH and GRIP SENSOR activations for them.
// This is needed because SDL reports them as plain buttons and GyroLib only treats a button as a stick touch or
// a grip when this property is set. GyroLib's patched SDL already sets them for the Steam Controller, also in the sensor
// worker that reads it under Steam Input (out of our reach here); the Steam Deck has only this.
void mark_pad_touch_sensors(SDL_Gamepad* pad) {
    // Only the Steam Controller and the Steam Deck, which maps its stick touches the same way and has no grips (SDL's
    // controller_list.h and SDL_gamepad.c).
    // We name the sensors by their raw joystick buttons and only mark a pair when the pad's mapping has it,
    // because Steam's virtual pad reports the same IDs with a different button layout.
    struct SensorPair {
        std::array<std::string_view, 2> mapping_entries;  // left, right
        std::array<const char*, 2> properties;            // left, right
        const char* name;
    };
    static constexpr std::array<SensorPair, 2> kSensorPairs = {{
        {{"misc3:b19,", "misc4:b18,"},
         {"gyrolib.controls.button.19.stick_touch", "gyrolib.controls.button.18.stick_touch"},
         "stick touch (STICK TOUCH activation available)"},
        {{"misc5:b21,", "misc6:b20,"},
         {"gyrolib.controls.button.21.grip_touch", "gyrolib.controls.button.20.grip_touch"},
         "grip sensors (GRIP SENSOR activation available)"},
    }};

    if (!pad || SDL_GetGamepadVendor(pad) != kValveVendorId ||
        (std::ranges::find(kSteamControllerProducts, SDL_GetGamepadProduct(pad)) == kSteamControllerProducts.end() &&
         std::ranges::find(kSteamDeckProducts, SDL_GetGamepadProduct(pad)) == kSteamDeckProducts.end())) {
        return;
    }

    SDL_Joystick* joystick = SDL_GetGamepadJoystick(pad);

    char* mapping = SDL_GetGamepadMapping(pad);
    const std::string mapping_text = mapping ? mapping : "none";
    SDL_free(mapping);

    const SDL_PropertiesID joystick_properties = SDL_GetJoystickProperties(joystick);

    for (const SensorPair& pair : kSensorPairs) {
        const bool has_layout = std::ranges::all_of(pair.mapping_entries, [&](std::string_view entry) {
            return mapping_text.find(entry) != std::string::npos;
        });

        if (!has_layout) {
            log("gyro: Valve controller %04X:%04X, %d raw buttons, not marked for %s (mapping %s)",
                SDL_GetGamepadVendor(pad), SDL_GetGamepadProduct(pad), SDL_GetNumJoystickButtons(joystick), pair.name,
                mapping_text.c_str());
            continue;
        }

        SDL_SetNumberProperty(joystick_properties, pair.properties[0], GL_LEFT);
        SDL_SetNumberProperty(joystick_properties, pair.properties[1], GL_RIGHT);
        log("gyro: Valve controller %04X:%04X %s marked", SDL_GetGamepadVendor(pad), SDL_GetGamepadProduct(pad),
            pair.name);
    }
}

// Every SDL gamepad GyroLib opened, each checked once: under Steam Input GyroLib pairs Steam's virtual pad with the real
// Steam Controller as one device, and the selected pad (xinput::selected_gamepad) can be the virtual one, so the real
// controller's sensors would never be marked (Onimusha: Way of the Sword, Steam Controller 2026 through its puck).
void mark_touch_sensors() {
    static std::vector<SDL_JoystickID> checked;
    static uint64_t next_scan_ns = 0;
    const uint64_t now_ns = SDL_GetTicksNS();
    if (now_ns < next_scan_ns) return;
    next_scan_ns = now_ns + 500'000'000;  // as often as xinput's own pad lookup
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return;
    for (int i = 0; i < count; ++i) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);  // only the ones already open; adds no reference
        if (!pad || std::ranges::find(checked, ids[i]) != checked.end()) continue;
        checked.push_back(ids[i]);
        mark_pad_touch_sensors(pad);
    }
    SDL_free(ids);
}

// A Valve controller can reach GyroLib's SDL as a controller of its own, with its gyro, next to Steam's virtual pad for
// it ("Steam Controller": a Steam handle, no sensors): on Windows a Steam Controller shown by unhide_steam_controller,
// under Wine/Proton one read through hidraw (PROTON_ENABLE_HIDRAW: the Steam Deck's own, or a Steam Controller). The
// panel then lists two controllers, the real one not being under Steam Input (no Steam Input mouse row) and the virtual
// pad having no gyro. GyroLib pairs a virtual pad with the controller behind it only for its isolated sensor reader's
// controllers, so we join the two into one, as that pairing would: the virtual pad's endpoint takes the real controller's
// physical identity. GyroLib's readers keep an association made by the host when they refresh their controllers.
// Under a game's official Steam Input layout Steam makes no virtual pad: the second one is then the endpoint of the
// game's own Steam Input ("Steam Input controller", The Last of Us Part II), joined the same way when it is the only one.
// That endpoint may be another controller's (a DualSense through Steam Input beside the Steam Controller): the type Steam
// gives it tells, legacy_steam::other_makers_pad.
// Within one family of controllers (products), the real one has no Steam handle and the virtual one has one. Their IDs
// can differ: Steam's virtual pad for a Steam Controller on Bluetooth (28DE:1303) reports the wired one's (28DE:1302).
namespace legacy_steam {
bool other_makers_pad();
}
void join_with_virtual_pad(gl_context* ctx, gl_sdl* reader, std::span<const std::uint16_t> products, const char* name) {
    uint64_t real = 0, virtual_pad = 0;
    int reals = 0, virtual_pads = 0, api_pads = 0, count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return;
    for (int i = 0; i < count; ++i) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
        if (!pad || SDL_GetGamepadVendor(pad) != kValveVendorId ||
            std::ranges::find(products, SDL_GetGamepadProduct(pad)) == products.end()) continue;
        const uint64_t endpoint = gl_sdl_endpoint_for_instance(reader, ids[i]);
        if (!endpoint) continue;
        if (SDL_GetGamepadSteamHandle(pad)) {
            virtual_pad = endpoint;
            ++virtual_pads;
        } else {
            real = endpoint;
            ++reals;
        }
    }
    SDL_free(ids);
    if (reals != 1 || virtual_pads > 1) return;  // none of them, or no telling which belongs to which
    const bool through_api = virtual_pads == 0;
    uint64_t real_group = 0, virtual_group = 0;
    for (uint32_t i = 0, n = gl_endpoint_count(ctx); i < n; ++i) {
        gl_endpoint e{};
        if (gl_get_endpoint(ctx, i, &e) != GL_OK || !e.connected) continue;
        if (through_api && e.source == GL_SOURCE_STEAM) {
            virtual_pad = e.id;
            ++api_pads;
        }
        if (e.id == real) real_group = e.physical_id;
        if (e.id == virtual_pad) virtual_group = e.physical_id;
    }
    if (through_api && api_pads != 1) return;
    if (!real_group || !virtual_group || real_group == virtual_group) return;
    for (uint32_t i = 0, n = through_api ? gl_endpoint_count(ctx) : 0; i < n; ++i) {
        gl_endpoint e{};  // already another controller's (a Steam Deck next to a Steam Controller): left there
        if (gl_get_endpoint(ctx, i, &e) == GL_OK && e.connected && e.id != virtual_pad && e.physical_id == virtual_group) return;
    }
    if (through_api && legacy_steam::other_makers_pad()) return;
    if (gl_associate_endpoint(ctx, virtual_pad, real_group) == GL_OK)
        log("gyro: %s joined with %s (one controller in the panel)",
            through_api ? "the game's Steam Input controller" : "Steam's virtual pad", name);
}

void join_valve_pads_with_virtual_pads(gl_context* ctx, gl_sdl* reader) {
    static uint64_t next_scan_ns = 0;
    const uint64_t now_ns = SDL_GetTicksNS();
    if (now_ns < next_scan_ns) return;
    next_scan_ns = now_ns + 500'000'000;  // GyroLib's own enumeration period
    join_with_virtual_pad(ctx, reader, kSteamDeckProducts, "the Steam Deck's own controller");
    join_with_virtual_pad(ctx, reader, kSteamControllerProducts, "the Steam Controller itself");
    join_with_virtual_pad(ctx, reader, kClassicSteamControllerProducts, "the classic Steam Controller itself");
}

// GyroLib's selected controller is under Steam Input, by the rule that shows its Steam Input mouse row: one of its
// endpoints comes from the game's own Steam Input (the game's official layout: SDL may see no pad at all, The Last of Us
// Part II), or is Steam's virtual pad (it has a Steam handle), even when the pad Gyro4All reads is the physical one
// (join_with_virtual_pad).
bool selected_group_under_steam_input(gl_context* ctx, gl_sdl* reader) {
    static uint64_t next_scan_ns = 0;
    static bool result = false;
    const uint64_t now_ns = SDL_GetTicksNS();
    if (now_ns < next_scan_ns) return result;
    next_scan_ns = now_ns + 250'000'000;
    result = false;
    const uint64_t group = gl_get_selected_device(ctx);
    if (!group) return result;
    for (uint32_t e = 0, n = gl_endpoint_count(ctx); e < n && !result; ++e) {
        gl_endpoint info{};
        result = gl_get_endpoint(ctx, e, &info) == GL_OK && info.connected && info.physical_id == group &&
                 info.source == GL_SOURCE_STEAM;
    }
    if (result) return result;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return result;
    for (int i = 0; i < count && !result; ++i) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
        if (!pad || !SDL_GetGamepadSteamHandle(pad)) continue;
        const uint64_t endpoint = gl_sdl_endpoint_for_instance(reader, ids[i]);
        for (uint32_t e = 0, n = endpoint ? gl_endpoint_count(ctx) : 0; e < n && !result; ++e) {
            gl_endpoint info{};
            result = gl_get_endpoint(ctx, e, &info) == GL_OK && info.id == endpoint && info.physical_id == group;
        }
    }
    SDL_free(ids);
    return result;
}

// Updates the profiles from the selected controller after gl_update: the result is reported on the next frame.
// gameplay = the default view may turn the camera now.
void update_sensitivity_profiles(SDL_Gamepad* pad, bool gameplay) {
    static uint64_t order = 0;
    for (Profile& p : g_profiles) {
        const bool down = gameplay && pad && p.button >= 0 && profile_button_down(pad, p.button, p.trigger_threshold);
        const bool pressed = down && !p.down;
        p.down = down;
        if (!gameplay) p.on = false;
        else if (!p.toggle) p.on = down;
        else if (pressed) p.on = !p.on;
        if (pressed && p.on) {
            p.since = ++order;
            if (p.toggle)  // a newly toggled profile replaces the other toggled one
                for (Profile& other : g_profiles)
                    if (&other != &p && other.toggle) other.on = false;
        }
    }
}

uint32_t sensitivity_profile() {
    const Profile* best = nullptr;
    for (const Profile& p : g_profiles)
        if (p.on && (!best || p.since > best->since)) best = &p;
    return best ? best->id : 0;
}

// Motion delivery, for the status line. Samples and distinct arrival times come from GyroLib's sample observer; the
// camera updates count how often the gyro turned the camera, and how often it did so without a new sample. The Switch
// Pro over Bluetooth measures a sample every ~5 ms but its reports reach the PC 1-4 at a time with gaps of 3-68 ms;
// since 1.3.1 GyroLib spreads such bursts over the following updates itself ("burst delivery"), which shows here as
// rotation on updates without new samples. (GyroUE 0.6.14-0.6.19 had its own pacer for this, Pacing=1.)
struct Delivery {
    uint64_t samples = 0, arrivals = 0, last_arrival_ns = 0;
    uint64_t updates = 0, turned = 0, spread = 0;  // camera updates; with rotation; with rotation but no new sample
    uint64_t since_ns = 0;

    void on_sample(const gl_sample& sample) {
        ++samples;
        if (sample.arrival_ns != last_arrival_ns) ++arrivals, last_arrival_ns = sample.arrival_ns;
    }
    void on_update(bool camera, uint32_t new_samples, bool rotation) {
        if (!camera) return;
        ++updates;
        if (rotation) ++turned, spread += new_samples == 0;
    }
} g_delivery;

// TriggerTrace=1 in Gyro4All.ini: one log line per trigger hold (trigger_trace.hpp).
bool g_trigger_trace = false;
std::array<gyro4all::TriggerTrace, 2> g_trigger_traces;

// Motion trace (MotionTrace=1 in Gyro4All.ini; a number over 1: that many seconds instead of 30): per-sample and
// per-frame timing in Gyro4All\motion-trace.csv,
// to see where motion gets bunched (controller, transport, frame) and how GyroLib's burst delivery spreads it.
//   S,sensor_ns,arrival_ns,gyro_x,gyro_y,gyro_z         every accepted sample (GyroLib sample observer)
//   F,now_ns,new_samples,raw_yaw,raw_pitch,yaw,pitch     every frame while the gyro may turn the camera (raw = GyroLib
//                                                        output, yaw/pitch = applied: after SensorPacing)
//   B,now_ns,bias_x,bias_y,bias_z,calibration_state,stationary,camera   10 times a second, gate open or closed
//   M,now_ns                                             F9 pressed: the player saw drift (tools/motion_trace_drift.py)
struct Trace {
    bool wanted = false, done = false;
    int seconds = 30;
    FILE* file = nullptr;
    uint64_t start_ns = 0, next_bias_ns = 0;
    bool mark_down = false;
} g_trace;

void GL_CALL on_sample(void*, uint64_t endpoint, const gl_sample* sample) {
    if (!sample) return;
    if (g_motion_endpoint && endpoint != g_motion_endpoint) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            log("gyro: samples of another endpoint than the one GyroLib turns with (the same controller through Steam "
                "Input and SDL): left out of sensor pacing and the motion statistics");
        }
        return;
    }
    g_delivery.on_sample(*sample);
    g_pacer.sample(sample->sensor_ns, sample->arrival_ns);
    if (g_trace.file)
        std::fprintf(g_trace.file, "S,%llu,%llu,%.3f,%.3f,%.3f\n", (unsigned long long)sample->sensor_ns,
                     (unsigned long long)sample->arrival_ns, sample->gyro_dps.x, sample->gyro_dps.y, sample->gyro_dps.z);
}

void trace_frame(uint64_t now_ns, bool camera, uint32_t new_samples, const gl_output& out, double pitch, double yaw) {
    if (!g_trace.wanted || g_trace.done) return;
    if (!g_trace.file) {
        if (!camera) return;  // start with the first gameplay frame (with StickFallbackTest: with the fallback on)
        if (g_fallback_test && !g_stick_fallback.active()) return;
        const std::wstring path = settings::mod_dir() + L"\\motion-trace.csv";
        if (_wfopen_s(&g_trace.file, path.c_str(), L"wb") != 0 || !g_trace.file) {
            log("trace: cannot create %s", narrow(path).c_str());
            g_trace.done = true;
            return;
        }
        std::fprintf(g_trace.file, "kind,a,b,c,d,e,f\n");
        g_trace.start_ns = now_ns;
        log("trace: recording %d s of motion timing to %s", g_trace.seconds, narrow(path).c_str());
    }
    if (now_ns >= g_trace.next_bias_ns) {
        g_trace.next_bias_ns = now_ns + 100000000;
        gl_diagnostics d{};
        gl_get_diagnostics(g_gyro->get(), &d);
        std::fprintf(g_trace.file, "B,%llu,%.3f,%.3f,%.3f,%u,%u,%d\n", (unsigned long long)now_ns, d.bias.x, d.bias.y, d.bias.z,
                     d.calibration_state, d.stationary, camera ? 1 : 0);
    }
    const bool mark = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
    if (mark && !g_trace.mark_down) {
        std::fprintf(g_trace.file, "M,%llu\n", (unsigned long long)now_ns);
        log("trace: drift mark");
        notify::show(notice::text<notice::Id::DriftMarkSaved>(), 2);
    }
    g_trace.mark_down = mark;
    if (camera)
        std::fprintf(g_trace.file, "F,%llu,%u,%.5f,%.5f,%.5f,%.5f\n", (unsigned long long)now_ns, new_samples,
                     out.yaw_degrees, out.pitch_degrees, yaw, pitch);
    if (now_ns - g_trace.start_ns >= uint64_t(g_trace.seconds) * 1'000'000'000ull) {
        std::fclose(g_trace.file);
        g_trace.file = nullptr;
        g_trace.done = true;
        log("trace: done (motion-trace.csv)");
    }
}

// The stick fallback's deflection this frame and what it learnt from (after the frame's F line), while it is on.
void trace_stick() {
    if (!g_trace.file) return;
    if (const std::string line = g_stick_fallback.trace(); !line.empty()) std::fprintf(g_trace.file, "%s\n", line.c_str());
}

// The game's stick as the stick fallback learnt it, saved to the game's profile so the next session starts with it.
void save_stick_model() {
    std::string text;
    if (!g_stick_fallback.take_save(text)) return;
    CreateDirectoryW((settings::mod_dir() + L"\\profiles").c_str(), nullptr);
    if (GetFileAttributesW(settings::profile_path().c_str()) == INVALID_FILE_ATTRIBUTES) {
        const std::string header = "; Gyro4All profile for " + narrow(settings::exe_stem()) + ", written by Gyro4All.\r\n\r\n";
        if (FILE* file = nullptr; _wfopen_s(&file, settings::profile_path().c_str(), L"wb") == 0 && file) {
            std::fwrite(header.data(), 1, header.size(), file);
            std::fclose(file);
        }
    }
    const bool ok = WritePrivateProfileStringW(settings::kSection, L"StickFallbackLearned", std::wstring(text.begin(), text.end()).c_str(),
                                               settings::profile_path().c_str());
    log("stick fallback: StickFallbackLearned=%s %s %s", text.c_str(), ok ? "saved to" : "could not be saved to",
        narrow(settings::profile_path()).c_str());
}

void sync_zoom_support(const std::vector<ViewInfo>& views) {
    gl_context* ctx = g_gyro->get();
    const auto set = [&](uint32_t id, bool available) {
        const int32_t result = gl_set_gameplay_context_zoom_available(ctx, id, available ? 1 : 0);
        if (result != GL_OK) log("zoom: view %u capability change failed (%d)", id, result);
    };
    // Manual zoom levels (ZoomAimButton= and ZoomLevelsFOV=) make the default view zoom-capable in any game.
    const auto available = [](const ViewInfo& v) { return v.zoom_available || (v.id == 1 && manual_zoom()); };
    for (const ViewInfo& v : views)
        if (std::find(g_registered.begin(), g_registered.end(), v.id) != g_registered.end()) set(v.id, available(v));
    const bool default_zoom = std::any_of(views.begin(), views.end(), [&](const ViewInfo& v) {
        return v.id == 1 && available(v);
    });
    for (const Profile& p : g_profiles)
        if (p.registered) set(p.id, default_zoom);
}

// Gives every engine view its GyroLib view (a tab in the panel, inheriting its parent's settings) and withdraws the
// ones the engine no longer has: at start, and after the engine's views changed during play (Engine::views_changed).
// A view can't take a sensitivity profile's id once that profile has its tab (at start the view wins, see
// register_sensitivity_profiles).
void register_views() {
    gl_context* ctx = g_gyro->get();
    const std::vector<ViewInfo> views = g_engine->views();
    for (const ViewInfo& v : views) {
        if (std::find(g_registered.begin(), g_registered.end(), v.id) != g_registered.end()) continue;
        if (std::any_of(std::begin(g_profiles), std::end(g_profiles), [&](const Profile& p) { return p.id == v.id && p.registered; })) {
            log("profile: view %u '%s' ignored, its id belongs to a sensitivity profile", v.id, v.label.c_str());
            continue;
        }
        try {
            g_gyro->register_view(v.id, v.label.c_str());
        } catch (const std::exception& e) {
            log("profile: view %u '%s' not registered with GyroLib: %s", v.id, v.label.c_str(), e.what());
            continue;
        }
        if (v.parent) gl_set_context_parent(ctx, v.id, v.parent);
        g_registered.push_back(v.id);
    }
    for (auto it = g_registered.begin(); it != g_registered.end();) {
        const uint32_t id = *it;
        if (id == 1 || std::any_of(views.begin(), views.end(), [&](const ViewInfo& v) { return v.id == id; })) {
            ++it;
            continue;
        }
        gl_unregister_gameplay_context(ctx, id);
        log("profile: view %u withdrawn (no longer in the engine's views)", id);
        it = g_registered.erase(it);
    }
    sync_zoom_support(views);
}

// We unhide the real Steam Controller (1302-1305: every connection) from SDL so GyroLib
// can read its grip and stick touch sensors, while the game continues using Steam's virtual gamepad.
// This is needed because Steam Input can't be disabled and its virtual pad doesn't
// expose these sensors.
void unhide_steam_controller() {
    // We match Steam's "0xVVVV/0xPPPP" entries upper-cased against the IDs of kSteamControllerProducts,
    // because Steam writes them in lower case.
    constexpr std::array<std::string_view, 4> kSteamControllerIds = {"0X28DE/0X1302", "0X28DE/0X1303", "0X28DE/0X1304",
                                                                     "0X28DE/0X1305"};

    // What SDL needs to show Steam's virtual pad with its Steam handle.
    const auto is_set = [](const char* name) { return GetEnvironmentVariableA(name, nullptr, 0) > 1 ? "set" : "not set"; };
    log("gyro: Steam's launch environment: SteamVirtualGamepadInfo %s, SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD %s, "
        SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES " %s",
        is_set("SteamVirtualGamepadInfo"), is_set("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD"),
        is_set(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES));

    std::vector<char> ignore_list(32768);  // the longest an environment variable can be

    const DWORD length = GetEnvironmentVariableA(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, ignore_list.data(),
                                                 static_cast<DWORD>(ignore_list.size()));

    if (length == 0 || length >= ignore_list.size()) {
        return;
    }

    std::string still_hidden, unhidden;
    std::string_view remaining(ignore_list.data(), length);

    while (!remaining.empty()) {
        const std::size_t comma = remaining.find(',');
        const std::string_view device_id = remaining.substr(0, comma);

        remaining = comma == std::string_view::npos ? std::string_view() : remaining.substr(comma + 1);

        if (device_id.empty()) {
            continue;
        }

        std::string upper_id(device_id);
        std::ranges::transform(upper_id, upper_id.begin(),
                               [](unsigned char character) { return static_cast<char>(std::toupper(character)); });

        const bool is_steam_controller = std::ranges::find(kSteamControllerIds, upper_id) != kSteamControllerIds.end();

        std::string& destination = is_steam_controller ? unhidden : still_hidden;

        if (!destination.empty()) {
            destination += ',';
        }

        destination += device_id;
    }

    const std::string unhidden_note =
        unhidden.empty() ? ""
                         : " (Steam Controller " + unhidden + " shown to GyroLib for its grip and stick touch sensors)";

    log("gyro: Steam hides from SDL: %s%s", ignore_list.data(), unhidden_note.c_str());

    if (!unhidden.empty()) {
        SetEnvironmentVariableA(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, still_hidden.c_str());
    }
}

// The controller-related launch environment the game got under Wine/Proton (Steam's options and Proton's), for reports.
// A Steam Deck's own controller (28DE:1205) reaches the game only when PROTON_ENABLE_HIDRAW lists it and
// SDL_GAMECONTROLLER_IGNORE_DEVICES is emptied at launch (winebus, started with the game's environment, drops the devices
// Steam lists there). GyroLib's SDL then opens it as a controller of its own next to Steam's virtual pad: SDL skips its
// ignore list under Wine when Steam allows its virtual pad (SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD), so it can't be
// hidden from this process (MODLOG 2026-12-11).
void log_wine_environment() {
    if (!host::under_wine()) return;
    auto env = [](const char* name) -> std::string {
        char value[1024];
        SetLastError(0);
        const DWORD n = GetEnvironmentVariableA(name, value, DWORD(std::size(value)));
        if (n == 0) return GetLastError() == ERROR_ENVVAR_NOT_FOUND ? "unset" : "empty";
        return n < std::size(value) ? std::string(value) : "(too long)";
    };
    log("gyro: Wine: PROTON_ENABLE_HIDRAW=%s | SDL_GAMECONTROLLER_IGNORE_DEVICES=%s | SteamVirtualGamepadInfo=%s | "
        "SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD=%s",
        env("PROTON_ENABLE_HIDRAW").c_str(), env("SDL_GAMECONTROLLER_IGNORE_DEVICES").c_str(),
        env("SteamVirtualGamepadInfo").c_str(), env("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD").c_str());
}

// The panel language matching Windows' display language, for a first start (no gyrolib.ini yet): GyroLib's languages
// only, English for any other. A saved gyrolib.ini keeps the player's own choice (its ui.language overrides this).
const char* windows_language() {
    const LANGID language = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(language)) {
    case LANG_FRENCH: return "fr";
    case LANG_GERMAN: return "de";
    case LANG_SPANISH: return "es";
    case LANG_ITALIAN: return "it";
    case LANG_PORTUGUESE: return "pt";
    case LANG_RUSSIAN: return "ru";
    case LANG_CHINESE:  // Simplified only: GyroLib has no Traditional Chinese
        switch (SUBLANGID(language)) {
        case SUBLANG_NEUTRAL:
        case SUBLANG_CHINESE_SIMPLIFIED:
        case SUBLANG_CHINESE_SINGAPORE: return "zh-CN";
        default: return "en";
        }
    default: return "en";
    }
}

bool start_gyro() {
    log_wine_environment();
    unhide_steam_controller();
    const std::wstring dll = settings::install_dir() + L"\\gyrolib.dll";
    if (!deps::check_gyrolib(dll)) return false;  // the game's own runtime DLLs would crash GyroLib
    HMODULE gyrolib = LoadLibraryW(dll.c_str());
    if (!gyrolib) {
        log("gyro: cannot load %s (error %lu)", narrow(dll).c_str(), GetLastError());
        return false;
    }
    deps::guard_sdl_thread_names(gyrolib);
    log("gyro: GyroLib ABI %u (built against SDK %s)", gl_abi_version(), GL_VERSION_STRING);
    g_gyro.emplace();
    gl_context* ctx = g_gyro->get();
    register_views();
    register_sensitivity_profiles(ctx, g_engine->views());
    sync_zoom_support(g_engine->views());
    gl_set_host_capabilities(ctx, GL_HOST_MENU_STATE);

    // Mod defaults (an existing gyrolib.ini overrides them): always on, calibrate in menus, no flick stick.
    gl_setting_set(ctx, "gyro.activation", 0);
    gl_setting_set(ctx, "calibration.automatic", 1);
    gl_setting_set(ctx, "flick.mode", 0);
    // Adapt to Zoom on, in the views that don't inherit it. Not only where zoom is available now: an engine may find the
    // FOV later, and GyroLib ignores and hides the switch until then.
    for (const ViewInfo& v : g_engine->views())
        if (!v.parent) gl_setting_set(ctx, ("context." + std::to_string(v.id) + ".gyro.zoom_compensation").c_str(), 1);
    for (const ViewInfo& v : g_engine->views())
        for (const auto& [key, value] : v.defaults)
            if (gl_setting_set(ctx, ("context." + std::to_string(v.id) + "." + key).c_str(), value) != GL_OK)
                log("gyro: view %u '%s' default %s=%g not taken by GyroLib", v.id, v.label.c_str(), key.c_str(), value);
    const char* system_language = windows_language();
    gl_set_language(ctx, system_language);
    const std::string dir = narrow(settings::mod_dir());
    g_gyro->initialize_settings(dir.c_str());
    log("gyro: settings %s (menu key F%u, gamepad shortcut %u, language %s, Windows %s)", gl_get_settings_path(ctx),
        gl_get_menu_key(ctx), gl_get_gamepad_menu_shortcut(ctx), gl_get_language(ctx), system_language);
    double calibration = 0;
    if (!g_engine->sees_menus() && gl_setting_get(ctx, "calibration.automatic", &calibration) == GL_OK &&
        calibration == double(GL_CAL_MENUS)) {
        gl_setting_set(ctx, "calibration.automatic", GL_CAL_ANYTIME);
        log("gyro: calibration.automatic menus only -> any time (the %s module can't see the game's menus)",
            g_engine->name());
    }
    // GyroLib 1.4.0's automatic-calibration limits (gyrolib.ini; panel: Any time, then "..."), for drift reports.
    double residual = 0, time_constant = 0, reference = 0;
    gl_setting_get(ctx, "calibration.automatic", &calibration);
    if (gl_setting_get(ctx, "calibration.active_residual_limit_dps", &residual) == GL_OK &&
        gl_setting_get(ctx, "calibration.active_time_constant_s", &time_constant) == GL_OK &&
        gl_setting_get(ctx, "calibration.manual_reference_limit_dps", &reference) == GL_OK)
        log("gyro: automatic calibration %.0f, during play residual limit %.2f deg/s, time constant %.2f s, "
            "manual reference limit %.2f deg/s", calibration, residual, time_constant, reference);

    // Recenter is offered from the start, so the panel shows it in the main menu too; a gameplay view that can't
    // support it withdraws it (update_recenter_support).
    gl_set_recenter_step_callback(ctx, &on_recenter_step, nullptr);
    g_recenter_supported = true;

    g_input.emplace(*g_gyro);
    gl_set_sample_observer(ctx, &on_sample, nullptr);  // delivery status (and the motion trace) need every sample
    log("gyro: SDL reader started");
    return true;
}

// At start (always logged) and when a settings file is saved (only a change).
void load_pacer(const char* why, bool start) {
    SensorPacer::Settings s;
    s.on = settings::get(L"SensorPacing", 1) != 0;
    const int delay_us = settings::get(L"SensorPacingDelayUs", -1);
    s.delay_ns = delay_us < 0 ? -1 : int64_t(delay_us) * 1000;
    if (s.on == g_pacer.settings().on && s.delay_ns == g_pacer.settings().delay_ns && !start) return;
    g_pacer.configure(s);
    if (!s.on) log("settings: SensorPacing=0 (%s): each frame turns by the reports read in it", why);
    else if (s.delay_ns < 0) log("settings: SensorPacing=1 (%s): motion played back in sensor time, delay automatic", why);
    else log("settings: SensorPacing=1 (%s): motion played back in sensor time, delay %.1f ms", why, s.delay_ns * 1e-6);
}

// A Gyro4All.ini number that may have decimals (settings::get reads integers only).
double setting_number(const wchar_t* key, double fallback) {
    const std::string text = settings::get_string(key, L"");
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    return end != text.c_str() ? value : fallback;
}

void load_stick_camera(const char* why) {
    StickCamera::Settings s;
    s.speed = setting_number(L"StickSpeed", s.speed);
    s.speed_pitch = setting_number(L"StickSpeedPitch", s.speed_pitch);
    s.deadzone = setting_number(L"StickDeadzone", s.deadzone * 100) / 100;
    s.curve = setting_number(L"StickCurve", s.curve);
    s.edge = setting_number(L"StickEdge", s.edge * 100) / 100;
    s.edge_speed = setting_number(L"StickEdgeSpeed", s.edge_speed);
    s.edge_ramp_ms = setting_number(L"StickEdgeRamp", s.edge_ramp_ms);
    s.invert_y = settings::get(L"StickInvertY", 0) != 0;
    g_stick_camera.configure(s);
    g_pass_buttons.clear();
    std::string pass;
    for (const std::string& name : split(settings::get_string(L"StickCameraPassButtons"), ','))
        if (const int b = parse_button(name); b >= 0) {
            g_pass_buttons.push_back(b);
            pass += (pass.empty() ? "" : ",") + name;
        } else {
            log("settings: StickCameraPassButtons: unknown button '%s'", name.c_str());
        }
    if (!pass.empty()) log("settings: StickCameraPassButtons=%s (held over %llu ms: the right stick goes to the game)",
                           pass.c_str(), (unsigned long long)kPassMs);
    const StickCamera::Settings& c = g_stick_camera.settings();
    log("settings: StickCamera=1 (%s): yaw %.0f deg/s, pitch %.0f deg/s, deadzone %.0f%%, curve %.2f, edge %.0f%% -> "
        "%.0f deg/s in %.0f ms%s",
        why, c.speed, c.speed_pitch, c.deadzone * 100, c.curve, c.edge * 100, c.edge_speed, c.edge_ramp_ms,
        c.invert_y ? ", Y inverted" : "");
}

// A button setting (parse_button), logging an unknown name; -1 = none.
int button_setting(const wchar_t* key) {
    const std::string name = settings::get_string(key);
    const int button = name.empty() ? -1 : parse_button(name);
    if (!name.empty() && button < 0) log("settings: %s=%s: unknown button", narrow(key).c_str(), name.c_str());
    return button;
}

// Zoom compensation's settings (zoom.hpp): at start and when Gyro4All.ini or the game's profile is saved (logged when
// they change). The zoom levels start over only when their own settings change.
// GyroOffButtons= (comma-separated button names) and GyroOffHoldMs=: at start and when Gyro4All.ini or the game's profile is saved.
void load_off_buttons(const char* why) {
    std::vector<int> buttons;
    std::string names;
    for (const std::string& name : split(settings::get_string(L"GyroOffButtons"), ','))
        if (const int b = parse_button(name); b >= 0) {
            buttons.push_back(b);
            names += (names.empty() ? "" : ",") + name;
        } else {
            log("settings: GyroOffButtons: unknown button '%s'", name.c_str());
        }
    static bool loaded = false;
    const int hold_ms = std::clamp(settings::get(L"GyroOffHoldMs", 200), 0, 2000);
    if (loaded && buttons == g_off_buttons && hold_ms == g_off_hold_ms) return;  // logged at start and on a change only
    loaded = true;
    g_off_buttons = buttons;
    g_off_hold_ms = hold_ms;
    g_off_held = false;
    if (!names.empty()) log("settings: GyroOffButtons=%s (held for %d ms: no gyro until released) (%s)", names.c_str(),
                            hold_ms, why);
}

void load_zoom(const char* why) {
    const auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return s;
    };
    ZoomSettings z;
    z.strength = std::clamp(setting_number(L"ZoomStrength", 100), 0.0, 200.0) / 100;
    const std::string source = lower(settings::get_string(L"ZoomSource", L"Auto"));
    if (source != "auto" && source != "manual") log("settings: ZoomSource=%s not recognised (Auto or Manual)", source.c_str());
    z.manual_only = source == "manual";
    if (const double reference = fov::reference_setting(); reference > 0) z.reference = reference;
    for (const std::string& text : split(settings::get_string(L"ZoomLevelsFOV"), ',')) {
        const double level = std::strtod(text.c_str(), nullptr);
        if (fov::is_valid(level)) z.levels.push_back(level);
        else log("settings: ZoomLevelsFOV: '%s' is not a field of view (degrees, 1-178)", text.c_str());
    }
    z.aim = button_setting(L"ZoomAimButton");
    z.cycle = button_setting(L"ZoomCycleButton");
    for (const std::string& name : split(settings::get_string(L"ZoomResetButtons"), ','))
        if (const int b = parse_button(name); b >= 0) z.reset.push_back(b);
        else log("settings: ZoomResetButtons: unknown button '%s'", name.c_str());
    const std::string mode = lower(settings::get_string(L"ZoomAimMode", L"Hold"));
    if (mode != "hold" && mode != "toggle") log("settings: ZoomAimMode=%s not recognised (Hold or Toggle)", mode.c_str());
    z.ramp_ns = uint64_t(std::clamp(setting_number(L"ZoomRampMs", 150), 0.0, 2000.0) * 1e6);
    const ZoomLevels::Settings levels{int(z.levels.size()), mode == "toggle", settings::get(L"ZoomRememberLevel", 0) != 0};

    std::string fovs;
    for (const double level : z.levels) fovs += std::format("{}{:g}", fovs.empty() ? "" : ",", level);
    const std::string summary = std::format(
        "ZoomStrength={:g} ZoomSource={} | manual zoom {}: aim {} ({}), cycle {}, levels {} against {:g} horizontal, "
        "remember {}, {} reset button(s), ramp {} ms",
        z.strength * 100, z.manual_only ? "Manual" : "Auto",
        z.aim >= 0 && !z.levels.empty() ? "on" : "off (needs ZoomAimButton= and ZoomLevelsFOV=)",
        settings::get_string(L"ZoomAimButton", L"-"), levels.toggle ? "Toggle" : "Hold",
        settings::get_string(L"ZoomCycleButton", L"-"), fovs.empty() ? "-" : fovs, z.reference,
        levels.remember ? "on" : "off", z.reset.size(), z.ramp_ns / 1'000'000);
    static std::string logged;
    if (summary != logged) {
        logged = summary;
        log("settings: %s (%s)", summary.c_str(), why);
        for (const Profile& p : g_profiles)
            if (z.aim >= 0 && p.button == z.aim)
                log("settings: ZoomAimButton is also %sProfileButton: both apply (the profile's settings, the zoom's FOV)",
                    p.key);
    }
    const ZoomLevels::Settings& old = g_zoom_levels.settings();
    if (levels.count != old.count || levels.toggle != old.toggle || levels.remember != old.remember ||
        z.levels != g_zoom.levels)
        g_zoom_levels.configure(levels);
    g_zoom = std::move(z);
}

// Before every gl_update: the FOVs for GyroLib's zoom compensation in the active view, with ZoomStrength applied. The
// engine's (the game's own FOV) unless ZoomSource=Manual; else, in the default view and its sensitivity profiles, the
// manual zoom level's, ramped. Nothing reported: GyroLib leaves the gyro unscaled this update, so a frame the engine couldn't
// read takes the last FOVs (ZoomHold).
void report_zoom(const EngineFrame& f, uint32_t view, bool default_view, uint64_t now_ns) {
    const int level = g_zoom_levels.level();
    const double level_fov = level ? g_zoom.levels[size_t(level - 1)] : g_zoom.reference;
    const double manual_scale = g_zoom_ramp.step(zoom_scale(level_fov, g_zoom.reference), now_ns, g_zoom.ramp_ns);
    g_zoom_report = {};
    if (!view) return;
    std::optional<ZoomHold::Fovs> read;
    if (f.zoom_fov && fov::is_valid(f.zoom_fov->current_vertical) && fov::is_valid(f.zoom_fov->reference_vertical))
        read = ZoomHold::Fovs{f.zoom_fov->current_vertical, f.zoom_fov->reference_vertical};
    const auto game = g_zoom_hold.step(read, now_ns);
    double current = 0, reference = 0;
    if (!g_zoom.manual_only && game) {
        g_zoom_held += game->held;
        reference = game->reference;
        current = strengthened_fov(game->current, reference, g_zoom.strength);
        g_zoom_report = {"the game's", view, game->current, reference, zoom_scale(game->current, reference, g_zoom.strength), true};
    } else if (manual_zoom() && default_view) {
        // The tan ratio is the same for horizontal and vertical FOVs: 16:9 only makes them valid vertical FOVs.
        reference = fov::vertical_from_horizontal(g_zoom.reference, 16.0 / 9);
        const double scale = std::pow(manual_scale, g_zoom.strength);
        current = fov_for_scale(reference, scale);
        g_zoom_report = {"manual", view, level_fov, g_zoom.reference, scale, false};
    } else {
        return;
    }
    const int32_t result = gl_set_gameplay_context_fov(g_gyro->get(), view, current, reference);
    if (result != GL_OK) log("zoom: view %u FOV report failed (%d)", view, result);
}

// Whether a file's last write time differs from the one seen (which is then updated); a missing file has none.
bool file_changed(const std::wstring& path, FILETIME& seen) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    const FILETIME time = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) ? data.ftLastWriteTime : FILETIME{};
    const bool changed = CompareFileTime(&time, &seen) != 0;
    seen = time;
    return changed;
}

void check_settings_file() {
    const ULONGLONG now = GetTickCount64();
    if (now < g_next_ini_check) return;
    g_next_ini_check = now + 1000;
    {
        const bool mod = file_changed(settings::settings_path(), g_mod_ini_time);
        const bool profile = file_changed(settings::profile_path(), g_profile_ini_time);
        const char* why = mod ? "Gyro4All.ini saved" : "the game's profile saved";
        if (mod || profile) load_pacer(why, false);
        if (g_stick_camera_on && (mod || profile)) load_stick_camera(why);
        if (mod || profile) {  // NativeFlickStick applies on save (StickCamera itself still needs a restart)
            g_native_flick = settings::get(L"NativeFlickStick", 0) != 0;
            nativepad::set_suppression(g_native_flick || g_stick_camera_on);
        }
        if (mod || profile) {
            const bool manual = manual_zoom();
            load_sensitivity_profiles(false);
            load_zoom(why);
            load_off_buttons(why);
            g_engine->settings_changed();
            if (manual != manual_zoom()) sync_zoom_support(g_engine->views());  // Adapt to Zoom shown or hidden
        }
    }
    const char* path = gl_get_settings_path(g_gyro->get());
    if (!path || !*path) return;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) return;
    if (g_ini_time.dwLowDateTime == 0 && g_ini_time.dwHighDateTime == 0) {
        g_ini_time = data.ftLastWriteTime;
        return;
    }
    if (CompareFileTime(&data.ftLastWriteTime, &g_ini_time) != 0) {
        g_ini_time = data.ftLastWriteTime;
        const std::string ini = path;  // GyroLib's own string changes in the calls below
        if (gyrolib_file_is_current(g_gyro->get(), ini)) return;  // its own save (the panel): a load would drop the learned bias
        const int32_t r = gl_load_settings(g_gyro->get(), ini.c_str());
        log("gyro: gyrolib.ini changed, reloaded (result %d)", r);
    }
}

// The game's own PlayStation support closed the DualSense unread (it only knows the DualShock 4): remember it in the
// game's profile, so from the next start Gyro4All shows the DualSense to it as a DualShock 4 (PlayStation prompts, rumble,
// light bar). Until then the auto mode shows it as an Xbox controller. Once per session; never over a value the profile
// already has (shipped, set by the user, or taken back by unlearn_dualsense).
void learn_dualsense() {
    static bool done = false;
    if (done || !nativepad::dualsense_ignored() || !xinput::sony_library()) return;
    done = true;
    if (!settings::profile_setting(L"DualSenseAsDualShock4").empty()) return;
    CreateDirectoryW((settings::mod_dir() + L"\\profiles").c_str(), nullptr);
    const bool created = GetFileAttributesW(settings::profile_path().c_str()) == INVALID_FILE_ATTRIBUTES;
    if (created) {
        const std::string header = "; Gyro4All profile for " + narrow(settings::exe_stem()) + ", written by Gyro4All.\r\n"
                                   "; The game's own PlayStation support only knows the DualShock 4: the DualSense is shown to it as one.\r\n\r\n";
        if (FILE* file = nullptr; _wfopen_s(&file, settings::profile_path().c_str(), L"wb") == 0 && file) {
            std::fwrite(header.data(), 1, header.size(), file);
            std::fclose(file);
        }
    }
    const bool ok = WritePrivateProfileStringW(settings::kSection, L"DualSenseAsDualShock4", L"1", settings::profile_path().c_str()) &&
                    WritePrivateProfileStringW(settings::kSection, L"DualSenseAsDualShock4Learned", L"1", settings::profile_path().c_str());
    log("dualsense: the game's own PlayStation support closed the DualSense unread (it only knows the DualShock 4): %s %s",
        ok ? (created ? "profile created," : "profile updated,") : "could not write", narrow(settings::profile_path()).c_str());
    if (ok)
        notify::show(notice::text<notice::Id::DualSenseAsXboxForNow>(), 15);
}

// The DualShock 4 identity learn_dualsense wrote was rejected too (the game opened the DualSense shown as a DualShock 4
// and closed it unread): the game doesn't use PlayStation controllers this way at all. xinput.cpp already shows the
// DualSense as an Xbox controller; the profile gets DualSenseAsDualShock4=0, which also keeps it from being learned again.
void unlearn_dualsense() {
    static bool done = false;
    if (done || !nativepad::learned_ds4_rejected()) return;
    done = true;
    const wchar_t* path = settings::profile_path().c_str();
    const bool ok = WritePrivateProfileStringW(settings::kSection, L"DualSenseAsDualShock4", L"0", path) &&
                    WritePrivateProfileStringW(settings::kSection, L"DualSenseAsDualShock4Learned", nullptr, path);
    log("dualsense: the game rejected the DualSense shown as a DualShock 4 too (opened, closed unread): shown as an Xbox "
        "controller, DualSenseAsDualShock4=0 %s %s",
        ok ? "written to" : "could not be written to", narrow(settings::profile_path()).c_str());
    notify::show(notice::text<notice::Id::DualSenseNotDs4>(), 10);
}

void status() {
    gl_gyro_state gs{};
    gl_get_gyro_state(g_gyro->get(), &gs);
    gl_diagnostics d{};
    gl_get_diagnostics(g_gyro->get(), &d);
    log("status: %s | gyro enabled=%u motion=%u calib=%u samples=%llu still=%u bias=(%.2f %.2f %.2f) | applied "
        "yaw=%.1f pitch=%.1f",
        g_engine->status_scene().c_str(), gs.enabled, gs.motion_available, d.calibration_state,
        (unsigned long long)d.accepted_samples, d.stationary, d.bias.x, d.bias.y, d.bias.z, g_applied_yaw, g_applied_pitch);
    if (const std::string fallback = g_stick_fallback.status(); !fallback.empty()) log("status: %s", fallback.c_str());
    if (g_stick_camera_on) log("status: stick camera %s", g_stick_camera_state.c_str());
    if (const ZoomReport& z = g_zoom_report; z.view) {
        char key[64];
        std::snprintf(key, sizeof key, "context.%u.gyro.zoom_compensation", z.view);
        double on = 0;
        gl_setting_get_effective(g_gyro->get(), key, &on);
        log("status: zoom: %s field of view %.1f, unzoomed %.1f (%s degrees)%s, gyro x%.3f at ZoomStrength %.0f%%, "
            "Adapt to Zoom %s in view %u, %llu frames without a reading",
            z.source, z.current, z.reference, z.vertical ? "vertical" : "horizontal",
            z.vertical ? "" : std::format(", level {}", g_zoom_levels.level()).c_str(), z.scale, g_zoom.strength * 100,
            on != 0 ? "on" : "off", z.view, static_cast<unsigned long long>(g_zoom_held));
    }
    g_zoom_held = 0;
    g_engine->status_details();
    Delivery& m = g_delivery;
    const uint64_t now_ns = SDL_GetTicksNS();
    const double span = m.since_ns ? double(now_ns - m.since_ns) * 1e-9 : 0;
    if (span > 0)
        log("status: motion %.0f samples/s in %.0f arrivals/s | camera updates %.0f/s, %.0f%% turned, %.0f%% of "
            "those without a new sample (GyroLib burst delivery)",
            m.samples / span, m.arrivals / span, m.updates / span, m.updates ? 100.0 * m.turned / m.updates : 0.0,
            m.turned ? 100.0 * m.spread / m.turned : 0.0);
    if (g_pacer.settings().on) {
        uint32_t paced = 0, extrapolated = 0, bursts = 0, stalls = 0;
        g_pacer.take_counts(paced, extrapolated, bursts, stalls);
        if (paced || bursts || stalls)
            log("status: sensor pacing: delay %.2f ms%s, %u frames paced, %.0f%% past the last report (extrapolated), %u "
                "left to GyroLib's burst delivery, %u stalls",
                g_pacer.delay_ms(), g_pacer.settings().delay_ns < 0 ? " (automatic)" : "", paced,
                paced ? 100.0 * extrapolated / paced : 0.0, bursts, stalls);
    }
    m.samples = m.arrivals = m.updates = m.turned = m.spread = 0;
    m.since_ns = now_ns;
}

// GyroLib's panel (or the Gyro4All window open alone) is driven with the controller while it is open, so the game reads
// an idle controller then (XInput and its own PlayStation support), and after the panel closes until every button is
// released and the triggers are up: the press that closed it doesn't reach the game either.
// Only buttons a person presses count: SDL also reports sensors as buttons (the Steam Controller's stick touches are
// MISC3/MISC4 and its grip sensors MISC5/MISC6, "pressed" for as long as they are touched: mark_touch_sensors), which
// kept the game's controller idle until an Alt+Tab made SDL release them. The vendor MISC2..MISC6 slots are left out,
// and the wait ends after kPanelReleaseMs whatever is still reported held, so nothing can keep the controller from the
// game.
constexpr uint64_t kPanelReleaseMs = 1500;
bool pressable(SDL_GamepadButton b) { return b < SDL_GAMEPAD_BUTTON_MISC2; }  // MISC1 (Share) and the paddles count
bool panel_has_pad(gl_context* ctx, SDL_Gamepad* pad) {
    static bool held = false;
    static ULONGLONG closed_at = 0;
    if (gl_panel_open(ctx) || overlay::settings_open()) {
        closed_at = 0;
        return held = true;
    }
    if (!held || !pad) return held = false;
    const ULONGLONG now = GetTickCount64();
    if (!closed_at) closed_at = now;
    int busy = -1;  // the button still held (SDL_GAMEPAD_BUTTON_COUNT = a trigger), -1 = none
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000 ||
        SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000)
        busy = SDL_GAMEPAD_BUTTON_COUNT;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT && busy < 0; ++b)
        if (pressable(SDL_GamepadButton(b)) && SDL_GetGamepadButton(pad, SDL_GamepadButton(b))) busy = b;
    if (busy >= 0 && now - closed_at >= kPanelReleaseMs) {
        const char* name = busy == SDL_GAMEPAD_BUTTON_COUNT ? "a trigger"
                                                             : SDL_GetGamepadStringForButton(SDL_GamepadButton(busy));
        log("panel: closed, %s still held after %llu ms: the controller goes back to the game anyway",
            name ? name : "a button", (unsigned long long)kPanelReleaseMs);
        busy = -1;
    }
    return held = busy >= 0;
}

// Offers (or withdraws) the recenter button for the active view: decided when the view changes, and retried while the
// engine can't tell yet (no withdrawal on a transient read failure, which would cancel a transition). It starts
// offered (start_gyro). No gameplay view keeps the current state: GyroLib discards requests in menus anyway, and
// withdrawing there would hide the setting in the panel opened from a menu.
void update_recenter_support(uint32_t view_id) {
    if (!view_id) return;
    if (view_id == g_recenter_view && (g_recenter_supported || g_recenter_final)) return;
    std::string detail;
    const Engine::Recenter r = g_engine->recenter_support(detail);
    const bool supported = r == Engine::Recenter::Yes;
    const bool changed = supported != g_recenter_supported || view_id != g_recenter_view;
    g_recenter_view = view_id;
    g_recenter_final = r == Engine::Recenter::No;
    if (!changed) return;
    if (supported != g_recenter_supported)
        gl_set_recenter_step_callback(g_gyro->get(), supported ? &on_recenter_step : nullptr, nullptr);
    g_recenter_supported = supported;
    // Views that take turns (Unreal's Match=Camera views and their base view): each view's support is logged once,
    // then only changes.
    static std::vector<std::pair<uint32_t, bool>> logged;
    const std::pair<uint32_t, bool> entry{view_id, supported};
    if (std::find(logged.begin(), logged.end(), entry) != logged.end()) return;
    logged.push_back(entry);
    log("recenter: %s in view %u %s", supported ? "available" : "unavailable", view_id, detail.c_str());
}

// A state logged when it changes and the new value has held for a while, so a hold-to-aim button or a pad being
// picked up doesn't flood the log. The first value is logged at once.
struct StateLog {
    int logged = -1, pending = -1;
    ULONGLONG since = 0;
    bool changed(int value, ULONGLONG now, ULONGLONG hold_ms) {
        if (value == logged) return pending = -1, false;
        if (value != pending) pending = value, since = now;
        if (logged >= 0 && now - since < hold_ms) return false;
        logged = value, pending = -1;
        return true;
    }
};

// The window in front when the game isn't: its process file name and window class.
std::string foreground_window() {
    const HWND w = GetForegroundWindow();
    if (!w) return "none";
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    wchar_t cls[128] = {}, path[MAX_PATH] = {};
    GetClassNameW(w, cls, 128);
    DWORD size = MAX_PATH;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        if (!QueryFullProcessImageNameW(p, 0, path, &size)) path[0] = 0;
        CloseHandle(p);
    }
    const wchar_t* file = std::wcsrchr(path, L'\\');
    return std::format("{} (window class {})", narrow(file ? file + 1 : path), narrow(cls));
}

// A reopened controller (another USB port, a Bluetooth drop) comes back as a new GyroLib endpoint whose bias is zero: the
// manual calibration saved in gyrolib.ini isn't applied to it, and with the pad in hand automatic calibration may not learn
// it back, so the view drifts at the sensor's own offset until a manual recalibration (MODLOG 2026-11-14, RDR2). Once
// motion is back, load gyrolib.ini again so its saved calibration applies to the new endpoint; if the bias still reads zero
// a few seconds later, a notice asks for a recalibration. Only when the controller had a calibration before the reopen:
// a pad never calibrated (bias zero all along, nothing saved in gyrolib.ini) lost nothing, and reopens are common at
// start with Steam Input (it takes the pad over) or when the panel opens.
struct ReopenRestore {
    ULONGLONG load_at = 0, check_at = 0;
    bool had_calibration = false;
} g_reopen;

bool zero_bias(const gl_vec3& b) { return b.x == 0 && b.y == 0 && b.z == 0; }

void restore_after_reopen(const gl_diagnostics& d, ULONGLONG now, bool reopened, bool had_calibration) {
    if (reopened) {
        g_reopen.load_at = now + 1000;
        g_reopen.check_at = 0;
        g_reopen.had_calibration = had_calibration;
        return;
    }
    // Only for SDL motion: Steam Input samples never get a local bias (GyroLib), so zero is normal there.
    if (g_reopen.load_at && now >= g_reopen.load_at && d.source == GL_SOURCE_SDL && d.accepted_samples > 200) {
        g_reopen.load_at = 0;
        g_reopen.check_at = now + 5000;
        if (!zero_bias(d.bias)) {
            log("gyro: the reopened controller kept its calibration: bias=(%.2f %.2f %.2f)", d.bias.x, d.bias.y, d.bias.z);
            g_reopen.check_at = 0;
            return;
        }
        const char* path = gl_get_settings_path(g_gyro->get());
        const int32_t r = path && *path ? gl_load_settings(g_gyro->get(), path) : -1;
        log("gyro: the reopened controller has no calibration (bias 0 0 0): gyrolib.ini loaded again for its saved one "
            "(result %d)", r);
    }
    if (g_reopen.check_at && now >= g_reopen.check_at) {
        g_reopen.check_at = 0;
        if (d.source != GL_SOURCE_SDL) return;
        if (!zero_bias(d.bias)) {
            log("gyro: calibration restored after the reopen: bias=(%.2f %.2f %.2f)", d.bias.x, d.bias.y, d.bias.z);
            return;
        }
        if (!g_reopen.had_calibration) {
            log("gyro: no calibration after the reopen (bias 0 0 0), none before it either: no notice");
            return;
        }
        log("gyro: calibration still missing after the reopen (bias 0 0 0): notice to recalibrate");
        notify::show(notice::text<notice::Id::ReconnectedUncalibrated>(), 12);
    }
}

// What the "gyro on/off" line can't see: focus, GyroLib's own permission (activation mode, focus, pause, menus,
// calibration) and the sensor stream. A gyro that stops while Gyro4All still says "gyro on" shows up here.
void log_gyro_changes(bool focused, const gl_gyro_state& gs) {
    static StateLog focus, enabled, motion, still, source;
    static StateLog touch{0};  // logged only once a controller has touch sensors
    static uint64_t last_samples = 0;
    static gl_vec3 last_bias{};
    gl_diagnostics d{};
    gl_get_diagnostics(g_gyro->get(), &d);
    const ULONGLONG now = GetTickCount64();
    // With the bias, so a drift that stops after an Alt+Tab can be told apart: bias learned while unfocused, or not the gyro.
    if (focus.changed(focused, now, 500))
        log("focus: %s (bias=(%.2f %.2f %.2f))",
            focused                ? "the game window is in front"
            : host::steam_overlay_open() ? "lost to the Steam overlay"
                                   : ("lost to " + foreground_window()).c_str(),
            d.bias.x, d.bias.y, d.bias.z);
    if (enabled.changed(gs.enabled != 0, now, 1000))
        log("gyro: GyroLib %s", gs.enabled ? "enables the gyro"
                                           : "suspends the gyro (activation mode, focus, pause, menus or calibration)");
    if (motion.changed(gs.motion_available != 0, now, 1000))
        log("gyro: motion data %s", gs.motion_available ? "available" : "lost (no controller with a gyro)");
    if (source.changed(int(d.source), now, 0)) log("gyro: motion source %u", d.source);
    // Which touch sensors GyroLib sees (under Steam Input through its sensor worker): the panel offers STICK TOUCH and
    // GRIP SENSOR only for these.
    uint32_t stick = 0, grip = 0;
    for (uint32_t i = 0, n = gl_endpoint_count(g_gyro->get()); i < n; ++i) {
        gl_endpoint e{};
        if (gl_get_endpoint(g_gyro->get(), i, &e) != GL_OK || !e.connected) continue;
        stick |= e.caps.stick_touch;
        grip |= e.caps.grip_touch;
    }
    if (touch.changed(int(stick | grip << 8), now, 0))
        log("gyro: touch sensors: sticks %u, grips %u (0 none, 1 left, 2 right, 3 both)", stick, grip);
    if (still.changed(d.stationary != 0, now, 3000))
        log("gyro: the controller %s", d.stationary ? "reads as lying still" : "moves");
    const bool reopened = d.accepted_samples < last_samples;
    if (reopened)
        log("gyro: GyroLib's sample count restarted (%llu -> %llu): the controller was reopened",
            (unsigned long long)last_samples, (unsigned long long)d.accepted_samples);
    last_samples = d.accepted_samples;
    restore_after_reopen(d, now, reopened, !zero_bias(last_bias));
    last_bias = d.bias;
}

// Steamworks SDKs before 1.48 (Horizon Zero Dawn's steam_api64.dll) export no SteamAPI_SteamInput_v00N accessor, which
// GyroLib's reader looks for. Their public SteamInternal_FindOrCreateUserInterface (what the SDK's SteamInput() calls)
// gives SteamInput001, the only version such a DLL's flat functions were built for; it feeds GyroLib's provider adapter
// (gl_steam_create). Not SteamClient(): that legacy export's interface version doesn't match the flat functions'.
namespace legacy_steam {
struct MotionData {  // InputMotionData_t
    float quat_x, quat_y, quat_z, quat_w;
    float accel_x, accel_y, accel_z;  // +/-32768 = +/-2 g
    float vel_x, vel_y, vel_z;        // +/-32768 = +/-2000 deg/s
};
using Handle_t = int32_t(__cdecl*)();
using FindInterface_t = void*(__cdecl*)(int32_t user, const char* version);
using Connected_t = int(__cdecl*)(void* input, uint64_t* handles);
using Motion_t = MotionData(__cdecl*)(void* input, uint64_t handle);

void* g_input = nullptr;
Connected_t g_connected = nullptr;
Motion_t g_motion = nullptr;
gl_steam* g_reader = nullptr;
int g_pads_connected = 0;  // controllers this reader's Steam Input reported at its last poll

bool has_accessor(HMODULE steam) {
    for (int v = 1; v <= 9; ++v) {
        char name[32];
        std::snprintf(name, sizeof name, "SteamAPI_SteamInput_v%03d", v);
        if (GetProcAddress(steam, name)) return true;
    }
    return false;
}

std::atomic<bool> g_faulted{false};  // an access violation in the game's Steam DLL: the reader reports nothing more

// SteamAPI_Shutdown frees steamclient's DLL, and with it the object behind g_input, while the game's window can still pump
// messages, so Gyro4All's frames still run. It sets the user to 0: checked right before every call. The __try isn't enough,
// a game with its own vectored handler takes the access violation as a crash (Cyberpunk 2077, on closing).
Handle_t g_user = nullptr;  // SteamAPI_GetHSteamUser: only reads a variable of the game's Steam DLL
bool steam_up() { return !g_user || g_user() != 0; }

int connected(uint64_t* all) {
    if (g_faulted || !steam_up()) return 0;
    __try {
        return g_connected(g_input, all);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return 0;
    }
}

bool read_motion(uint64_t handle, MotionData* m) {
    if (g_faulted || !steam_up()) return false;
    __try {
        *m = g_motion(g_input, handle);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return false;
    }
}

using InputType_t = int(__cdecl*)(void* input, uint64_t handle);
int input_type(InputType_t type, uint64_t handle) {
    __try {
        return type(g_input, handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return 0;
    }
}

// Whether the only controller of the game's Steam Input is known to be no Valve one (ESteamInputType: 2-3 Xbox, 5-13
// PlayStation, Switch and mobile). Unknown, generic and newer types say nothing: false, as when it can't be asked.
bool other_makers_pad() {
    uint64_t all[16] = {};
    if (!g_input || !g_connected || connected(all) != 1) return false;
    const HMODULE steam = GetModuleHandleW(L"" G4A_STEAM_API);
    const auto type = steam ? reinterpret_cast<InputType_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetInputTypeForHandle"))
                            : nullptr;
    if (!type) return false;
    const int kind = input_type(type, all[0]);
    const bool other = kind == 2 || kind == 3 || (kind >= 5 && kind <= 13);
    static int logged = -1;
    if (std::exchange(logged, kind) != kind)
        log("gyro: the game's Steam Input controller is of type %d: %s", kind,
            other ? "another maker's, not joined with the Valve one" : "may be the Valve one");
    return other;
}

uint32_t GL_CALL handles(void*, uint64_t* out, uint32_t capacity) {
    uint64_t all[16] = {};  // STEAM_INPUT_MAX_COUNT
    const int n = std::clamp(connected(all), 0, 16);
    const uint32_t count = std::min(uint32_t(n), capacity);
    std::memcpy(out, all, count * sizeof(uint64_t));
    g_pads_connected = n;
    return count;
}

extern uint64_t g_now_ns;  // this frame's poll time (defined with the controls below)

uint32_t GL_CALL motion(void*, uint64_t handle, gl_steam_motion* out) {
    MotionData m{};
    if (!read_motion(handle, &m)) return 0;
    *out = {m.accel_x, m.accel_y, m.accel_z, m.vel_x, m.vel_y, m.vel_z};
    return 1;
}

// Controls. These old DLLs have no raw button state, only the game's own actions. The ones read here are Horizon Zero
// Dawn's (action set GamepadSetting), named after the Xbox-style button they stand for; under its official layout each one
// is that physical button. A button counts only while its action is bound to a physical origin, and its label is that
// origin's name from Steam, so a remapped layout still shows which button is read.
#pragma pack(push, 1)  // isteaminput.h packs these to 1
struct DigitalData {
    bool state, active;
};
struct AnalogData {
    int32_t mode;
    float x, y;
    bool active;
};
#pragma pack(pop)
static_assert(sizeof(DigitalData) == 2 && sizeof(AnalogData) == 13);
using ActionHandle_t = uint64_t(__cdecl*)(void* input, const char* name);
using Digital_t = DigitalData(__cdecl*)(void* input, uint64_t handle, uint64_t action);
using Analog_t = AnalogData(__cdecl*)(void* input, uint64_t handle, uint64_t action);
using CurrentSet_t = uint64_t(__cdecl*)(void* input, uint64_t handle);
using Origins_t = int(__cdecl*)(void* input, uint64_t handle, uint64_t set, uint64_t action, int32_t* origins);
using OriginName_t = const char*(__cdecl*)(void* input, int32_t origin);

struct Button {
    const char* action;
    uint32_t ordinal;  // SDL_GamepadButton
};
constexpr Button kButtons[] = {
    {"button_a", SDL_GAMEPAD_BUTTON_SOUTH},
    {"button_b", SDL_GAMEPAD_BUTTON_EAST},
    {"button_x", SDL_GAMEPAD_BUTTON_WEST},
    {"button_y", SDL_GAMEPAD_BUTTON_NORTH},
    {"button_start", SDL_GAMEPAD_BUTTON_START},
    {"button_touchpad", SDL_GAMEPAD_BUTTON_TOUCHPAD},
    // The game has no action for Back (DualSense Create): its touchpad click is the map, Back's place on an Xbox pad. Read
    // as Back too, so GyroLib's Start + Back panel shortcut (shown only when both exist) is Options + touchpad here.
    {"button_touchpad", SDL_GAMEPAD_BUTTON_BACK},
    {"left_stick_click", SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {"right_stick_click", SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {"left_bumper", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"right_bumper", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"dpad_up", SDL_GAMEPAD_BUTTON_DPAD_UP},
    {"dpad_down", SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    {"dpad_left", SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {"dpad_right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    {"right_back_panel", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1},
    {"left_back_panel", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1},
};
enum { kLeftStick, kRightStick, kLeftTrigger, kRightTrigger, kAnalogs };
constexpr const char* kAnalogNames[kAnalogs] = {"left_stick", "right_stick", "left_trigger", "right_trigger"};
constexpr int kMaxOrigins = 8;  // STEAM_INPUT_MAX_ORIGINS

ActionHandle_t g_digital_handle = nullptr, g_analog_handle = nullptr;
Digital_t g_digital = nullptr;
Analog_t g_analog = nullptr;
CurrentSet_t g_current_set = nullptr;
Origins_t g_digital_origins = nullptr, g_analog_origins = nullptr;
OriginName_t g_origin_name = nullptr;

uint64_t g_digital_actions[std::size(kButtons)] = {};
uint64_t g_analog_actions[kAnalogs] = {};
bool g_actions_ready = false;
ULONGLONG g_next_action_lookup = 0;
uint64_t g_now_ns = 0;

struct Pad {
    uint64_t handle = 0;
    uint32_t buttons = 0;   // bound buttons, SDL ordinal bits
    uint32_t analogs = 0;   // bound analog actions, 1 << kLeftStick...
    ULONGLONG next_origins = 0;
    std::array<std::string, 32> labels;
    std::string trigger_labels[2];
};
std::array<Pad, 16> g_pads;
uint32_t g_nav_buttons = 0;  // the first controller's buttons and axes this frame, for the panel's navigation
int16_t g_nav_axes[6] = {};
bool g_nav_seen = false;

// While a panel captures the gamepad, the game's own reads of its actions return released buttons and centred axes. The
// game calls Steam Input through the interface object (C++ virtuals), not the flat functions Gyro4All calls, so the
// object gets a private vtable (com::make_private) with these two slots replaced; Gyro4All's own reads (t_ours) pass.
std::atomic<bool> g_block_game{false};
std::atomic<uint32_t> g_held_reads{0}, g_held_inputs{0};  // the game's reads while blocked, and those with some input
ThreadValue<bool> t_ours;
// The virtuals return their struct through a hidden pointer (ret), as MSVC does for member functions. x64: one calling
// convention (__fastcall is it). x86: __thiscall (this in ecx, the rest on the stack, popped by the callee), which a free
// function can't declare: __fastcall with an unused second parameter (edx) passes and pops exactly the same.
#if defined(_M_IX86)
#define G4A_THIS_EDX , void* /*edx*/
#define G4A_EDX , nullptr
#else
#define G4A_THIS_EDX
#define G4A_EDX
#endif
using VDigital_t = DigitalData*(__fastcall*)(void* self G4A_THIS_EDX, DigitalData* ret, uint64_t handle, uint64_t action);
using VAnalog_t = AnalogData*(__fastcall*)(void* self G4A_THIS_EDX, AnalogData* ret, uint64_t handle, uint64_t action);
// The two interfaces a game can read its actions through: ISteamInput, and the older ISteamController, still in new DLLs
// (The Last of Us Part II gets both and reads only the second). Same functions and structs, other vtable slots.
enum ActionApi { kSteamInputApi, kSteamControllerApi, kActionApis };
struct ActionReads {
    int digital_slot = -1, analog_slot = -1;
    VDigital_t digital = nullptr;
    VAnalog_t analog = nullptr;
    bool hooked = false;
};
ActionReads g_action_reads[kActionApis];

// GyroLib's Start + Back panel shortcut kept from the game's reads of its Start and Back actions (menu_chord_filter.hpp):
// the two actions (0 = unknown), whether the shortcut can open the panel, and a filter per controller.
std::atomic<uint64_t> g_chord_start{0}, g_chord_back{0};
std::atomic<bool> g_chord_enabled{false};
std::mutex g_chord_mutex;
struct ChordPad {
    uint64_t handle = 0;
    MenuChordFilter filter;
};
ChordPad g_chord_pads[16];

template <ActionApi Api>
DigitalData* __fastcall hk_vdigital(void* self G4A_THIS_EDX, DigitalData* ret, uint64_t handle, uint64_t action) {
    const auto original = com::original_of(self, g_action_reads[Api].digital_slot, g_action_reads[Api].digital);
    DigitalData* r = original(self G4A_EDX, ret, handle, action);
    if (t_ours || !r) return r;
    if (g_block_game.load(std::memory_order_relaxed)) {
        g_held_reads.fetch_add(1, std::memory_order_relaxed);
        if (r->state) g_held_inputs.fetch_add(1, std::memory_order_relaxed);
        r->state = false;
    }
    const uint64_t start = g_chord_start.load(std::memory_order_relaxed), back = g_chord_back.load(std::memory_order_relaxed);
    if (!action || !start || !back || start == back || (action != start && action != back)) return r;
    DigitalData other{};
    original(self G4A_EDX, &other, handle, action == start ? back : start);
    const uint32_t mine = action == start ? MenuChordFilter::kStart : MenuChordFilter::kBack;
    const uint32_t theirs = mine ^ (MenuChordFilter::kStart | MenuChordFilter::kBack);
    const uint32_t down = (r->state ? mine : 0) | (other.state ? theirs : 0);
    MenuChordFilter::Result f;
    {
        std::lock_guard lock(g_chord_mutex);
        ChordPad* pad = nullptr;
        for (ChordPad& p : g_chord_pads)
            if (p.handle == handle) pad = &p;
        for (ChordPad& p : g_chord_pads)
            if (!pad && !p.handle) pad = &p, p.handle = handle;
        if (!pad) return r;
        f = pad->filter.update(down, g_chord_enabled.load(std::memory_order_relaxed), MenuChordFilter::now_ms());
    }
    if (f.hide & mine) r->state = false;
    if ((f.tap & mine) && !g_block_game.load(std::memory_order_relaxed)) r->state = r->active = true;
    return r;
}
// A brief right-stick touch the game gets (camera_waits_for_stick): until this time, this deflection.
std::atomic<uint64_t> g_nudge_until{0};
std::atomic<float> g_nudge_x{0}, g_nudge_y{0};
template <ActionApi Api>
AnalogData* __fastcall hk_vanalog(void* self G4A_THIS_EDX, AnalogData* ret, uint64_t handle, uint64_t action) {
    const auto original = com::original_of(self, g_action_reads[Api].analog_slot, g_action_reads[Api].analog);
    AnalogData* r = original(self G4A_EDX, ret, handle, action);
    if (!t_ours && g_block_game.load(std::memory_order_relaxed) && r) {
        g_held_reads.fetch_add(1, std::memory_order_relaxed);
        if (r->x != 0 || r->y != 0) g_held_inputs.fetch_add(1, std::memory_order_relaxed);
        r->x = r->y = 0;
    } else if (!t_ours && r && action && action == g_analog_actions[kRightStick] &&
             g_now_ns < g_nudge_until.load(std::memory_order_relaxed) && std::fabs(r->x) + std::fabs(r->y) < 0.2f) {
        r->x = g_nudge_x.load(std::memory_order_relaxed);
        r->y = g_nudge_y.load(std::memory_order_relaxed);
        r->active = true;
    }
    return r;
}

// The vtable slot a flat function calls: its first call/jmp through [rax+disp] (mov rax,[rcx] first; x86: [eax+disp],
// the same encoding).
int flat_slot(const void* flat) {
    const uint8_t* c = static_cast<const uint8_t*>(flat);
    uint8_t b[96] = {};
    SIZE_T got = 0;
    if (!c || !ReadProcessMemory(GetCurrentProcess(), c, b, sizeof b, &got) || got != sizeof b) return -1;
    for (int i = 0; i + 2 < int(sizeof b); ++i) {
        if (b[i] != 0xFF) continue;
        const uint8_t m = b[i + 1];
        if (m == 0x50 || m == 0x60) return b[i + 2] / int(sizeof(void*));  // call/jmp [rax+disp8]
        if ((m == 0x90 || m == 0xA0) && i + 6 <= int(sizeof b)) {  // call/jmp [rax+disp32]
            int32_t d = 0;
            std::memcpy(&d, b + i + 2, 4);
            return d / int(sizeof(void*));
        }
    }
    return -1;
}

void hook_game_reads(ActionApi api, void* object, void* digital_flat, void* analog_flat) {
    ActionReads& reads = g_action_reads[api];
    if (reads.hooked) return;
    const char* const name = api == kSteamInputApi ? "ISteamInput" : "ISteamController";
    const int digital = flat_slot(digital_flat), analog = flat_slot(analog_flat);
    if (digital < 0 || analog < 0 || digital > 64 || analog > 64) {
        log("gyro: Steam Input: %s action data slots not found (%d, %d); the game keeps the controller under the panel", name,
            digital, analog);
        return;
    }
    void** vt = com::vtable_of(object);
    reads.digital_slot = digital;
    reads.analog_slot = analog;
    reads.digital = reinterpret_cast<VDigital_t>(vt[digital]);
    reads.analog = reinterpret_cast<VAnalog_t>(vt[analog]);
    const com::SlotHook input_hooks[] = {{digital, reinterpret_cast<void*>(&hk_vdigital<kSteamInputApi>)},
                                         {analog, reinterpret_cast<void*>(&hk_vanalog<kSteamInputApi>)}};
    const com::SlotHook controller_hooks[] = {{digital, reinterpret_cast<void*>(&hk_vdigital<kSteamControllerApi>)},
                                              {analog, reinterpret_cast<void*>(&hk_vanalog<kSteamControllerApi>)}};
    reads.hooked = com::make_private(object, api == kSteamInputApi ? input_hooks : controller_hooks, std::size(input_hooks));
    log("gyro: Steam Input: the game's %s action reads %s (slots %d, %d): held back while a panel captures the controller",
        name, reads.hooked ? "hooked" : "not hooked", digital, analog);
}

// One guarded call into the game's Steam DLL: an access violation turns the reader off instead of closing the game.
template <class F>
bool guarded(F&& call) {
    if (g_faulted || !steam_up()) return false;
    t_ours = true;
    __try {
        call();
        t_ours = false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        t_ours = false;
        g_faulted = true;
        return false;
    }
}

// The action handles exist once the game has loaded its action manifest; looked up again once a second until then.
bool actions_ready() {
    if (g_actions_ready) return true;
    if (!g_digital_handle || !g_analog_handle || !g_digital || !g_analog) return false;
    const ULONGLONG now = GetTickCount64();
    if (now < g_next_action_lookup) return false;
    g_next_action_lookup = now + 1000;
    int found = 0;
    for (size_t i = 0; i < std::size(kButtons); ++i)
        if (guarded([&] { g_digital_actions[i] = g_digital_handle(g_input, kButtons[i].action); }) && g_digital_actions[i])
            ++found;
    for (int i = 0; i < kAnalogs; ++i)
        if (guarded([&] { g_analog_actions[i] = g_analog_handle(g_input, kAnalogNames[i]); }) && g_analog_actions[i])
            ++found;
    if (!found) return false;
    g_actions_ready = true;
    for (size_t i = 0; i < std::size(kButtons); ++i) {  // the panel shortcut's actions (hk_vdigital)
        if (kButtons[i].ordinal == SDL_GAMEPAD_BUTTON_START && g_digital_actions[i]) g_chord_start = g_digital_actions[i];
        if (kButtons[i].ordinal == SDL_GAMEPAD_BUTTON_BACK && g_digital_actions[i]) g_chord_back = g_digital_actions[i];
    }
    log("gyro: Steam Input controls: %d of %zu of the game's action handles found", found, std::size(kButtons) + kAnalogs);
    return true;
}

Pad& pad(uint64_t handle) {
    for (Pad& p : g_pads)
        if (p.handle == handle) return p;
    for (Pad& p : g_pads)
        if (!p.handle) return p = Pad{handle};
    return g_pads[0] = Pad{handle};
}

std::string origin_name(int32_t origin) {
    const char* name = nullptr;
    if (g_origin_name) guarded([&] { name = g_origin_name(g_input, origin); });
    return name ? name : "";
}

// Which actions have a physical origin in the current action set, and that origin's name. Once a second: layouts change.
void refresh_origins(Pad& p) {
    const ULONGLONG now = GetTickCount64();
    if (now < p.next_origins) return;
    p.next_origins = now + 1000;
    uint64_t set = 0;
    if (!g_current_set || !g_digital_origins || !guarded([&] { set = g_current_set(g_input, p.handle); }) || !set) return;
    uint32_t buttons = 0, analogs = 0;
    for (size_t i = 0; i < std::size(kButtons); ++i) {
        int32_t origins[kMaxOrigins] = {};
        int n = 0;
        if (!g_digital_actions[i] ||
            !guarded([&] { n = g_digital_origins(g_input, p.handle, set, g_digital_actions[i], origins); }) || n <= 0)
            continue;
        buttons |= 1u << kButtons[i].ordinal;
        p.labels[kButtons[i].ordinal] = origin_name(origins[0]);
    }
    for (int i = 0; i < kAnalogs && g_analog_origins; ++i) {
        int32_t origins[kMaxOrigins] = {};
        int n = 0;
        if (!g_analog_actions[i] ||
            !guarded([&] { n = g_analog_origins(g_input, p.handle, set, g_analog_actions[i], origins); }) || n <= 0)
            continue;
        analogs |= 1u << i;
        if (i >= kLeftTrigger) p.trigger_labels[i - kLeftTrigger] = origin_name(origins[0]);
    }
    if (buttons != p.buttons || analogs != p.analogs)
        log("gyro: Steam Input controls of %016llx: buttons %08x, sticks %s%s, triggers %s%s", (unsigned long long)p.handle,
            buttons, analogs & 1 << kLeftStick ? "L" : "", analogs & 1 << kRightStick ? "R" : "",
            analogs & 1 << kLeftTrigger ? "L" : "", analogs & 1 << kRightTrigger ? "R" : "");
    p.buttons = buttons;
    p.analogs = analogs;
}

bool read_analog(uint64_t handle, int index, AnalogData* a) {
    *a = {};
    return g_analog_actions[index] && guarded([&] { *a = g_analog(g_input, handle, g_analog_actions[index]); }) &&
           a->active && std::isfinite(a->x) && std::isfinite(a->y);
}

uint32_t GL_CALL controls(void*, uint64_t handle, gl_capabilities* caps, gl_controls* out) {
    if (!actions_ready()) return 0;
    Pad& p = pad(handle);
    refresh_origins(p);
    uint32_t pressed = 0;
    for (size_t i = 0; i < std::size(kButtons); ++i) {
        const uint32_t bit = 1u << kButtons[i].ordinal;
        DigitalData d{};
        if ((p.buttons & bit) && guarded([&] { d = g_digital(g_input, handle, g_digital_actions[i]); }) && d.active &&
            d.state)
            pressed |= bit;
    }
    caps->buttons = p.buttons;
    caps->sticks = (p.analogs & 1 << kLeftStick ? GL_LEFT : 0) | (p.analogs & 1 << kRightStick ? GL_RIGHT : 0);
    *out = {};
    out->timestamp_ns = g_now_ns;
    out->buttons = pressed;
    AnalogData a{};
    if ((p.analogs & 1 << kLeftStick) && read_analog(handle, kLeftStick, &a)) {
        out->left_x = std::clamp(a.x, -1.f, 1.f);
        out->left_y = std::clamp(a.y, -1.f, 1.f);
    }
    if ((p.analogs & 1 << kRightStick) && read_analog(handle, kRightStick, &a)) {
        out->right_x = std::clamp(a.x, -1.f, 1.f);
        out->right_y = std::clamp(a.y, -1.f, 1.f);
    }
    if (&p == &g_pads[0] || !g_pads[0].handle) {  // the panel's navigation: the first controller, SDL ranges (down = +Y)
        g_nav_buttons = pressed;
        auto axis = [](float v) { return int16_t(std::clamp(v, -1.f, 1.f) * 32767); };
        g_nav_axes[0] = axis(out->left_x);
        g_nav_axes[1] = axis(-out->left_y);
        g_nav_axes[2] = axis(out->right_x);
        g_nav_axes[3] = axis(-out->right_y);
        g_nav_seen = true;
    }
    return 1;
}

const char* GL_CALL button_label(void*, uint64_t handle, uint32_t button) {
    for (const Pad& p : g_pads)
        if (p.handle == handle && button < 32 && (p.buttons & 1u << button) && !p.labels[button].empty())
            return p.labels[button].c_str();
    return nullptr;
}

// Triggers go beside the provider (it has no trigger field): their travel, and their names, for each pad Steam reads.
void submit_triggers(gl_context* ctx, gl_steam* reader) {
    for (const Pad& p : g_pads) {
        if (!p.handle || !(p.analogs & (1 << kLeftTrigger | 1 << kRightTrigger))) continue;
        const uint64_t endpoint = gl_steam_endpoint_for_handle(reader, p.handle);
        if (!endpoint) continue;
        gl_trigger_input t{};
        t.timestamp_ns = g_now_ns;
        AnalogData a{};
        if ((p.analogs & 1 << kLeftTrigger) && read_analog(p.handle, kLeftTrigger, &a)) {
            t.available |= GL_LEFT;
            t.left = std::clamp(a.x, 0.f, 1.f);
        }
        if ((p.analogs & 1 << kRightTrigger) && read_analog(p.handle, kRightTrigger, &a)) {
            t.available |= GL_RIGHT;
            t.right = std::clamp(a.x, 0.f, 1.f);
        }
        if (t.available) gl_submit_trigger_input(ctx, endpoint, &t);
        for (int side = 0; side < 2; ++side)
            if (!p.trigger_labels[side].empty())
                gl_set_trigger_label(ctx, endpoint, side ? GL_RIGHT : GL_LEFT, p.trigger_labels[side].c_str());
    }
}

// DLLs with an accessor (GyroLib's own reader, gl_steam_runtime): the game's ISteamInput through the same flat functions,
// only for new_steam_frame. The accessor returns null until the game has initialised Steam: tried again once a second.
using Accessor_t = void*(__cdecl*)();
void* call_accessor(Accessor_t accessor) {
    __try {
        return accessor();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return nullptr;
    }
}

void bind_accessor(HMODULE steam) {
    static ULONGLONG next = 0;
    if (g_input || g_faulted || !steam) return;
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 1000;
    g_user = reinterpret_cast<Handle_t>(GetProcAddress(steam, "SteamAPI_GetHSteamUser"));
    if (!steam_up()) return;
    g_connected = reinterpret_cast<Connected_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetConnectedControllers"));
    g_motion = reinterpret_cast<Motion_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetMotionData"));
    if (!g_connected || !g_motion) {
        next = ~0ull;
        return;
    }
    for (int v = 9; v >= 1; --v) {
        char name[32];
        std::snprintf(name, sizeof name, "SteamAPI_SteamInput_v%03d", v);
        auto accessor = reinterpret_cast<Accessor_t>(GetProcAddress(steam, name));
        if (!accessor) continue;
        g_input = call_accessor(accessor);
        if (g_input) log("gyro: Steam Input read only on the game's new Steam frames (its %s)", name);
        return;
    }
    next = ~0ull;
}

// The same hold for a game on the accessor route (The Last of Us Part II under its official layout: neither XInput nor a
// pad to hide, only its actions): hooked the first time a panel takes the controller while Steam Input has one. Which of
// the two interfaces the game reads isn't known, so both are.
void hook_accessor_reads() {
    static bool tried = false;
    if (tried || g_reader || !g_input || g_faulted) return;
    uint64_t handles[16] = {};
    if (connected(handles) <= 0) return;
    tried = true;
    const HMODULE steam = GetModuleHandleW(L"" G4A_STEAM_API);
    if (!steam) return;
    const auto address = [steam](const char* name) { return reinterpret_cast<void*>(GetProcAddress(steam, name)); };
    void* digital = address("SteamAPI_ISteamInput_GetDigitalActionData");
    void* analog = address("SteamAPI_ISteamInput_GetAnalogActionData");
    if (digital && analog) hook_game_reads(kSteamInputApi, g_input, digital, analog);
    digital = address("SteamAPI_ISteamController_GetDigitalActionData");
    analog = address("SteamAPI_ISteamController_GetAnalogActionData");
    if (!digital || !analog) return;
    for (int v = 9; v >= 1; --v) {  // a DLL exports one, its own SDK's
        char name[32];
        std::snprintf(name, sizeof name, "SteamAPI_SteamController_v%03d", v);
        const auto accessor = reinterpret_cast<Accessor_t>(GetProcAddress(steam, name));
        if (!accessor) continue;
        if (void* const controller = call_accessor(accessor)) hook_game_reads(kSteamControllerApi, controller, digital, analog);
        return;
    }
}

// True when any connected controller's motion differs from the last call's (a new Steam frame), or there is none. Every
// controller, not only the first: one without a gyro (an Xbox pad beside a Steam Controller) never changes, and checking
// only it would never poll again.
bool new_steam_frame() {
    if (!g_input) return true;
    uint64_t all[16] = {};
    const int n = std::clamp(connected(all), 0, 16);
    if (n == 0) return true;
    static MotionData last[16]{};
    static uint64_t last_handle[16]{};
    bool changed = false;
    for (int i = 0; i < n; ++i) {
        MotionData m{};
        if (!read_motion(all[i], &m)) return true;
        if (all[i] != last_handle[i] || std::memcmp(&m, &last[i], sizeof m) != 0) changed = true;
        last[i] = m;
        last_handle[i] = all[i];
    }
    return changed;
}

// The modern GyroLib Steam bridge supplies motion only. Read an opted-in game's menu actions even when its motion
// data has not advanced. Steam Input reports the two actions on the same controller for the shortcut.
void poll_menu_chord(gl_context* ctx, Engine::SteamMenuActions actions, bool focused, bool panel_changed) {
    static MenuChord chord;
    static uint64_t start_action = 0, back_action = 0;
    static ULONGLONG next_lookup = 0;
    bool available = false, any_pressed = false, both_pressed = false;
    if (actions.start && actions.back && g_input && !g_faulted && focused && overlay::available() && gl_get_gamepad_menu_shortcut(ctx)) {
        const ULONGLONG now = GetTickCount64();
        if ((!start_action || !back_action) && now >= next_lookup) {
            next_lookup = now + 1000;
            const HMODULE steam = GetModuleHandleW(L"" G4A_STEAM_API);
            if (steam) {
                g_digital_handle = reinterpret_cast<ActionHandle_t>(
                    GetProcAddress(steam, "SteamAPI_ISteamInput_GetDigitalActionHandle"));
                g_digital = reinterpret_cast<Digital_t>(
                    GetProcAddress(steam, "SteamAPI_ISteamInput_GetDigitalActionData"));
            }
            if (g_digital_handle && g_digital && guarded([&] {
                    start_action = g_digital_handle(g_input, actions.start);
                    back_action = g_digital_handle(g_input, actions.back);
                }) && start_action && back_action) {
                log("panel: Steam Input Start + Back actions ready (%s + %s)", actions.start, actions.back);
                g_chord_start = start_action;
                g_chord_back = back_action;
                // The game's own reads of the two actions (hk_vdigital); the old Steamworks route hooked them already.
                const auto analog = steam ? GetProcAddress(steam, "SteamAPI_ISteamInput_GetAnalogActionData") : nullptr;
                if (analog)
                    hook_game_reads(kSteamInputApi, g_input, reinterpret_cast<void*>(g_digital), reinterpret_cast<void*>(analog));
            }
        }
        if (start_action && back_action && start_action != back_action) {
            uint64_t handles[16]{};
            const int count = std::clamp(connected(handles), 0, 16);
            for (int i = 0; i < count; ++i) {
                DigitalData start{}, back{};
                if (!guarded([&] {
                        start = g_digital(g_input, handles[i], start_action);
                        back = g_digital(g_input, handles[i], back_action);
                    }) || !start.active || !back.active) continue;
                available = true;
                any_pressed |= start.state || back.state;
                both_pressed |= start.state && back.state;
            }
        }
    }
    if (chord.update(available, any_pressed, both_pressed) && !panel_changed) {
        const bool open = !gl_panel_open(ctx);
        gl_set_panel_open(ctx, open ? 1 : 0);
        log("panel: Steam Input Start + Back %s", open ? "opened the panel" : "closed the panel");
    }
}

// The interface from the old route, in its own frame: an access violation inside the game's Steam DLL turns the reader off
// instead of closing the game.
void* query_input(Handle_t user, FindInterface_t find) {
    __try {
        const int32_t u = user();
        return u ? find(u, "SteamInput001") : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// The game shut Steam down (it does on closing): the interface is gone. GyroLib's reader checks this itself.
void drop_after_shutdown() {
    if (!g_input || steam_up()) return;
    g_input = nullptr;
    g_pads_connected = 0;
    log("gyro: the game shut Steam down: its Steam Input is no longer read");
}

// Null when the DLL has an accessor (GyroLib's own reader then) or lacks the old route.
gl_steam* create(HMODULE steam) {
    if (has_accessor(steam)) return nullptr;
    auto user = reinterpret_cast<Handle_t>(GetProcAddress(steam, "SteamAPI_GetHSteamUser"));
    auto find = reinterpret_cast<FindInterface_t>(GetProcAddress(steam, "SteamInternal_FindOrCreateUserInterface"));
    g_connected = reinterpret_cast<Connected_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetConnectedControllers"));
    g_motion = reinterpret_cast<Motion_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetMotionData"));
    if (!user || !find || !g_connected || !g_motion) return nullptr;
    g_user = user;
    log("gyro: the game's " G4A_STEAM_API " predates SDK 1.48; asking it for SteamInput001");
    g_input = query_input(user, find);
    log("gyro: SteamInput001 %s", g_input ? "found" : "not available");
    if (!g_input) return nullptr;
    g_digital_handle = reinterpret_cast<ActionHandle_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetDigitalActionHandle"));
    g_analog_handle = reinterpret_cast<ActionHandle_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetAnalogActionHandle"));
    g_digital = reinterpret_cast<Digital_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetDigitalActionData"));
    g_analog = reinterpret_cast<Analog_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetAnalogActionData"));
    g_current_set = reinterpret_cast<CurrentSet_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetCurrentActionSet"));
    g_digital_origins = reinterpret_cast<Origins_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetDigitalActionOrigins"));
    g_analog_origins = reinterpret_cast<Origins_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetAnalogActionOrigins"));
    g_origin_name = reinterpret_cast<OriginName_t>(GetProcAddress(steam, "SteamAPI_ISteamInput_GetStringForActionOrigin"));
    static const gl_steam_provider provider{nullptr, &handles, &motion, &controls};
    gl_steam* reader = gl_steam_create(g_gyro->get(), &provider);
    if (reader) gl_steam_set_button_label_provider(reader, &button_label, nullptr);
    if (reader && g_digital && g_analog)
        hook_game_reads(kSteamInputApi, g_input, reinterpret_cast<void*>(g_digital), reinterpret_cast<void*>(g_analog));
    return reader;
}
}  // namespace legacy_steam

// A game that reads its controller through Steam Input's own API with its official in-game layout gets no Steam virtual
// pad while it has focus, and Steam hides the physical controller from the game's process: GyroLib then sees only its
// Steam Input endpoint ("Steam Input controller"), with no controls of its own, so the panel can't be used with the
// controller and its controller settings are missing (Horizon Forbidden West, MODLOG 2026-12-09). Told once, after
// 5 s in focus like that. Not with Gyro4All's reader for old Steamworks DLLs (Horizon Zero Dawn): it shows the controller.
void warn_hidden_controller(bool focused) {
    static ULONGLONG since = 0;
    static bool told = false;
    if (told || legacy_steam::g_reader) return;
    bool steam = false, sdl = false;
    for (uint32_t i = 0, n = gl_endpoint_count(g_gyro->get()); i < n; ++i) {
        gl_endpoint e{};
        if (gl_get_endpoint(g_gyro->get(), i, &e) != GL_OK || !e.connected) continue;
        steam |= e.source == GL_SOURCE_STEAM;
        sdl |= e.source == GL_SOURCE_SDL;
    }
    const ULONGLONG now = GetTickCount64();
    if (!focused || !steam || sdl) {
        since = 0;
        return;
    }
    if (!since) since = now;
    if (now - since < 5000) return;
    told = true;
    log("gyro: Steam Input hides the controller: GyroLib sees only Steam Input's endpoint, no controller of its own "
        "(the game's official Steam Input layout)");
    notify::show(notice::text<notice::Id::SteamInputOfficialLayout>(), 15);
}

// GyroLib's reader calls into the game's Steam DLL, and not every one is Steam's: GOG's Steam wrapper faults on the first
// call (Mullet Mad Jack, GOG). The reader is dropped then, and left undestroyed: its state is unknown after the fault.
int32_t poll_runtime(uint64_t now_ns) {
    __try {
        return gl_steam_runtime_poll(g_steam, now_ns, ++g_steam_frame);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_steam = nullptr;
        g_next_steam_check = ~0ull;
        log("gyro: Steam Input reader off: access violation in the game's " G4A_STEAM_API);
        return GL_UNAVAILABLE;
    }
}

// Game thread, after the SDL poll and before gl_update, once per frame (the game updates Steam once per frame too).
void poll_steam(uint64_t now_ns) {
    if (!g_steam && !legacy_steam::g_reader) {
        const ULONGLONG now = GetTickCount64();
        if (now < g_next_steam_check) return;
        g_next_steam_check = now + 1000;
        HMODULE steam = GetModuleHandleW(L"" G4A_STEAM_API);
        if (!steam) return;
        legacy_steam::g_reader = legacy_steam::create(steam);
        if (legacy_steam::g_reader) {
            log("gyro: Steam Input reader started (the game's " G4A_STEAM_API " predates SDK 1.48: SteamInput001)");
        } else {
            g_steam = gl_steam_runtime_create(g_gyro->get());
            log("gyro: Steam Input reader %s (the game's " G4A_STEAM_API ")", g_steam ? "started" : "unavailable");
        }
        if (!g_steam && !legacy_steam::g_reader) {
            g_next_steam_check = ~0ull;
            return;
        }
    }
    // The old DLLs' motion changes once per game Steam frame (SteamAPI_RunFrame), and Gyro4All's frame can run several
    // times between two (Horizon Zero Dawn: about 660 polls a second at 145 fps): every poll was a new sample to
    // GyroLib, and the turn came out ~4.7 times too large. Polled only when the first controller's data changed. GyroLib's
    // own reader (newer DLLs) too: DOOM: The Dark Ages turned ~4 times too far under Steam Input (~1040 polls a second).
    legacy_steam::drop_after_shutdown();
    if (legacy_steam::g_reader && !legacy_steam::g_input) return;
    if (g_steam) legacy_steam::bind_accessor(GetModuleHandleW(L"" G4A_STEAM_API));
    if ((legacy_steam::g_reader || g_steam) && !legacy_steam::new_steam_frame()) return;
    legacy_steam::g_now_ns = now_ns;
    const int32_t r = legacy_steam::g_reader ? gl_steam_poll(legacy_steam::g_reader, now_ns, ++g_steam_frame)
                                             : poll_runtime(now_ns);
    if (legacy_steam::g_reader && r == GL_OK) legacy_steam::submit_triggers(g_gyro->get(), legacy_steam::g_reader);
    if (legacy_steam::g_reader)
        panel_host::set_steam_pad(legacy_steam::g_pads_connected > 0 && legacy_steam::g_nav_seen, legacy_steam::g_nav_buttons,
                                  legacy_steam::g_nav_axes);
    if (legacy_steam::g_reader)
        overlay::steam_pad_navigation(legacy_steam::g_pads_connected > 0 ? legacy_steam::g_nav_buttons : 0, now_ns);
    static int32_t last = 1;
    static std::string last_error;
    const char* error = g_steam                      ? gl_steam_runtime_error(g_steam)
                        : legacy_steam::g_faulted    ? "access violation in the game's " G4A_STEAM_API "; reader off"
                                                     : nullptr;
    const std::string text = error ? error : "";
    if (r != last || text != last_error) {
        last = r;
        last_error = text;
        log("gyro: Steam Input reader: %s%s%s", r == GL_OK ? "ok" : r == GL_UNAVAILABLE ? "unavailable" : "error",
            text.empty() ? "" : ": ", text.c_str());
    }
}

// GyroLib's flick stick uses the right stick in this GyroLib view: any mode but Off and touchpad only (the effective
// value, so a controller without a right stick reads as Off).
bool flick_uses_stick(uint32_t view) {
    if (!view) return false;
    char id[48];
    std::snprintf(id, sizeof id, "context.%u.flick.mode", view);
    double mode = GL_FLICK_OFF;
    if (gl_setting_get_effective(g_gyro->get(), id, &mode) != GL_OK) return false;
    return int(mode) != GL_FLICK_OFF && int(mode) != GL_FLICK_TOUCHPAD;
}

// The stick camera's state: kept for the status line, logged when it changes (not for idle, which follows the gyro's
// gate, logged already).
void log_stick_camera(const char* state) {
    if (g_stick_camera_state == state) return;
    g_stick_camera_state = state;
    static std::string logged;
    if (!*state || std::strncmp(state, "idle", 4) == 0 || logged == state) return;
    logged = state;
    log("stick camera: %s", state);
}

void frame() {
    if (!g_gyro && !start_gyro()) {
        g_failed = true;
        return;
    }
    check_settings_file();

    // Settings panel: attach once the game's swapchain (or D3D9 device) is known. Without a renderer, never
    // leave the (invisible) panel open, or it would hold the gyro suspended.
    overlay::attach(g_gyro->get());
    overlay::poll_menu_key(g_gyro->get(), host::game_has_focus());
    overlay::sync_settings_window(g_gyro->get());
    overlay::process();
    // The Gyro4All window expanded alone: GyroLib's panel is closed, so its own gate is off; the gyro stays off here.
    const bool settings_open = overlay::settings_open();
    if (!overlay::available() && gl_panel_open(g_gyro->get())) gl_set_panel_open(g_gyro->get(), 0);
    g_panel_busy = settings_open || gl_panel_open(g_gyro->get());

    const EngineFrame f = g_engine->read_frame();
    if (g_engine->views_changed()) {
        register_views();
        g_recenter_view = 0;  // decide recenter support again
        g_recenter_final = false;
    }
    const bool view = f.view_id != 0;

    gl_host_state host{};
    host.focused = host::game_has_focus();
    host.paused = f.paused;
    // Menus: some games (Cronos) show no cursor in gamepad menus, so pause and "no gameplay view" count too
    // (automatic "menus only" calibration needs it).
    host.menu_open = !f.in_game || f.cursor || f.paused || !view;
    host.camera_allowed = view && !f.cursor && !g_off_held && !settings_open;
    // Log every change of whether the gyro may turn the camera, with the reason, so a gyro that "suddenly stops"
    // can be matched to a cursor, a pause or a lost view at that exact moment.
    {
        const char* gate = settings_open ? "off: Gyro4All settings open"
                           : !view     ? "off: no gameplay view"
                           : f.cursor  ? "off: mouse cursor shown"
                           : f.paused  ? "off: game paused"
                           : g_off_held ? "off: a GyroOffButtons button held"
                                       : "on";
        static std::string last_gate;
        if (last_gate != gate) {
            last_gate = gate;
            log("gyro %s (target %s)", gate, f.target.c_str());
        }
    }
    const uint64_t now_ns = SDL_GetTicksNS();
    update_recenter_support(f.view_id);
    g_recenter_fraction = 0;
    // The default view (and the views that stand in for it, EngineFrame::base_view_id) reports the active sensitivity
    // profile instead (decided from last frame's buttons).
    const bool default_view = (f.base_view_id ? f.base_view_id : f.view_id) == 1;
    const uint32_t profile = default_view ? sensitivity_profile() : 0;
    if (profile != g_last_profile) {
        g_last_profile = profile;
        std::string label = "none";
        for (const ViewInfo& v : g_engine->views())
            if (v.id == f.view_id) label = v.label;
        for (const Profile& p : g_profiles)
            if (p.id == profile) label = p.label;
        log("profile: %s", label.c_str());
    }
    g_input->poll(now_ns);
    join_valve_pads_with_virtual_pads(g_gyro->get(), g_input->get());
    // GyroLib's SDL reader errors, its isolated sensor reader's first (under Steam Input it reads the hidden controller's
    // gyro): logged when they change.
    {
        static std::string last_error;
        const char* error = g_input->error();
        if (const std::string now_error = error ? error : ""; now_error != last_error) {
            last_error = now_error;
            log("gyro: SDL reader: %s", now_error.empty() ? "ok" : now_error.c_str());
        }
    }
    poll_steam(now_ns);
    const uint32_t active_view = profile ? profile : f.view_id;
    report_zoom(f, active_view, default_view, now_ns);
    const auto menu_actions = g_steam ? g_engine->steam_menu_actions() : Engine::SteamMenuActions{};
    const bool poll_menu_actions = menu_actions.start && menu_actions.back;
    const bool panel_was_open = poll_menu_actions && gl_panel_open(g_gyro->get());
    const gl_output out = g_gyro->update(now_ns, host, active_view);
    if (poll_menu_actions)
        legacy_steam::poll_menu_chord(g_gyro->get(), menu_actions, host.focused,
                                    panel_was_open != (gl_panel_open(g_gyro->get()) != 0));
    if (g_trigger_trace) {
        gl_trigger_input t{};
        gl_get_trigger_input(g_gyro->get(), &t);
        for (int side = 0; side < 2; ++side) {
            const uint32_t bit = side ? GL_RIGHT : GL_LEFT;
            const std::string line = g_trigger_traces[size_t(side)].update(
                now_ns, (t.available & bit) != 0, side ? t.right : t.left, gl_get_trigger_label(g_gyro->get(), bit));
            if (!line.empty()) log("%s", line.c_str());
        }
    }
    // GyroLib's flick stick needs the game's own right-stick rotation suppressed: possible for the controller shown to
    // the game as XInput, or when the game reads the controller itself through a checked report layout.
    SDL_Gamepad* pad = xinput::selected_gamepad(g_gyro->get(), g_input->get(), out);
    mark_touch_sensors();
    overlay::draw(pad);  // D3D11/D3D10/D3D9 games: GyroLib's static panel, built after gl_update
    // Gamepad access to the Gyro4All settings window: L3+R3 (both stick clicks) while the panel is open folds or
    // unfolds it. ImGui's gamepad nav cannot cross windows (the panel of GyroLib and the settings window are
    // separate), so the chord drives it through the panel API; the window itself is d-pad navigable once focused.
    {
        static bool expand_chord = false;
        const bool both_sticks =
            (pad && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_STICK) &&
             SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK)) ||
            (legacy_steam::g_reader && legacy_steam::g_pads_connected > 0 &&
             (~legacy_steam::g_nav_buttons & (1u << SDL_GAMEPAD_BUTTON_LEFT_STICK | 1u << SDL_GAMEPAD_BUTTON_RIGHT_STICK)) == 0);
        if (both_sticks && !expand_chord) {
            const bool open = gl_panel_open(g_gyro->get()) || settings_open || overlay::capture() != 0;
            static int logged = 0;
            if (logged++ < 8)
                log("panel: L3+R3 %s", open ? "folds or unfolds the Gyro4All settings window" : "ignored: no panel open");
            if (open) panel_host::expand_toggle();
        }
        expand_chord = both_sticks;
    }
    const bool neutral = panel_has_pad(g_gyro->get(), pad);
    {
        static uint64_t off_since = 0;
        bool held = false;
        for (int b : g_off_buttons) held = held || (pad && profile_button_down(pad, b));
        if (!held) off_since = 0;
        else if (!off_since) off_since = now_ns;
        g_off_held = held && now_ns - off_since >= uint64_t(g_off_hold_ms) * 1'000'000;
    }
    const bool aim_gameplay = default_view && host.camera_allowed && host.focused && !f.paused && !neutral;
    update_sensitivity_profiles(pad, aim_gameplay);
    localize_sensitivity_profiles(g_gyro->get());
    notice::set_language(g4a::settings_text::language_index(gl_get_language(g_gyro->get())));
    // Manual zoom levels, like the profiles: read after gl_update, reported on the next frame.
    if (manual_zoom()) {
        const auto down = [&](int b) { return pad && b >= 0 && profile_button_down(pad, b); };
        const bool reset = std::any_of(g_zoom.reset.begin(), g_zoom.reset.end(), down);
        const int before = g_zoom_levels.level();
        const int level = g_zoom_levels.update(aim_gameplay, down(g_zoom.aim), down(g_zoom.cycle), reset);
        if (level != before)
            log("zoom: %s", level ? std::format("level {} of {} ({:g} degrees)", level, g_zoom.levels.size(),
                                                g_zoom.levels[size_t(level - 1)]).c_str()
                                  : "not aiming");
    }
    xinput::set_neutral(neutral);
    nativepad::set_neutral(neutral);
    dinputpad::frame(neutral, pad);
    const unsigned panel_capture = overlay::capture();
    // Held until every button is released after the panel lets go: the press that closed it (cross on its close button,
    // circle, the shortcut) doesn't reach the game: neutral follows the SDL controller's buttons, g_nav_buttons the old
    // Steamworks reader's.
    {
        static bool blocking = false;
        const bool was_blocking = blocking;
        const bool captured = neutral || (panel_capture & GL_OVERLAY_CAPTURE_GAMEPAD) != 0;
        if (captured) legacy_steam::hook_accessor_reads();
        blocking = captured || (blocking && legacy_steam::g_nav_buttons != 0);
        legacy_steam::g_block_game.store(blocking, std::memory_order_relaxed);
        if (was_blocking && !blocking && legacy_steam::g_action_reads[legacy_steam::kSteamInputApi].hooked)
            log("panel: while it had the controller, the game's Steam Input action reads held back: %u, %u of them with input",
                legacy_steam::g_held_reads.exchange(0), legacy_steam::g_held_inputs.exchange(0));
    }
    dinputpad::set_capture((panel_capture & GL_OVERLAY_CAPTURE_MOUSE) != 0, (panel_capture & GL_OVERLAY_CAPTURE_KEYBOARD) != 0);
    // Steam Input's mouse, per GyroLib's input.steam_mouse row (Convert's turn joins the gyro's below).
    double mouse_pitch = 0, mouse_yaw = 0;
    bool under_steam_input = false;
    {
        steammouse::Frame m;
        m.ctx = g_gyro->get();
        m.pad = pad;
        m.view = profile ? profile : f.view_id;
        m.focused = host.focused;
        m.camera = view && host.camera_allowed && host.focused && !f.paused && !g_engine->hold_gyro();
        m.panel_mouse = (panel_capture & GL_OVERLAY_CAPTURE_MOUSE) != 0;
        m.legacy_steam = legacy_steam::g_reader && legacy_steam::g_pads_connected > 0;
        m.group_steam = selected_group_under_steam_input(g_gyro->get(), g_input->get());
        under_steam_input = m.group_steam;
        if (m.legacy_steam || m.group_steam || (pad && SDL_GetGamepadSteamHandle(pad))) nativepad::steam_input_seen();
        steammouse::frame(m, mouse_pitch, mouse_yaw);
    }
    // Long-press blocking: the activation button's press is held back from the game, or given to it as a short tap,
    // wherever the game reads that controller through a path Gyro4All can change.
    const longpress::Mask buttons = longpress::frame(g_gyro->get(), pad, now_ns, host.focused && !neutral, g_long_press);
    // GyroLib's Start + Back panel shortcut is kept from the game on each of its reads (menu_chord_filter.hpp), not
    // here: games read on their own threads, ahead of this frame, so a frame-level hide comes after the press.
    {
        const bool shortcut = host.focused && !neutral && overlay::available() && gl_get_gamepad_menu_shortcut(g_gyro->get());
        xinput::set_menu_chord(shortcut);
        nativepad::set_menu_chord(shortcut);
        dinputpad::set_menu_chord(shortcut);
        legacy_steam::g_chord_enabled.store(shortcut, std::memory_order_relaxed);
        wgipad::frame(shortcut, neutral);
    }
    const bool real_buttons = xinput::set_buttons(pad, buttons.hide, buttons.tap);
    const bool native_buttons = nativepad::set_buttons(buttons.hide, buttons.tap);
    // Stick camera: in gameplay (the gyro's camera gate, focus, no pause, no panel), unless GyroLib's flick stick uses the
    // right stick (it keeps priority) or the stick fallback gives the gyro's turn to the game's own stick.
    const bool stick_gameplay = g_stick_camera_on && pad && view && host.camera_allowed && host.focused && !f.paused &&
                                !neutral && !g_engine->hold_gyro();
    const bool flick = stick_gameplay && (out.suppress_native_right_stick || flick_uses_stick(profile ? profile : f.view_id));
    // A pass button held over kPassMs: the right stick goes to the game until every pass button is released.
    static uint64_t pass_since = 0;
    bool pass_held = false;
    for (int b : g_pass_buttons) pass_held = pass_held || (pad && profile_button_down(pad, b));
    if (!pass_held) pass_since = 0;
    else if (!pass_since) pass_since = now_ns;
    const bool passing = pass_held && now_ns - pass_since >= kPassMs * 1'000'000;
    const bool stick_want = stick_gameplay && !flick && !passing && !g_stick_fallback.active();
    const bool xinput_shown = xinput::frame(g_gyro->get(), g_input->get(), out, stick_want, under_steam_input);
    // The selected pad is a real XInput controller the game polls (Steam Input's virtual pad, an Xbox pad): its right
    // stick is centred for the game while GyroLib's flick stick owns it.
    xinput::set_real_stick_hidden(real_buttons && !xinput_shown && out.suppress_native_right_stick != 0);
    const bool native = nativepad::frame(pad, (out.suppress_native_right_stick != 0 || stick_want) && !xinput_shown);
    learn_dualsense();
    unlearn_dualsense();
    // The stick camera turns only where the game reads the centred stick (otherwise both would turn the camera).
    const bool stick_active = stick_want && (xinput_shown || native);
    g_stick_hidden = stick_active || out.suppress_native_right_stick != 0;
    double stick_pitch = 0, stick_yaw = 0;
    if (stick_active)
        g_stick_camera.turn(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0f,
                            -SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f, now_ns, stick_pitch, stick_yaw);
    else g_stick_camera.reset();
    log_stick_camera(!g_stick_camera_on ? ""
                     : stick_active      ? (xinput_shown ? "on (the controller shown as XInput)"
                                                         : "on (the game's own controller reports)")
                     : flick             ? "off while GyroLib's flick stick uses the right stick"
                     : stick_gameplay && passing ? "idle (a StickCameraPassButtons button held: the stick goes to the game)"
                     : stick_gameplay && g_stick_fallback.active() ? "off while the stick fallback turns the camera"
                     : stick_want ? "unavailable: Gyro4All can't hide the right stick from the game here (Steam Input, a "
                                    "real Xbox controller, or the game's own controller reports not checked yet: move "
                                    "the right stick)"
                                  : "idle (no gameplay)");
    // Flick stick through the game's own reports only with NativeFlickStick=1 (StickCamera=1 arms them too); through a
    // real XInput controller the game polls (Steam Input) wherever long-press blocking works on it.
    const bool flick_suppression = xinput_shown || real_buttons || (native && g_native_flick);
    const bool long_press = xinput_shown || real_buttons || native_buttons;
    if (flick_suppression != g_stick_suppression || long_press != g_long_press) {
        g_stick_suppression = flick_suppression;
        if (long_press != g_long_press)
            log("long-press blocking %s", long_press ? (xinput_shown ? "available (the controller shown as XInput)"
                                                       : real_buttons ? "available (the real XInput controller)"
                                                                      : "available (the game's own controller reports)")
                                                     : "unavailable: the game reads the controller in a way Gyro4All can't change");
        g_long_press = long_press;
        gl_set_host_capabilities(g_gyro->get(), GL_HOST_MENU_STATE |
                                                    (g_stick_suppression ? GL_HOST_NATIVE_STICK_SUPPRESSION : 0u) |
                                                    (g_long_press ? GL_HOST_LONG_PRESS_BLOCKING : 0u));
    }

    double gyro_deg = 0;  // gyro rotation actually written this frame
    double pitch = out.pitch_degrees, yaw = out.yaw_degrees;
    {
        gl_gyro_state gs{};
        gl_get_gyro_state(g_gyro->get(), &gs);
        const bool camera = view && host.camera_allowed && gs.enabled;
        log_gyro_changes(host.focused, gs);
        warn_hidden_controller(host.focused);
        // Played back in sensor time while the gyro may turn the camera; otherwise what wasn't played back is dropped.
        // Not Steam's motion: it has no sensor timestamps (GyroLib stamps it on arrival), and played back with the
        // pacer's extrapolation it turned about 1.3 times too far (Horizon Zero Dawn's reader for old Steamworks DLLs,
        // whose motion GyroLib reports as source SDL).
        // GyroLib's own Steam reader too (source Steam): its samples carry the arrival time, not the sensor's. Another
        // endpoint: the pacer starts over (its clock offsets belong to the old one).
        if (out.endpoint_id && out.endpoint_id != g_motion_endpoint) {
            if (g_motion_endpoint) g_pacer.configure(g_pacer.settings());
            g_motion_endpoint = out.endpoint_id;
        }
        if (camera && !g_engine->hold_gyro() && !legacy_steam::g_reader && out.source != GL_SOURCE_STEAM)
            g_pacer.frame(now_ns, pitch, yaw);
        else g_pacer.reset();
        g_delivery.on_update(camera, gs.new_samples, out.yaw_degrees != 0 || out.pitch_degrees != 0);
        trace_frame(now_ns, camera, gs.new_samples, out, pitch, yaw);
    }
    // The game holds its camera until it sees the right stick (camera_waits_for_stick): when the gyro starts turning in
    // that time, the game sees a right-stick touch toward the turn for kNudgeNs: in its old Steam Input reads (Horizon
    // Zero Dawn), else in the pad input it reads itself (its own HID reports, XInput, DirectInput; Horizon Forbidden
    // West), through the stick outputs below.
    static uint64_t pad_nudge_until = 0;
    static float pad_nudge_x = 0, pad_nudge_y = 0;
    {
        static uint32_t waited = 0;
        static bool nudged = false;
        const uint32_t waits = view && host.camera_allowed ? g_engine->camera_waits_for_stick() : 0;
        if (waits && waits != waited) nudged = false;
        waited = waits;
        if (waits && !nudged && std::fabs(yaw) + std::fabs(pitch) > 0.02) {
            nudged = true;
            constexpr uint64_t kNudgeNs = 100'000'000;
            constexpr float kNudge = 0.3f;
            const double n = std::max(std::fabs(yaw), std::fabs(pitch));
            const float x = float(kNudge * yaw / n), y = float(kNudge * pitch / n);
            if (legacy_steam::g_reader) {
                legacy_steam::g_nudge_x = x;
                legacy_steam::g_nudge_y = y;
                legacy_steam::g_nudge_until = now_ns + kNudgeNs;
            } else {
                pad_nudge_x = x;
                pad_nudge_y = y;
                pad_nudge_until = now_ns + kNudgeNs;
            }
            static int logged = 0;
            if (logged++ < 3) log("gyro: the game holds its camera until the right stick moves: a %d ms touch given", int(kNudgeNs / 1'000'000));
        }
    }
    // Stick fallback: when the game undoes the gyro's camera writes, its turn goes to the game as right-stick input;
    // when the engine has no hook for the game's camera at all, always (blind). StickFallback=0: never.
    const bool turning = view && host.camera_allowed && !g_engine->hold_gyro();
    MomentFrame moment;  // this frame, for MarkKey=
    double moment_pitch = 0, moment_yaw = 0;
    if (g_fallback_off) {
        static bool logged = false;
        if (f.no_camera && !f.no_camera_for_now && !logged) {
            logged = true;
            log("stick fallback: off (StickFallback=0), and the engine has no hook for this game's camera: the gyro "
                "can't turn it");
            notify::show(notice::text<notice::Id::NoCameraNoFallback>(), 10);
        }
    } else if (f.no_camera || f.stick_pitch || f.stick_yaw) {
        if (g_mark_key.vk && !f.no_camera) {
            uintptr_t camera = 0;
            moment.known = g_engine->view_angles(moment_pitch, moment_yaw, camera);
        }
        g_stick_fallback.frame_blind(turning && host.focused && !f.paused && !neutral, now_ns,
                                     f.stick_yaw && !f.no_camera ? "the engine writes the pitch, the yaw goes to the stick "
                                                                   "(blind: no angles to learn from)"
                                                                 : nullptr);
    } else {
        double view_pitch = 0, view_yaw = 0;
        uintptr_t camera = 0;
        const bool known = turning && !neutral && g_engine->view_angles(view_pitch, view_yaw, camera);
        // The stick camera's turn counts as the player's stick: no verdict on the gyro's writes while it turns (a turn
        // against the game's pitch limit is no undone write, and isn't owed to the game's stick).
        const bool player_stick = (stick_active && (stick_pitch != 0 || stick_yaw != 0)) ||
                                  (pad && (std::abs(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX)) > 6000 ||
                                           std::abs(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY)) > 6000));
        if (g_fallback_test) {
            // Forced in the first minute of gameplay and every other one after, detection only in between (to compare
            // both in any game).
            static const ULONGLONG since = GetTickCount64();
            static int phase = -1;
            const int now_phase = int((GetTickCount64() - since) / 60000 % 2);
            if (now_phase != phase) {
                phase = now_phase;
                g_stick_fallback.force(phase == 0);
                log("stick fallback test: %s for a minute", phase == 0 ? "forced on" : "detection only");
                notify::show(phase == 0 ? notice::text<notice::Id::FallbackTestStick>() : notice::text<notice::Id::FallbackTestDirect>(), 4);
            }
        }
        g_stick_fallback.frame(known, view_pitch, view_yaw, camera, player_stick, now_ns,
                                known ? g_engine->game_yaw_turn() : 0, !f.stick_unlike);
        if (known) moment.known = true, moment_pitch = view_pitch, moment_yaw = view_yaw;
        else if (g_mark_key.vk && !f.no_camera) moment.known = g_engine->view_angles(moment_pitch, moment_yaw, camera);
    }
    if (const WriteVerdict verdict = g_stick_fallback.take_verdict(); verdict != WriteVerdict::None) {
        if (verdict == WriteVerdict::Started)
            log("stick fallback:   at that moment: view %u, target %s, %s", f.view_id, f.target.c_str(),
                g_engine->status_scene().c_str());
        g_engine->write_judged(verdict);
    }
    // The stick camera's turn goes with the gyro's (one write; the engine's follow check sees both); the stick fallback
    // judges and owes the gyro's share only.
    double turn_pitch = pitch + stick_pitch + mouse_pitch, turn_yaw = yaw + stick_yaw + mouse_yaw;
    double gyro_pitch = pitch, gyro_yaw = yaw;  // the gyro's share of the turn
    if (turning && (turn_yaw != 0 || turn_pitch != 0)) {
        // A turn the view can't take (past the game's pitch limit) is left out, the gyro's share in proportion.
        const double asked_pitch = turn_pitch, asked_yaw = turn_yaw;
        g_engine->limit_turn(turn_pitch, turn_yaw);
        if (turn_pitch != asked_pitch) gyro_pitch *= asked_pitch != 0 ? turn_pitch / asked_pitch : 0;
        if (turn_yaw != asked_yaw) gyro_yaw *= asked_yaw != 0 ? turn_yaw / asked_yaw : 0;
    }
    if (turning && f.stick_pitch && (turn_yaw != 0 || turn_pitch != 0)) {
        // Yaw written by the engine, the gyro's pitch to the blind stick fallback (EngineFrame::stick_pitch).
        const bool written = turn_yaw != 0 && g_engine->apply(0, turn_yaw);
        if (written) {
            g_applied_this_frame = true;
            g_applied_yaw += turn_yaw;
            gyro_deg = std::abs(turn_yaw);
            moment.wrote_yaw = float(turn_yaw);
        }
        if (gyro_pitch != 0) g_stick_fallback.turn(gyro_pitch, 0, false);
        moment.mode = 'P', moment.stick_pitch = float(gyro_pitch);
    } else if (turning && f.stick_yaw && !f.no_camera && (turn_yaw != 0 || turn_pitch != 0)) {
        // Pitch written by the engine, the gyro's yaw to the blind stick fallback (EngineFrame::stick_yaw).
        const bool written = turn_pitch != 0 && g_engine->apply(turn_pitch, 0);
        if (written) {
            g_applied_this_frame = true;
            g_applied_pitch += turn_pitch;
            gyro_deg = std::abs(turn_pitch);
            moment.wrote_pitch = float(turn_pitch);
        }
        if (gyro_yaw != 0) g_stick_fallback.turn(0, gyro_yaw, false);
        moment.mode = 'Y', moment.stick_yaw = float(gyro_yaw);
    } else if (turning && (turn_yaw != 0 || turn_pitch != 0)) {
        const bool direct = g_stick_fallback.direct();
        const bool written = direct && g_engine->apply(turn_pitch, turn_yaw);
        if (written) {
            g_applied_this_frame = true;
            g_applied_yaw += turn_yaw;
            g_applied_pitch += turn_pitch;
            gyro_deg = std::abs(turn_yaw) + std::abs(turn_pitch);
            moment.wrote_yaw = float(turn_yaw), moment.wrote_pitch = float(turn_pitch);
        }
        if (gyro_yaw != 0 || gyro_pitch != 0) g_stick_fallback.turn(gyro_pitch, gyro_yaw, written);
        moment.mode = written ? 'D' : g_stick_fallback.blind() ? 'B' : 'S';
        if (!written) moment.stick_yaw = float(gyro_yaw), moment.stick_pitch = float(gyro_pitch);
    }
    float stick_x = 0, stick_y = 0;
    if (!g_stick_fallback.stick(stick_x, stick_y) || neutral) stick_x = stick_y = 0;
    if (f.stick_nudge_x != 0 && stick_x == 0 && stick_y == 0 && !neutral && host.focused && !f.paused)
        stick_x = std::clamp(f.stick_nudge_x, -1.0f, 1.0f);
    if (now_ns < pad_nudge_until && stick_x == 0 && stick_y == 0 && !neutral && host.focused && !f.paused) {
        stick_x = pad_nudge_x;
        stick_y = pad_nudge_y;
    }
    trace_stick();
    save_stick_model();
    dinputpad::set_stick(stick_x, stick_y);
    xinput::set_stick(stick_x, stick_y);
    nativepad::set_stick(stick_x, stick_y);
    // Recenter after the gyro delta (GyroLib's order); it isn't gyro motion, so the follow check doesn't count it.
    if (g_recenter_fraction > 0 && view && f.view_id == g_recenter_view && g_recenter_supported && host.camera_allowed &&
        !g_engine->hold_gyro()) {
        if (g_engine->recenter(g_recenter_fraction)) g_applied_this_frame = true;
        else log("recenter: view %u rotation not written, request dropped", f.view_id);
    }
    // Convert movement's share of the yaw asked for: the follow check judges the gyro's (and stick camera's) turn only.
    const double own_yaw = std::abs(yaw + stick_yaw), convert_yaw = std::abs(mouse_yaw);
    const double follow_share = convert_yaw > 0 ? own_yaw / (own_yaw + convert_yaw) : 1.0;
    g_engine->after_frame(gyro_deg, follow_share);
    if (g_mark_key.vk) {
        moment.ns = now_ns;
        moment.gyro_yaw = float(yaw), moment.gyro_pitch = float(pitch);
        moment.cam_yaw = float(moment_yaw), moment.cam_pitch = float(moment_pitch);
        g_moments.add(moment);
        if (probe_key_pressed(g_mark_key, host.focused, g_mark_down)) {
            static int marks = 0;
            log("mark %d (%s): view %u, target %s, %s%s", ++marks, g_mark_key.name.c_str(), f.view_id, f.target.c_str(),
                g_engine->status_scene().c_str(), g_stick_fallback.active() ? ", stick fallback on" : "");
            log("mark %d:   the last 4 s (degrees right and up; frames: D written, S stick fallback, B stick blind, Y yaw to "
                "the stick, P pitch to the stick, - gyro off):", marks);
            for (const std::string& line : g_moments.summary(now_ns)) log("mark %d:   %s", marks, line.c_str());
            MessageBeep(MB_OK);
        }
    }

    const ULONGLONG now = GetTickCount64();
    if (now >= g_next_status) {
        g_next_status = now + kStatusMs;
        status();
        perf::report();
    }
}

}  // namespace

namespace host {

bool steam_overlay_open() {
    // Steam's in-game overlay (Shift+Tab, the Steam button) draws inside the game window, which keeps the focus, and is
    // driven with the same injected mouse Steam Input makes from a trackpad or the gyro: blocking that mouse while it is
    // open leaves the overlay without a cursor (MODLOG 2026-12-06). GameOverlayRenderer's exports, no arguments: true
    // while the overlay is open (SteamOverlayIsUsingMouse: in its desktop mode; ...Gamepad: in either mode). Looked up
    // again every 5 s until Steam has injected the renderer.
    using Fn = bool(__cdecl*)();
    static Fn mouse = nullptr, gamepad = nullptr;
    static ULONGLONG next_look = 0;
    // Under Wine/Proton the overlay is Steam's native one and the name answers with Proton's lsteamclient.dll, whose
    // SteamOverlayIsUsing* are Wine stubs: calling one aborts the game (issue #149). The check stays off there.
    static const bool wine = [] {
        const bool found = under_wine();
        if (found) log("steam overlay: running under Wine/Proton; the overlay check is off");
        return found;
    }();
    if (wine) return false;
    if (!mouse && !gamepad) {
        const ULONGLONG now = GetTickCount64();
        if (now < next_look) return false;
        next_look = now + 5000;
        HMODULE renderer = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN,
                                sizeof(void*) == 8 ? L"GameOverlayRenderer64.dll" : L"GameOverlayRenderer.dll", &renderer))
            return false;
        mouse = reinterpret_cast<Fn>(GetProcAddress(renderer, "SteamOverlayIsUsingMouse"));
        gamepad = reinterpret_cast<Fn>(GetProcAddress(renderer, "SteamOverlayIsUsingGamepad"));
        log("steam overlay: GameOverlayRenderer found (%s%s); the gyro and the Steam Input mouse rows pause while it is open",
            mouse ? "SteamOverlayIsUsingMouse" : "", gamepad ? (mouse ? ", SteamOverlayIsUsingGamepad" : "SteamOverlayIsUsingGamepad") : "");
    }
    return (mouse && mouse()) || (gamepad && gamepad());
}

bool under_wine() {
    static const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
    return wine;
}

bool game_has_focus() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId() && !steam_overlay_open();
}

bool right_stick_moving(bool* available) {
    gl_flick_input fi{};
    if (!g_gyro || gl_get_flick_input(g_gyro->get(), &fi) != GL_OK || !(fi.available & GL_FLICK_INPUT_STICK)) return false;
    if (available) *available = true;
    return std::hypot(fi.stick_x, fi.stick_y) > 0.3f;
}

bool mouse_moving() { return GetTickCount64() - g_mouse_moved_at.load() < 150; }

bool panel_open() { return g_panel_busy; }

bool stick_hidden() { return g_stick_hidden; }

bool stick_fallback_active() { return g_stick_fallback.active(); }

}  // namespace host

void host_raw_input(void* raw_input_handle) {
    RAWINPUT raw{};
    UINT size = sizeof(raw);
    // A HID report doesn't fit (or isn't a mouse): that read fails and is ignored.
    if (GetRawInputData(static_cast<HRAWINPUT>(raw_input_handle), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) ==
        UINT(-1))
        return;
    if (raw.header.dwType != RIM_TYPEMOUSE || (raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) return;
    if (raw.data.mouse.lLastX != 0 || raw.data.mouse.lLastY != 0) g_mouse_moved_at = GetTickCount64();
}

void host_configure(Engine& engine) {
    g_engine = &engine;
    settings::ensure_file(engine.default_settings());
    const int trace = settings::get(L"MotionTrace", 0);
    g_trace.wanted = trace != 0;
    g_trace.seconds = trace > 1 ? trace : 30;
    if (g_trace.wanted) log("settings: MotionTrace=%d (%d s from the first gameplay frame)", trace, g_trace.seconds);
    g_trigger_trace = settings::get(L"TriggerTrace", 0) != 0;
    if (g_trigger_trace) log("settings: TriggerTrace=1 (one line per trigger hold: how much it moves while held)");
    // On-screen notices (camera check, probe progress); Notices=0 keeps them in the log only.
    const bool notices = settings::get(L"Notices", 1) != 0;
    log("settings: Notices=%d (Gyro4All.ini, the game's profile overrides)", notices ? 1 : 0);
    notify::set_enabled(notices);
    notice::set_language(g4a::settings_text::language_index(windows_language()));  // until GyroLib's panel has one
    engine.configure();
    load_sensitivity_profiles(true);
    g_native_flick = settings::get(L"NativeFlickStick", 0) != 0;
    // StickFallback=0: for games whose camera writes always last, where the fallback would only start by mistake (the
    // gyro pushed against a pitch limit, a scene that takes the camera over) and turn the camera through the stick.
    g_fallback_off = settings::get(L"StickFallback", 1) == 0;
    if (g_fallback_off) log("settings: StickFallback=0 (the gyro never goes to the game as right-stick input)");
    g_fallback_test = !g_fallback_off && settings::get(L"StickFallbackTest", 0) != 0;
    g_mark_key = parse_probe_key(settings::get_string(L"MarkKey"));
    if (g_mark_key.vk) log("settings: MarkKey=%s (logs the last 4 s of the gyro's turns when pressed)", g_mark_key.name.c_str());
    if (g_fallback_test) log("settings: StickFallbackTest=1 (the stick fallback forced on every other minute)");
    // The game's stick as the stick fallback learnt it in an earlier session (written to the profile by save_stick_model).
    if (const std::string saved = settings::get_string(L"StickFallbackLearned"); !saved.empty()) {
        const std::string what = g_stick_fallback.restore(saved) ? "(the game's stick: " + g_stick_fallback.model().describe() + ")"
                                                                 : std::string("(unreadable: ignored, learnt again)");
        log("settings: StickFallbackLearned=%s %s", saved.c_str(), what.c_str());
    }
    load_pacer("Gyro4All.ini, the game's profile overrides", true);
    load_zoom("Gyro4All.ini, the game's profile overrides");
    load_off_buttons("Gyro4All.ini, the game's profile overrides");
    g_stick_camera_on = settings::get(L"StickCamera", 0) != 0;
    if (g_stick_camera_on) load_stick_camera("Gyro4All.ini, the game's profile overrides");
    file_changed(settings::settings_path(), g_mod_ini_time);
    file_changed(settings::profile_path(), g_profile_ini_time);
    // The game's own PlayStation reports: right-stick suppression for flick stick and the stick camera.
    nativepad::install(g_native_flick || g_stick_camera_on, settings::get(L"DualSenseAsDualShock4", 0) != 0,
                       settings::profile_setting(L"DualSenseAsDualShock4") == "1" &&
                           settings::profile_setting(L"DualSenseAsDualShock4Learned") == "1");
    xinput::Settings xs;
    xs.mode = settings::get(L"XInput", xinput::Auto);
    xs.nintendo_labels = settings::get(L"XInputNintendoLabels", 0) != 0;
    xs.touchpad_back = settings::get(L"XInputTouchpadBack", 1) != 0;
    xs.trace = settings::get(L"XInputTrace", 0) != 0;
    xs.export_hooks = engine.managed_input();
    xs.refuse_wgi = engine.wgi_falls_back_to_xinput();
    xs.xinput_only = engine.reads_xinput_only();
    xs.window_class = engine.window_class();
    xs.controllers_changed = [] { g_engine->controllers_changed(); };
    xinput::install(xs);
    // The game's DirectInput controllers: idle while GyroLib's panel has the controller (every XInput mode), and
    // XInput auto mode's sign (registered by xinput::install).
    dinputpad::install();
    // Diagnostics: which code writes an address (finding a camera's source); off unless WriteWatch is set.
    if (!settings::get_string(L"WriteWatch").empty()) writewatch::start();
    // Diagnostics: the exceptions that end the game, logged when raised; off unless CrashLog=1.
    if (settings::get(L"CrashLog", 0)) crashlog::start();
}

bool host_frame() {
    if (g_failed) return false;
    g_applied_this_frame = false;
    try {
        frame();
    } catch (const std::exception& e) {
        log("fatal: %s (gyro disabled for this session)", e.what());
        g_failed = true;
    } catch (...) {
        log("fatal: unknown exception (gyro disabled for this session)");
        g_failed = true;
    }
    return g_applied_this_frame;
}

}  // namespace gyro4all
