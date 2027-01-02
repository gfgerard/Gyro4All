// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The interface between the engine-neutral core and an engine module (engines/<engine>/). The core owns the loader,
// hooks, GyroLib, the controller (XInput, native pad), the overlay and notices; an engine module finds the game's
// scene and camera and turns the view. Adding an engine: a new engines/<engine>/ module implementing Engine, listed
// in src/engine_registry.cpp. The core never includes anything from engines/.
//
// Threads: detect/module_prefix/window_class/default_settings/configure/frame_source run in DllMain; everything else on
// the game thread, once per frame (read_frame, recenter_support, then apply and recenter, then after_frame), where all
// GyroLib calls happen too. The game thread is the main thread (the core's PeekMessageW hook) unless the engine
// runs the frame itself (frame_source).
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace gyro4all {

// A gameplay view, registered with GyroLib as a settings context (its own sensitivity, curves...).
struct ViewInfo {
    uint32_t id = 1;     // 1 = the default view
    std::string label;
    uint32_t parent = 0; // settings inheritance (0 = none)
    bool zoom_available = false;  // the engine can report this view's current and unzoomed vertical FOV
    // GyroLib settings this view starts with (keys without the "context.<id>." prefix, e.g. "gyro.activation"); a saved
    // gyrolib.ini overrides them, as it does the mod's other defaults.
    std::vector<std::pair<std::string, double>> defaults = {};
};

struct ZoomFov {
    double current_vertical = 0;
    double reference_vertical = 0;
};

// What the core needs from the engine each frame.
struct EngineFrame {
    bool in_game = false;  // a local player exists (else: loading, front end)
    bool paused = false;   // the game is paused
    bool cursor = false;   // the mouse cursor is shown (menus, inventories)
    uint32_t view_id = 0;  // the active gameplay view (0 = none: menus, cutscenes, spectator)
    // The view view_id stands in for, when the engine switches between several rotations of one camera (Unreal's
    // Match=Camera views): the default view (1) for its alternatives, so the sensitivity profiles apply to them too.
    // 0 = view_id itself.
    uint32_t base_view_id = 0;
    std::string target;    // what the camera looks at (e.g. its class), for the log
    // The engine has no hook for this game's camera at all (no camera model fits it): the gyro then always goes to the
    // game as right-stick input (the stick fallback, blind: no angles to learn from, no camera writes). Report the
    // default view (view_id 1, in_game) with it, so the gyro's gate (focus, pause, cursor) and GyroLib's view still
    // apply.
    bool no_camera = false;
    // With no_camera: only for now (another camera, a menu, loading), the engine has its hooks in this game. So no "camera
    // wasn't found" notice with StickFallback=0.
    bool no_camera_for_now = false;
    // The engine turns the yaw itself but not the pitch this frame (Resident Evil 5's camera modes whose pitch is the
    // stick's position itself): apply() gets the yaw only (pitch 0), and the gyro's pitch goes to the game as
    // right-stick input (the stick fallback, blind, on that axis only).
    bool stick_pitch = false;
    // The other way round: the engine turns the pitch itself but not the yaw this frame (RDR2's first-person camera while
    // the game holds it to the body's heading): apply() gets the pitch only (yaw 0), and the gyro's yaw goes to the game
    // as right-stick input (the stick fallback, blind, on that axis only).
    bool stick_yaw = false;
    // The game's stick turns this camera otherwise than its usual ones (RDR2's cover camera: slower, another curve): the
    // stick fallback still runs but doesn't learn its model (saved for the whole game) from it.
    bool stick_unlike = false;
    // Current and unzoomed reference FOV for GyroLib's zoom compensation. Both vertical degrees, same projection.
    // Empty or invalid values bypass compensation for this update; the engine converts any horizontal FOV itself.
    std::optional<ZoomFov> zoom_fov;
    // A small right-stick deflection (-1..1, horizontal) shown to the game this frame, while the player's own stick and
    // the stick fallback are idle: for games whose camera only goes free after seeing stick input (0 = none).
    float stick_nudge_x = 0;
};

// What the stick fallback found about the gyro's camera writes this frame (Engine::write_judged).
enum class WriteVerdict {
    None,
    Kept,       // last frame's write lasted
    Undone,     // the game put the camera back (also a probe write while the fallback runs)
    Started,    // ... for the last of the writes in a row that start the stick fallback
    KeptAgain,  // that fallback ended: the game keeps the writes again
    Ended,      // that fallback ended otherwise (another camera, no readable view, a stick that turns nothing)
};

// View ids of the core's sensitivity profiles (ADS, ALT_ADS, OTHER): an engine must not give them to its own views.
inline constexpr uint32_t kSensitivityViewIds[] = {1001, 1002, 1003};

class Engine {
public:
    virtual ~Engine() = default;
    virtual const char* name() const = 0;  // "Unreal"; also the value of Engine= in Gyro4All.ini
    // DllMain: the game was made with this engine (cheap checks on the exe and its folder only).
    virtual bool detect(const std::wstring& exe_path) const = 0;
    // DllMain: file-name prefix of the game's own DLLs (modular builds), hooked like the exe ("" = the exe only); several
    // separated by '|' when they share none (whole file names work too: Risen's "engine.dll|game.dll|gui2.dll").
    virtual std::wstring module_prefix(const std::wstring& /*exe_stem*/) const { return {}; }
    // DllMain: the same game's exe stem in other stores' builds (e.g. Unreal's -Win64- / -WinGDK-), whose profile is
    // used when profiles\<exe stem>.ini doesn't exist.
    virtual std::vector<std::wstring> profile_aliases(const std::wstring& /*exe_stem*/) const { return {}; }
    // DllMain: the engine's games are protected exes whose imports the protector resolves itself, in tables the
    // import scan doesn't recognize (e.g. Frostbite with Denuvo/EA's OOA): hook system DLL exports inline instead.
    virtual bool inline_hooks() const { return false; }
    // DllMain: a mod loader installed next to this game takes a game module's GetProcAddress import for itself, in its own
    // DllMain, finding it by the system function's address (Unity Doorstop). The core's hook on that import then waits
    // until the DLLs loaded with the exe have initialised and goes in front of the loader's (hooks::add_after_startup).
    virtual bool loader_takes_get_proc_address(const std::wstring& /*exe_path*/) const { return false; }
    // The engine's games call controller APIs from managed code, resolved at run time: no import table shows those calls.
    // (Games that resolve XInput with GetProcAddress need nothing here: the core sees they have no XInput import.)
    virtual bool managed_input() const { return false; }
    // Games that receive Start and Back as Steam Input actions can name them for the panel shortcut.
    // The core reads these actions independently of the Steam motion reader.
    struct SteamMenuActions { const char* start = nullptr; const char* back = nullptr; };
    virtual SteamMenuActions steam_menu_actions() const { return {}; }
    // The game reads gamepads through Windows.Gaming.Input first and loads XInput only when its classes can't be
    // activated (Unity 6's player). With XInput=2 they are refused in the game modules, so the game reads the Xbox
    // controller Gyro4All shows (Windows.Gaming.Input sees real devices only). Off by default: a game without that
    // fallback would lose every gamepad.
    virtual bool wgi_falls_back_to_xinput() const { return false; }
    // The game reads controllers through XInput only, whatever it opens through DirectInput or HID, and looks for them
    // only at certain moments (at start): any controller is shown as XInput at once, and its slot reads as connected even
    // before the first frames. Not for games with their own DualSense support.
    virtual bool reads_xinput_only() const { return false; }
    // Window class of the game's windows, which get WM_DEVICECHANGE when the virtual Xbox controller comes or goes
    // (nullptr = every top-level window of the game thread).
    virtual const wchar_t* window_class() const { return nullptr; }
    // Game thread, right after that WM_DEVICECHANGE: for games that look for controllers only at other times (e.g. when
    // their viewport is created), make the game look again now.
    virtual void controllers_changed() {}
    // The engine's own commented [Gyro4All] settings, written first into a new Gyro4All.ini ("\r\n" line ends).
    virtual const char* default_settings() const { return ""; }
    // DllMain, after settings::configure and settings::ensure_file: read the profile.
    virtual void configure() = 0;
    // Game thread: Gyro4All.ini or the game's profile was saved (by hand or from the settings panel). Re-read what
    // applies without a restart (e.g. ZoomReferenceFOV=).
    virtual void settings_changed() {}
    // The gameplay views (at least the default one, id 1), registered with GyroLib on the first frame.
    virtual std::vector<ViewInfo> views() const = 0;
    // DllMain: true when the engine calls frame() itself, once per frame and always on the same thread, instead of the
    // core's PeekMessageW hook on the main thread. For engines whose main thread only waits for window messages (RE
    // Engine: GetMessageW, frame on its game update thread) or stops pumping them (Frostbite: frame on the module's own
    // thread, woken by the game's Present). Everything the "game thread" notes above say then holds for that thread.
    using FrameFn = void (*)();
    virtual bool frame_source(FrameFn /*frame*/) { return false; }
    // DllMain: besides the core's PeekMessageW frames, the engine may run a gyro frame itself, on the game thread, right
    // before the game's camera update, so each update takes the turn made up to that moment. For games whose camera
    // updates more often than they pump window messages (Max Payne 3: ~165 updates a second, ~100 pumps): the updates
    // with no gyro frame before them got no turn, and the view shook. A call from another thread does nothing.
    virtual void extra_frames(FrameFn /*frame*/) {}
    // DllMain: the engine's DllMain thread may never pump window messages (DOOM 2016): until the first gyro frame, the
    // thread that gets the visible game window's messages becomes the game thread instead. Off by default (a splash
    // screen's thread could pump first).
    virtual bool adopt_pump_thread() const { return false; }
    // DllMain: the game thread is the one that pumps the messages of a top-level window of this class, whichever thread
    // that is and however late it starts; no gyro frame runs before it pumps (Space Marine 2: the DllMain thread pumps
    // only the splash screen's window, then stops, and another thread pumps the game window). nullptr = the DllMain thread
    // (or adopt_pump_thread's choice).
    virtual const wchar_t* pump_window_class() const { return nullptr; }
    // DllMain: this exe of the game's folder is a launcher (DOOM: The Dark Ages' idTechLauncher.exe, an Electron app that
    // pumps messages and starts the game later): Gyro4All stays a plain system-DLL proxy there and leaves the session to
    // the game it starts.
    virtual bool is_launcher(const std::wstring& /*exe_path*/) const { return false; }
    // Game thread: this exe, which the game is starting from its own folder, is another game of a collection (UNCHARTED 4
    // starts The Lost Legacy from its menu, then closes): it gets the session even after a camera turned here.
    virtual bool starts_other_game(const std::wstring& /*exe_path*/) const { return false; }

    // DllMain: at start the game may open every file of its folder and keep it open without write sharing (GTA V
    // Enhanced), so Gyro4All's settings couldn't be saved: until the first gyro frame, the core holds its INI files open
    // for writing, which refuses such opens.
    virtual bool locks_install_folder() const { return false; }

    // Game thread, once per frame: read the scene and pick the view.
    virtual EngineFrame read_frame() = 0;
    // Game thread, after read_frame: views() changed since the last call (e.g. the profile file was edited, or the
    // camera probe added a view). The core then registers the new views with GyroLib and withdraws removed ones.
    virtual bool views_changed() { return false; }
    // The gyro must not turn the camera now, although the view allows it (e.g. while a camera probe captures).
    virtual bool hold_gyro() const { return false; }
    // The game holds its camera still until it sees right-stick input (Horizon Zero Dawn for about two seconds after the
    // bow is drawn with L2): the core then gives the game a brief right-stick touch when the gyro starts turning.
    // 0 when not; otherwise a number that changes with every new hold (each one gets its touch).
    virtual uint32_t camera_waits_for_stick() const { return 0; }
    // Before apply: trims the turn (degrees, the gyro's senses) to what the active view can still take, e.g. up to the
    // game's pitch limit, so a turn stopped there isn't judged as a write the game undid (the stick fallback).
    virtual void limit_turn(double& /*pitch*/, double& /*yaw*/) {}
    // Turn the active view by GyroLib's output (degrees, already integrated). True when it was written.
    virtual bool apply(double pitch, double yaw) = 0;
    // Camera recenter (GyroLib's camera.recenter_button) in the active gameplay view: Yes = it can level this view's
    // pitch; NotYet = not now (e.g. its rotation can't be read yet), asked again next frame; No = never in this view.
    // detail = the view and the reason or level, for the log.
    enum class Recenter { Yes, NotYet, No };
    virtual Recenter recenter_support(std::string& detail) {
        detail = "not supported by this engine";
        return Recenter::No;
    }
    // Removes `fraction` (0..1) of the remaining pitch to the active view's level, through the same writes as apply.
    // True when it was written (or there was nothing to do).
    virtual bool recenter(double /*fraction*/) { return false; }
    // The active gameplay view's current angles, read back from the game (degrees, in the sense apply turns them: pitch
    // up, yaw right; any zero), and which camera they belong to (any value that changes with it). For the stick fallback
    // (stick_fallback.hpp): false = this view can't be read, no fallback for it.
    virtual bool view_angles(double& /*pitch*/, double& /*yaw*/, uintptr_t& /*camera*/) { return false; }
    // The yaw (degrees, right) in those angles that the game turned the view by itself since the last frame (its own
    // camera steering), where the engine can read it: without it, steering against the gyro looks like undone writes.
    virtual double game_yaw_turn() const { return 0; }
    // Game thread, after view_angles and before apply, on each frame with a verdict on the gyro's writes (never None): for
    // an engine to log what tells the camera or state that undoes them. Diagnostics only.
    virtual void write_judged(WriteVerdict /*verdict*/) {}
    // The engine reports menus and pauses (EngineFrame in_game/paused/cursor/view_id). False: GyroLib's "menus only"
    // automatic calibration would never run, so the core makes it "any time".
    virtual bool sees_menus() const { return true; }
    // After apply: gyro_deg = |yaw| + |pitch| actually written this frame (0 if none). follow_share (0..1): the part of
    // that write a follow check may judge as the gyro's. Steam Input's mouse under Convert movement is left out: an
    // always-on gyro-to-mouse keeps turning through moments the camera ignores writes, which falsely started AutoProbe.
    virtual void after_frame(double /*gyro_deg*/, double /*follow_share*/) {}
    // Periodic status: the scene part of the status line ("view=... pc=..."), then any detail lines of its own.
    virtual std::string status_scene() const = 0;
    virtual void status_details() {}
};

// Every engine module linked in (src/engine_registry.cpp), in detection order.
std::span<Engine* const> all_engines();
// The engine used when none detects the game (src/engine_registry.cpp).
Engine& fallback_engine();

// DllMain: Engine= in Gyro4All.ini (or the game's profile) forces an engine by name; else the first one whose detect()
// matches; else fallback_engine(). Logs the choice. Needs settings::configure first.
Engine& select_engine(const std::wstring& exe_path);

}  // namespace gyro4all
