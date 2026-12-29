// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Mass Effect: Andromeda (MODLOG 2026-10-26). The camera is a chain of ContactCamera (Cinebot) controllers; the stick
// reaches it through ContactCamera::InputControllerAxesStrategy, whose per-frame input read (exe+0xbc44e0 in the EA app
// build) first loads the camera's current yaw / pitch (float degrees, relative to the character, yaw 0..360) into a
// pair in the strategy (+0xC0 / +0xC4), then calls its odometer's vtable slot 3, which adds this frame's stick turn:
//   pair.yaw += rate_x * odometer[+0x10] * sensitivity * dt, pair.pitch += rate_y * odometer[+0x14] * ...
// The camera then follows the pair (with its spring, recentering and limits). Written from outside, the pair is lost to
// the next frame's load; added to right after the odometer, it turns the camera like the stick.
// - Signs (measured): stick right lowers the pair's yaw; looking up raises its pitch. So the gyro's yaw (right
//   positive) is subtracted, its pitch (up positive) added.
// - Found at run time by its code (no exe addresses): the odometer update's prologue (up to `mov rax,[rip+..]`) occurs
//   once in the exe, and its accumulation (`movss xmm0,[rsp+70h]; mulss xmm0,[rdi+10h]` ... `[rdi+14h]`) is checked at
//   its offset. The vtable slots that hold it (in the exe's data) are swapped for the hook: no code is changed.
// - Signature of the slot: (odometer, Vec2 axes by value, Vec2 speeds by value, float dt, float* pair).
// - Whose pair: the player's strategy is the one that runs; each pair the hook sees gets the same total turn and keeps
//   how much of it it already has (a camera blend runs two). A camera that starts (weapon out, aiming, scanner...) takes
//   its angles from the last tick's view, so it has that tick's turn; the game reuses the freed cameras' addresses, so what
//   an earlier camera had there doesn't count. The player's update first waits for Gyro4All's frame
//   (sync_gyro_frame), so a frame's turn lands in this update, not the next.
// - Gate: an odometer update in the last 100 ms (the camera takes input), and the view near the point the camera follows: in
//   the menus the player's camera keeps running, but it updates twice per tick (MenuPace) and the view is another scene's.
//   The weapon wheel leaves the camera and the view as in play: there the game's interface has the pad: its
//   ClientAutoReleaseUIInputEntity keeps the player in a static map (player -> count) meanwhile, empty in play (g_ui_input:
//   its size).
// - Inverted cameras: the scanner (d-pad down) shows its pair's pitch the other way (view pitch = -pair pitch; the stick
//   still looks up there: the game feeds it inverted). Each camera says what it is: pair -> its strategy (pair - 0xC0 or
//   - 0xD8) -> +0x18 InputController -> +0x30 CinebotCameraMode -> +0x100 the mode's name, so the known modes' signs are a
//   table (kModes), right from the first update. A mode that isn't in it is learned from the view: while its pair's pitch
//   moves, the view's tilt is compared with it (mea_pitch_sign.hpp: held tilts only). Until then it is taken as upright.
//   Absolute (view up = up), so the game's invert-Y option doesn't matter.
// - Lag: the pair is read on the game's 30 Hz tick, and each rendered frame shows the view between the last two ticks: the
//   turn showed 33 ms late. So the frame's view is turned by what it lacks (mea_view_lead.hpp) where the game builds its
//   render view (exe+0x14fb000, once per frame and view: r9 = the view's settings, 5th and 6th arguments = its transforms).
//   Which ticks and how far between them: the transform manager's client buffers, manager+0x68 -> +0x420 the newest tick's
//   buffer (+0x418 its number, +0x420 the one before), +0x428 the fraction. An update made while tick n is the newest shows
//   as tick n + 1. The camera goes round the point it follows (the mode's TrackableController, +0x200; it stands at the feet
//   while a weapon is out, and those modes turn round a point above it), so the view's shift goes with its turn. That
//   point is taken between the same two ticks as the view. With a weapon out the yaw goes through the body and shows as n + 2
//   walking, n + 3 standing (the pitch as n + 1): each tick's own view (the InputController's CinebotCamera, +0x28; rows right,
//   up, back at +0x10) tells which.
// - Zoom: the view's settings hold its vertical FOV (+0x94, radians); each mode's own FOV is at mode+0x98 (degrees). The
//   exploration camera's is the unzoomed one (60; weapon out and scanner 45, aiming 25).
#include "fb_camera.hpp"
#include "mea_pitch_sign.hpp"
#include "mea_view_lead.hpp"

#include "fov.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>

namespace gyro4all::fb {

namespace {

// mov [rsp+18h],r8; mov [rsp+10h],rdx; push rdi; sub rsp,50h; mov rax,[rip+rel32]
constexpr uint8_t kStart[] = {0x4C, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24,
                              0x10, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0x05};
// movss xmm0,[rsp+70h]; mulss xmm0,[rdi+10h]; mulss xmm0,xmm7 (the yaw's rate times the odometer's yaw scale)
constexpr uint8_t kAccumulate[] = {0xF3, 0x0F, 0x10, 0x44, 0x24, 0x70, 0xF3, 0x0F,
                                   0x59, 0x47, 0x10, 0xF3, 0x0F, 0x59, 0xC7};
constexpr size_t kAccumulateAt = 0xF9;
// mulss xmm0,[rdi+14h]; mulss xmm0,xmm6 (the pitch's)
constexpr uint8_t kAccumulatePitch[] = {0xF3, 0x0F, 0x59, 0x47, 0x14, 0xF3, 0x0F, 0x59, 0xC6};
constexpr size_t kAccumulatePitchAt = 0x120;
constexpr ULONGLONG kRecentMs = 100;
constexpr unsigned kSyncMs = 4;  // longest wait for Gyro4All's frame in the update
// The code that copies the render view to its static copy (exe+0x16e78cd): movups xmm0,[rcx]; movaps [rip+view],xmm0;
// movups xmm1,[rcx+10h]; movaps [rip+view+10h],xmm1; movups xmm0,[rcx+20h]; movaps [rip+view+20h],xmm0. Rows: right,
// up, then the view's z axis, which points back (looking up lowers its y). Three other matrix copies in the exe have
// the same stores; this one comes right after mov rcx,[rdx]; lea rdx,[rdi+disp32] (the others after imul rax,rax,58h).
constexpr uint8_t kViewBefore[] = {0x48, 0x8B, 0x0A, 0x48, 0x8D, 0x97};
constexpr size_t kViewBeforeAt = 10;  // before the first store's movups
constexpr uint8_t kViewRow0[] = {0x0F, 0x10, 0x01, 0x0F, 0x29, 0x05};
constexpr uint8_t kViewRow1[] = {0x0F, 0x10, 0x49, 0x10, 0x0F, 0x29, 0x0D};
constexpr uint8_t kViewRow2[] = {0x0F, 0x10, 0x41, 0x20, 0x0F, 0x29, 0x05};
constexpr size_t kViewRow1At = 10, kViewRow2At = 21;
// The render view's build (exe+0x14fb000): mov rax,rsp; push rbx; push r14; sub rsp,98h; movss xmm0,[r9+40h].
constexpr uint8_t kBuild[] = {0x48, 0x8B, 0xC4, 0x53, 0x41, 0x56, 0x48, 0x81, 0xEC, 0x98,
                              0x00, 0x00, 0x00, 0xF3, 0x41, 0x0F, 0x10, 0x41, 0x40};
// In it: movss xmm0,[r9+94h]; ucomiss xmm0,[rcx+0F0h] (the FOV).
constexpr uint8_t kBuildFov[] = {0xF3, 0x41, 0x0F, 0x10, 0x81, 0x94, 0x00, 0x00, 0x00,
                                 0x0F, 0x2E, 0x81, 0xF0, 0x00, 0x00, 0x00};
constexpr size_t kBuildFovAt = 0x73;
// The transform manager: mov rsi,[rip+manager] (7 bytes), then mov r14,rdx; mov r8,rdx; mov edx,[rcx]; lea rcx,[rsi+10h].
constexpr uint8_t kManager[] = {0x4C, 0x8B, 0xF2, 0x4C, 0x8B, 0xC2, 0x8B, 0x11, 0x48, 0x8D, 0x4E, 0x10};
constexpr uint8_t kManagerLoad[] = {0x48, 0x8B, 0x35};
// Its interpolation: movss xmm1,[rcx+428h] (the fraction); occurs once.
constexpr uint8_t kFraction[] = {0xF3, 0x0F, 0x10, 0x89, 0x28, 0x04, 0x00, 0x00};
// ClientAutoReleaseUIInputEntity taking the pad (exe+0x8e2160): inc [rip+map size] (6 bytes), then jmp +1Ch; lea r9,[rsp+0A8h];
// lea rdx,[rsp+38h]; lea rcx,[rip+map]. Occurs once; the map's size is at map + 0x28.
constexpr uint8_t kUiInput[] = {0xEB, 0x1C, 0x4C, 0x8D, 0x8C, 0x24, 0xA8, 0x00, 0x00,
                                 0x00, 0x48, 0x8D, 0x54, 0x24, 0x38, 0x48, 0x8D, 0x0D};
constexpr uint8_t kUiInputCount[] = {0xFF, 0x05};
constexpr uintptr_t kMapSize = 0x28;
constexpr uintptr_t kClientBuffers = 0x68, kNewest = 0x420, kBufferFraction = 0x428, kBufferTick = 0x418;
constexpr uintptr_t kViewFov = 0x94;
constexpr float kDegrees = 57.2957795f;

// The game's camera modes on foot (their case varies in the game): the pitch's sign, how far above its TrackableController's
// point the camera's turn is centred (metres), and the view's pitch limits (degrees up).
// Measured, except the other moves' and sniper modes' height and limits and exploration's lower limit: their relatives' values.
// The hub's (ships, stations) and the ship's cockpit's limits aren't known: 90, seen from the camera instead (g_pitch_blocked).
struct Mode {
    const char* name;
    int pitch_sign;
    float pivot_height;
    float lowest = -75, highest = 60;
};
constexpr Mode kModes[] = {
    {"PlayerExplorationCameraMode", 1, 0},   {"PlayerCombatCameraMode", 1, 1.333f},
    {"PlayerJumpingCombatCameraMode", 1, 1.333f}, {"PlayerAimCameraMode", 1, 1.556f},
    {"PlayerAimSniperCameraMode", 1, 1.556f},     {"PlayerScanningCameraMode", -1, 0, -50},
    {"PlayerJumpingExplorationCameraMode", 1, 0}, {"PlayerJumpAimCameraMode", 1, 1.556f},
    {"PlayerSprintExplorationMode", 1, 0},        {"PlayerSprintCombatMode", 1, 1.333f},
    {"PlayerEvadeCombatCameraMode", 1, 1.333f},   {"PlayerJumpEvadeCombatCameraMode", 1, 1.333f},
    {"PlayerMantleCombatCameraMode", 1, 1.333f},  {"PlayerMeleeHeavyMode", 1, 1.333f},
    {"PlayerHubCameraMode", 1, 0, -90, 90},       {"PlayerHubZoomCameraMode", 1, 0, -90, 90},
    {"PlayerEvadeExplorationCameraMode", 1, 0},   {"PlayerEvadeExplorationJumpCameraMode", 1, 0},
    {"CinebotMode_TempestCockpit", -1, 0, -90, 90},
};
constexpr char kUnzoomedMode[] = "PlayerExplorationCameraMode";
constexpr float kPivotReach = 15;  // farther from the camera than this, the followed point isn't its pivot (m)

constexpr uint32_t kBodyLate = 2;  // the weapon-out cameras' yaw (pivot_height > 0) goes with the body: 1 tick late walking, 2 standing
constexpr float kElsewhere = 50;   // farther than this, the view isn't that camera's: a menu's scene (m)

using Update = void (*)(void* odometer, uint64_t axes, uint64_t speeds, float dt, float* pair);
std::atomic<Update> g_original{nullptr};

// The gyro's turn so far (degrees, GyroLib's signs), added to by turn() on Gyro4All's frame thread.
std::atomic<double> g_total_yaw{0.0}, g_total_pitch{0.0};

struct Record {
    uintptr_t pair = 0;
    double applied_yaw = 0, applied_pitch = 0;  // of g_total_*, already added to this pair
    ULONGLONG last = 0;
    MenuPace pace;
    PitchSign sign;  // whether the camera shows the pair's pitch upright (modes that aren't in kModes)
    uintptr_t mode_object = 0;
    const Mode* mode = nullptr;  // of kModes, null = another one
    float left_pitch = NAN, turned_pitch = 0;  // the pair's pitch after the last update, and that update's turn
};
constexpr int kRecords = 8;
std::mutex g_mutex;  // guards g_records (the update runs on the game's job threads)
Record g_records[kRecords];
uintptr_t g_view = 0;  // the static copy of the render view (rows right, up, back), 0 = not found: no learning
std::atomic<uint32_t> g_calls{0}, g_sync_timeouts{0}, g_inverted_calls{0};
std::atomic<ULONGLONG> g_last{0};
std::atomic<uintptr_t> g_pair{0};

// The render view's side: what the frames lack of the gyro's turn, and where the camera turns round.
std::mutex g_lead_mutex;  // guards the next ones, up to g_pitch_blocked
ViewLead g_lead;
std::optional<std::array<float, 3>> g_pivot;  // the last one known
float g_lowest = -90, g_highest = 90;  // the view's pitch limits, degrees up
uintptr_t g_controller = 0;            // the running camera's InputController
float g_pivot_height = 0;              // of the point it goes round, above the one it follows (m)
uint32_t g_most_late = 0;              // how many ticks late its view can take a turn
std::atomic<uint32_t> g_late_max{0};   // the latest since the last status line
int g_pitch_blocked = 0;  // a camera whose limits aren't known stands at one: +1 up, -1 down
uintptr_t g_manager = 0;           // the global that holds the transform manager, 0 = not found: no lead
uintptr_t g_trackable_type = 0;    // TrackableController's TypeInfo
std::atomic<bool> g_build_hooked{false};
std::atomic<bool> g_menu{false};       // the camera updates at the menus' pace
std::atomic<bool> g_elsewhere{false};  // the view isn't the player camera's (a menu's scene)
uintptr_t g_ui_input = 0;              // how many players' pads the interface has (int), 0 = not found
std::atomic<bool> g_wheel{false};      // the interface has the pad over the player's view: the weapon wheel
std::atomic<float> g_game_pitch{NAN};  // the game's own view pitch (before the lead), degrees up
std::atomic<float> g_fov{0}, g_unzoomed{60};  // vertical, degrees
std::atomic<ULONGLONG> g_fov_at{0};
std::atomic<uint32_t> g_builds{0}, g_led{0};
std::atomic<float> g_lead_max{0};  // the largest lead since the last status line, degrees

// Tick numbers and the fraction between them, as the frame being built uses them.
struct Ticks {
    uint32_t from = 0, to = 0;
    float fraction = 0;
};
bool read_ticks(Ticks& t) {
    uintptr_t manager = 0, buffers = 0, newest = 0, before = 0;
    return g_manager && mem::rd(g_manager, manager) && manager && mem::rd(manager + kClientBuffers, buffers) && buffers &&
           mem::rd(buffers + kNewest, newest) && newest && mem::rd(newest + kBufferTick, t.to) &&
           mem::rd(newest + kNewest, before) && before && mem::rd(before + kBufferTick, t.from) &&
           mem::rd(buffers + kBufferFraction, t.fraction);
}

// The camera mode a pair belongs to (0 = the objects aren't laid out as known) and its InputController.
uintptr_t mode_of(uintptr_t pair, uintptr_t& controller, std::string& name) {
    for (const uintptr_t in_strategy : {uintptr_t(0xC0), uintptr_t(0xD8)}) {
        uintptr_t mode = 0, text = 0;
        char chars[64] = {};
        if (!mem::rd(pair - in_strategy + 0x18, controller) || !controller || !mem::rd(controller + 0x30, mode) || !mode ||
            !mem::rd(mode + 0x100, text) || !text || !mem::guarded_copy(chars, text, sizeof chars - 1))
            continue;
        name = chars;
        if (name.size() > 4 && _stricmp(name.c_str() + name.size() - 4, "mode") == 0) return mode;  // most end in CameraMode, the sprints' and the melee's don't
    }
    return 0;
}

// The point the mode's camera follows: its TrackableController, before the InputController in the mode's chain (+0x40).
bool followed_point(uintptr_t controller, float at[3]) {
    for (int i = 0; i < 16 && controller; ++i) {
        uintptr_t vtable = 0, get_type = 0;
        uint8_t code[8] = {};
        if (!mem::rd(controller, vtable) || !mem::rd(vtable, get_type) || !mem::rd(get_type, code)) return false;
        int32_t rel = 0;
        std::memcpy(&rel, code + 3, sizeof rel);
        // getType: lea rax,[rip+type]; ret
        if (code[0] == 0x48 && code[1] == 0x8D && code[2] == 0x05 && get_type + 7 + rel == g_trackable_type)
            return mem::guarded_copy(at, controller + 0x200, 3 * sizeof(float)) && std::isfinite(at[0] + at[1] + at[2]);
        if (!mem::rd(controller + 0x40, controller)) return false;
    }
    return false;
}

// The newest tick's own view, from the camera's object: until the update that follows it holds that tick's result.
std::optional<TickView> tick_view(uintptr_t controller, float pivot_height) {
    uintptr_t camera = 0;
    float rows[12] = {};
    if (!controller || !mem::rd(controller + 0x28, camera) || !camera || !mem::rd(camera + 0x10, rows) ||
        !(std::abs(rows[9]) <= 1.001f))
        return std::nullopt;
    TickView view{camera, -std::atan2(rows[8], rows[10]) * kDegrees, std::nullopt};
    if (std::array<float, 3> at{}; followed_point(controller, at.data())) {
        at[1] += pivot_height;
        view.pivot = at;
    }
    return view;
}

using Build = void (*)(void* view, uint32_t id, void* output, uintptr_t settings, const float* first, const float* second);
Build g_build = nullptr;

// A render view's build. Turns the main view by the gyro's turn it doesn't show yet.
void hk_build(void* view, uint32_t id, void* output, uintptr_t settings, const float* first, const float* second) {
    if ((id & 0xFFFF) != 0) return g_build(view, id, output, settings, first, second);
    ++g_builds;
    const ULONGLONG now = GetTickCount64();
    if (float fov = 0; mem::rd(settings + kViewFov, fov) && fov::is_valid(fov * kDegrees)) {
        g_fov = fov * kDegrees;
        g_fov_at = now;
    }
    // A transform: rows right, up, back, position; the same again with the position moved by the last row.
    struct alignas(16) Transform {  // the game reads it with aligned loads
        float view[16], moved[16], move[4];
    };
    Transform a, b;
    const bool readable = mem::guarded_copy(&b, reinterpret_cast<uintptr_t>(second), sizeof b) &&
                          mem::guarded_copy(&a, reinterpret_cast<uintptr_t>(first), sizeof a);
    if (readable && std::abs(b.view[9]) <= 1) g_game_pitch = -std::asin(b.view[9]) * kDegrees;
    Ticks ticks;
    if (!readable || now - g_last.load(std::memory_order_relaxed) > kRecentMs || !read_ticks(ticks))
        return g_build(view, id, output, settings, first, second);
    sync_gyro_frame(kSyncMs);  // outside the lock: the frame calls turn()
    std::optional<Turn> lead;
    float lowest = 0, highest = 0;
    std::optional<std::array<float, 3>> pivot;
    {
        std::lock_guard lock(g_lead_mutex);
        if (!g_lead.saw(ticks.to)) g_lead.seen(ticks.to, tick_view(g_controller, g_pivot_height), g_most_late);
        if (g_lead.late() > g_late_max.load(std::memory_order_relaxed)) g_late_max = g_lead.late();
        lead = g_lead.lead(ticks.from, ticks.to, ticks.fraction, {g_total_yaw.load(), g_total_pitch.load()});
        if (lead && lead->pitch * g_pitch_blocked > 0) lead->pitch = 0;
        pivot = g_lead.pivot(ticks.from, ticks.to, ticks.fraction);
        if (pivot) g_pivot = pivot;
        else pivot = g_pivot;
        lowest = g_lowest, highest = g_highest;
    }
    const auto within = [&pivot](const float* at, float reach) {
        const float x = at[0] - (*pivot)[0], y = at[1] - (*pivot)[1], z = at[2] - (*pivot)[2];
        return x * x + y * y + z * z < reach * reach;
    };
    const bool elsewhere = pivot && !within(b.view + 12, kElsewhere);
    g_elsewhere = elsewhere;
    if (elsewhere || g_menu.load(std::memory_order_relaxed) || !lead || (lead->yaw == 0 && lead->pitch == 0)) return g_build(view, id, output, settings, first, second);
    for (Transform* t : {&a, &b}) {
        const bool near_pivot = pivot && within(t->view + 12, kPivotReach);
        float shift[3] = {}, none[3] = {};
        Turn turn = *lead;
        const double pitch = -std::asin(std::clamp(t->view[9], -1.0f, 1.0f)) * kDegrees;
        turn.pitch = pitch_within(turn.pitch, pitch, lowest, highest);
        turn_view(t->view, turn, near_pivot ? pivot->data() : nullptr, shift);
        turn_view(t->moved, turn, nullptr, none);
        for (int k = 0; k < 3; ++k) t->moved[12 + k] += shift[k];
    }
    ++g_led;
    const float size = float(std::max(std::abs(lead->yaw), std::abs(lead->pitch)));
    if (size > g_lead_max.load(std::memory_order_relaxed)) g_lead_max = size;
    g_build(view, id, output, settings, a.view, b.view);
}

// The view's pitch (degrees, up positive) without the lead, NaN when unreadable.
float view_pitch() {
    if (g_build_hooked) return g_game_pitch;
    float back[3] = {};
    if (!g_view || !mem::rd(g_view + 0x20, back) || !(std::abs(back[1]) <= 1)) return NAN;
    return float(-std::asin(back[1]) * 180.0 / 3.14159265358979323846);
}

void hk_update(void* odometer, uint64_t axes, uint64_t speeds, float dt, float* pair) {
    float before[2] = {};
    const bool read_before = pair && mem::rd(reinterpret_cast<uintptr_t>(pair), before);
    g_original.load(std::memory_order_relaxed)(odometer, axes, speeds, dt, pair);
    ++g_calls;
    const auto at = reinterpret_cast<uintptr_t>(pair);
    if (!at) return;
    float after[2] = {};
    // The odometer's own change (the stick's), wrapping at 360.
    const bool read_both = read_before && mem::rd(at, after);
    const float yaw_change = read_both ? std::remainder(after[0] - before[0], 360.0f) : 0.0f;
    const float pitch_change = read_both ? std::remainder(after[1] - before[1], 360.0f) : 0.0f;
    if (!sync_gyro_frame(kSyncMs)) ++g_sync_timeouts;
    float add_yaw = 0, add_pitch = 0;
    int pitch_sign = 1;
    uintptr_t controller = 0;
    std::string name;
    const uintptr_t mode = mode_of(at, controller, name);
    bool starts = false;
    Turn total;
    int blocked = 0;
    float pivot_height = 0, lowest = -90, highest = 90;
    Ticks ticks;
    const bool ticking = g_build_hooked && read_ticks(ticks);
    std::optional<Turn> last_tick;  // the turn in the view a camera that starts now begins from
    if (ticking) {
        std::lock_guard lock(g_lead_mutex);
        last_tick = g_lead.taken(ticks.to);
    }
    {
        std::lock_guard lock(g_mutex);
        const ULONGLONG now = GetTickCount64();
        Record* r = nullptr;
        for (Record& s : g_records)
            if (s.pair == at) r = &s;
        if (!r) {  // a new pair, or the oldest one's slot
            r = &g_records[0];
            for (Record& s : g_records)
                if (s.last < r->last) r = &s;
            *r = {};
            r->pair = at;
            log("fb: Andromeda: odometer 0x%llX turns the pair at 0x%llX (thread %lu)",
                (unsigned long long)reinterpret_cast<uintptr_t>(odometer), (unsigned long long)at,
                GetCurrentThreadId());
        }
        // A camera that starts: a new pair, or a known address after a pause or with another mode.
        if (mode != r->mode_object || now - r->last > kRecentMs) {
            starts = true;
            const Turn has = last_tick.value_or(Turn{g_total_yaw.load(), g_total_pitch.load()});
            *r = {};
            r->pair = at;
            r->applied_yaw = has.yaw;
            r->applied_pitch = has.pitch;
            r->mode_object = mode;
            for (const Mode& m : kModes)
                if (_stricmp(name.c_str(), m.name) == 0) r->mode = &m;
            log("fb: Andromeda: camera %s at 0x%llX: the gyro's pitch %s", name.empty() ? "of an unknown layout" : name.c_str(),
                (unsigned long long)at,
                !r->mode ? "is learned from the view" : r->mode->pitch_sign < 0 ? "inverted" : "as is");
        }
        r->last = now;
        if (ticking) g_menu = r->pace.update(ticks.to);
        if (int32_t players = 0; g_ui_input && mem::rd(g_ui_input, players)) {
            const bool wheel = players > 0;
            if (g_wheel.exchange(wheel) != wheel)
                log("fb: Andromeda: the game's interface %s the pad (camera %s)", wheel ? "takes" : "gives back", name.c_str());
        }
        if (r->mode) {
            pitch_sign = r->mode->pitch_sign;
            pivot_height = r->mode->pivot_height;
            lowest = r->mode->lowest;
            highest = r->mode->highest;
        }
        else if (r->sign.relation() < 0) pitch_sign = -1;
        const double yaw = g_total_yaw.load(std::memory_order_relaxed);
        const double pitch = g_total_pitch.load(std::memory_order_relaxed);
        total = {yaw, pitch};
        add_yaw = float(yaw - r->applied_yaw);
        add_pitch = float(pitch - r->applied_pitch);
        r->applied_yaw = yaw;
        r->applied_pitch = pitch;
        // The camera undid most of the last turn's pitch: it stands at its limit that way.
        const float undone = std::remainder(before[1] - r->left_pitch, 360.0f);
        if (highest >= 90 && std::abs(r->turned_pitch) > 0.02f && undone * r->turned_pitch < 0 &&
            std::abs(undone) > 0.5f * std::abs(r->turned_pitch))
            blocked = r->turned_pitch * pitch_sign > 0 ? 1 : -1;
        r->turned_pitch = pitch_change + pitch_sign * add_pitch;
        r->left_pitch = before[1] + r->turned_pitch;
        if (!r->mode && r->sign.update(pitch_change + pitch_sign * add_pitch, view_pitch(), now)) {
            const bool up = r->sign.relation() > 0;
            log("fb: Andromeda: the pair at 0x%llX tilts the view %s when its pitch goes up: the gyro's pitch %s",
                (unsigned long long)at, up ? "up" : "down", up ? "as is" : "inverted");
        }
        g_last = now;
        g_pair = at;
    }
    float unzoomed = 0;
    if (mode && name == kUnzoomedMode && mem::rd(mode + 0x98, unzoomed) && unzoomed > 20 && unzoomed < 150)
        g_unzoomed = unzoomed;
    if (ticking) {
        std::lock_guard lock(g_lead_mutex);
        const uint32_t most_late = pivot_height > 0 ? kBodyLate : 0;
        if (!g_lead.saw(ticks.to))
            g_lead.seen(ticks.to, starts || !mode ? std::nullopt : tick_view(controller, pivot_height), most_late);
        g_lead.tick(ticks.to + 1, total, -yaw_change);
        g_controller = mode ? controller : 0;
        g_pivot_height = pivot_height;
        g_most_late = most_late;
        g_pitch_blocked = blocked;
        g_lowest = lowest;
        g_highest = highest;
        if (!mode) g_pivot.reset();
    }
    if (add_yaw == 0 && add_pitch == 0) return;
    if (pitch_sign < 0) ++g_inverted_calls;
    float angles[2] = {};
    if (!mem::rd(at, angles)) return;
    angles[0] -= add_yaw;
    angles[1] += pitch_sign * add_pitch;
    mem::guarded_store(at, angles, sizeof angles);
}

bool code_at(uintptr_t at, const uint8_t* bytes, size_t n) {
    uint8_t code[32] = {};
    return n <= sizeof code && mem::guarded_copy(code, at, n) && std::memcmp(code, bytes, n) == 0;
}

// Swaps a pointer in the exe's data (a vtable slot) for the hook, atomically.
bool swap_pointer(uintptr_t slot, void* hook, std::string& why) {
    auto* p = reinterpret_cast<void**>(slot);
    DWORD old = 0;
    if (!VirtualProtect(p, sizeof(void*), PAGE_READWRITE, &old)) {
        why = std::format("can't make {} writable (error {})", mem::module_offset(slot), GetLastError());
        return false;
    }
    InterlockedExchangePointer(p, hook);
    VirtualProtect(p, sizeof(void*), old, &old);
    return true;
}

class MeaCamera final : public Camera {
public:
    const char* game() const override { return "Andromeda"; }

    // The odometer update, by its code, and the vtable slots that hold it.
    bool resolve(const TypeTable& types, std::string& why) override {
        if (!types.find("InputControllerAxesStrategy")) return why = "no InputControllerAxesStrategy type", false;
        std::vector<uintptr_t> starts;
        for (const uintptr_t at : find_pattern(kStart, sizeof kStart))
            if (code_at(at + kAccumulateAt, kAccumulate, sizeof kAccumulate) &&
                code_at(at + kAccumulatePitchAt, kAccumulatePitch, sizeof kAccumulatePitch))
                starts.push_back(at);
        if (starts.size() != 1)
            return why = std::format("the odometer update's code found {} times (needs 1)", starts.size()), false;
        slots_ = find_in_image({starts[0]});
        if (slots_.empty())
            return why = std::format("no vtable slot holds the odometer update at {}", mem::module_offset(starts[0])),
                   false;
        update_ = starts[0];
        find_view();
        if (const TypeDesc* trackable = types.find("TrackableController")) g_trackable_type = trackable->type;
        find_build();
        find_ui_input();
        return true;
    }

    // The render view's build and the transform manager. Not found: no zoom compensation, or the turn shows with the game's
    // own 33 ms.
    void find_build() {
        const auto builds = find_pattern(kBuild, sizeof kBuild);
        if (builds.size() == 1 && code_at(builds[0] + kBuildFovAt, kBuildFov, sizeof kBuildFov)) build_ = builds[0];
        else log("fb: Andromeda: the render view's build found %zu times (needs 1): no zoom compensation, no lag fix", builds.size());
        const auto managers = find_pattern(kManager, sizeof kManager);
        int32_t rel = 0;
        if (managers.size() == 1 && find_pattern(kFraction, sizeof kFraction).size() == 1 &&
            code_at(managers[0] - 7, kManagerLoad, sizeof kManagerLoad) && mem::rd(managers[0] - 4, rel))
            g_manager = managers[0] + rel;
        else log("fb: Andromeda: the transform manager's code found %zu times (needs 1): no lag fix", managers.size());
    }

    // How many players' pads the interface has. Not found: the gyro stays on in the weapon wheel.
    static void find_ui_input() {
        const auto found = find_pattern(kUiInput, sizeof kUiInput);
        int32_t count = 0, map = 0;
        if (found.size() == 1 && code_at(found[0] - 6, kUiInputCount, sizeof kUiInputCount) && mem::rd(found[0] - 4, count) &&
            mem::rd(found[0] + sizeof kUiInput, map) &&
            found[0] + count == found[0] + sizeof kUiInput + 4 + map + kMapSize) {
            g_ui_input = found[0] + count;
            log("fb: Andromeda: the interface's hold on the pad at %s", mem::module_offset(g_ui_input).c_str());
        } else {
            log("fb: Andromeda: the interface's hold on the pad found %zu times (needs 1): the gyro stays on in the weapon wheel",
                found.size());
        }
    }

    // The static copy of the render view, for learning inverted cameras: the code that fills it (with its prefix)
    // occurs once and its three stores land 0x10 apart. Not found: every camera is taken as upright.
    static void find_view() {
        std::vector<uintptr_t> views;
        for (const uintptr_t at : find_pattern(kViewRow0, sizeof kViewRow0)) {
            if (!code_at(at - kViewBeforeAt, kViewBefore, sizeof kViewBefore) ||
                !code_at(at + kViewRow1At, kViewRow1, sizeof kViewRow1) ||
                !code_at(at + kViewRow2At, kViewRow2, sizeof kViewRow2))
                continue;
            const auto target = [&](size_t store) {  // the rip-relative store's address (7-byte movaps)
                int32_t rel = 0;
                return mem::rd(at + store + 3, rel) ? at + store + 7 + rel : uintptr_t(0);
            };
            const uintptr_t view = target(3);
            if (view && target(kViewRow1At + 4) == view + 0x10 && target(kViewRow2At + 4) == view + 0x20)
                views.push_back(view);
        }
        if (views.size() == 1) {
            g_view = views[0];
            log("fb: Andromeda: render view copy at %s: inverted cameras are learned from it",
                mem::module_offset(g_view).c_str());
        } else {
            log("fb: Andromeda: the render view copy's code found %zu times (needs 1): inverted cameras aren't detected",
                views.size());
        }
    }

    bool install(std::string& why) override {
        g_original = reinterpret_cast<Update>(update_);  // before the swap: a call may come right after it
        std::string slots;
        for (const uintptr_t slot : slots_) {
            if (!swap_pointer(slot, reinterpret_cast<void*>(&hk_update), why)) return false;
            slots += " " + mem::module_offset(slot);
        }
        log("fb: Andromeda: hooked the camera's odometer update %s (vtable slot%s at%s)",
            mem::module_offset(update_).c_str(), slots_.size() > 1 ? "s" : "", slots.c_str());
        hooked_ = true;
        if (build_ && hooks::hook_function(reinterpret_cast<void*>(build_), reinterpret_cast<void*>(&hk_build),
                                           reinterpret_cast<void**>(&g_build))) {
            g_build_hooked = true;
            log("fb: Andromeda: hooked the render view's build %s; transform manager at %s", mem::module_offset(build_).c_str(),
                g_manager ? mem::module_offset(g_manager).c_str() : "(not found)");
        } else if (build_) {
            log("fb: Andromeda: the render view's build could not be hooked: no zoom compensation, no lag fix");
        }
        return true;
    }

    // Degrees, yaw right / pitch up positive; hk_update gives each pair its share with the pair's signs.
    bool turn(double pitch, double yaw) override {
        if (!hooked_ || GetTickCount64() - g_last.load(std::memory_order_relaxed) > kRecentMs) return false;
        g_total_yaw.fetch_add(yaw);
        g_total_pitch.fetch_add(pitch);
        return true;
    }

    CameraFrame read() override {
        CameraFrame f;
        const bool running = GetTickCount64() - g_last.load(std::memory_order_relaxed) <= kRecentMs;
        const bool elsewhere = g_menu.load(std::memory_order_relaxed) || g_elsewhere.load(std::memory_order_relaxed);
        const bool wheel = g_wheel.load(std::memory_order_relaxed);
        f.in_game = running;
        f.active = running && !elsewhere && !wheel;
        f.target = running && elsewhere ? std::string("a menu")
                   : running && wheel ? std::string("the weapon wheel")
                   : running ? std::format("camera input 0x{:X}", g_pair.load())
                           : std::string(hooked_ ? "no camera input running" : "not hooked");
        if (f.active && GetTickCount64() - g_fov_at.load(std::memory_order_relaxed) <= kRecentMs)
            f.zoom_fov = ZoomFov{g_fov.load(), g_unzoomed.load()};
        return f;
    }

    uintptr_t watch_address() const override { return g_pair.load(std::memory_order_relaxed); }

    std::string status() const override {
        int pairs = 0, inverted = 0;
        {
            std::lock_guard lock(g_mutex);
            const ULONGLONG now = GetTickCount64();
            for (const Record& r : g_records)
                if (r.pair && now - r.last <= 1000) {
                    ++pairs;
                    inverted += (r.mode ? r.mode->pitch_sign : r.sign.relation()) < 0 ? 1 : 0;
                }
        }
        return std::format("camera: Andromeda, {}; odometer updates {} ({} without the gyro's frame in time, {} with "
                           "the pitch inverted), pairs now {} ({} inverted), gyro turn so far yaw {:.1f} pitch {:.1f} deg; "
                           "views built {}, turned ahead {} (up to {:.1f} deg; the body up to {} ticks late), FOV {:.1f} of {:.1f} vertical",
                           hooked_ ? "hooked" : "not hooked", g_calls.load(), g_sync_timeouts.load(),
                           g_inverted_calls.load(), pairs, inverted, g_total_yaw.load(), g_total_pitch.load(),
                           g_builds.load(), g_led.load(), g_lead_max.exchange(0), g_late_max.exchange(0), g_fov.load(), g_unzoomed.load());
    }

private:
    uintptr_t update_ = 0, build_ = 0;
    std::vector<uintptr_t> slots_;
    bool hooked_ = false;
};

}  // namespace

std::unique_ptr<Camera> make_mea_camera() { return std::make_unique<MeaCamera>(); }

}  // namespace gyro4all::fb
