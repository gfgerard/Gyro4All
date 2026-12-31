// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "naughty_dog.hpp"

#include "engine.hpp"
#include "hooks.hpp"
#include "host.hpp"
#include "log.hpp"
#include "naughty_dog_camera.hpp"
#include "overlay.hpp"
#include "settings.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <mutex>
#include <string>
#include <utility>

namespace gyro4all::naughtyDog {

namespace {

Engine::FrameFn g_frame = nullptr;
HANDLE g_present_event = nullptr;

// While the cameras the gyro turns update (an update within kUpdatingMs), the gyro frame runs once per game frame, asked
// for by the first camera update of each one, which waits for it (sync_frame; as in the Foundation module). Woken by
// Present instead, it ran out of step with the updates: some game frames got no turn and the next one two (jitter).
constexpr ULONGLONG kUpdatingMs = 200;
constexpr int64_t kNewFrameUs = 1000;  // a game frame's cameras update closer together than this
constexpr DWORD kFrameWaitMs = 4;
HANDLE g_update_event = nullptr;  // auto-reset: a camera update asks for a frame
HANDLE g_frame_done = nullptr;    // auto-reset: that frame ran
std::atomic<ULONGLONG> g_last_update{0};
std::atomic<int64_t> g_last_update_us{0};
std::atomic<uint64_t> g_synced{0}, g_late{0};  // frames asked for, and those not done within kFrameWaitMs
bool updating() { return GetTickCount64() - g_last_update.load(std::memory_order_relaxed) < kUpdatingMs; }

using PrepareFn = void (*)(uintptr_t, uintptr_t);
PrepareFn g_free_prepare = nullptr, g_aim_prepare = nullptr, g_auto_prepare = nullptr;
// The animated camera's (UNCHARTED: its own update slot) and the rope camera's updates: three arguments passed on.
using UpdateFn = uintptr_t (*)(uintptr_t, uintptr_t, uintptr_t);
UpdateFn g_animated_prepare = nullptr, g_spline_update = nullptr;
PrepareFn g_edge_prepare = nullptr, g_cover_prepare = nullptr;
// Set before the hooks run: the exe's base, and whether the shared animated update also turns the phone camera.
uintptr_t g_image = 0;
bool g_photo_hooked = false;
constexpr auto kRead = [](uintptr_t p, auto& out) { return mem::rd(p, out); };
constexpr ULONGLONG kCameraFreshMs = 150, kTurnFreshMs = 100;

// The game's layout, chosen by matches_build before any hook is installed; the native threads only read it afterwards.
const Layout* g_layout = &kPart1;

std::wstring exe_name() {
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    const wchar_t* name = std::wcsrchr(path, L'\\');
    return name ? name + 1 : path;
}

template <size_t N>
bool has_code(uintptr_t address, const std::array<uint8_t, N>& expected) {
    std::array<uint8_t, N> code{};
    return mem::rd(address, code) && code == expected;
}

// The layout of this exe when its code matches it (the update functions' first bytes and vtable slots), else none.
const Layout* matches_build(uintptr_t image) {
    const std::wstring name = exe_name();
    const auto known = std::find_if(kLayouts.begin(), kLayouts.end(),
                                    [&name](const Layout* l) { return _wcsicmp(name.c_str(), l->exe) == 0; });
    if (known == kLayouts.end()) return nullptr;
    const Layout& l = **known;
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    const auto slot = [image, &l](uintptr_t vtable, uintptr_t function) {
        return mem::rdp(image + vtable + l.prepare_slot, 1) == image + function;
    };
    const auto swim_update = [&](uintptr_t vtable) { return slot(vtable, l.free_prepare); };
    const bool ok = image && mem::rd(image, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 &&
                    dos.e_lfanew < 0x1000 && mem::rd(image + dos.e_lfanew, nt) && nt.Signature == IMAGE_NT_SIGNATURE &&
                    nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
                    nt.OptionalHeader.SizeOfImage >= std::max(l.timer_slot, l.manager_slot) + 16 &&
                    has_code(image + l.free_prepare, l.free_code) && has_code(image + l.aim_prepare, l.aim_code) &&
                    slot(l.strafe_vtable, l.free_prepare) && slot(l.zoom_vtable, l.aim_prepare) &&
                    std::all_of(l.swim_vtables.begin(), l.swim_vtables.end(), swim_update) &&
                    (!l.uncharted() || has_code(image + l.pitch_at, l.pitch_at_code));
    return ok ? &l : nullptr;
}

// Checked apart: without it only the animated camera goes without gyro.
bool matches_animated(uintptr_t image) {
    const Layout& l = *g_layout;
    return l.animated_vtable && has_code(image + l.animated_prepare, l.animated_code) &&
           mem::rdp(image + l.animated_vtable + (l.animated_slot ? l.animated_slot : l.prepare_slot), 1) ==
               image + l.animated_prepare;
}

// The phone camera runs the animated cameras' update: hooked with it.
bool matches_photo(uintptr_t image) {
    const Layout& l = *g_layout;
    return l.photo_vtable && l.animated_slot && matches_animated(image) &&
           mem::rdp(image + l.photo_vtable + l.animated_slot, 1) == image + l.animated_prepare;
}

// The phone camera's PlayerPhotographController: through the camera's player handle, generation-checked; 0 if not found.
uintptr_t photo_controller(uintptr_t image, uintptr_t camera) {
    const Layout& l = *g_layout;
    int32_t index = -1;
    uint32_t generation = 0, live = 0;
    if (!mem::rd(camera + l.photo_owner, index) || index < 0 || index >= 0x100000) return 0;
    const uintptr_t slot = image + l.photo_owner_table + static_cast<uintptr_t>(index) * 16;
    const uintptr_t handle = mem::rdp(slot);
    if (!mem::plausible(handle) || !mem::rd(slot + 8, generation) || !generation) return 0;
    const uintptr_t player = mem::rdp(handle + 8);
    if (!mem::plausible(player) || !mem::rd(player + l.generation, live) || live != generation) return 0;
    const uintptr_t controller = mem::rdp(player + l.photo_controller);
    return mem::plausible(controller) && mem::rdp(controller) == image + l.photo_controller_vtable ? controller : 0;
}

bool matches_spline(uintptr_t image) {
    const Layout& l = *g_layout;
    return l.spline_vtable && has_code(image + l.spline_update, l.spline_code) &&
           mem::rdp(image + l.spline_vtable + l.spline_slot, 1) == image + l.spline_update;
}

bool matches_edge(uintptr_t image) {
    const Layout& l = *g_layout;
    return l.edge_vtable && has_code(image + l.edge_prepare, l.edge_code) &&
           mem::rdp(image + l.edge_vtable + l.prepare_slot, 1) == image + l.edge_prepare;
}

bool matches_cover(uintptr_t image) {
    const Layout& l = *g_layout;
    return l.cover_vtable && has_code(image + l.cover_prepare, l.cover_code) &&
           mem::rdp(image + l.cover_vtable + l.prepare_slot, 1) == image + l.cover_prepare;
}

bool matches_auto(uintptr_t image) {
    const Layout& l = *g_layout;
    return l.auto_vtable && has_code(image + l.auto_prepare, l.auto_code) &&
           mem::rdp(image + l.auto_vtable + l.prepare_slot, 1) == image + l.auto_prepare;
}

// Both strafe kinds: the same base class fields.
bool strafe(Mode mode) { return mode == Mode::free || mode == Mode::strafe_auto; }

bool matches_fov_layout(uintptr_t image) {
    const Layout& l = *g_layout;
    if (l.uncharted()) return l.displayed_fov && l.free_nominal_fov;  // plain fields of the checked build
    return l.settings_getter && l.projection_x && mem::rdp(image + l.strafe_vtable + l.settings_slot, 1) == image + l.settings_getter &&
           has_code(image + l.settings_getter, l.settings_code) && has_code(image + l.scaled_getter, l.scaled_code);
}

std::optional<ProjectionFov> displayed_fov(uintptr_t image, Camera camera) {
    // This is the displayed camera, not the target FOV of the current control. Read the angle and projection
    // together, and verify that the same active camera/manager still owns them on both sides of that read.
    const Layout& l = *g_layout;
    if (!camera.manager || active_camera(image, l, kRead) != camera) return {};
    if (!l.projection_x) {
        float horizontal = 0;
        if (!mem::rd(camera.manager + l.displayed_fov, horizontal) || active_camera(image, l, kRead) != camera) return {};
        return window_fov(horizontal, fov::game_window_aspect());
    }
    std::array<float, 64> data{};  // from the displayed FOV to the projection's Y scale
    const size_t x = (l.projection_x - l.displayed_fov) / sizeof(float), y = (l.projection_y - l.displayed_fov) / sizeof(float);
    if (y >= data.size() || !mem::rd(camera.manager + l.displayed_fov, data) || active_camera(image, l, kRead) != camera) return {};
    return projection_fov(data[0], data[x], data[y]);
}

// Both native Prepare methods use this exact game-time delta (zero while the game is paused).
bool game_running(uintptr_t image) {
    const uintptr_t timer = mem::rdp(image + g_layout->timer_slot);
    int64_t ticks = 0;
    return timer && mem::rd(timer + g_layout->timer_ticks, ticks) && ticks > 0;
}

bool cursor_over_game() {
    CURSORINFO cursor{sizeof cursor};
    if (!GetCursorInfo(&cursor) || !(cursor.flags & CURSOR_SHOWING) || !cursor.hCursor) return false;

    // After Alt+Tab the pointer can still be visible on a second monitor while the game has focus.
    // Keep the menu guard if we can't establish that the pointer is outside the game window.
    const HWND window = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    RECT bounds{};
    return pid != GetCurrentProcessId() || !GetWindowRect(window, &bounds) || PtInRect(&bounds, cursor.ptScreenPos);
}

// UNCHARTED's strafe camera: the game's pitch of its curves at t, in degrees, called on the camera's own update thread
// (Prepare's). The game's function returns atan2's radians.
double pitch_at(uintptr_t camera, float t) {
    using PitchAtFn = float (*)(uintptr_t, float);
    const auto fn = reinterpret_cast<PitchAtFn>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + g_layout->pitch_at);
    return fn(camera + g_layout->free_eye, t) / kRad;
}

struct HeadingState { Direction heading{}; float t = 0; };

const char* read_heading(Camera camera, HeadingState& state) {
    const Layout& l = *g_layout;
    if (!mem::rd(camera.object + l.free_yaw, state.heading) || !turn_heading(state.heading, 0)) return "strafe heading";
    if (!mem::rd(camera.object + l.free_accumulator, state.t) || !std::isfinite(state.t) || state.t < 0 || state.t > 1)
        return "strafe pitch outside 0..1";
    return nullptr;
}

struct FreeState {
    std::array<float, 4> yaw{};
    PitchCurves curves{};
    float applied = 0, low = 0, high = 0, accumulator = 0;  // the auto camera's accumulator is its applied pitch
};

uintptr_t pitch_source(Mode mode) { return mode == Mode::free ? g_layout->free_accumulator : g_layout->free_pitch; }

const char* read_free(Camera camera, FreeState& state) {
    const uintptr_t p = camera.object;
    const Layout& l = *g_layout;
    if (!mem::rd(p + l.free_yaw, state.yaw) || !turn_yaw(state.yaw, 0)) return "free yaw";
    if (!mem::rd(p + l.free_eye, state.curves.eye) || !mem::rd(p + l.free_target, state.curves.target) ||
        !mem::rd(p + l.free_pitch, state.applied) || !mem::rd(p + l.free_pitch + 4, state.low) ||
        !mem::rd(p + l.free_pitch + 8, state.high) || !mem::rd(p + pitch_source(camera.mode), state.accumulator))
        return "free fields unreadable";
    if (!std::isfinite(state.applied) || !std::isfinite(state.accumulator) || state.applied < state.low ||
        state.applied > state.high || state.accumulator < state.low || state.accumulator > state.high)
        return "free pitch outside bounds";
    if (!curve_top(state.curves, state.low, state.high)) return "free curve invalid";
    return nullptr;
}

struct AimState { AimDirections directions{}; float blend = 0; PitchRange range{}; };

bool read_aim(Camera camera, AimState& state) {
    const uintptr_t p = camera.object;
    const Layout& l = *g_layout;
    AimLimits limits{};
    uint8_t has_up = 0, has_down = 0;
    if (l.uncharted()) {  // one direction, no blend or limits known
        Direction own{};
        if (!mem::rd(p + l.aim_directions, own)) return false;
        state.directions = {own, own};
        state.blend = 0;
        state.range = aim_pitch_range({});
        return aim_angles(state.directions, 0).has_value();
    }
    if (!mem::rd(p + l.aim_directions, state.directions) || !mem::rd(p + l.aim_blend, state.blend) ||
        !mem::rd(p + l.aim_override, limits.override_both) || !mem::rd(p + l.aim_up, limits.up) ||
        !mem::rd(p + l.aim_up + 4, has_up) || !mem::rd(p + l.aim_up + 8, limits.down) || !mem::rd(p + l.aim_up + 12, has_down))
        return false;
    limits.has_up = has_up != 0;
    limits.has_down = has_down != 0;
    state.range = aim_pitch_range(limits);
    return aim_angles(state.directions, state.blend).has_value();
}

struct Scene {
    Camera camera{};
    Angles angles{};
    double low_pitch = 0, high_pitch = 0;
    double low_yaw = 0, high_yaw = 0;  // the phone camera's only
    double nominal_fov = 0;
    bool held = false;  // the game shows something and ignores the stick (game_holds_view)
};

// Where the animated camera's two angles move the view in this scene; nothing when it can't be read (no turn then).
std::optional<AnimatedAxes> read_animated_axes(uintptr_t camera) {
    const Layout& l = *g_layout;
    if (!l.animated_frame) return AnimatedAxes{};
    uintptr_t stick = 0;
    uint8_t around = 0;
    if ((l.animated_stick && !mem::rd(camera + l.animated_stick, stick)) || !mem::rd(camera + l.animated_around, around)) return {};
    if ((stick || !l.animated_stick) && !around) return AnimatedAxes{-1, 0, 0, -1};  // turned in the view's own frame: left and down
    std::array<float, 4> frame{}, view{};
    if (!mem::rd(camera + l.animated_frame, frame) || !mem::rd(camera + l.animated_view, view)) return {};
    return animated_axes(frame, view);
}

// Sample after the game's camera update, on that camera's own thread. The worker must not try to qualify a
// camera from separate reads while its source fields and render copies are being changed by the game.
const char* read_scene(Camera camera, Scene& scene) {
    if (camera.mode == Mode::spline) {
        std::array<float, 2> offsets{};
        if (!mem::rd(camera.object + g_layout->spline_turn, offsets) || !turn_spline(offsets, 0, 0)) return "rope camera turn";
        scene.angles = {-offsets[0], -offsets[1]};
        scene.low_pitch = -kSplinePitchLimit;
        scene.high_pitch = kSplinePitchLimit;
        scene.camera = camera;
        return nullptr;
    }
    if (camera.mode == Mode::photo) {
        const uintptr_t controller = photo_controller(g_image, camera.object);
        PhotoTurn turn{};
        if (!controller || !mem::rd(controller + g_layout->photo_limits, turn) || !valid_photo(turn)) return "phone camera turn";
        scene.angles = {turn.yaw, -turn.pitch};  // in GyroLib's directions: yaw right, pitch up
        scene.low_yaw = turn.yaw_min;
        scene.high_yaw = turn.yaw_max;
        scene.low_pitch = -turn.pitch_max;
        scene.high_pitch = -turn.pitch_min;
        scene.camera = camera;
        return nullptr;
    }
    if (camera.mode == Mode::cover) {
        Direction heading{};
        std::array<float, 2> pitch{};  // shown, target
        if (!mem::rd(camera.object + g_layout->cover_heading, heading) || !turn_heading(heading, 0) ||
            !mem::rd(camera.object + g_layout->cover_pitch, pitch) || !turn_cover_pitch(pitch[1], 0))
            return "cover camera turn";
        scene.angles = {direction_angles(*unit_direction(heading)).yaw, pitch[1]};
        scene.low_pitch = -kCoverPitchLimit;
        scene.high_pitch = kCoverPitchLimit;
        scene.camera = camera;
        return nullptr;
    }
    if (camera.mode == Mode::animated) {
        AnimatedTurn turn{};
        if (!mem::rd(camera.object + g_layout->animated_turn, turn) || !valid_animated(turn)) return "animated camera turn";
        scene.camera = camera;
        return nullptr;
    }
    Direction own{};
    if (!mem::rd(camera.object + (strafe(camera.mode) ? g_layout->free_direction : g_layout->aim_direction), own) ||
        !unit_direction(own))
        return "camera direction unreadable";
    if (camera.mode == Mode::free && g_layout->uncharted()) {
        HeadingState state{};
        if (const char* error = read_heading(camera, state)) return error;
        const double pitch = pitch_at(camera.object, state.t), upper = pitch_at(camera.object, 0), lower = pitch_at(camera.object, 1);
        if (!std::isfinite(pitch) || !std::isfinite(upper) || !std::isfinite(lower) || upper <= lower) return "strafe curve evaluation";
        const auto v = unit_direction(state.heading);
        scene.angles = {direction_angles(*v).yaw, pitch};
        scene.low_pitch = lower;
        scene.high_pitch = upper;
        float nominal = 0;
        if (mem::rd(camera.object + g_layout->free_nominal_fov, nominal) && fov::is_valid(nominal)) scene.nominal_fov = nominal;
    } else if (strafe(camera.mode)) {
        FreeState state{};
        if (const char* error = read_free(camera, state)) return error;
        const auto pitch = curve_pitch(state.curves, state.applied);
        const auto top = curve_top(state.curves, state.low, state.high);
        const auto lower = curve_pitch(state.curves, state.high), upper = curve_pitch(state.curves, top.value_or(state.low));
        if (!pitch || !top || !lower || !upper) return "free curve evaluation";
        scene.angles = {std::remainder(180.0 - state.yaw[0], 360.0), *pitch};
        scene.low_pitch = *lower;
        scene.high_pitch = *upper;
        float nominal = 0;
        // The configured FOV is the strafe camera's field (past the end of the auto camera).
        if (camera.mode == Mode::free && mem::rd(camera.object + g_layout->free_nominal_fov, nominal) && fov::is_valid(nominal))
            scene.nominal_fov = nominal;
    } else {
        AimState state{};
        if (!read_aim(camera, state)) return "aim vectors or blend";
        const auto angles = aim_angles(state.directions, state.blend);
        if (!angles) return "aim angle calculation";
        scene.angles = *angles; // The weapon's sway affects the view but not the angle the player turns.
        scene.low_pitch = state.range.low;
        scene.high_pitch = state.range.high;
        scene.held = game_holds_view(camera, *g_layout, kRead);
    }
    scene.camera = camera;
    return nullptr;
}

// The camera a native update runs for, when it is one the gyro turns and is in use: the active one, or one blending in or
// out next to it. Other controls share these updates (balancing, ropes...) with a vtable of their own.
Camera updated_camera(uintptr_t image, uintptr_t self, Mode mode, const Camera& active) {
    uint32_t generation = 0, state = 0;
    if (!active.object || camera_mode(image, *g_layout, mem::rdp(self)) != mode || !mem::rd(self + g_layout->generation, generation) ||
        !generation || !mem::rd(self + g_layout->state, state) || state != 2) return {};
    return {self, generation, mode, active.manager, active.manager_generation};
}

void on_present() {
    if (!updating()) SetEvent(g_present_event);
}

int64_t now_us() {
    static const int64_t frequency = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x.QuadPart; }();
    LARGE_INTEGER x;
    QueryPerformanceCounter(&x);
    return x.QuadPart * 1000000 / frequency;
}

// MotionTrace: a line for each update of a camera the gyro turns, from the first turn on, in Gyro4All\naughtydog-trace.csv:
// the microsecond, the camera (address, generation, mode, whether it is the active one), the gyro's turn, and the camera's
// angles before that turn, after it and after the game's update.
class CameraTrace {
public:
    void configure() {
        const int wanted = settings::get(L"MotionTrace", 0);
        seconds_ = wanted > 1 ? wanted : wanted ? 30 : 0;
    }
    bool on() const { return seconds_ != 0; }
    void line(const Camera& camera, bool active, const Turn& turn, const Angles& before, const Angles& turned, const Angles& after) {
        std::lock_guard lock(mutex_);
        const int64_t now = now_us();
        if (!seconds_ || (!file_ && turn.pitch == 0 && turn.yaw == 0)) return;
        if (!file_) {
            if (_wfopen_s(&file_, (settings::mod_dir() + L"\\naughtydog-trace.csv").c_str(), L"wb") != 0 || !file_) {
                file_ = nullptr;
                seconds_ = 0;
                return;
            }
            std::fprintf(file_, "us,camera,generation,mode,active,turn_yaw,turn_pitch,yaw_before,pitch_before,yaw_turned,pitch_turned,yaw_after,pitch_after\n");
            start_ = now;
        }
        std::fprintf(file_, "%lld,%llx,%u,%d,%d,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f\n", static_cast<long long>(now),
                     static_cast<unsigned long long>(camera.object), camera.generation, static_cast<int>(camera.mode), active ? 1 : 0,
                     turn.yaw, turn.pitch, before.yaw, before.pitch, turned.yaw, turned.pitch, after.yaw, after.pitch);
        if (now - start_ < int64_t(seconds_) * 1000000) return;
        std::fclose(file_);
        file_ = nullptr;
        seconds_ = 0;
        log("naughtydog: camera trace done (naughtydog-trace.csv)");
    }

private:
    std::mutex mutex_;
    std::atomic<int> seconds_{0};
    FILE* file_ = nullptr;
    int64_t start_ = 0;
} g_trace;

// The update being traced: its camera and turn, from prepare to finish_prepare on the same thread.
struct TracedUpdate {
    Camera camera{};
    bool active = false;
    Turn turn{};
    Angles before{}, turned{};
};
thread_local TracedUpdate t_traced{};

Angles traced_angles(const Camera& camera) {
    Scene scene{};
    return read_scene(camera, scene) ? Angles{} : scene.angles;
}

// In a camera's update, before its turn is taken and with no lock held.
void sync_frame() {
    if (!g_update_event) return;
    const int64_t now = now_us(), last = g_last_update_us.exchange(now, std::memory_order_relaxed);
    g_last_update.store(GetTickCount64(), std::memory_order_relaxed);
    if (now - last < kNewFrameUs) return;
    ResetEvent(g_frame_done);  // a frame that finished after an earlier wait timed out
    SetEvent(g_update_event);
    ++g_synced;
    if (WaitForSingleObject(g_frame_done, kFrameWaitMs) != WAIT_OBJECT_0) ++g_late;
}

DWORD WINAPI frame_thread(void*) {
    log("naughtydog: gyro frame thread %lu, woken by the camera updates, else by Present or a 16 ms timeout", GetCurrentThreadId());
    const HANDLE events[] = {g_update_event, g_present_event};
    // T1X can go over a second between message pumps. Keep the DX12 panel's snapshots fresh.
    for (;;) {
        const DWORD woken = WaitForMultipleObjects(2, events, FALSE, 16);
        if (woken == WAIT_FAILED) break;
        const bool asked = woken == WAIT_OBJECT_0;
        if (!asked && updating()) continue;
        g_frame();
        if (asked) SetEvent(g_frame_done);
    }
    log("naughtydog: frame worker wait failed (error %lu)", GetLastError());
    return 0;
}

class NaughtyDogEngine final : public Engine {
public:
    const char* name() const override { return "NaughtyDog"; }

    bool detect(const std::wstring& exe_path) const override {
        const auto separator = exe_path.find_last_of(L"\\/");
        const wchar_t* name = exe_path.c_str() + (separator == std::wstring::npos ? 0 : separator + 1);
        // The -l exes (another renderer path) are detected too, for the notice: their layout isn't known (stick fallback).
        for (const wchar_t* exe : {L"tlou-i.exe", L"tlou-i-l.exe", L"tlou-ii.exe", L"tlou-ii-l.exe", L"u4.exe", L"u4-l.exe",
                                   L"tll.exe", L"tll-l.exe"})
            if (_wcsicmp(name, exe) == 0) return true;
        return false;
    }

    // UNCHARTED 4 and The Lost Legacy start each other from their menus, after playing too.
    bool starts_other_game(const std::wstring& exe_path) const override { return detect(exe_path); }

    // The window's message pump is the fallback if the frame worker fails to start.
    const wchar_t* pump_window_class() const override { return L"T1X"; }

    bool frame_source(FrameFn frame) override {
        const auto close_events = [] {
            for (HANDLE* event : {&g_present_event, &g_update_event, &g_frame_done})
                if (*event) CloseHandle(std::exchange(*event, nullptr));
        };
        g_present_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        g_update_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        g_frame_done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!g_present_event || !g_update_event || !g_frame_done) {
            log("naughtydog: frame worker event creation failed (error %lu)", GetLastError());
            close_events();
            return false;
        }
        g_frame = frame;
        if (HANDLE thread = CreateThread(nullptr, 0, &frame_thread, nullptr, 0, nullptr)) {
            CloseHandle(thread);
            overlay::on_present(&on_present);
            return true;
        }
        log("naughtydog: frame worker creation failed (error %lu)", GetLastError());
        close_events();
        return false;
    }

    void configure() override {}
    bool views_changed() override { return std::exchange(views_changed_, false); }
    void settings_changed() override { load_zoom_reference(); }
    std::vector<ViewInfo> views() const override {
        return {{1, "Default", 0, fov_layout_ && free_hooked_},
                {2, "Aiming", 1, fov_layout_ && aim_hooked_}};
    }

    EngineFrame read_frame() override {
        EngineFrame frame{};
        scene_ = {};
        if (!checked_layout_) {
            checked_layout_ = true;
            install_camera_hooks();
            views_changed_ = true;
        }
        frame.cursor = cursor_over_game();
        if (!image_ || (!free_hooked_ && !aim_hooked_)) {
            frame.in_game = true;
            frame.view_id = 1;
            frame.no_camera = true;
            return frame;
        }
        frame.paused = !game_running(image_);
        const bool focused = host::game_has_focus(), panel = host::panel_open();
        const char* gate = nullptr;
        const char* native_error = nullptr;
        ULONGLONG age = 0;
        {
            std::lock_guard lock(mutex_);
            const ULONGLONG now = GetTickCount64();
            const Camera camera = native_scene_.camera;
            age = native_scene_ms_ ? now - native_scene_ms_ : 0;
            frame.in_game = camera.object != 0 && age <= kCameraFreshMs;
            if (frame.paused) gate = "paused";
            else if (!focused) gate = "unfocused";
            else if (frame.cursor) gate = "cursor";
            else if (panel) gate = "panel";
            else if (!frame.in_game) gate = "no fresh native camera";
            else if (native_scene_.held) gate = "the game shows a hint";
            native_error = native_error_;
            if (gate) {
                eligible_camera_ = {};
            } else {
                eligible_camera_ = camera;
                scene_ = native_scene_;
            }
        }
        const ULONGLONG now = GetTickCount64();
        if (now >= next_diagnostic_) {
            next_diagnostic_ = now + 2000;
            log("naughtydog: gate=%s native=%s age=%llums free=%llu aim=%llu other=%llu snapshots=%llu rejected=%llu queued=%llu writes=%llu drops=%llu synced=%llu late=%llu",
                gate ? gate : "ready", native_error, static_cast<unsigned long long>(age),
                static_cast<unsigned long long>(free_calls_.load()), static_cast<unsigned long long>(aim_calls_.load()),
                static_cast<unsigned long long>(other_calls_.load()),
                static_cast<unsigned long long>(snapshots_.load()), static_cast<unsigned long long>(rejected_.load()),
                static_cast<unsigned long long>(queued_.load()), static_cast<unsigned long long>(written_.load()),
                static_cast<unsigned long long>(dropped_.load()),
                static_cast<unsigned long long>(g_synced.load()), static_cast<unsigned long long>(g_late.load()));
        }
        if (gate) return frame;
        switch (scene_.camera.mode) {
            case Mode::free: frame.view_id = 1; frame.target = "CameraControlStrafe"; break;
            case Mode::aim: frame.view_id = 2; frame.target = "CameraControlZoom"; break;
            case Mode::animated: frame.view_id = 1; frame.target = "CameraControlAnimatedStick"; break;
            case Mode::strafe_auto: frame.view_id = 1; frame.target = "CameraControlStrafeAutoGenerated"; break;
            case Mode::spline: frame.view_id = 1; frame.target = "CameraControlSpline"; break;
            case Mode::photo: frame.view_id = 1; frame.target = "CameraControlAnimatedPhotographMode"; break;
            case Mode::cover: frame.view_id = 1; frame.target = "CameraControlCover"; break;
            default: break;
        }
        if (fov_layout_ && (strafe(scene_.camera.mode) || scene_.camera.mode == Mode::aim))
            frame.zoom_fov = zoom_fov(scene_);
        return frame;
    }

    void limit_turn(double& pitch, double& yaw) override {
        // The animated camera's angles are limited as they are written (turn_animated): their directions change with the scene.
        if (scene_.camera.object && scene_.camera.mode != Mode::animated)
            pitch = limit_pitch(scene_.angles.pitch, pitch, scene_.low_pitch, scene_.high_pitch);
        if (scene_.camera.mode == Mode::photo)
            yaw = limit_pitch(scene_.angles.yaw, yaw, scene_.low_yaw, scene_.high_yaw);
    }

    bool apply(double pitch, double yaw) override {
        if (!scene_.camera.object || !std::isfinite(pitch) || !std::isfinite(yaw) || !host::game_has_focus() || !game_running(image_))
            return false;
        std::lock_guard lock(mutex_);
        const ULONGLONG now = GetTickCount64();
        if (eligible_camera_ != scene_.camera || native_scene_.camera != scene_.camera || now - native_scene_ms_ > kCameraFreshMs ||
            host::panel_open()) return false;
        turns_.add(pitch, yaw);
        ++queued_;
        return true;
    }

    // apply() queues a turn for a different thread, so the core's synchronous one-frame write verdict cannot
    // distinguish a pending/dropped turn from one undone by the game. Keep automatic stick fallback off until
    // the native delivery cadence is verified. status_details reports the actual native writes.

    std::string status_scene() const override {
        if (!image_) return "view=none (NaughtyDog unsupported build)";
        if (scene_.camera.mode == Mode::free) return "view=CameraControlStrafe";
        if (scene_.camera.mode == Mode::aim) return "view=CameraControlZoom";
        if (scene_.camera.mode == Mode::animated) return "view=CameraControlAnimatedStick";
        if (scene_.camera.mode == Mode::strafe_auto) return "view=CameraControlStrafeAutoGenerated";
        if (scene_.camera.mode == Mode::spline) return "view=CameraControlSpline";
        if (scene_.camera.mode == Mode::photo) return "view=CameraControlAnimatedPhotographMode";
        if (scene_.camera.mode == Mode::cover) return "view=CameraControlCover";
        return "view=none";
    }

    void status_details() override {
        if (image_) log("naughtydog: native camera turns=%llu dropped=%llu partial=%llu pitch kept from recentring=%llu",
            static_cast<unsigned long long>(written_.load()), static_cast<unsigned long long>(dropped_.load()),
            static_cast<unsigned long long>(partial_.load()), static_cast<unsigned long long>(kept_pitch_.load()));
    }

    // The GyroLib owner stays on the Present-driven worker. Only the native camera's update thread writes its source.
    void prepare(uintptr_t self, Mode mode) {
        if (!image_) return;
        if (strafe(mode)) ++free_calls_;
        else if (mode == Mode::aim) ++aim_calls_;
        else ++other_calls_;
        const Camera active = active_camera(image_, *g_layout, kRead);
        const Camera camera = updated_camera(image_, self, mode, active);
        if (!camera.object) return;
        sync_frame();
        Turn turn{};
        {
            std::lock_guard lock(mutex_);
            turn = turns_.take(camera, GetTickCount64(), kTurnFreshMs,
                                turn_carries(eligible_camera_, active, *g_layout, kRead));
        }
        if (g_trace.on()) {
            const Angles now = traced_angles(camera);
            t_traced = {camera, active == camera, turn, now, now};
        }
        if (turn.pitch == 0 && turn.yaw == 0) return;
        if (apply_on_camera(camera, active, turn)) ++written_;
        else ++dropped_;
        if (g_trace.on()) t_traced.turned = traced_angles(camera);
    }

    void finish_prepare(uintptr_t self, Mode mode) {
        keep_gyro_pitch(self, mode);
        if (const TracedUpdate traced = std::exchange(t_traced, {}); traced.camera.object == self)
            g_trace.line(traced.camera, traced.active, traced.turn, traced.before, traced.turned, traced_angles(traced.camera));
        Scene next{};
        const Camera camera = active_camera(image_, *g_layout, kRead);
        const char* error = "not the active control";
        if (camera.object == self && camera.mode == mode) error = read_scene(camera, next);
        std::lock_guard lock(mutex_);
        if (!error) {
            native_scene_ = next;
            native_scene_ms_ = GetTickCount64();
            native_error_ = "ok";
            ++snapshots_;
        } else {
            native_error_ = error;
            ++rejected_;
        }
    }

private:
    void install_camera_hooks();

    // While the stick is idle the strafe camera pulls its pitch back to rest (moving, riding), the gyro's turn included,
    // and on horseback eases the applied pitch towards the accumulator so slowly that the view barely follows (the stick
    // sets the applied pitch directly). Keep the pitch the gyro wrote before this update, in both: the gyro aims it, as the
    // stick would.
    void keep_gyro_pitch(uintptr_t self, Mode mode) {
        const GyroPitch written = std::exchange(t_gyro_pitch, {});
        const uintptr_t stick_offset = g_layout->free_stick;
        if (mode != Mode::free || !stick_offset || written.camera != self) return;
        float stick = 0, now = 0, applied = 0, low = 0, high = 0;
        const uintptr_t accumulator = self + g_layout->free_accumulator, applied_at = self + g_layout->free_pitch;
        if (!mem::rd(self + stick_offset, stick) || !std::isfinite(stick) || std::abs(stick) > 0.01f ||
            !mem::rd(accumulator, now) || !mem::rd(applied_at, applied) || !mem::rd(applied_at + 4, low) ||
            !mem::rd(applied_at + 8, high) || !(low <= written.value && written.value <= high) ||
            (now == written.value && applied == written.value))
            return;
        const Camera active = active_camera(image_, *g_layout, kRead);
        if (active.object == self && active.mode == mode && mem::guarded_store(accumulator, &written.value, sizeof written.value) &&
            mem::guarded_store(applied_at, &written.value, sizeof written.value))
            ++kept_pitch_;
    }

    struct GyroPitch { uintptr_t camera = 0; float value = 0; };
    static inline thread_local GyroPitch t_gyro_pitch{};

    void load_zoom_reference() {
        const double setting = fov::reference_setting();
        if (setting != configured_reference_) {
            configured_reference_ = setting;
            if (setting > 0) log("naughtydog: zoom reference %.2f degrees horizontal (configured)", setting);
            else log("naughtydog: zoom reference learnt from the configured strafe FOV in gameplay");
        }
    }

    std::optional<ZoomFov> zoom_fov(const Scene& scene) {
        const auto projection = displayed_fov(image_, scene.camera);
        if (!projection) return {};
        float global_scale = g_layout->fov_global_scale ? 0.0f : 1.0f;
        if (g_layout->fov_global_scale) mem::rd(image_ + g_layout->fov_global_scale, global_scale);
        const double horizontal_reference = zoom_reference_.observe(scene.camera, *projection, scene.nominal_fov,
                                                                    global_scale, configured_reference_, GetTickCount64());
        const double vertical_reference = fov::vertical_from_horizontal(horizontal_reference, projection->aspect);
        if (!fov::is_valid(vertical_reference)) return {};
        if (scene.camera.mode != logged_fov_mode_ || std::abs(projection->horizontal - logged_fov_) > 0.5 ||
            std::abs(horizontal_reference - logged_reference_) > 0.05) {
            log("naughtydog: FOV %.2f horizontal %.2f vertical, reference %.2f horizontal %.2f vertical, aspect %.4f",
                projection->horizontal, projection->vertical, horizontal_reference, vertical_reference, projection->aspect);
            logged_fov_mode_ = scene.camera.mode;
            logged_fov_ = projection->horizontal;
            logged_reference_ = horizontal_reference;
        }
        return ZoomFov{projection->vertical, vertical_reference};
    }

    bool apply_on_camera(const Camera& camera, const Camera& active, const Turn& turn) {
        const uintptr_t self = camera.object;
        // The worker can revoke eligibility while the native thread is reading the rotation. Check again with the
        // queue lock held during the final stores, but never hold it while running the original Prepare.
        const auto eligible = [&] {
            // The owner thread alone queries Steam overlay focus; the native callback checks the
            // foreground PID and the owner's published eligibility without calling the Steam API.
            DWORD foreground_pid = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &foreground_pid);
            return turn_carries(eligible_camera_, active, *g_layout, kRead) && foreground_pid == GetCurrentProcessId() &&
                   !cursor_over_game() && game_running(image_) &&
                   active_camera(image_, *g_layout, kRead) == active &&
                   updated_camera(image_, self, camera.mode, active) == camera;
        };
        {
            std::lock_guard lock(mutex_);
            if (!eligible()) return false;
        }
        if (camera.mode == Mode::free && g_layout->uncharted()) {
            HeadingState state{};
            if (read_heading(camera, state)) return false;
            const Layout& l = *g_layout;
            // 0x10 after the heading is the heading the stick aims at, which the heading follows: both turn by the
            // gyro's yaw, keeping the stick's lead (copying the heading over it drops the stick to its slowest speed).
            Direction target{};
            if (!mem::rd(self + l.free_yaw + 0x10, target)) return false;
            const auto heading = turn_heading(state.heading, turn.yaw), aimed = turn_heading(target, turn.yaw);
            const auto t = invert_pitch([self](float x) { return pitch_at(self, x); }, state.t, turn.pitch);
            if (!heading || !aimed || !t) return false;
            std::lock_guard lock(mutex_);
            if (!eligible()) return false;
            // The accumulator's copy is written as the game writes it.
            if (turn.yaw != 0 && (!mem::guarded_store(self + l.free_yaw, &*heading, sizeof *heading) ||
                                  !mem::guarded_store(self + l.free_yaw + 0x10, &*aimed, sizeof *aimed))) return false;
            if (turn.pitch != 0 && (!mem::guarded_store(self + l.free_accumulator, &*t, sizeof *t) ||
                                    !mem::guarded_store(self + l.free_pitch, &*t, sizeof *t))) {
                if (turn.yaw != 0) ++partial_;
                return false;
            }
            return true;
        }
        if (strafe(camera.mode)) {
            FreeState state{};
            if (read_free(camera, state)) return false;
            const auto yaw = turn_yaw(state.yaw, turn.yaw);
            const auto pitch = turn_pitch(state.curves, state.accumulator, state.low, state.high, turn.pitch);
            if (!yaw || !pitch) return false;
            std::lock_guard lock(mutex_);
            if (!eligible()) return false;
            if (turn.yaw != 0 && !mem::guarded_store(self + g_layout->free_yaw, yaw->data(), sizeof *yaw)) return false;
            if (turn.pitch != 0 && !mem::guarded_store(self + pitch_source(camera.mode), &*pitch, sizeof *pitch)) {
                if (turn.yaw != 0) ++partial_;
                return false;
            }
            if (turn.pitch != 0 && camera.mode == Mode::free) t_gyro_pitch = {self, *pitch};
            return true;
        }
        if (camera.mode == Mode::spline) {
            std::array<float, 2> offsets{};
            if (!mem::rd(self + g_layout->spline_turn, offsets)) return false;
            const auto next = turn_spline(offsets, turn.pitch, turn.yaw);
            if (!next) return false;
            std::lock_guard lock(mutex_);
            return eligible() && mem::guarded_store(self + g_layout->spline_turn, next->data(), sizeof *next);
        }
        if (camera.mode == Mode::cover) {
            const Layout& l = *g_layout;
            Direction heading{}, target{};
            float pitch = 0;
            if (!mem::rd(self + l.cover_heading, heading) || !mem::rd(self + l.cover_heading + 0x10, target) ||
                !mem::rd(self + l.cover_pitch + 4, pitch))
                return false;
            // Both headings turn by the gyro's yaw, keeping the stick's lead, as in the strafe camera.
            const auto turned = turn_heading(heading, turn.yaw), aimed = turn_heading(target, turn.yaw);
            const auto next = turn_cover_pitch(pitch, turn.pitch);
            if (!turned || !aimed || !next) return false;
            std::lock_guard lock(mutex_);
            if (!eligible()) return false;
            if (turn.yaw != 0 && (!mem::guarded_store(self + l.cover_heading, &*turned, sizeof *turned) ||
                                  !mem::guarded_store(self + l.cover_heading + 0x10, &*aimed, sizeof *aimed))) return false;
            if (turn.pitch != 0 && !mem::guarded_store(self + l.cover_pitch + 4, &*next, sizeof *next)) {
                if (turn.yaw != 0) ++partial_;
                return false;
            }
            return true;
        }
        if (camera.mode == Mode::photo) {
            const uintptr_t controller = photo_controller(image_, self);
            PhotoTurn state{};
            if (!controller || !mem::rd(controller + g_layout->photo_limits, state)) return false;
            const auto next = turn_photo(state, turn.pitch, turn.yaw);
            if (!next) return false;
            std::lock_guard lock(mutex_);
            return eligible() &&
                   mem::guarded_store(controller + g_layout->photo_limits + offsetof(PhotoTurn, yaw), next->data(), sizeof *next);
        }
        if (camera.mode == Mode::animated) {
            AnimatedTurn state{};
            if (!mem::rd(self + g_layout->animated_turn, state)) return false;
            const auto axes = read_animated_axes(self);
            const auto next = axes ? turn_animated(state, turn.pitch, turn.yaw, *axes) : std::nullopt;
            if (!next) return false;
            std::lock_guard lock(mutex_);
            return eligible() && mem::guarded_store(self + g_layout->animated_turn, next->data(), sizeof *next);
        }
        AimState state{};
        if (!read_aim(camera, state)) return false;
        if (g_layout->uncharted()) {
            const auto next = turn_direction(state.directions.first, turn.pitch, turn.yaw, state.range);
            if (!next) return false;
            std::lock_guard lock(mutex_);
            return eligible() && mem::guarded_store(self + g_layout->aim_directions, &*next, sizeof *next);
        }
        const auto next = turn_aim(state.directions, state.blend, turn.pitch, turn.yaw, state.range);
        if (!next) return false;
        std::lock_guard lock(mutex_);
        return eligible() && mem::guarded_store(self + g_layout->aim_directions, &*next, sizeof *next);
    }

    uintptr_t image_ = 0;
    bool checked_layout_ = false, views_changed_ = false;
    bool free_hooked_ = false, aim_hooked_ = false, fov_layout_ = false;
    ZoomReference zoom_reference_{};
    double configured_reference_ = -1, logged_fov_ = 0, logged_reference_ = 0;
    Mode logged_fov_mode_ = Mode::none;
    Scene scene_{}; // GyroLib owner only.
    std::mutex mutex_;
    Scene native_scene_{};
    Camera eligible_camera_{};
    ULONGLONG native_scene_ms_ = 0, next_diagnostic_ = 0;
    const char* native_error_ = "waiting for camera update";
    TurnLedger turns_{};
    std::atomic<uint64_t> written_{0}, dropped_{0}, partial_{0}, queued_{0};
    std::atomic<uint64_t> free_calls_{0}, aim_calls_{0}, other_calls_{0}, snapshots_{0}, rejected_{0}, kept_pitch_{0};
};

NaughtyDogEngine* g_engine = nullptr;

void free_prepare(uintptr_t self, uintptr_t info) {
    g_engine->prepare(self, Mode::free);
    g_free_prepare(self, info);
    g_engine->finish_prepare(self, Mode::free);
}

void aim_prepare(uintptr_t self, uintptr_t info) {
    g_engine->prepare(self, Mode::aim);
    g_aim_prepare(self, info);
    g_engine->finish_prepare(self, Mode::aim);
}

// The animated cameras' shared update (UNCHARTED 4): the animated-stick camera's, and the phone camera's when hooked.
uintptr_t animated_prepare(uintptr_t self, uintptr_t info, uintptr_t extra) {
    const Layout& l = *g_layout;
    const Mode mode = g_photo_hooked && l.photo_vtable && mem::rdp(self) == g_image + l.photo_vtable ? Mode::photo : Mode::animated;
    g_engine->prepare(self, mode);
    const uintptr_t result = g_animated_prepare(self, info, extra);
    g_engine->finish_prepare(self, mode);
    return result;
}

uintptr_t spline_update(uintptr_t self, uintptr_t a, uintptr_t b) {
    g_engine->prepare(self, Mode::spline);
    const uintptr_t result = g_spline_update(self, a, b);
    g_engine->finish_prepare(self, Mode::spline);
    return result;
}

void edge_prepare(uintptr_t self, uintptr_t info) {
    g_engine->prepare(self, Mode::free);
    g_edge_prepare(self, info);
    g_engine->finish_prepare(self, Mode::free);
}

void cover_prepare(uintptr_t self, uintptr_t info) {
    g_engine->prepare(self, Mode::cover);
    g_cover_prepare(self, info);
    g_engine->finish_prepare(self, Mode::cover);
}

void auto_prepare(uintptr_t self, uintptr_t info) {
    g_engine->prepare(self, Mode::strafe_auto);
    g_auto_prepare(self, info);
    g_engine->finish_prepare(self, Mode::strafe_auto);
}

void NaughtyDogEngine::install_camera_hooks() {
    const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const Layout* layout = matches_build(image);
    if (!layout) {
        log("naughtydog: unknown camera layout; requesting stick fallback");
        return;
    }
    g_layout = layout;
    image_ = image;
    g_image = image;
    g_engine = this;
    free_hooked_ = hooks::hook_function(reinterpret_cast<void*>(image + layout->free_prepare),
        reinterpret_cast<void*>(&free_prepare), reinterpret_cast<void**>(&g_free_prepare));
    aim_hooked_ = hooks::hook_function(reinterpret_cast<void*>(image + layout->aim_prepare),
        reinterpret_cast<void*>(&aim_prepare), reinterpret_cast<void**>(&g_aim_prepare));
    // Before the hook: its check reads the update's first bytes, which the hook replaces.
    g_photo_hooked = matches_photo(image);
    const bool animated_hooked = matches_animated(image) &&
        hooks::hook_function(reinterpret_cast<void*>(image + layout->animated_prepare),
            reinterpret_cast<void*>(&animated_prepare), reinterpret_cast<void**>(&g_animated_prepare));
    const bool auto_hooked = matches_auto(image) &&
        hooks::hook_function(reinterpret_cast<void*>(image + layout->auto_prepare),
            reinterpret_cast<void*>(&auto_prepare), reinterpret_cast<void**>(&g_auto_prepare));
    const bool spline_hooked = matches_spline(image) &&
        hooks::hook_function(reinterpret_cast<void*>(image + layout->spline_update),
            reinterpret_cast<void*>(&spline_update), reinterpret_cast<void**>(&g_spline_update));
    const bool edge_hooked = matches_edge(image) &&
        hooks::hook_function(reinterpret_cast<void*>(image + layout->edge_prepare),
            reinterpret_cast<void*>(&edge_prepare), reinterpret_cast<void**>(&g_edge_prepare));
    const bool cover_hooked = matches_cover(image) &&
        hooks::hook_function(reinterpret_cast<void*>(image + layout->cover_prepare),
            reinterpret_cast<void*>(&cover_prepare), reinterpret_cast<void**>(&g_cover_prepare));
    g_trace.configure();
    fov_layout_ = matches_fov_layout(image);
    if (fov_layout_) load_zoom_reference();
    log("naughtydog: %ls camera layout verified; native hooks free=%d aim=%d animated=%d auto=%d rope=%d edge=%d phone=%d cover=%d",
        layout->exe, free_hooked_, aim_hooked_, animated_hooked, auto_hooked, spline_hooked, edge_hooked,
        animated_hooked && g_photo_hooked, cover_hooked);
    log("naughtydog: displayed FOV layout %s", fov_layout_ ? "verified" : "unavailable");
}

}  // namespace

Engine& engine() {
    static NaughtyDogEngine engine;
    return engine;
}

}  // namespace gyro4all::naughtyDog
