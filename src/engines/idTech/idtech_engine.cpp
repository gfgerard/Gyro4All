// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// id Tech (id Software): DOOM (2016), id Tech 6, first. The game is detected by its resource container next to the exe
// (base\gameresources.resources). Its launcher exe (DOOMx64.exe) relaunches DOOMx64vk.exe for Vulkan, which then owns
// the session (dllmain.cpp), and the game pumps window messages on a thread of its own (the core adopts it).
//
// The scene: id's type info in the exe (idtech_types.hpp) gives the field offsets by name; RTTI gives idGameLocal's
// vtable, and gameLocal (a heap object) starts with it; the local idPlayer is found in the heap by its vtable and its
// embedded physicsObj's (idPhysics_Player), or through gameLocal.playerList. physicsObj holds viewAngles, which follow
// the camera, and current.deltaViewAngles, the offset the game adds to the input's angles (spawns, teleports) and
// otherwise leaves alone (MODLOG 2026-10-19). The gyro's turn is added to deltaViewAngles, in id Tech's senses:
// idAngles are degrees, pitch positive looking down, yaw positive turning left.
// id Tech 5 (Wolfenstein: The New Order) has type info without the player's fields: the offsets are fixed (found with
// WriteWatch in the Game Pass build 1.14.1.0) and checked against the game's own equation on every new player; the input
// generator's angles, at an exe address in that build, are searched for by value in any other.
// The Evil Within (Tango's id Tech 5) has the same input path in third person, with its own offsets (MODLOG 2026-12-17).
// MachineGames' id Tech 6 (Wolfenstein II) likewise: no idPlayer or player physics in its type info, a Havok player
// physics (idHavokPhysics_Player, RTTI) embedded in idPlayer, and, as in id Tech 5, the input generator's angles in the
// exe as the view's source (found by turn recordings in the Game Pass build 1.5.0.0; the generator is found by its
// vtable, the physics offset in the player, so other builds and stores need no exe address).
// MachineGames' id Tech 7 (Indiana Jones and the Great Circle): an entity-component game with no idPlayer, idGameLocal
// or player physics at all (type info or RTTI); the input generator's angles are the view's source too, at another
// offset (Game Pass build 1.16.1.0, MODLOG 2026-10-20). The generator stands in for the player (there is none).
#include "idtech.hpp"
#include "idtech_types.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "settings.hpp"
#include "writewatch.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <optional>

namespace gyro4all::idtech {

namespace {

// The view's pitch limits (DOOM's pm_minviewpitch / pm_maxviewpitch defaults are within them): the gyro never pushes
// the view past them, so the turn it adds doesn't pile up in deltaViewAngles beyond what the game shows.
constexpr float kMinPitch = -89.0f, kMaxPitch = 89.0f;
// id Tech 5 and 7: the player's game time unchanged this long means paused or loading (a 60 Hz tick changes it every
// 16.7 ms); id Tech 5: over kTickMs its view angles aren't reported (view_angles), so the core's stick fallback can't
// take the writes the paused game doesn't apply for undone ones (it did in DOOM Eternal, while the pause menu or the
// map opened).
constexpr ULONGLONG kFrozenMs = 60, kTickMs = 20;
// limit_turn: how long the view must stay put while turns ask for more pitch to count as the game's limit.
constexpr ULONGLONG kStuckMs = 40;

// Milliseconds from the performance counter (GetTickCount64 moves in ~15.6 ms steps: too coarse for kTickMs).
ULONGLONG precise_ms() {
    static const LONGLONG freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f.QuadPart;
    }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return ULONGLONG(now.QuadPart / (freq / 1000));
}

// Field offsets from the type info (-1 = not found). The player's physics object by game: id Tech 6 (DOOM 2016)
// idPlayer.physicsObj (idPhysics_Player); id Tech 7 (DOOM Eternal) idPlayer.physicsObjHavok (idHavokPhysics_Player),
// which also holds a deltaViewAngles of its own and has no idGameLocal; id Tech 8 (The Dark Ages) a pointer,
// idPlayer.idPlayerPhysicsInfo (idPlayerPhysicsInfo), with the same fields (MODDING_PLAN of each game).
struct Layout {
    int generation = 6;           // id Tech 5, 6, 7 or 8
    bool tech7 = false;           // id Tech 7 or later: no idGameLocal, the gate reads the player's physics game time
    bool tech5 = false;           // id Tech 5: fixed offsets, the gate reads the player's input command (game_tick)
    bool physics_ptr = false;     // id Tech 8: the player holds a pointer to its physics object
    bool mg6 = false;             // MachineGames' id Tech 6 (Wolfenstein II): fixed offsets, the view in the player
    bool mg7 = false;             // MachineGames' id Tech 7 (Indiana Jones): no player objects, only the input generator
    int64_t player_list = -1;     // idGameLocal.playerList (idEntityList<idPlayer>, 32 bytes; id Tech 6 only)
    int64_t physics = -1;         // idPlayer.physicsObj / physicsObjHavok (embedded) / idPlayerPhysicsInfo (pointer)
    int64_t view_angles = -1;     // <physics>.viewAngles (idAngles)
    int64_t physics_delta = -1;   // <physics>.deltaViewAngles (idAngles; id Tech 7 only)
    int64_t current = -1;         // <physics>.current (playerPState_t)
    int64_t delta_angles = -1;    // playerPState_t.deltaViewAngles (idAngles)
    int64_t game_time = -1;       // <physics>.currentGameTime (int64; id Tech 7 only: the gate's pause/load signal)
    int64_t cmd = -1;             // <physics>'s current input command (id Tech 5: 0x4c bytes, new every game tick)
    size_t cmd_bytes = 0x4c;      // id Tech 5: how much of it game_tick reads
    int64_t cmd_angles = -1;      // <physics>.current's input angles (id Tech 5: short[3], SHORT2ANGLE)
    int64_t zoom_fov = -1;        // idPlayer.zoomFov (idInterpolate<float>; DOOM 2016 and DOOM Eternal)
    uint32_t zoom_ends = 0;       // zoomFov's interpolation ends (from, to: two floats) and current value, by its size
    uint32_t zoom_current = 0;
    bool complete() const;
};

// The fields behind the gyro's gate (IdTech::gate: pause, menus, inhibited input, the death camera), plus other
// candidates kept for diagnostics: all logged whenever one changes. Offsets resolved by name on the scan thread.
enum class Base { GameLocal, GameLocal2, Player };
struct Watch {
    const char* label;
    Base base;
    const char* cls;
    const char* field;
    int64_t extra;  // added to the field's offset (a member of an embedded struct)
    uint32_t bytes;  // 1, 4 or 8
    int64_t offset = -1;
};
Watch g_watches[] = {
    {"menu", Base::GameLocal, "idGameLocal", "frameParms", 0x14, 1},          // gameFrameParms_t.isMenuActive
    {"dialog", Base::GameLocal, "idGameLocal", "frameParms", 0x12, 1},        // .isDialogActive
    {"dialogPause", Base::GameLocal, "idGameLocal", "frameParms", 0x13, 1},   // .isDialogPausing
    {"advance", Base::GameLocal, "idGameLocal", "frameParms", 0x18, 1},       // .advanceTime
    {"menu2", Base::GameLocal2, "idGameLocal", "frameParms", 0x14, 1},        // the same, other gameLocal candidate
    {"advance2", Base::GameLocal2, "idGameLocal", "frameParms", 0x18, 1},
    {"pausedTime", Base::GameLocal, "idGameLocal", "gamePausedTime", 0, 4},
    {"gamestate", Base::GameLocal, "idGameLocal", "gamestate", 0, 4},
    {"skippable", Base::GameLocal, "idGameLocal", "skippableSync", 0, 8},
    {"inhibit", Base::Player, "idPlayer", "inhibitFlags", 0, 4},
    {"consumeGui", Base::Player, "idPlayer", "shouldConsumeNonGuiInput", 0, 1},
    {"interaction", Base::Player, "idPlayer", "inInteractionView", 0, 1},
    {"deathCam", Base::Player, "idPlayer", "deathCamera", 0, 8},
    {"arGuis", Base::Player, "idPlayer", "activeARGuis", 8, 4},              // idList num
    {"interactCam", Base::Player, "idPlayer", "dynamicInteractionCamera", 0, 8},
    {"slowCam", Base::Player, "idPlayer", "slowMotionCamera", 0, 8},
    {"specCam", Base::Player, "idPlayer", "spectatorCamera", 0, 8},
};

// Written by the scan thread before g_ready is set, read-only afterwards.
Image g_image;
TypeTable g_types;
Layout g_layout;
uintptr_t g_game_vtable = 0, g_player_vtable = 0, g_physics_vtable = 0;
// The Evil Within's and its sequel's other player classes (0 = none) and the view object of The Assignment's and The
// Consequences' player.
uintptr_t g_dlc_player_vtables[2] = {}, g_dlc_physics_vtable = 0;
uintptr_t g_cmdgen_vtable = 0;  // MachineGames id Tech 7: idUsercmdGenLocal's vtable (the stand-in player's check)
// id Tech 5 and MachineGames: exe offset of the input generator's angles (float pitch, yaw, roll), -1 = unknown. Found
// by the scan thread (id Tech 5: again whenever the game thread's check rejects it), read by the game thread.
std::atomic<int64_t> g_input_angles{-1};
std::atomic<bool> g_need_input{false};  // id Tech 5: the game thread's check rejected g_input_angles: search .data
// MachineGames id Tech 6: where idHavokPhysics_Player is embedded in idPlayer (scan thread only; the Game Pass 1.5.0.0
// offset first, any other build's found in the player).
int64_t g_mg6_physics = 0xeb68;
std::atomic<bool> g_ready{false};
std::atomic<bool> g_scan_started{false};
bool g_tech5_wob = false;    // detect(): Wolfenstein: The Old Blood: the input generator stands in for the player
bool g_tech5_rage = false;   // detect(): RAGE (2011), id Tech 5 with its own offsets
bool g_tech5_tew = false;    // detect(): The Evil Within, Tango's id Tech 5 with its own offsets
bool g_tech5_tew2 = false;   // detect(): The Evil Within 2, the same engine with other offsets (g_tech5_tew is set too)
bool g_tech5_files = false;  // detect(): the install has id Tech 5's resource files (set before the scan thread starts)
// Found by the scan thread, any time after g_ready.
std::atomic<uintptr_t> g_game_local{0};
std::atomic<uintptr_t> g_game_local2{0};  // the second heap candidate, if any (gate candidates only)
std::atomic<uintptr_t> g_heap_player{0};  // an idPlayer found in the heap by its vtable
std::atomic<bool> g_need_player{true};    // the game thread has no valid player: scan the heap for one

bool Layout::complete() const {
    if (mg6 || mg7 || g_tech5_wob) return g_input_angles >= 0;
    return physics >= 0 && view_angles >= 0 && current >= 0 && (delta_angles >= 0 || tech5);
}

// The input generator's angles in memory, 0 while unknown.
uintptr_t input_at() {
    const int64_t off = g_input_angles;
    return off < 0 ? 0 : g_image.base + uintptr_t(off);
}

// The one static object in .data starting with vtable: 0 if none or more than one. MachineGames' input generator
// (idUsercmdGenLocal) is found this way in every build and store, instead of at an exe offset.
uintptr_t single_static(uintptr_t vtable) {
    if (!vtable) return 0;
    const uintptr_t at = find_qword(g_image.data.begin, g_image.data.end, vtable);
    return at && !find_qword(at + 8, g_image.data.end, vtable) ? at : 0;
}

int64_t field(const char* cls, const char* name) {
    uint32_t size = 0;
    const int64_t off = g_types.field(cls, name, &size);
    if (off < 0) log("idtech: type info: %s.%s not found", cls, name);
    else log("idtech: type info: %s.%s at 0x%llx (%u bytes)", cls, name, (unsigned long long)off, size);
    return off;
}

// gameLocal: a static object in .data starting with its vtable, else a heap object.
// Whether gameLocal candidate g lists player in its playerList (idEntityList's layout isn't in the type info: each of its
// 4 qwords is tried as the player and as an array of player pointers).
bool lists_player(uintptr_t g, uintptr_t player) {
    uint64_t q[4] = {};
    if (!player || g_layout.player_list < 0 || !mem::guarded_copy(q, g + uintptr_t(g_layout.player_list), sizeof q))
        return false;
    for (uint64_t v : q) {
        if (v == player) return true;
        if (mem::plausible(v))
            for (int k = 0; k < 4; ++k)
                if (mem::rdp(v + 8 * k) == player) return true;
    }
    return false;
}

// gameLocal: every object with idGameLocal's vtable (.data, then the heap); the one whose playerList holds the local
// player is confirmed, else the first is used provisionally. Called every 5 s until confirmed.
std::atomic<uintptr_t> g_current_player{0};  // the game thread's player, for the check
std::atomic<bool> g_game_confirmed{false};
HANDLE g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);  // wakes the scan thread (player or gameLocal needed)
void find_game_local() {
    if (!g_game_vtable) return;
    uintptr_t hits[8];
    size_t n = 0;
    if (const uintptr_t s = find_qword(g_image.data.begin, g_image.data.end, g_game_vtable)) hits[n++] = s;
    uint64_t bytes = 0;
    const ULONGLONG start = GetTickCount64();
    n += heap_find(g_game_vtable, hits + n, 8 - n, &bytes);
    const uintptr_t player = g_current_player;
    uintptr_t pick = 0;
    for (size_t i = 0; i < n && !pick; ++i)
        if (lists_player(hits[i], player)) pick = hits[i];
    if (pick) g_game_confirmed = true;
    else if (n) pick = hits[0];
    if (!pick || (pick == g_game_local && !g_game_confirmed)) return;
    std::string all;
    for (size_t i = 0; i < n; ++i) all += " " + mem::module_offset(hits[i]);
    log("idtech: gameLocal %s (%s; candidates:%s; %.2f GB scanned, %llu ms)", mem::module_offset(pick).c_str(),
        g_game_confirmed ? "its playerList holds the player" : "provisional: no player to check yet", all.c_str(),
        double(bytes) / (1 << 30), GetTickCount64() - start);
    g_game_local = pick;
    g_game_local2 = n > 1 ? (hits[0] == pick ? hits[1] : hits[0]) : 0;
}

// The player's physics object: embedded (id Tech 6/7) or behind a pointer (id Tech 8). 0 if unreadable.
uintptr_t physics_of(uintptr_t player) {
    if (!player || g_layout.physics < 0) return 0;
    const uintptr_t at = player + uintptr_t(g_layout.physics);
    return g_layout.physics_ptr ? mem::rdp(at) : at;
}

// The player straight from the heap: an object with idPlayer's vtable whose physics object (embedded or by pointer)
// starts with its physics class's vtable.
// MachineGames id Tech 6: the physics object embedded in player, at g_mg6_physics or, the first time it isn't there
// (another build), wherever the player's first 0x20000 bytes hold its vtable (8-aligned).
bool mg6_physics(uintptr_t player) {
    if (mem::rdp(player + uintptr_t(g_mg6_physics)) == g_physics_vtable) return true;
    static bool searched = false;
    if (searched) return false;
    const uintptr_t at = find_qword(player + 8, player + 0x20000, g_physics_vtable);
    if (!at) return false;
    searched = true;
    log("idtech: MachineGames id Tech 6: idHavokPhysics_Player at idPlayer+0x%llx (not +0x%llx)",
        (unsigned long long)(at - player), (unsigned long long)g_mg6_physics);
    g_mg6_physics = int64_t(at - player);
    return true;
}

bool has_physics(uintptr_t player) {
    if (g_layout.mg6) return mg6_physics(player);
    const uintptr_t vtable = mem::rdp(physics_of(player));
    return vtable && (vtable == g_physics_vtable || vtable == g_dlc_physics_vtable);
}

void find_heap_player() {
    if (!g_player_vtable || !g_physics_vtable || (g_layout.physics < 0 && !g_layout.mg6)) return;
    uintptr_t hits[64];
    uint64_t bytes = 0;
    const ULONGLONG start = GetTickCount64();
    size_t n = 0, valid = 0;
    uintptr_t player = 0;
    const auto scan = [&](uintptr_t vtable) {
        n = heap_find(vtable, hits, 64, &bytes);
        for (size_t i = 0; i < n; ++i)
            if (has_physics(hits[i])) {
                if (!player) player = hits[i];
                ++valid;
            }
    };
    scan(g_player_vtable);
    // The Evil Within's DLC players: one of the two classes per call, only while the main game's isn't there (each scan
    // reads the whole heap).
    static unsigned turn = 0;
    if (!player)
        if (const uintptr_t dlc = g_dlc_player_vtables[turn++ % 2]) scan(dlc);
    static size_t last_valid = size_t(-1), last_n = size_t(-1);
    if (valid != last_valid || n != last_n) {
        last_valid = valid;
        last_n = n;
        log("idtech: heap scan: %zu idPlayer vtables, %zu with a physicsObj (%.2f GB, %llu ms)", n, valid,
            double(bytes) / (1 << 30), GetTickCount64() - start);
    }
    if (player) g_heap_player = player;
}

// id Tech 5: the input generator's angles when the game thread's check rejected the Game Pass 1.14.1.0 address (another
// build or store): the one float triple in .data equal to the player's input command angles (the generator turns its
// floats into the command's shorts every tick; yaw unwrapped, so compared modulo 360). Zeros are everywhere: only tried
// with a command yaw away from 0, and kept only when a single triple matches.
void find_tech5_input() {
    const uintptr_t physics = physics_of(g_current_player);
    int16_t cmd[3] = {};
    if (!physics || !mem::guarded_copy(cmd, physics + uintptr_t(g_layout.current) + uintptr_t(g_layout.cmd_angles),
                                       sizeof cmd))
        return;
    constexpr float kShort = 360.0f / 65536.0f;
    const float want[3] = {cmd[0] * kShort, cmd[1] * kShort, cmd[2] * kShort};
    if (std::fabs(want[1]) < 1.0f) return;
    uintptr_t found = 0;
    size_t matches = 0;
    float page[0x400 + 2];
    for (uintptr_t p = g_image.data.begin & ~uintptr_t(0xFFF); p < g_image.data.end; p += 0x1000) {
        // Each page plus the next 8 bytes (a triple across the boundary), else the page alone.
        const bool more = mem::guarded_copy(page, p, sizeof page);
        if (!more && !mem::guarded_copy(page, p, 0x1000)) continue;
        const size_t starts = (more ? 0x400 + 2 : 0x400) - 2;
        for (size_t i = 0; i < starts; ++i) {
            bool ok = true;
            for (int k = 0; k < 3 && ok; ++k)
                ok = std::isfinite(page[i + k]) && std::fabs(std::remainder(page[i + k] - want[k], 360.0f)) < 0.01f;
            if (ok && ++matches == 1) found = p + 4 * i;
        }
    }
    static size_t last = size_t(-1);
    if (matches != last) {
        last = matches;
        log("idtech: id Tech 5 input angles search (command pitch %.2f, yaw %.2f): %zu matches in .data%s", want[0],
            want[1], matches, matches == 1 ? (" at " + mem::module_offset(found)).c_str() : "");
    }
    if (matches != 1) return;
    g_input_angles = int64_t(found - g_image.base);
    g_need_input = false;
}

DWORD WINAPI scan_thread(void*) {
    const ULONGLONG start = GetTickCount64();
    if (!g_image.load()) {
        log("idtech: the exe's sections can't be read");
        return 0;
    }
    const size_t classes = g_types.load(g_image);
    log("idtech: type info: %zu classes (%llu ms)", classes, GetTickCount64() - start);
    g_layout.generation = g_tech5_files                            ? 5
                          : g_types.find("idPhysics_Player")        ? 6
                          : g_types.find("idHavokPhysics_Player") ? 7
                          : g_types.find("idPlayerPhysicsInfo")   ? 8
                                                                  : 6;
    g_layout.tech7 = g_layout.generation >= 7;
    g_layout.tech5 = g_layout.generation == 5;
    g_layout.physics_ptr = g_layout.generation == 8 || g_layout.tech5;
    // MachineGames' id Tech 6 (Wolfenstein II): neither idPlayer nor a player physics class in the type info (only
    // nested structs such as idHavokPhysics_Player::crusher_t), but idHavokPhysics_Player in the RTTI.
    g_layout.mg6 = g_layout.generation == 6 && !g_types.find("idPlayer") && !g_types.find("idPhysics_Player") &&
                   rtti_vtable(g_image, ".?AVidHavokPhysics_Player@@");
    // MachineGames' id Tech 7 (Indiana Jones): not even an idPlayer in the RTTI (an entity-component game), but the
    // input generator idUsercmdGenLocal.
    g_layout.mg7 = g_layout.generation == 6 && !g_layout.mg6 && !g_types.find("idPlayer") &&
                   !rtti_vtable(g_image, ".?AVidPlayer@@") && rtti_vtable(g_image, ".?AVidUsercmdGenLocal@@");
    const char* physics_class = g_layout.generation == 8               ? "idPlayerPhysicsInfo"
                                : g_layout.generation == 7 || g_layout.mg6 ? "idHavokPhysics_Player"
                                : g_tech5_tew                              ? "idPresentablePlayer"
                                                                           : "idPhysics_Player";
    const char* physics_field = g_layout.generation == 8   ? "idPlayerPhysicsInfo"
                                : g_layout.generation == 7 ? "physicsObjHavok"
                                                           : "physicsObj";
    if (g_layout.mg7) log("idtech: MachineGames id Tech 7 (%s type info; no player objects)", g_types.layout());
    else
        log("idtech: id Tech %d (%s type info; player physics %s%s)", g_layout.generation, g_types.layout(),
            physics_class, g_layout.physics_ptr ? ", by pointer" : "");
    if (g_layout.tech5) {
        // id Tech 5 (MODLOG 2026-10-19, Game Pass 1.14.1.0): idPlayer+0x310 points to the idPhysics_Player; there,
        // SetPlayerInput (exe+0x411930) stores the input command at +0x43c and the view angles at +0x488, copied from
        // the player state at +0x343c, whose SetViewAngles (exe+0x60D130) keeps deltaViewAngles (+0x13c) = view -
        // SHORT2ANGLE(the command's angles, short[3] at +0x60): view = command angles + deltaViewAngles. The command's
        // angles come from the input generator's float angles in the exe (+0x1c1cb40), where the stick and mouse turns
        // add up. The gyro adds there too: on foot the view follows 1:1, and a mounted gun (the plane turret) turns
        // with its own ratio and limits, as with the stick; the gun ignores deltaViewAngles. The generator is
        // idUsercmdGenLocal, the one static object in .data with its vtable (exe+0x1c1cb30 in Game Pass 1.14.1.0), its
        // angles at +0x10 as in Wolfenstein II: found that way in any build or store. Else the Game Pass address, which
        // check_tech5 rejects in any other build; the scan thread then searches them by their values (find_tech5_input).
        g_cmdgen_vtable = rtti_vtable(g_image, ".?AVidUsercmdGenLocal@@");
        const uintptr_t gen = single_static(g_cmdgen_vtable);
        g_input_angles = gen ? int64_t(gen - g_image.base) + 0x10 : 0x1c1cb40;
        log("idtech: id Tech 5 idUsercmdGenLocal %s: input angles at %s", gen ? mem::module_offset(gen).c_str() : "not found",
            mem::module_offset(g_image.base + uintptr_t(int64_t(g_input_angles))).c_str());
        if (g_tech5_rage) {
            // RAGE (Steam 9200, MODLOG 2026-11-11): physics pointer at idPlayer+0x340; the physics object holds
            // repeated player-state blocks: the command's short angles at +0x30a6 (pitch, yaw), its time at +0x30c4
            // (new every tick) and the float view angles at +0x3120. deltaViewAngles not located (0 on foot): the
            // check takes view = command.
            g_layout.physics = 0x340;
            g_layout.view_angles = 0x3120;
            g_layout.cmd = 0x30a0;
            g_layout.current = 0x3046;
            g_layout.delta_angles = -1;
            g_layout.cmd_angles = 0x60;
            log("idtech: RAGE offsets: physics at idPlayer+0x340, viewAngles +0x3120, command angles +0x30a6, "
                "command +0x30a0 (deltaViewAngles unknown, taken as 0)");
        } else if (g_tech5_tew2) {
            // The Evil Within 2 (MODLOG 2026-12-17, the Epic build's type info): idEntity.presentable +0x208 points to the
            // player's idPresentablePlayer. There: ucmdTracker1 (idUCmdTracker, +0x4bec) has the input command's short
            // angles at +0x54 and the view angles at +0x80; physicsObj (+0x47f0).current (+0xf8).deltaViewAngles (+0x24).
            // The tick signal is ucmdTracker1.usercmd.serverGameTime (+0x4c30): new every frame in play, frozen in the pause
            // menu (the first game's interpolators aren't evaluated every tick here). The player is an idPlayer_Sebastian.
            g_layout.physics = 0x208;
            g_layout.view_angles = 0x4c6c;
            g_layout.cmd = 0x4c30;
            g_layout.cmd_bytes = 4;
            g_layout.current = 0x490c;
            g_layout.delta_angles = 0;
            g_layout.cmd_angles = 0x4c40 - 0x490c;
            g_dlc_player_vtables[0] = rtti_vtable(g_image, ".?AVidPlayer@@");
            g_dlc_player_vtables[1] = rtti_vtable(g_image, ".?AVidDlcBoxmanPlayer@@");
            log("idtech: The Evil Within 2 offsets: idPresentablePlayer at idPlayer+0x208, viewAngles +0x4c6c, "
                "deltaViewAngles +0x490c, command angles +0x4c40, game time +0x4c30");
        } else if (g_tech5_tew) {
            // The Evil Within (MODLOG 2026-12-17, the Epic build's code): idPlayer+0x2a8 points to its
            // idPresentablePlayer, which holds everything here (its idPhysics_Player is embedded at +0x4bf0): the input
            // command's short angles at +0x5028, the view angles at +0x505c and deltaViewAngles at +0x4cfc. The game
            // clamps the view itself and puts the difference in deltaViewAngles, so the input angles never run away
            // from the view. Its other cameras (idTargetCamera) turn by the command's change. The tick signal isn't the
            // command, which a player standing still repeats, but the view's interpolators at +0x5198 (FOV) and +0x51c0
            // (yaw): evaluating them each tick stores the game's time in them.
            g_layout.physics = 0x2a8;
            g_layout.view_angles = 0x505c;
            g_layout.cmd = 0x5198;
            g_layout.current = 0x4cfc;
            g_layout.delta_angles = 0;
            g_layout.cmd_angles = 0x5028 - 0x4cfc;
            g_dlc_player_vtables[0] = rtti_vtable(g_image, ".?AVidDlcKidPlayer@@");
            g_dlc_player_vtables[1] = rtti_vtable(g_image, ".?AVidDlcBoxman2Player@@");
            g_dlc_physics_vtable = rtti_vtable(g_image, ".?AVidPresentableDlcKidPlayer@@");
            log("idtech: The Evil Within offsets: idPresentablePlayer at idPlayer+0x2a8, viewAngles +0x505c, "
                "deltaViewAngles +0x4cfc, command angles +0x5028, game time +0x5198");
        } else {
        g_layout.physics = 0x310;
        g_layout.view_angles = 0x488;
        g_layout.cmd = 0x43c;
        g_layout.current = 0x343c;
        g_layout.delta_angles = 0x13c;
        g_layout.cmd_angles = 0x60;
        log("idtech: id Tech 5 offsets (no player fields in its type info): physics at idPlayer+0x310, viewAngles +0x488, "
            "deltaViewAngles +0x3578, input command +0x43c (checked against the game's own equation)");
        }
    } else if (g_layout.mg6) {
        // Wolfenstein II (MODLOG 2026-10-20, Game Pass 1.5.0.0): one idPlayer in the heap with its
        // idHavokPhysics_Player embedded at +0xeb68 (mg6_physics: another build's offset is found in the player), whose
        // view angles (physics+0xff8) are the input generator's angles plus a constant delta (yaw -175.28, pitch +80.05
        // over a 15 s stick recording). The input generator (idUsercmdGenLocal) is a static object (exe+0x3db7980 in
        // that build), found by its vtable as in Indiana Jones; its accumulated float angles (pitch, yaw, roll; yaw
        // unwrapped) at +0x10: the gyro adds there, as in id Tech 5.
        g_cmdgen_vtable = rtti_vtable(g_image, ".?AVidUsercmdGenLocal@@");
        if (const uintptr_t gen = single_static(g_cmdgen_vtable)) {
            g_input_angles = int64_t(gen - g_image.base) + 0x10;
            log("idtech: MachineGames id Tech 6 (no player fields in its type info): idUsercmdGenLocal at %s, input "
                "angles +0x10; physics (idHavokPhysics_Player) at idPlayer+0xeb68 or found in it",
                mem::module_offset(gen).c_str());
        } else {
            log("idtech: MachineGames id Tech 6: no single idUsercmdGenLocal in .data (vtable %s): no scene",
                mem::module_offset(g_cmdgen_vtable).c_str());
        }
    } else if (g_layout.mg7) {
        // Indiana Jones (MODLOG 2026-10-20, Game Pass 1.16.1.0): one idUsercmdGenLocal, static in .data
        // (exe+0x64a9a20 in that build), found by its vtable; its accumulated float angles (pitch, yaw; yaw unwrapped)
        // at +0x9a8 drive the view (a live +30 yaw / -15 pitch write turned it and held). +0x9b4/+0x9b8 are the
        // stick's per-frame rates.
        g_cmdgen_vtable = rtti_vtable(g_image, ".?AVidUsercmdGenLocal@@");
        const uintptr_t gen = single_static(g_cmdgen_vtable);
        float angles[2] = {};
        if (gen && mem::guarded_copy(angles, gen + 0x9a8, sizeof angles) && std::isfinite(angles[0]) &&
            std::isfinite(angles[1])) {
            g_input_angles = int64_t(gen - g_image.base) + 0x9a8;
            log("idtech: MachineGames id Tech 7: idUsercmdGenLocal at %s, input angles +0x9a8 (pitch %.2f, yaw %.2f)",
                mem::module_offset(gen).c_str(), angles[0], angles[1]);
        } else {
            log("idtech: MachineGames id Tech 7: no single idUsercmdGenLocal in .data (vtable %s): no scene",
                mem::module_offset(g_cmdgen_vtable).c_str());
        }
    } else {
        if (!g_layout.tech7) g_layout.player_list = field("idGameLocal", "playerList");
        g_layout.physics = field("idPlayer", physics_field);
        g_layout.view_angles = field(physics_class, "viewAngles");
        if (g_layout.tech7) g_layout.physics_delta = field(physics_class, "deltaViewAngles");
        g_layout.current = field(physics_class, "current");
        g_layout.delta_angles = field("playerPState_t", "deltaViewAngles");
        if (g_layout.tech7) g_layout.game_time = field(physics_class, "currentGameTime");
        // The zoom FOV (zoom_fov): idPlayer.zoomFov, an idInterpolate<float> with int game times in DOOM 2016 (28
        // bytes: from +0xc, to +0x10, current +0x18) and long long ones in DOOM Eternal (48 bytes: +0x14, +0x18, +0x28).
        if (g_layout.generation == 6 || g_layout.generation == 7) {
            uint32_t size = 0;
            const int64_t off = g_types.field("idPlayer", "zoomFov", &size);
            if (off >= 0 && (size == 28 || size == 48)) {
                g_layout.zoom_fov = off;
                g_layout.zoom_ends = size == 28 ? 0xc : 0x14;
                g_layout.zoom_current = size == 28 ? 0x18 : 0x28;
                log("idtech: type info: idPlayer.zoomFov at 0x%llx (%u bytes)", (unsigned long long)off, size);
            } else {
                log("idtech: type info: idPlayer.zoomFov %s: no zoom FOV", off < 0 ? "not found" : "of an unknown size");
            }
        }
    }
    for (Watch& w : g_watches) {
        if (g_layout.tech5 || g_layout.mg6 || g_layout.mg7) break;  // none of the gate fields are in their type info
        const int64_t off = g_types.field(w.cls, w.field);
        w.offset = off < 0 ? -1 : off + w.extra;
        if (off < 0) log("idtech: type info: %s.%s not found (gate candidate %s)", w.cls, w.field, w.label);
    }

    // id Tech 5: no playerList to tell its 4 idGameLocal instances apart, and the gate doesn't need it.
    g_game_vtable = g_layout.tech5 || g_layout.mg6 || g_layout.mg7 ? 0 : rtti_vtable(g_image, ".?AVidGameLocal@@");
    g_player_vtable = rtti_vtable(g_image, g_tech5_tew2 ? ".?AVidPlayer_Sebastian@@" : ".?AVidPlayer@@");
    g_physics_vtable = rtti_vtable(g_image, (std::string(".?AV") + physics_class + "@@").c_str());
    log("idtech: RTTI vtables: idGameLocal %s, idPlayer %s, %s %s (%llu ms)", mem::module_offset(g_game_vtable).c_str(),
        mem::module_offset(g_player_vtable).c_str(), physics_class, mem::module_offset(g_physics_vtable).c_str(),
        GetTickCount64() - start);
    // No player layout (an id Tech generation not mapped yet, e.g. id Tech 5): no scene, and no heap scans for it.
    if (!g_layout.complete()) {
        log("idtech: the player's view fields aren't all in the type info: no scene (the gyro has no view to turn)");
        return 0;
    }
    g_ready = true;
    // WriteWatch=player+<hex offset>: the local idPlayer (finding the source of a view without type info).
    writewatch::provide("player", [] { return g_current_player.load(); });
    // Then every 5 s: gameLocal until found, and a player whenever the game thread has none (loading, front end).
    // Every 5 s, every second while the player or gameLocal is missing, and at once when the game thread asks.
    for (bool logged = false;; WaitForSingleObject(g_wake, g_need_player || !g_game_confirmed ? 1000 : 5000)) {
        // gameLocal is recreated with the level: a confirmed one that no longer lists the current player is searched
        // for again.
        if (g_game_confirmed && g_current_player && !lists_player(g_game_local, g_current_player)) {
            log("idtech: gameLocal %s no longer lists the player: searching again", mem::module_offset(g_game_local).c_str());
            g_game_confirmed = false;
        }
        if (!g_game_confirmed && g_game_vtable) {
            find_game_local();
            if (!g_game_local && !logged) {
                logged = true;
                log("idtech: gameLocal not found yet (.data or heap; retrying every 5 s)");
            }
        }
        if (g_need_player) find_heap_player();
        if (g_layout.tech5 && g_need_input) find_tech5_input();
    }
}

bool is_player(uintptr_t p) {
    if (!mem::plausible(p)) return false;
    if (g_player_vtable && mem::rdp(p) == g_player_vtable) return true;
    return rtti_name(g_image, p).find("Player@@") != std::string::npos;
}

struct Angles {
    float pitch = 0, yaw = 0, roll = 0;
};

class IdTech final : public Engine {
public:
    const char* name() const override { return "idTech"; }

    bool detect(const std::wstring& exe_path) const override {
        const std::wstring dir = exe_path.substr(0, exe_path.find_last_of(L"\\/"));
        // DOOM 2016 and Eternal: base\gameresources.resources; The Dark Ages: base\common.resources; Indiana Jones and
        // the Great Circle (MachineGames' id Tech 7): base\gameresources_pc.resources.
        auto has = [&](const wchar_t* file) { return GetFileAttributesW((dir + file).c_str()) != INVALID_FILE_ATTRIBUTES; };
        // Wolfenstein: The Old Blood: MachineGames' id Tech 5, like The New Order. Its install also has RAGE's marker
// files, so it is told apart by its exe and takes The New Order's offsets.
        const std::wstring exe_file = exe_path.substr(exe_path.find_last_of(L"\\/") + 1);
        if (_wcsicmp(exe_file.c_str(), L"WolfOldBlood_x64.exe") == 0) {
            g_tech5_rage = false;
            g_tech5_files = true;
            g_tech5_wob = true;
            return true;
        }
        // id Tech 5 (RAGE): base\gameresources.resources as DOOM's, so it is told apart first by base\streamed.resources
        // and the virtualtextures folder.
        g_tech5_rage = g_tech5_files = has(L"\\base\\streamed.resources") && has(L"\\virtualtextures");
        if (g_tech5_files) return true;
        // The Evil Within (Tango's id Tech 5): base\*.tangoresource.
        g_tech5_tew = g_tech5_files = has(L"\\base\\common.tangoresource");
        if (g_tech5_files) return true;
        // The Evil Within 2: base\*.pkr.
        g_tech5_tew2 = g_tech5_tew = g_tech5_files = has(L"\\base\\common.pkr") && has(L"\\virtualtextures");
        if (g_tech5_files) return true;
        for (const wchar_t* marker :
             {L"\\base\\gameresources.resources", L"\\base\\common.resources", L"\\base\\gameresources_pc.resources"})
            if (has(marker)) return true;
        // id Tech 5 (Wolfenstein: The New Order): base\master.index over base\chunk<N>.resources.
        g_tech5_files = has(L"\\base\\master.index") && has(L"\\base\\chunk0.resources");
        return g_tech5_files;
    }

    void configure() override {}
    bool adopt_pump_thread() const override { return true; }

    // DOOM Eternal looks at the four XInput slots at start and, it seems, when its window is activated (seen in logs),
    // and not for a WM_DEVICECHANGE: a controller shown later was never read unless the player switched windows.
    bool reads_xinput_only() const override { return _wcsicmp(settings::exe_stem().c_str(), L"DOOMEternalx64vk") == 0; }

    // id's mod launcher next to the game (DOOM Eternal, The Dark Ages): it pumps messages from the start, so it would
    // run Gyro4All and keep the session from the game it starts.
    bool is_launcher(const std::wstring& exe_path) const override {
        const std::wstring file = exe_path.substr(exe_path.find_last_of(L"\\/") + 1);
        return _wcsicmp(file.c_str(), L"idTechLauncher.exe") == 0;
    }

    // RAGE and The Evil Within (render_view_zoom_fov) and DOOM 2016 and Eternal (zoom_fov) report their FOV: GyroLib's Adapt to Zoom is shown for
    // their view. DOOM's field is known only once the scan thread has read the type info: views_changed then.
    std::vector<ViewInfo> views() const override { return {{1, "default", 0, g_tech5_rage || g_tech5_tew || doom_zoom()}}; }
    bool views_changed() override {
        if (zoom_view_sent_ || !doom_zoom()) return false;
        zoom_view_sent_ = true;
        return true;
    }

    EngineFrame read_frame() override {
        if (!g_scan_started.exchange(true)) {
            if (HANDLE t = CreateThread(nullptr, 0, &scan_thread, nullptr, 0, nullptr)) CloseHandle(t);
        }
        if (g_ready) {
            find_player();
            g_current_player = player_;
            log_watches();
        }
        return gate();
    }

    // GyroLib's turn (degrees; pitch up, yaw right) added to the physics object's current.deltaViewAngles (pitch down,
    // yaw left): the delta every generation keeps (id Tech 7/8 also wrap its yaw by 360 degrees themselves; the physics
    // object's own deltaViewAngles stays 0, MODLOG 2026-10-19). id Tech 8 recomputes this delta every tick during some
    // animations (weapon reloads, spawning) to make the camera follow them: the gyro's writes are lost meanwhile (the
    // mouse, through the input command, still works there).
    bool apply(double pitch, double yaw) override {
        if (!player_) return false;
        const uintptr_t physics = g_layout.mg6 || g_layout.mg7 || g_tech5_wob ? player_ : physics_of(player_);
        if (!physics) return false;
        if (g_layout.tech5 && !g_tech5_wob && tech5_checked_ != player_) {
            const ULONGLONG now = GetTickCount64();
            if (now < tech5_next_check_) return false;
            tech5_next_check_ = now + 1000;
            if (!check_tech5()) return false;
            tech5_checked_ = player_;
        }
        if (g_layout.tech5 || g_layout.mg6 || g_layout.mg7) {
            // The input generator's angles (pitch down, yaw left), like a stick turn: no pitch limit here, the game
            // clamps the view itself (and a gun to its own limits).
            const uintptr_t at = input_at();
            float input[2];
            if (!at || !mem::guarded_copy(input, at, sizeof input) || !std::isfinite(input[0]) || !std::isfinite(input[1]))
                return false;
            input[0] -= float(pitch);
            input[1] -= float(yaw);
            if (!mem::guarded_store(at, input, sizeof input)) return false;
            if (!first_write_logged_) {
                first_write_logged_ = true;
                log("idtech: first gyro write to the input angles at %s", mem::module_offset(at).c_str());
            }
            return true;
        }
        const uintptr_t delta_at = physics + uintptr_t(g_layout.current) + uintptr_t(g_layout.delta_angles);
        Angles view, delta;
        if (!mem::rd(physics + uintptr_t(g_layout.view_angles), view) || !mem::rd(delta_at, delta)) return false;
        if (!std::isfinite(view.pitch) || !std::isfinite(delta.pitch) || !std::isfinite(delta.yaw)) return false;
        // Pitch: only as far as the limits allow from the current view.
        const float from = std::clamp(view.pitch, kMinPitch, kMaxPitch);
        delta.pitch += std::clamp(from - float(pitch), kMinPitch, kMaxPitch) - from;
        delta.yaw = std::remainder(delta.yaw - float(yaw), 360.0f);
        if (!mem::guarded_store(delta_at, &delta, sizeof(float) * 2)) return false;
        if (!first_write_logged_) {
            first_write_logged_ = true;
            log("idtech: first gyro write to deltaViewAngles at %s", mem::module_offset(delta_at).c_str());
        }
        return true;
    }

    // id Tech 6+ (deltaViewAngles path): the view stops short of kMin/kMaxPitch (DOOM 2016: pushing the gyro to the top or
    // bottom made the core's stick fallback take the stopped view for writes the game undid, MODLOG 2026-10-31). The
    // limit isn't read from the game: a view beyond 45 degrees that stays put for kStuckMs (several 60 Hz ticks: the view
    // only moves on the game's ticks) while every turn asks for more is taken as the limit there, and the turn stops at
    // it from then on (raised again if the view ever goes past it).
    void limit_turn(double& pitch, double& /*yaw*/) override {
        if (g_layout.tech5 || g_layout.mg6 || g_layout.mg7 || !player_) return;
        const uintptr_t physics = physics_of(player_);
        Angles view;
        if (!physics || !mem::rd(physics + uintptr_t(g_layout.view_angles), view) || !std::isfinite(view.pitch)) return;
        const double up = -double(view.pitch);  // gyro sense
        const ULONGLONG now = precise_ms();
        const bool recent = now - asked_at_ < 100;
        const bool still = std::abs(up - last_up_) < 0.05;
        const int pushing = !recent || !still ? 0 : asked_up_ > up + 0.25 && up > 45 ? 1 : asked_up_ < up - 0.25 && up < -45 ? -1 : 0;
        if (!pushing || pushing != stuck_dir_) {
            stuck_dir_ = pushing;
            stuck_since_ = now;
        } else if (now - stuck_since_ >= kStuckMs) {
            if (pushing > 0 && up < top_) {
                top_ = up;
                log("idtech: the view stops at %.1f degrees up: the gyro's pitch stops there", top_);
            } else if (pushing < 0 && up > bottom_) {
                bottom_ = up;
                log("idtech: the view stops at %.1f degrees down: the gyro's pitch stops there", -bottom_);
            }
        }
        if (up > top_) top_ = std::min(up, double(kMaxPitch));
        if (up < bottom_) bottom_ = std::max(up, double(kMinPitch));
        pitch = std::clamp(pitch, bottom_ - up, top_ - up);
        asked_up_ = up + pitch;
        asked_at_ = now;
        last_up_ = up;
    }

    // The input angles the gyro writes, in GyroLib's senses (pitch up, yaw right), for the core's stick fallback;
    // camera = the player. id Tech 5: a gun follows them at its own ratio, the view may stop at its pitch limits:
    // neither is a write the game undid. DOOM (2016), Eternal and The Dark Ages: never, so no stick fallback there.
    // Their writes last in gameplay; the game drops them only while it holds the view itself (weapon wheel, some
    // reloads, spawning), where the fallback's right stick steered the weapon wheel instead (bug report 2026-12-01).
    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        if (!g_layout.tech5 && !g_layout.mg6 && !g_layout.mg7) return false;
        Angles view;
        if (!player_ || !input_at() || !mem::guarded_copy(&view, input_at(), sizeof(float) * 2)) return false;
        if (g_layout.tech5 && !g_tech5_wob && precise_ms() - game_time_changed_ > kTickMs) return false;
        pitch = -view.pitch;
        yaw = -view.yaw;
        camera = player_;
        return true;
    }

    std::string status_scene() const override {
        return std::format("view={} gameLocal={} player={}", player_ ? "default" : "none",
                           g_game_local ? mem::module_offset(g_game_local) : "-",
                           player_ ? mem::module_offset(player_) : "-");
    }

private:
    // The local player: the first idPlayer reachable from gameLocal.playerList. The list's layout isn't in the type
    // info (a template), so each of its 4 qwords is tried as the player itself and as an array of player pointers.
    void find_player() {
        if (g_layout.mg7 || g_tech5_wob) {
            // No player objects: the input generator stands in (static, so it stays; checked by its vtable).
            const uintptr_t gen = input_at() - (g_tech5_wob ? 0x10 : 0x9a8);
            const uintptr_t now = mem::rdp(gen) == g_cmdgen_vtable ? gen : 0;
            if (now != player_) {
                player_ = now;
                g_need_player = false;
                log("idtech: input generator %s %s", mem::module_offset(gen).c_str(), now ? "found" : "gone");
            }
            return;
        }
        if (player_ && is_player(player_)) return;
        if (player_) {
            log("idtech: player %s gone", mem::module_offset(player_).c_str());
            player_ = 0;
        }
        if (!g_need_player.exchange(true)) SetEvent(g_wake);
        const ULONGLONG now = GetTickCount64();
        if (!g_layout.complete()) return;
        if (const uintptr_t heap = g_heap_player.exchange(0); heap && is_player(heap)) {
            player_ = heap;
            log("idtech: player %s (%s, heap scan)", mem::module_offset(player_).c_str(),
                rtti_name(g_image, player_).c_str());
            g_need_player = false;
            return;
        }
        if (now < next_player_try_) return;
        next_player_try_ = now + 1000;
        if (!g_game_local) return;
        const uintptr_t list = g_game_local + uintptr_t(g_layout.player_list);
        uint64_t q[4] = {};
        if (!mem::guarded_copy(q, list, sizeof q)) return;
        for (int i = 0; i < 4 && !player_; ++i) {
            if (is_player(q[i])) {
                player_ = q[i];
                how_ = std::format("playerList qword {}", i);
            } else if (mem::plausible(q[i])) {
                for (int k = 0; k < 4 && !player_; ++k)
                    if (const uintptr_t p = mem::rdp(q[i] + 8 * k); is_player(p)) {
                        player_ = p;
                        how_ = std::format("playerList qword {} [{}]", i, k);
                    }
            }
        }
        if (player_) {
            g_need_player = false;
            log("idtech: player %s (%s, %s), playerList %016llx %016llx %016llx %016llx", mem::module_offset(player_).c_str(),
                rtti_name(g_image, player_).c_str(), how_.c_str(), q[0], q[1], q[2], q[3]);
        } else if (!list_logged_) {
            list_logged_ = true;
            log("idtech: no player in playerList yet: %016llx %016llx %016llx %016llx", q[0], q[1], q[2], q[3]);
        }
    }

    // A value that changes every game tick while the game runs: id Tech 7/8 the physics game time, id Tech 5 a hash of
    // the player's input command (it carries the tick's time and frame number). False = unreadable.
    bool game_tick(int64_t& t) const {
        const uintptr_t physics = physics_of(player_);
        if (!physics) return false;
        if (g_layout.tech5) {
            uint8_t cmd[0x4c];
            const size_t n = std::min(g_layout.cmd_bytes, sizeof cmd);
            if (!mem::guarded_copy(cmd, physics + uintptr_t(g_layout.cmd), n)) return false;
            uint64_t h = 1469598103934665603ull;  // FNV-1a
            for (size_t i = 0; i < n; ++i) h = (h ^ cmd[i]) * 1099511628211ull;
            t = int64_t(h);
            return true;
        }
        return g_layout.game_time >= 0 && mem::rd(physics + uintptr_t(g_layout.game_time), t);
    }

    // id Tech 5's fixed offsets, checked on each new player: the command's yaw is the input angles' yaw as a short (the
    // input generator's), and view yaw = SHORT2ANGLE(the command's yaw) + deltaViewAngles yaw. A mismatch (another
    // build) leaves the gyro off; when only the input angles' address is wrong (it is the Game Pass build's), the scan
    // thread searches .data for them (find_tech5_input) and the next check tries its result.
    bool check_tech5() const {
        const uintptr_t physics = physics_of(player_);
        const uintptr_t state = physics + uintptr_t(g_layout.current);
        Angles view, delta{};
        int16_t angles[3] = {};
        if (!physics || !mem::rd(physics + uintptr_t(g_layout.view_angles), view) ||
            (g_layout.delta_angles >= 0 && !mem::rd(state + uintptr_t(g_layout.delta_angles), delta)) ||
            !mem::guarded_copy(angles, state + uintptr_t(g_layout.cmd_angles), sizeof angles))
            return false;
        constexpr float kShort = 360.0f / 65536.0f;
        const float command = angles[1] * kShort;
        const bool view_ok = std::isfinite(view.yaw) && std::fabs(std::remainder(command + delta.yaw - view.yaw, 360.0f)) < 0.05f;
        // A tick may pass between the reads (the stick or mouse turning): a few degrees of slack. A yaw of 0 on both
        // sides proves nothing (any zeroed memory): checked again once the player has turned. Unless the address comes from
        // the input generator's own vtable: a loaded game starts with both at 0, and nothing has to be searched then.
        float input[2] = {};
        const uintptr_t at = input_at();
        const bool known = at && g_cmdgen_vtable && mem::rdp(at - 0x10) == g_cmdgen_vtable;
        const bool input_ok = at && mem::guarded_copy(input, at, sizeof input) && std::isfinite(input[1]) &&
                              std::fabs(std::remainder(input[1] - command, 360.0f)) < 3.0f &&
                              (known || std::fabs(command) >= 1.0f || input[1] != 0.0f);
        if (input_ok) g_need_input = false;
        else if (view_ok && !known && !g_need_input.exchange(true)) SetEvent(g_wake);
        const bool ok = view_ok && input_ok;
        const int state_now = ok ? 1 : view_ok ? 2 : 0;
        if (state_now == last_check_) return ok;  // logged on each change only (retried every second while it fails)
        last_check_ = state_now;
        log("idtech: id Tech 5 check, view yaw %.3f = command %.3f + delta %.3f, input angles yaw %.3f at %s: %s",
            view.yaw, command, delta.yaw, input[1], at ? mem::module_offset(at).c_str() : "-",
            ok        ? "ok"
            : view_ok && known ? "the command doesn't follow the input angles yet"
            : view_ok ? "input angles not there (another build or store?): searching .data for them"
                      : "MISMATCH (another build? the gyro stays off)");
        return ok;
    }

    // A watched field's value by label; false = unknown (no object yet, field not in the type info, unreadable).
    bool watch(const char* label, uint64_t& v) const {
        for (const Watch& w : g_watches) {
            if (std::strcmp(w.label, label)) continue;
            const uintptr_t base = w.base == Base::Player      ? player_
                                   : w.base == Base::GameLocal ? g_game_local.load()
                                                               : g_game_local2.load();
            v = 0;
            return base && w.offset >= 0 && mem::guarded_copy(&v, base + uintptr_t(w.offset), w.bytes);
        }
        return false;
    }

    // The gyro's gate, from what the game itself does (MODLOG 2026-10-19, matched to pause, map, glory kills in game).
    // gameLocal's flags are only read from the gameLocal that lists this player (it is recreated with each level or
    // checkpoint load; the old one reads 0s, and gamePausedTime 0 looked like a pause), checked every frame:
    // - no gameplay view: no such gameLocal yet, or the game's time not advancing (gameFrameParms_t.advanceTime 0:
    //   loading; the game undid the gyro's writes then), the player's input inhibited by the game
    //   (idUCmdTracker::inhibitFlags_t nonzero: glory kills, the map, scripted moments), or the death camera;
    // - paused: the engine's menu flag (gameFrameParms_t.isMenuActive: pause menu and its dialogs) or the game's pause
    //   time set (gamePausedTime is -1 while running: pause menu, map/codex);
    // - cursor: the player's GUI consumes the input (shouldConsumeNonGuiInput).
    EngineFrame gate() {
        EngineFrame f;
        f.in_game = player_ != 0;
        if (!player_) return f;
        const bool game = g_game_confirmed && lists_player(g_game_local, player_);
        if (!game && g_game_confirmed) {
            g_game_confirmed = false;  // a stale gameLocal: the scan thread looks for the new one right away
            SetEvent(g_wake);
        }
        uint64_t v = 0;
        const char* why = nullptr;
        if ((g_layout.tech7 || g_layout.tech5) && !g_tech5_wob) {
            // id Tech 7 (DOOM Eternal) has no idGameLocal: the player's own physics game time says whether the game
            // runs (id Tech 5: its input command, a new one every tick). Frozen for over kFrozenMs (it advances every
            // game tick, 60 Hz): paused (pause menu, map) or loading.
            // And a new player's first 2 s of advancing game time: the game sets its view up to ~1.2 s after its time
            // starts (it undid the gyro's writes then and started the stick fallback, MODLOG 2026-10-19).
            const ULONGLONG now = precise_ms();
            if (player_ != gated_player_) {
                gated_player_ = player_;
                game_time_changed_ = now;
                player_since_ = 0;  // set when its game time first advances
                last_game_time_ = 0;
            }
            int64_t t = 0;
            if (game_tick(t) && t != last_game_time_) {
                if (last_game_time_ && !player_since_) player_since_ = now;
                last_game_time_ = t;
                game_time_changed_ = now;
            }
            const bool frozen = now - game_time_changed_ > kFrozenMs;
            if (frozen != frozen_logged_) {
                frozen_logged_ = frozen;
                log("idtech: game time %s", frozen ? "frozen (paused or loading)" : "advancing");
            }
            if (frozen) f.paused = true;
            // The Evil Within: the gyro adds to the input angles, which a spawn doesn't rewrite: a short wait is enough.
            if (!player_since_ || now - player_since_ < (g_tech5_tew ? 300u : 2000u)) why = "player just spawned";
            // RAGE's vehicles: the player's command angles freeze while the vehicle camera keeps resetting the input
            // angles (MODLOG 2026-11-11). On foot the command follows the input angles within a tick.
            if (!why && !frozen && g_tech5_rage && !rage_follows(now)) why = "vehicle (the player's command doesn't follow the input angles)";
            // The Evil Within 2: an enemy's grab, escaped with the stick (MODLOG 2026-12-17): idPlayer_Sebastian
            // normalState (+0xd3b8) is 19 for its whole length (3.5 to 3.8 s) and nowhere else in play.
            int32_t state = 0;
            if (!why && g_tech5_tew2 && mem::rdp(player_) == g_player_vtable && mem::rd(player_ + 0xd3b8, state) && state == 19)
                why = "grabbed by an enemy (escape with the stick)";
            // The first game: idAnimatedEntity.synchroTargets (+0x478, idList: count at +0x480) holds the enemy while
            // its grab animates the player with it, and is empty in play.
            if (!why && g_tech5_tew && !g_tech5_tew2 && mem::rdp(player_) == g_player_vtable && mem::rd(player_ + 0x480, state) &&
                state > 0)
                why = "grabbed by an enemy (escape with the stick)";
        } else if (g_layout.mg6 || g_layout.mg7 || g_tech5_wob) {
            // No pause or menu signal mapped yet: the game pauses itself when it loses focus (the core's focus gate
            // covers that); its pause menu and cutscenes are still to find.
        } else if (!game) {
            why = "waiting for the game's state";
        } else {
            if (watch("menu", v) && v) f.paused = true;
            if (watch("pausedTime", v) && uint32_t(v) != 0xFFFFFFFFu) f.paused = true;
            if (watch("advance", v) && !v) why = "game time not advancing (loading)";
        }
        if (watch("consumeGui", v) && v) f.cursor = true;
        if (!why && watch("inhibit", v) && v) why = "player input inhibited";
        if (!why && watch("deathCam", v) && v) why = "death camera";
        f.view_id = why ? 0 : 1;
        f.target = why ? why : g_layout.mg7 ? "idUsercmdGenLocal" : "idPlayer";
        if (g_tech5_rage && !why && !f.paused) f.zoom_fov = render_view_zoom_fov("RAGE", rage_render_fov());
        if (g_tech5_tew && !why && !f.paused) f.zoom_fov = render_view_zoom_fov(g_tech5_tew2 ? "The Evil Within 2" : "The Evil Within", tew_render_fov(), tew2_unzoomed_fov());
        if (doom_zoom() && !why && !f.paused) f.zoom_fov = doom_zoom_fov();
        return f;
    }

    static bool doom_zoom() { return g_ready && g_layout.zoom_fov >= 0; }

    // DOOM 2016's and Eternal's zoom: idPlayer.zoomFov, an idInterpolate<float> between the unzoomed FOV and the
    // weapon's zoomed one (95 -> 47.5 through a scope; offsets in Layout::zoom_ends / zoom_current, MODLOG 2026-12-03).
    // Horizontal degrees (the game's FOV setting), converted with the window's aspect. Unzoomed reference:
    // ZoomReferenceFOV= (horizontal), else the wider end of the interpolation (zooming in or out).
    std::optional<ZoomFov> doom_zoom_fov() {
        float ends[2], current = 0;
        const uintptr_t at = player_ + uintptr_t(g_layout.zoom_fov);
        if (!mem::guarded_copy(ends, at + g_layout.zoom_ends, sizeof ends) || !mem::rd(at + g_layout.zoom_current, current) ||
            !fov::is_valid(current))
            return std::nullopt;
        if (zoom_reference_ < 0) zoom_reference_ = fov::reference_setting();
        const double wider = std::max(ends[0], ends[1]);
        const double reference = zoom_reference_ > 0 ? zoom_reference_ : fov::is_valid(wider) ? std::max(wider, double(current)) : current;
        const double aspect = fov::game_window_aspect();
        ZoomFov z;
        z.current_vertical = fov::vertical_from_horizontal(current, aspect);
        z.reference_vertical = fov::vertical_from_horizontal(reference, aspect);
        if (!fov::is_valid(z.current_vertical) || !fov::is_valid(z.reference_vertical)) return std::nullopt;
        if (std::fabs(current - logged_fov_) > 1 && fov_logs_ < 50) {
            ++fov_logs_;
            logged_fov_ = current;
            log("idtech: zoom FOV %.1f degrees horizontal (unzoomed %.1f; vertical %.1f of %.1f)", current, reference,
                z.current_vertical, z.reference_vertical);
        }
        return z;
    }

    // RAGE's fov_x, fov_y: in the player's render view at +0x18 (pointer at exe+0x29b59e0 in the one PC build, Steam and
    // other stores alike, MODLOG 2026-12-02). 85.4/50.5 degrees -> 27.4/14.2 through the scope.
    static uintptr_t rage_render_fov() {
        const uintptr_t view = mem::rdp(g_image.base + 0x29b59e0);
        return view ? view + 0x18 : 0;
    }

    // The Evil Within's: in the render view inside the player's idPresentablePlayer (MODLOG 2026-12-17). 65/39.4 degrees
    // -> 48/28.1 aiming, 20/11.3 and 7/3.9 through the rifle's scope. The sequel's: 80/50.5 -> 50/29.4 aiming.
    uintptr_t tew_render_fov() const {
        const uintptr_t presentable = physics_of(player_);
        return presentable ? presentable + (g_tech5_tew2 ? 0x250 : 0x274) : 0;
    }

    // The Evil Within 2's FOV without the weapon's zoom (horizontal, 0 = unknown). It changes with the player's state (65
    // to 100 degrees), so the widest FOV seen isn't the reference there. Sebastian: the render FOV, held from the aim's
    // start (isAim) until it stops rising back. idPresentablePlayer.lastFov isn't used for him: it follows the zoom in
    // some places and stays at an old value (55 or 47 against 65) after loading a save. The other player classes have no
    // isAim: lastFov, held the same way.
    float tew2_unzoomed_fov() {
        float fov = 0;
        const uintptr_t presentable = g_tech5_tew2 ? physics_of(player_) : 0;
        // idPlayer_Sebastian: playerInputParameters_t (+0xd324) isAim.
        const bool sebastian = presentable && mem::rdp(player_) == g_player_vtable;
        if (!presentable || !mem::rd(presentable + (sebastian ? 0x250 : 0x4dfc), fov) || !fov::is_valid(fov)) return 0;
        uint8_t aim = 0;
        const bool aiming = sebastian && mem::rd(player_ + 0xd3a4, aim) && aim == 1;
        const ULONGLONG now = GetTickCount64();
        if (aim_player_ != player_) {
            aim_player_ = player_;
            aim_held_ = false;
        }
        if (aiming || fov > aim_last_fov_) aim_rising_ms_ = now;
        aim_last_fov_ = fov;
        if (aiming) aim_held_ = true;
        else if (fov >= unzoomed_fov_ || now - aim_rising_ms_ > 150) aim_held_ = false;
        if (!aim_held_ || !fov::is_valid(unzoomed_fov_) || fov > unzoomed_fov_) unzoomed_fov_ = fov;
        return unzoomed_fov_;
    }

    // The zoom of a game whose render view (fov_x, fov_y at `at`) follows it with its ramp. Unzoomed reference:
    // ZoomReferenceFOV= (horizontal), else the game's own unzoomed FOV (horizontal, 0 = unknown), else the widest fov_y
    // seen with this player. Both values checked against each
    // other (the same aspect zoomed or not), so another build's memory there is ignored.
    std::optional<ZoomFov> render_view_zoom_fov(const char* game, uintptr_t at, float unzoomed = 0) {
        float xy[2];
        if (!at || !mem::guarded_copy(xy, at, sizeof xy) || !fov::is_valid(xy[0]) || !fov::is_valid(xy[1]) ||
            xy[1] >= xy[0])
            return std::nullopt;
        const double aspect = std::tan(xy[0] * std::numbers::pi / 360) / std::tan(xy[1] * std::numbers::pi / 360);
        if (!(aspect > 1.0 && aspect < 4.0)) return std::nullopt;
        if (zoom_reference_ < 0) zoom_reference_ = fov::reference_setting();
        if (widest_player_ != player_) {
            widest_player_ = player_;
            widest_fov_ = 0;
        }
        if (xy[1] > widest_fov_) {
            const bool first = widest_fov_ == 0;
            widest_fov_ = xy[1];
            if (first) log("idtech: %s: first FOV seen %.1f degrees vertical (%.1f horizontal)", game, xy[1], xy[0]);
        }
        ZoomFov z;
        z.current_vertical = xy[1];
        z.reference_vertical = zoom_reference_ > 0 ? fov::vertical_from_horizontal(zoom_reference_, aspect)
                               : unzoomed > 0      ? fov::vertical_from_horizontal(unzoomed, aspect)
                                                   : widest_fov_;
        if (!fov::is_valid(z.reference_vertical)) return std::nullopt;
        if (std::fabs(xy[1] - logged_fov_) > 1 && fov_logs_ < 50) {
            ++fov_logs_;
            logged_fov_ = xy[1];
            log("idtech: %s: FOV %.1f degrees vertical (unzoomed %.1f)", game, z.current_vertical, z.reference_vertical);
        }
        return z;
    }

    // RAGE: false once the player's command angles (SHORT2ANGLE) have stayed more than 5 degrees from the input angles
    // for 250 ms (several ticks: a fast turn is copied on the next one); true again as soon as they meet.
    bool rage_follows(ULONGLONG now) {
        const uintptr_t physics = physics_of(player_);
        int16_t cmd[2] = {};
        float input[2] = {};
        const uintptr_t at = input_at();
        if (!physics || !at || !mem::guarded_copy(cmd, physics + uintptr_t(g_layout.current + g_layout.cmd_angles), sizeof cmd) ||
            !mem::guarded_copy(input, at, sizeof input) || !std::isfinite(input[0]) || !std::isfinite(input[1]))
            return true;
        constexpr float kShort = 360.0f / 65536.0f;
        const float off = std::max(std::fabs(std::remainder(input[0] - cmd[0] * kShort, 360.0f)),
                                   std::fabs(std::remainder(input[1] - cmd[1] * kShort, 360.0f)));
        if (off < 5.0f) apart_since_ = 0;
        else if (!apart_since_) apart_since_ = now;
        const bool follows = !apart_since_ || now - apart_since_ < 250;
        if (follows != rage_follows_logged_) {
            rage_follows_logged_ = follows;
            log("idtech: RAGE: the player's command %s the input angles (%.1f degrees apart): %s", follows ? "follows" : "no longer follows",
                off, follows ? "on foot" : "vehicle or scripted view, gyro off");
        }
        return follows;
    }

    // The gate candidates (g_watches) and the Windows cursor, one line whenever any of them changes ("-" = unreadable).
    void log_watches() {
        std::string line;
        for (const Watch& w : g_watches) {
            const uintptr_t base = w.base == Base::Player      ? player_
                                   : w.base == Base::GameLocal ? g_game_local.load()
                                                               : g_game_local2.load();
            uint64_t v = 0;
            const bool ok = base && w.offset >= 0 && mem::guarded_copy(&v, base + uintptr_t(w.offset), w.bytes);
            line += std::format(" {}={}", w.label, ok ? std::format("{:x}", v) : "-");
        }
        CURSORINFO ci{sizeof ci};
        line += std::format(" cursor={}", GetCursorInfo(&ci) ? int(ci.flags & CURSOR_SHOWING) : -1);
        if (line == last_watch_line_) return;
        last_watch_line_ = line;
        // At most 20 lines a second (some candidates may flicker).
        const ULONGLONG now = GetTickCount64();
        if (now - watch_window_ >= 1000) {
            watch_window_ = now;
            watch_lines_ = 0;
        }
        if (++watch_lines_ <= 20) log("idtech: gate%s", line.c_str());
    }

    bool first_write_logged_ = false;
    // limit_turn: the view's pitch limits as seen (gyro sense, degrees) and the pitch the last turn asked for.
    double top_ = kMaxPitch, bottom_ = kMinPitch, asked_up_ = 0, last_up_ = 0;
    ULONGLONG asked_at_ = 0, stuck_since_ = 0;
    int stuck_dir_ = 0;
    uintptr_t player_ = 0;
    bool zoom_view_sent_ = false;     // DOOM: views_changed reported its zoom-capable view
    double zoom_reference_ = -1;      // ZoomReferenceFOV= (horizontal degrees), read on first use; 0 = unset
    uintptr_t aim_player_ = 0;        // tew2_unzoomed_fov's state: the player it is for, the reference, held by an aim
    float unzoomed_fov_ = 0, aim_last_fov_ = 0;
    bool aim_held_ = false;
    ULONGLONG aim_rising_ms_ = 0;
    uintptr_t widest_player_ = 0;     // the player widest_fov_ was seen with
    float widest_fov_ = 0, logged_fov_ = 0;
    int fov_logs_ = 0;
    ULONGLONG apart_since_ = 0;       // RAGE: when the command's angles last left the input angles (0 = together)
    bool rage_follows_logged_ = true;
    uintptr_t tech5_checked_ = 0;  // id Tech 5: the player whose offsets passed check_tech5
    ULONGLONG tech5_next_check_ = 0;
    mutable int last_check_ = -1;
    std::string how_;
    bool list_logged_ = false;
    ULONGLONG next_player_try_ = 0;
    std::string last_watch_line_;
    ULONGLONG watch_window_ = 0;
    int watch_lines_ = 0;
    uintptr_t gated_player_ = 0;
    ULONGLONG player_since_ = 0;
    int64_t last_game_time_ = 0;
    ULONGLONG game_time_changed_ = 0;
    bool frozen_logged_ = false;
};

IdTech g_engine;

}  // namespace

Engine& engine() { return g_engine; }

}  // namespace gyro4all::idtech
