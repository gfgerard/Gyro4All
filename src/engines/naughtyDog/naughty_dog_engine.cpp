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

#include <windows.h>

#include <atomic>
#include <cwchar>
#include <mutex>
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
PrepareFn g_free_prepare = nullptr, g_aim_prepare = nullptr, g_animated_prepare = nullptr;
constexpr auto kRead = [](uintptr_t p, auto& out) { return mem::rd(p, out); };
constexpr ULONGLONG kCameraFreshMs = 150, kTurnFreshMs = 100;

bool matches_build(uintptr_t image) {
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    const wchar_t* name = std::wcsrchr(path, L'\\');
    if (_wcsicmp(name ? name + 1 : path, L"tlou-i.exe") != 0) return false;

    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    // Both Prepare overrides have this shared prologue, followed by distinct stack allocations.
    constexpr std::array<uint8_t, 24> free_code{0x48,0x8B,0xC4,0x48,0x89,0x58,0x18,0x48,0x89,0x70,0x20,0x57,
        0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xEC,0xC0};
    constexpr std::array<uint8_t, 24> aim_code{0x48,0x8B,0xC4,0x48,0x89,0x58,0x18,0x48,0x89,0x70,0x20,0x57,
        0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xEC,0xB0};
    std::array<uint8_t, 24> free{}, aim{};
    uintptr_t free_slot = 0, aim_slot = 0;
    const auto swim_update = [image](uintptr_t vtable) { return mem::rdp(image + vtable + 0x260, 1) == image + kFreePrepare; };
    return image && mem::rd(image, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 && dos.e_lfanew < 0x1000 &&
           mem::rd(image + dos.e_lfanew, nt) && nt.Signature == IMAGE_NT_SIGNATURE &&
           nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
           nt.OptionalHeader.SizeOfImage >= kTimerSlot + sizeof(uintptr_t) &&
           mem::rd(image + kFreePrepare, free) && free == free_code &&
           mem::rd(image + kAimPrepare, aim) && aim == aim_code &&
           mem::rd(image + kStrafeVtable + 0x260, free_slot) && free_slot == image + kFreePrepare &&
           mem::rd(image + kZoomVtable + 0x260, aim_slot) && aim_slot == image + kAimPrepare &&
           std::all_of(kSwimVtables.begin(), kSwimVtables.end(), swim_update);
}

// Checked apart: without it only the animated camera goes without gyro.
bool matches_animated(uintptr_t image) {
    constexpr std::array<uint8_t, 32> expected{0x48,0x8B,0xC4,0x48,0x89,0x58,0x18,0x48,0x89,0x70,0x20,0x55,0x57,0x41,0x54,0x41,
        0x56,0x41,0x57,0x48,0x8D,0xA8,0x28,0xFE,0xFF,0xFF,0x48,0x81,0xEC,0xB0,0x02,0x00};
    std::array<uint8_t, 32> code{};
    return mem::rd(image + kAnimatedPrepare, code) && code == expected &&
           mem::rdp(image + kAnimatedVtable + 0x260, 1) == image + kAnimatedPrepare;
}

bool matches_fov_layout(uintptr_t image) {
    // The strafe settings getter returns this + 0x840; its configured FOV is the float at settings + 0x48.
    constexpr std::array<uint8_t, 8> getter{0x48,0x8D,0x81,0x40,0x08,0x00,0x00,0xC3};
    // The game's scaled FOV getter multiplies its local FOV by the live global FOV scale.
    constexpr std::array<uint8_t, 17> scaled_getter{0xC5,0xFA,0x10,0x05,0x44,0x35,0xEE,0x01,
        0xC5,0xFA,0x59,0x81,0xB8,0x05,0x00,0x00,0xC3};
    std::array<uint8_t, 8> code{};
    std::array<uint8_t, 17> scaled_code{};
    return mem::rdp(image + kStrafeVtable + 0x338, 1) == image + kStrafeSettingsGetter &&
           mem::rd(image + kStrafeSettingsGetter, code) && code == getter &&
           mem::rd(image + kScaledFovGetter, scaled_code) && scaled_code == scaled_getter;
}

std::optional<ProjectionFov> displayed_fov(uintptr_t image, Camera camera) {
    // This is the displayed camera, not the target FOV of the current control. Read the angle and projection
    // together, and verify that the same active camera/manager still owns them on both sides of that read.
    if (!camera.manager || active_camera(image, kRead) != camera) return {};
    std::array<float, (kProjectionY - kDisplayedHorizontalFov) / sizeof(float) + 1> data{};
    if (!mem::rd(camera.manager + kDisplayedHorizontalFov, data) || active_camera(image, kRead) != camera) return {};
    return projection_fov(data[0], data[(kProjectionX - kDisplayedHorizontalFov) / sizeof(float)], data.back());
}

// Both native Prepare methods use this exact game-time delta (zero while the game is paused).
bool game_running(uintptr_t image) {
    const uintptr_t timer = mem::rdp(image + kTimerSlot);
    int64_t ticks = 0;
    return timer && mem::rd(timer + 0x2E0, ticks) && ticks > 0;
}

bool cursor_visible() {
    CURSORINFO cursor{sizeof cursor};
    return GetCursorInfo(&cursor) && (cursor.flags & CURSOR_SHOWING) && cursor.hCursor;
}

struct FreeState {
    std::array<float, 4> yaw{};
    PitchCurves curves{};
    float applied = 0, low = 0, high = 0, accumulator = 0;
};

const char* read_free(Camera camera, FreeState& state) {
    const uintptr_t p = camera.object;
    if (!mem::rd(p + 0x3D0, state.yaw) || !turn_yaw(state.yaw, 0)) return "free yaw";
    if (!mem::rd(p + 0x498, state.curves.eye) || !mem::rd(p + 0x4D8, state.curves.target) ||
        !mem::rd(p + 0x528, state.applied) || !mem::rd(p + 0x52C, state.low) || !mem::rd(p + 0x530, state.high) ||
        !mem::rd(p + 0xB78, state.accumulator)) return "free fields unreadable";
    if (!std::isfinite(state.applied) || !std::isfinite(state.accumulator) || state.applied < state.low ||
        state.applied > state.high || state.accumulator < state.low || state.accumulator > state.high)
        return "free pitch outside bounds";
    if (!curve_top(state.curves, state.low, state.high)) return "free curve invalid";
    return nullptr;
}

struct AimState { AimDirections directions{}; float blend = 0; PitchRange range{}; };

bool read_aim(Camera camera, AimState& state) {
    const uintptr_t p = camera.object;
    AimLimits limits{};
    uint8_t has_up = 0, has_down = 0;
    if (!mem::rd(p + 0x9A0, state.directions) || !mem::rd(p + 0x9C0, state.blend) ||
        !mem::rd(p + 0x60C, limits.override_both) || !mem::rd(p + 0x890, limits.up) || !mem::rd(p + 0x894, has_up) ||
        !mem::rd(p + 0x898, limits.down) || !mem::rd(p + 0x89C, has_down)) return false;
    limits.has_up = has_up != 0;
    limits.has_down = has_down != 0;
    state.range = aim_pitch_range(limits);
    return aim_angles(state.directions, state.blend).has_value();
}

struct Scene {
    Camera camera{};
    Angles angles{};
    double low_pitch = 0, high_pitch = 0;
    double low_yaw = 0, high_yaw = 0;  // the animated camera's only
    double nominal_fov = 0;
    bool held = false;  // the game shows something and ignores the stick (game_holds_view)
};

// Sample after the game's camera update, on that camera's own thread. The worker must not try to qualify a
// camera from separate reads while its source fields and render copies are being changed by the game.
const char* read_scene(Camera camera, Scene& scene) {
    if (camera.mode == Mode::animated) {
        AnimatedTurn turn{};
        if (!mem::rd(camera.object + kAnimatedTurn, turn) || !valid_animated(turn)) return "animated camera turn";
        scene.angles = {turn.yaw, -turn.pitch};
        scene.low_yaw = turn.yaw_min;
        scene.high_yaw = turn.yaw_max;
        scene.low_pitch = -turn.pitch_max;
        scene.high_pitch = -turn.pitch_min;
        scene.camera = camera;
        return nullptr;
    }
    Direction own{};
    if (!mem::rd(camera.object + (camera.mode == Mode::free ? 0x360 : 0x9E0), own) || !unit_direction(own))
        return "camera direction unreadable";
    if (camera.mode == Mode::free) {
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
        if (mem::rd(camera.object + kStrafeNominalFov, nominal) && fov::is_valid(nominal)) scene.nominal_fov = nominal;
    } else {
        AimState state{};
        if (!read_aim(camera, state)) return "aim vectors or blend";
        const auto angles = aim_angles(state.directions, state.blend);
        if (!angles) return "aim angle calculation";
        scene.angles = *angles; // The weapon's sway affects the view but not the angle the player turns.
        scene.low_pitch = state.range.low;
        scene.high_pitch = state.range.high;
        scene.held = game_holds_view(camera, kRead);
    }
    scene.camera = camera;
    return nullptr;
}

// The camera a native update runs for, when it is one the gyro turns and is in use: the active one, or one blending in or
// out next to it. Other controls share these updates (balancing, ropes...) with a vtable of their own.
Camera updated_camera(uintptr_t image, uintptr_t self, Mode mode, const Camera& active) {
    uint32_t generation = 0, state = 0;
    if (!active.object || camera_mode(image, mem::rdp(self)) != mode || !mem::rd(self + 0x98, generation) || !generation ||
        !mem::rd(self + 0x2B8, state) || state != 2) return {};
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
        return _wcsicmp(name, L"tlou-i.exe") == 0 || _wcsicmp(name, L"tlou-i-l.exe") == 0;
    }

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
        frame.cursor = cursor_visible();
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
            log("naughtydog: gate=%s native=%s age=%llums free=%llu aim=%llu snapshots=%llu rejected=%llu queued=%llu writes=%llu drops=%llu synced=%llu late=%llu",
                gate ? gate : "ready", native_error, static_cast<unsigned long long>(age),
                static_cast<unsigned long long>(free_calls_.load()), static_cast<unsigned long long>(aim_calls_.load()),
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
            default: break;
        }
        if (fov_layout_ && (scene_.camera.mode == Mode::free || scene_.camera.mode == Mode::aim))
            frame.zoom_fov = zoom_fov(scene_);
        return frame;
    }

    void limit_turn(double& pitch, double& yaw) override {
        if (scene_.camera.object)
            pitch = limit_pitch(scene_.angles.pitch, pitch, scene_.low_pitch, scene_.high_pitch);
        if (scene_.camera.mode == Mode::animated)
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
        return "view=none";
    }

    void status_details() override {
        if (image_) log("naughtydog: native camera turns=%llu dropped=%llu partial=%llu",
            static_cast<unsigned long long>(written_.load()), static_cast<unsigned long long>(dropped_.load()),
            static_cast<unsigned long long>(partial_.load()));
    }

    // The GyroLib owner stays on the Present-driven worker. Only the native camera's update thread writes its source.
    void prepare(uintptr_t self, Mode mode) {
        if (!image_) return;
        if (mode == Mode::free) ++free_calls_;
        else if (mode == Mode::aim) ++aim_calls_;
        const Camera active = active_camera(image_, kRead);
        const Camera camera = updated_camera(image_, self, mode, active);
        if (!camera.object) return;
        sync_frame();
        Turn turn{};
        {
            std::lock_guard lock(mutex_);
            turn = turns_.take(camera, GetTickCount64(), kTurnFreshMs, eligible_camera_ == active);
        }
        if (turn.pitch == 0 && turn.yaw == 0) return;
        if (apply_on_camera(camera, active, turn)) ++written_;
        else ++dropped_;
    }

    void finish_prepare(uintptr_t self, Mode mode) {
        Scene next{};
        const Camera camera = active_camera(image_, kRead);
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
        float global_scale = 0;
        mem::rd(image_ + kFovGlobalScale, global_scale);
        const double horizontal_reference = zoom_reference_.observe(scene.camera, *projection, scene.nominal_fov,
                                                                    global_scale, configured_reference_);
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
            return eligible_camera_ == active && foreground_pid == GetCurrentProcessId() &&
                   !cursor_visible() && game_running(image_) &&
                   active_camera(image_, kRead) == active &&
                   updated_camera(image_, self, camera.mode, active) == camera;
        };
        {
            std::lock_guard lock(mutex_);
            if (!eligible()) return false;
        }
        if (camera.mode == Mode::free) {
            FreeState state{};
            if (read_free(camera, state)) return false;
            const auto yaw = turn_yaw(state.yaw, turn.yaw);
            const auto pitch = turn_pitch(state.curves, state.accumulator, state.low, state.high, turn.pitch);
            if (!yaw || !pitch) return false;
            std::lock_guard lock(mutex_);
            if (!eligible()) return false;
            if (turn.yaw != 0 && !mem::guarded_store(self + 0x3D0, yaw->data(), sizeof *yaw)) return false;
            if (turn.pitch != 0 && !mem::guarded_store(self + 0xB78, &*pitch, sizeof *pitch)) {
                if (turn.yaw != 0) ++partial_;
                return false;
            }
            return true;
        }
        if (camera.mode == Mode::animated) {
            AnimatedTurn state{};
            if (!mem::rd(self + kAnimatedTurn, state)) return false;
            const auto next = turn_animated(state, turn.pitch, turn.yaw);
            if (!next) return false;
            std::lock_guard lock(mutex_);
            return eligible() && mem::guarded_store(self + kAnimatedTurn, next->data(), sizeof *next);
        }
        AimState state{};
        if (!read_aim(camera, state)) return false;
        const auto next = turn_aim(state.directions, state.blend, turn.pitch, turn.yaw, state.range);
        if (!next) return false;
        std::lock_guard lock(mutex_);
        return eligible() && mem::guarded_store(self + 0x9A0, &*next, sizeof *next);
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
    std::atomic<uint64_t> free_calls_{0}, aim_calls_{0}, snapshots_{0}, rejected_{0};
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

void animated_prepare(uintptr_t self, uintptr_t info) {
    g_engine->prepare(self, Mode::animated);
    g_animated_prepare(self, info);
    g_engine->finish_prepare(self, Mode::animated);
}

void NaughtyDogEngine::install_camera_hooks() {
    const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!matches_build(image)) {
        log("naughtydog: unknown camera layout; requesting stick fallback");
        return;
    }
    image_ = image;
    g_engine = this;
    free_hooked_ = hooks::hook_function(reinterpret_cast<void*>(image + kFreePrepare),
        reinterpret_cast<void*>(&free_prepare), reinterpret_cast<void**>(&g_free_prepare));
    aim_hooked_ = hooks::hook_function(reinterpret_cast<void*>(image + kAimPrepare),
        reinterpret_cast<void*>(&aim_prepare), reinterpret_cast<void**>(&g_aim_prepare));
    const bool animated_hooked = matches_animated(image) &&
        hooks::hook_function(reinterpret_cast<void*>(image + kAnimatedPrepare),
            reinterpret_cast<void*>(&animated_prepare), reinterpret_cast<void**>(&g_animated_prepare));
    fov_layout_ = matches_fov_layout(image);
    if (fov_layout_) load_zoom_reference();
    log("naughtydog: tlou-i.exe camera layout verified; native hooks free=%d aim=%d animated=%d", free_hooked_,
        aim_hooked_, animated_hooked);
    log("naughtydog: displayed FOV layout %s", fov_layout_ ? "verified" : "unavailable");
}

}  // namespace

Engine& engine() {
    static NaughtyDogEngine engine;
    return engine;
}

}  // namespace gyro4all::naughtyDog
