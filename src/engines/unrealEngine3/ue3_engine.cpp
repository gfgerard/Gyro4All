// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Unreal Engine 3: Mass Effect Legendary Edition (BioWare's UE3 fork, 2021) first. A UE3 install: <root>\Binaries\Win64\<exe>
// and the cooked packages in <root>\<Game>\CookedPC* (CookedPC, CookedPCConsole, CookedPCConsole_<lang>), e.g. Mass Effect
// LE's Game\ME1\BioGame\CookedPCConsole. UE4/UE5 builds have Content\Paks instead. The Mass Effect LE exes are EA .ooa
// stubs: the core sees the section and hooks inline.
//
// The view (MODLOG 2026-10-22, Mass Effect LE 1): the local player's controller's Actor.Rotation, an int32 rotator (65536
// units per turn; pitch positive up, stored 0..65535; yaw unwrapped), the UE3 counterpart of UE4's ControlRotation: the
// camera follows it (Dishonored too, MODLOG 2026-10-26). Everything is found at run time, nothing per build:
// - GObjects: a TArray<UObject*> in the exe's writable sections whose first objects hold their own index (UObject.Index).
// - UObject's Class: the field where the class Class points to itself, Name and Outer before it (Mass Effect LE +0x50,
//   +0x48, +0x40; Dishonored packs UObject to 4 bytes: +0x4C, +0x44, +0x3C).
// - Names, whichever reads "Class" for the class Class and identifiers for other objects:
//   - BioWare's SFXName (Mass Effect LE): an FName is a 29-bit byte offset into a name chunk plus a 3-bit chunk index;
//     the chunk bases are an array in the exe's writable sections. A name entry: u32 flags, an 8-byte hash link
//     (packed), then the text (+12).
//   - UE3's GNames (Dishonored): a TArray<FNameEntry*> indexed by the FName's index, the text at +0x14 in Dishonored.
// - UProperty's offset field: the one holding FMatrix's plane offsets (0, 0x10, 0x20, 0x30) on Core.Object.Matrix.*Plane.
// - Then by name: Engine.Engine.GamePlayers, Engine.Player.Actor, Engine.Actor.Rotation, Engine.Controller.Pawn,
//   Engine.Actor.WorldInfo, and the GameEngine object (or a subclass's: SFXEngine in Mass Effect LE 2). UStruct's
//   SuperField: the field through which the class PlayerController reaches Controller. Optional: WorldInfo.Pauser
//   (Mass Effect; Dishonored has none) and the bools WorldInfo.Paused / bPlayersOnly / bIsMenuLevel, with UBoolProperty's
//   bitmask field: the one where WorldInfo's bools sharing an offset hold distinct single bits.
// Each frame: GameEngine.GamePlayers[0].Actor (the controller); a gameplay view while it has a pawn and the world is a
// game level (WorldInfo.bIsMenuLevel off; Dishonored keeps it on in play, so its profile has [Unreal3] MenuLevel=0),
// paused while Pauser is set or WorldInfo.Paused (Dishonored's pause menu) or bPlayersOnly (BioWare's menus) is on. If
// any of this isn't found, the gyro goes to the game as right-stick input (the core's blind stick fallback).
// The game clamps Rotation's pitch itself: limit_turn learns where it stops, so pushing the gyro against the limit isn't
// taken for writes the game undid (the stick fallback started that way in Mass Effect LE 3, MODLOG 2026-10-30).
// Zoom compensation (GyroLib's gyro.zoom_compensation): the displayed horizontal FOV is Camera.CameraCache's
// TPOV.FOV (the final POV, MODLOG 2026-10-22), the unzoomed reference is [Unreal3] ZoomReferenceFOV= or the generic
// [Gyro4All] ZoomReferenceFOV=, else PlayerController.DefaultFOV; both convert to vertical with the game window's
// client aspect. UE3 FOV is horizontal.
#include "unreal3.hpp"
#include "ue3_xinput.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "pitch_stop.hpp"
#include "settings.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string>
#include <vector>

namespace gyro4all::unreal3 {
namespace {

// Pointer size: 8 in x64 games, 4 in 32-bit ones (the x86 build: BioShock Infinite). TArray: Data, then Num and Max.
constexpr uintptr_t P = sizeof(void*);
// UObject's Index (x64: +0x08 in Mass Effect LE and Dishonored; x86: found by find_objects); the others are found
// (find_class_field, find_super_field).
uintptr_t g_index = 0;
uintptr_t g_outer = 0, g_name = 0, g_class = 0;
uintptr_t g_super_field = 0;  // UStruct.SuperField
constexpr double kUnitsPerDegree = 65536.0 / 360.0;
constexpr ULONGLONG kRetryMs = 2000, kGiveUpMs = 60000;

std::wstring g_cooked;  // detect(): the cooked package folder found, relative to the game's root (for the log)

// <root>\<sub>\CookedPC* with <root> two levels above the exe's folder (Binaries\Win64). Returns "<sub>\<CookedPC...>".
std::wstring find_cooked(const std::wstring& exe_path) {
    const std::wstring dir = exe_path.substr(0, exe_path.find_last_of(L"\\/"));
    const std::wstring root = dir + L"\\..\\..";
    WIN32_FIND_DATAW sub{};
    HANDLE subs = FindFirstFileW((root + L"\\*").c_str(), &sub);
    if (subs == INVALID_HANDLE_VALUE) return {};
    std::wstring found;
    do {
        if (!(sub.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || sub.cFileName[0] == L'.') continue;
        WIN32_FIND_DATAW cooked{};
        HANDLE c = FindFirstFileW((root + L"\\" + sub.cFileName + L"\\CookedPC*").c_str(), &cooked);
        if (c == INVALID_HANDLE_VALUE) continue;
        do {
            if (cooked.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) found = std::wstring(sub.cFileName) + L"\\" + cooked.cFileName;
        } while (found.empty() && FindNextFileW(c, &cooked));
        FindClose(c);
    } while (found.empty() && FindNextFileW(subs, &sub));
    FindClose(subs);
    return found;
}

// ------------------------------------------------------------------ reflection

uintptr_t g_objects = 0;  // address of GObjects (TArray<UObject*>)
uintptr_t g_names = 0;    // address of the name chunk array (BioWare) or of GNames (TArray<FNameEntry*>)
// Name tables that fit but read Core.Object.Matrix's planes wrong (find_members): decoys, skipped by find_names.
std::vector<uintptr_t> g_rejected_names;
enum class Names { Chunks, Array } g_names_kind = Names::Chunks;
uintptr_t g_name_text = 12;   // the text's offset in a name entry
uintptr_t g_prop_offset = 0;  // UProperty field holding the property's offset in its struct

struct Offsets {
    uint32_t game_players = 0, player_actor = 0, rotation = 0, local_rotation = 0, pawn = 0, world_info = 0, pauser = 0;
    // Zoom compensation, all optional: PlayerController.PlayerCamera -> the Camera object; Camera.CameraCache (a TPOV
    // struct) + TPOV.FOV inside it = the displayed FOV; PlayerController.DefaultFOV = the unzoomed reference.
    uint32_t player_camera = 0, camera_cache = 0, tpov_fov = 0, default_fov = 0;
    // When CameraCache's FOV isn't set (BioShock Infinite: always 0): Camera.FrameDelayedFOV, the displayed FOV (75, 82.5
    // sprinting, 55 aiming), against Camera.DefaultFOV (75; PlayerController.DefaultFOV reads 50 there).
    uint32_t camera_frame_fov = 0, camera_default_fov = 0;
    // No Camera object (Borderlands 2: PlayerController.PlayerCamera stays null): the controller's
    // WillowPlayerController.CachedFOVAngle (58.7 unzoomed, ~37 aiming; FOVAngle doesn't move there), against
    // PlayerController.DefaultFOV.
    uint32_t controller_fov = 0;
    // PlayerController.myHUD, for Gearbox's menu bool (g_hud_movie).
    uint32_t my_hud = 0;
} g_off;
// UBoolProperty's bitmask field (Mass Effect LE +0xD0, Dishonored +0xA4); a WorldInfo bool: offset and mask (0 = not
// found).
uintptr_t g_bool_mask = 0;
struct Bool {
    uint32_t offset = 0, mask = 0;
};
// bPlayersOnly: the pause menu and other full-screen menus freeze the world this way (Pauser stays empty, game time
// runs on). bIsMenuLevel: the main menu's world (entrymenu), whose controller has a pawn too. Paused: Dishonored's
// pause menu (no Pauser there).
Bool g_players_only, g_menu_level, g_paused;
// Borderlands GotY Enhanced: WillowHUD.bAnotherMovieOpen is on while a full-screen GFx menu is open (missions, the
// registration station), which neither pauses nor freezes the world.
Bool g_hud_movie;
uintptr_t g_engine = 0;  // the GameEngine object

uintptr_t object_at(int32_t i) {
    const uintptr_t data = mem::rdp(g_objects);
    return data ? mem::rdp(data + uintptr_t(i) * P) : 0;
}

int32_t object_count() {
    int32_t n = 0;
    return mem::rd(g_objects + P, n) ? n : 0;
}

// A name entry's text through the table at names, read as kind ("" if unreadable).
std::string name_text(uintptr_t names, Names kind, uintptr_t text_at, uint32_t value) {
    uintptr_t entry = 0;
    if (kind == Names::Chunks) {
        const uintptr_t chunk = mem::rdp(names + ((value >> 29) & 7) * P, 1);
        entry = chunk ? chunk + (value & 0x1FFFFFFF) : 0;
    } else {
        const uintptr_t data = mem::rdp(names);
        int32_t num = 0;
        // Entries at any byte (Dishonored packs them back to back).
        entry = data && mem::rd(names + P, num) && value < uint32_t(num) ? mem::rdp(data + uintptr_t(value) * P, 1) : 0;
    }
    char text[64] = {};
    if (!entry || !mem::guarded_copy(text, entry + text_at, sizeof text - 1)) return {};
    return std::string(text, strnlen(text, sizeof text - 1));
}

// The text of an FName value ("" if unreadable).
std::string fname(uint32_t value) { return name_text(g_names, g_names_kind, g_name_text, value); }

std::string name_of(uintptr_t object) {
    uint32_t value = 0;
    return object && mem::rd(object + g_name, value) ? fname(value) : std::string{};
}

uintptr_t class_of(uintptr_t object) { return mem::rdp(object + g_class); }
uintptr_t outer_of(uintptr_t object) { return mem::rdp(object + g_outer); }

// Whether an object's class is base_name or derives from it (Mass Effect LE 2's engine is an SFXEngine).
bool is_a(uintptr_t object, const char* base_name) {
    uintptr_t c = class_of(object);
    for (int depth = 0; c && depth < 32; ++depth, c = g_super_field ? mem::rdp(c + g_super_field) : 0)
        if (name_of(c) == base_name) return true;
    return false;
}

// GObjects by shape: plausible counts, and the first objects hold their own index, at the first field that does (x64
// +0x08 in Mass Effect LE and Dishonored; Gearbox's builds keep stock UE3's fields before it: +0x20 in 32-bit Borderlands
// 2, so later in their 64-bit builds).
bool find_objects() {
    constexpr uintptr_t first_index = P == 8 ? 0x08 : 0x04, last_index = P == 8 ? 0x80 : 0x40;
    for (const mem::Range& r : mem::writable_sections()) {
        for (uintptr_t a = (r.begin + P - 1) & ~(P - 1); a + P + 8 <= r.end; a += P) {
            const uintptr_t data = mem::rdp(a);
            int32_t num = 0, max = 0;
            if (!data || !mem::rd(a + P, num) || !mem::rd(a + P + 4, max) || num < 20000 || num > 5000000 || max < num ||
                max > num * 4)
                continue;
            for (uintptr_t f = first_index; f <= last_index; f += 4) {
                int good = 0;
                for (int32_t i = 1; i <= 16; ++i) {
                    int32_t index = -1;
                    const uintptr_t o = mem::rdp(data + uintptr_t(i) * P);
                    if (o && mem::rd(o + f, index) && index == i) ++good;
                }
                if (good >= 14) {
                    g_objects = a, g_index = f;
                    log("ue3: GObjects at %s, UObject Index +0x%llx", mem::module_offset(a).c_str(), (unsigned long long)f);
                    return true;
                }
            }
        }
    }
    return false;
}

// UObject's Class field (4-byte steps: Dishonored packs UObject): the class Class points to itself there, and the
// first objects' classes are objects whose class is that one. Before it: Name (an 8-byte FName) and Outer (a pointer).
bool find_class_field() {
    const int32_t n = std::min(object_count(), 20000);
    for (uintptr_t f = g_index + 4; f < 0x100; f += 4) {
        uintptr_t class_class = 0;
        for (int32_t i = 0; i < n && !class_class; ++i)
            if (const uintptr_t o = object_at(i); o && mem::rdp(o + f) == o) class_class = o;
        if (!class_class) continue;
        int good = 0;
        for (int32_t i = 0; i < 64; ++i) {
            const uintptr_t o = object_at(i);
            const uintptr_t c = o ? mem::rdp(o + f) : 0;
            good += c && mem::rdp(c + f) == class_class;
        }
        if (good >= 56) {
            g_class = f, g_name = f - 8, g_outer = f - 8 - P;
            log("ue3: UObject Class +0x%llx, Name +0x%llx, Outer +0x%llx (%d of the first 64 objects' classes are classes)",
                (unsigned long long)g_class, (unsigned long long)g_name, (unsigned long long)g_outer, good);
            return true;
        }
    }
    return false;
}

// A non-empty identifier.
bool identifier(const std::string& text) {
    if (text.empty()) return false;
    for (char c : text)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-')) return false;
    return true;
}

// The name table: where the class Class's name reads "Class", and other objects' names (in every chunk they use, with
// BioWare's) read as identifiers (Mass Effect LE 1 has a copy of chunk 0's base elsewhere in .data, before the array).
bool find_names() {
    uintptr_t class_class = 0;
    std::vector<uint32_t> samples;  // a few names from each chunk in use (BioWare's), spread over GObjects
    int per_chunk[8] = {};
    // Spread over all of GObjects: the first objects' names are all in chunk 0, and Mass Effect LE 2 has a decoy array
    // there whose chunk 0 is right and chunk 1 isn't.
    const int32_t n = object_count(), step = n / 20000 + 1;
    for (int32_t i = 0; i < n; i += step) {
        const uintptr_t o = object_at(i);
        uint32_t v = 0;
        if (o && mem::rd(o + g_name, v) && per_chunk[(v >> 29) & 7]++ < 8) samples.push_back(v);
    }
    for (int32_t i = 0; i < n && i < 20000 && !class_class; ++i) {  // every object, not the samples' stride
        const uintptr_t o = object_at(i);
        if (o && class_of(o) == o) class_class = o;
    }
    uint32_t value = 0;
    if (!class_class || !mem::rd(class_class + g_name, value)) return false;
    // Most samples, not all, in every chunk in use: some objects have names that aren't identifiers (Mass Effect LE 1:
    // "<uninitialized>"), and Mass Effect LE 3 has a decoy array whose chunk 0 is right and chunk 1 isn't (a third of its
    // names still read as identifiers, so a count over all the samples let it through). GNames values are plain
    // indices: one group.
    auto fits = [&](uintptr_t a, Names kind, uintptr_t text_at) {
        if (std::find(g_rejected_names.begin(), g_rejected_names.end(), a) != g_rejected_names.end()) return false;
        if (name_text(a, kind, text_at, value) != "Class") return false;
        if (kind == Names::Chunks) {
            // Every chunk the names use must exist and be its own: a decoy array can repeat chunk 0 in slot 1 (Mass Effect
            // LE 3), and what it reads there are fragments of other names, which still look like identifiers.
            uintptr_t seen[8] = {};
            for (uint32_t v : samples) {
                const uintptr_t slot = (v >> 29) & 7, chunk = mem::rdp(a + slot * P);
                if (!chunk || (std::find(seen, seen + 8, chunk) != seen + 8 && seen[slot] != chunk)) return false;
                seen[slot] = chunk;
            }
        }
        size_t good[8] = {}, total[8] = {};
        for (uint32_t v : samples) {
            ++total[(v >> 29) & 7];
            good[(v >> 29) & 7] += identifier(name_text(a, kind, text_at, v));
        }
        for (int c = 0; c < 8; ++c)
            if (good[c] * 4 < total[c] * 3) return false;
        g_names = a, g_names_kind = kind, g_name_text = text_at;
        return true;
    };
    const uintptr_t chunk_slot = ((value >> 29) & 7) * P;
    for (const mem::Range& r : mem::writable_sections()) {
        for (uintptr_t a = (r.begin + P - 1) & ~(P - 1); a + 64 <= r.end; a += P) {
            // Cheap filters first: a pointer where the chunk would be, or a TArray holding the class Class's index.
            if (mem::rdp(a + chunk_slot, 1) && fits(a, Names::Chunks, 12)) return true;
            int32_t num = 0, max = 0;
            if (mem::rdp(a) && mem::rd(a + P, num) && mem::rd(a + P + 4, max) && value < uint32_t(num) && num <= max &&
                max <= num * 4)
                for (uintptr_t text_at : {0x10, 0x14, 0x18, 0x0C, 0x08})
                    if (fits(a, Names::Array, text_at)) return true;
        }
    }
    // Every table that fits was rejected: try them all again next time (more objects loaded, other samples).
    g_rejected_names.clear();
    static bool logged = false;
    if (!logged) {
        logged = true;
        log("ue3: name table not found (the class Class at %s, its name value 0x%x, %zu sample names)",
            mem::module_offset(class_class).c_str(), value, samples.size());
    }
    return false;
}

// UStruct.SuperField: the field (4-byte steps) through which the class PlayerController reaches Controller.
void find_super_field(uintptr_t player_controller) {
    for (uintptr_t f = g_class + 8; f < 0x120 && player_controller && !g_super_field; f += 4)
        if (name_of(mem::rdp(player_controller + f)) == "Controller") g_super_field = f;
}

// UBoolProperty's bitmask field: where the given bools hold single bits, distinct among those sharing an offset (at
// least two must share one).
void find_bool_mask(const std::vector<uintptr_t>& bools) {
    std::vector<std::pair<int32_t, uintptr_t>> at;  // (offset, property)
    for (uintptr_t b : bools)
        if (int32_t offset = 0; mem::rd(b + g_prop_offset, offset)) at.push_back({offset, b});
    bool shared = false;
    for (size_t i = 0; i < at.size(); ++i)
        for (size_t j = i + 1; j < at.size(); ++j) shared = shared || at[i].first == at[j].first;
    if (!shared) return;
    for (uintptr_t f = g_prop_offset + 4; f < 0x120 && !g_bool_mask; f += 4) {
        bool ok = true;
        std::vector<std::pair<int32_t, uint32_t>> seen;  // (offset, bits so far)
        for (const auto& [offset, b] : at) {
            uint32_t m = 0;
            ok = ok && mem::rd(b + f, m) && m && !(m & (m - 1));
            if (!ok) break;
            auto it = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == offset; });
            if (it == seen.end()) seen.push_back({offset, m});
            else if (it->second & m) ok = false;
            else it->second |= m;
        }
        if (ok) g_bool_mask = f;
    }
}

// The rest by name, in one pass over GObjects.
bool find_members() {
    struct Want {
        const char* owner;
        const char* name;
        uint32_t* out;
        bool needed;
    } wants[] = {{"Engine", "GamePlayers", &g_off.game_players, true}, {"Player", "Actor", &g_off.player_actor, true},
                 {"Actor", "Rotation", &g_off.rotation, false},
                 // BioShock Infinite: Irrational's floating sections renamed Actor.Location/Rotation.
                 {"Actor", "XPrivateLocalRotation", &g_off.local_rotation, false},
                 {"Controller", "Pawn", &g_off.pawn, true},
                 {"Actor", "WorldInfo", &g_off.world_info, true},      {"WorldInfo", "Pauser", &g_off.pauser, false},
                 {"PlayerController", "PlayerCamera", &g_off.player_camera, false},
                 {"Camera", "CameraCache", &g_off.camera_cache, false},
                 {"TPOV", "FOV", &g_off.tpov_fov, false},
                 {"PlayerController", "DefaultFOV", &g_off.default_fov, false},
                 {"Camera", "FrameDelayedFOV", &g_off.camera_frame_fov, false},
                 {"Camera", "DefaultFOV", &g_off.camera_default_fov, false},
                 {"WillowPlayerController", "CachedFOVAngle", &g_off.controller_fov, false},
                 {"PlayerController", "myHUD", &g_off.my_hud, false}};
    uintptr_t planes[4] = {};  // Core.Object.Matrix.XPlane..WPlane
    std::vector<std::pair<uintptr_t, uint32_t*>> props;
    uintptr_t players_only = 0, players_only_pending = 0, menu_level = 0, paused = 0, hud_movie = 0, player_controller = 0;
    std::vector<uintptr_t> engines;
    const int32_t n = object_count();
    for (int32_t i = 0; i < n; ++i) {
        const uintptr_t o = object_at(i);
        if (!o) continue;
        const std::string cls = name_of(class_of(o));
        if (!cls.ends_with("Property")) {
            if (cls.ends_with("Engine") && !name_of(o).starts_with("Default__")) engines.push_back(o);
            else if (!player_controller && cls == "Class" && name_of(o) == "PlayerController") player_controller = o;
            continue;
        }
        const std::string name = name_of(o);
        const std::string owner = name_of(outer_of(o));
        if (owner == "Matrix" && name.size() == 6 && name.ends_with("Plane") && std::strchr("XYZW", name[0]))
            planes[std::strchr("XYZW", name[0]) - "XYZW"] = o;
        for (const Want& w : wants)
            if (name == w.name && owner == w.owner) props.push_back({o, w.out});
        if (owner == "WorldInfo" && cls == "BoolProperty") {
            if (name == "bPlayersOnly") players_only = o;
            else if (name == "bPlayersOnlyPending") players_only_pending = o;
            else if (name == "bIsMenuLevel") menu_level = o;
            else if (name == "Paused") paused = o;
        }
        if (owner == "WillowHUD" && cls == "BoolProperty" && name == "bAnotherMovieOpen") hud_movie = o;
    }
    // UProperty's offset field: FMatrix's planes are at 0, 0x10, 0x20, 0x30.
    g_prop_offset = 0;
    // x86: UProperty is smaller (pointers of 4 bytes), its offset field earlier.
    for (uintptr_t field = P == 8 ? 0x60 : 0x20; field < 0x100 && !g_prop_offset && planes[3]; field += 4) {
        bool all = true;
        for (int k = 0; k < 4 && all; ++k) {
            int32_t v = -1;
            all = planes[k] && mem::rd(planes[k] + field, v) && v == k * 0x10;
        }
        if (all) g_prop_offset = field;
    }
    if (!g_prop_offset) {
        // Core's Matrix is loaded before anything else, so its planes not reading back means the name table is wrong: a
        // decoy whose first chunk is right (Mass Effect LE 3's, found before the real one 3 s after start, while no
        // sampled object used the second chunk yet). The next try takes the next table that fits.
        if (g_names) {
            // Once per table: the rejected list is cleared when nothing else fits, so the same tables come back every
            // kRetryMs while the planes don't read (e.g. an offset field outside the search) until kGiveUpMs.
            static std::vector<uintptr_t> logged;
            if (std::find(logged.begin(), logged.end(), g_names) == logged.end()) {
                logged.push_back(g_names);
                log("ue3: the name table at %s doesn't read Core.Object.Matrix's planes: a decoy, looking for another",
                    mem::module_offset(g_names).c_str());
            }
            g_rejected_names.push_back(g_names);
            g_names = 0;
        }
        return false;
    }
    if (!g_super_field) find_super_field(player_controller);
    g_engine = 0;
    for (uintptr_t e : engines)
        if (!g_engine && is_a(e, "GameEngine")) g_engine = e;
    for (auto& [prop, out] : props) {
        int32_t v = 0;
        if (mem::rd(prop + g_prop_offset, v) && v > 0) *out = uint32_t(v);
    }
    if (!g_off.rotation) g_off.rotation = g_off.local_rotation;
    if (!g_off.rotation) {
        log("ue3: property Actor.Rotation (or XPrivateLocalRotation) not found");
        return false;
    }
    for (const Want& w : wants)
        if (!*w.out && w.needed) {
            // Once per property: the owner's own properties, to see what this game calls it.
            static std::vector<const char*> logged;
            if (std::find(logged.begin(), logged.end(), w.name) == logged.end()) {
                logged.push_back(w.name);
                std::string names;
                for (int32_t i = 0; i < n; ++i) {
                    const uintptr_t o = object_at(i);
                    if (o && name_of(outer_of(o)) == w.owner && name_of(class_of(o)).ends_with("Property")) {
                        int32_t at = 0;
                        mem::rd(o + g_prop_offset, at);
                        names += std::format(" {}:{}@0x{:x}", name_of(o), name_of(class_of(o)), at);
                    }
                }
                log("ue3: property %s.%s not found; %s's properties:%s", w.owner, w.name, w.owner, names.c_str());
            }
            return false;
        }
    // Optional: without them pauses or menus just aren't seen.
    std::vector<uintptr_t> world_bools;
    for (uintptr_t b : {players_only, players_only_pending, menu_level, paused})
        if (b) world_bools.push_back(b);
    if (!g_bool_mask) find_bool_mask(world_bools);
    auto read_bool = [](uintptr_t prop, const char* name, bool quiet = false) {
        Bool b;
        int32_t offset = 0;
        uint32_t mask = 0;
        if (prop && g_bool_mask && mem::rd(prop + g_prop_offset, offset) && offset > 0 &&
            mem::rd(prop + g_bool_mask, mask) && mask && !(mask & (mask - 1)))
            b = {uint32_t(offset), mask};
        else if (!quiet)
            log("ue3: WorldInfo.%s not found: no pause or menu detection through it", name);
        return b;
    };
    g_players_only = read_bool(players_only, "bPlayersOnly");
    g_menu_level = read_bool(menu_level, "bIsMenuLevel");
    g_paused = read_bool(paused, "Paused");
    g_hud_movie = g_off.my_hud ? read_bool(hud_movie, "bAnotherMovieOpen", true) : Bool{};
    if (g_hud_movie.mask)
        log("ue3: PlayerController.myHUD +0x%x, WillowHUD.bAnotherMovieOpen +0x%x/0x%x: its menus stop the gyro", g_off.my_hud,
            g_hud_movie.offset, g_hud_movie.mask);
    return g_engine != 0;
}

// ------------------------------------------------------------------ the engine

enum class Stage { Waiting, Ready, Failed };

class Unreal3Engine final : public Engine {
public:
    const char* name() const override { return "Unreal3"; }

    bool detect(const std::wstring& exe_path) const override {
        g_cooked = find_cooked(exe_path);
        return !g_cooked.empty();
    }

    void controllers_changed() override { recheck_controllers(); }

    void configure() override {
        log("ue3: cooked packages in %s", narrow(g_cooked).c_str());
        // Dishonored keeps WorldInfo.bIsMenuLevel on in play: its profile turns the menu check off.
        use_menu_level_ = settings::profile_int(L"Unreal3", L"MenuLevel", 1) != 0;
        if (!use_menu_level_) log("ue3: WorldInfo.bIsMenuLevel ignored (profile: [Unreal3] MenuLevel=0)");
        load_zoom_reference();
        // StickFallback=0 (the core's): with no camera hook the gyro turns nothing, which the log and status say.
        stick_fallback_ = settings::get(L"StickFallback", 1) != 0;
    }

    void settings_changed() override { load_zoom_reference(); }

    // The unzoomed horizontal FOV for zoom compensation: the player's own (the settings panel's) [Gyro4All]
    // ZoomReferenceFOV= wins, else the profile's [Unreal3] one; 0 reads PlayerController.DefaultFOV. At start and on save.
    void load_zoom_reference() {
        double fov = fov::reference_setting();
        if (fov == 0) fov = std::atof(settings::profile_string(L"Unreal3", L"ZoomReferenceFOV", L"0").c_str());
        if (!fov::is_valid(fov)) fov = 0;
        if (fov != zoom_reference_fov_)
            log("ue3: zoom reference FOV %.1f degrees ([Unreal3]/[Gyro4All] ZoomReferenceFOV%s)", fov,
                fov > 0 ? "" : ": 0, PlayerController.DefaultFOV");
        zoom_reference_fov_ = fov;
    }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        if (stage_ == Stage::Waiting) resolve();
        if (stage_ == Stage::Failed) {
            f.no_camera = true;
            f.in_game = true;
            f.view_id = 1;
            f.target = stick_fallback_ ? "no camera hook (gyro as right stick)" : "no camera hook (StickFallback=0)";
            return f;
        }
        if (stage_ != Stage::Ready) return f;
        const uintptr_t players = mem::rdp(g_engine + g_off.game_players);
        int32_t count = 0;
        const uintptr_t player = players && mem::rd(g_engine + g_off.game_players + P, count) && count > 0 ? mem::rdp(players) : 0;
        const uintptr_t pc = player ? mem::rdp(player + g_off.player_actor) : 0;
        if (pc != pc_) {
            pc_ = pc;
            acc_pitch_ = acc_yaw_ = 0;
            pitch_stop_.reset();  // another controller (a level load): its limits are learnt again
            log("ue3: player controller %s", pc ? (name_of(class_of(pc)) + " " + name_of(pc)).c_str() : "none");
        }
        if (!pc) return f;
        const uintptr_t world = mem::rdp(pc + g_off.world_info);
        const uintptr_t pauser = world && g_off.pauser ? mem::rdp(world + g_off.pauser) : 0;
        const bool players_only = world_bool(world, g_players_only), paused = world_bool(world, g_paused);
        const bool menu_level = use_menu_level_ && world_bool(world, g_menu_level);
        if (players_only != players_only_ || menu_level != menu_level_) {
            players_only_ = players_only;
            menu_level_ = menu_level;
            log("ue3: world %s%s", menu_level ? "is a menu level" : "is a game level",
                players_only ? ", frozen (bPlayersOnly: a menu)" : "");
        }
        const uintptr_t pawn = mem::rdp(pc + g_off.pawn);
        if (pawn != pawn_) {
            pawn_ = pawn;
            pawn_name_ = pawn ? name_of(class_of(pawn)) : std::string{};
        }
        f.in_game = true;
        f.paused = pauser != 0 || players_only || paused;
        f.cursor = g_hud_movie.mask && world_bool(mem::rdp(pc + g_off.my_hud), g_hud_movie);
        f.view_id = pawn && !menu_level ? 1 : 0;
        f.target = pawn ? pawn_name_ : "no pawn";
        if (f.view_id) {
            ZoomFov zoom;
            if (zoom_fov(pc, zoom.current_vertical, zoom.reference_vertical)) f.zoom_fov = zoom;
        }
        return f;
    }

    // The game's pitch limit isn't read from it (Camera.ViewPitchMin/Max aren't what every game clamps to): learnt by
    // PitchStop (core/pitch_stop.hpp).
    void limit_turn(double& pitch, double& /*yaw*/) override {
        int32_t r[3] = {};
        if (stage_ != Stage::Ready || !pc_ || !mem::rd(pc_ + g_off.rotation, r)) return;
        pitch_stop_.trim(int16_t(r[0] & 0xFFFF) / kUnitsPerDegree, pitch);
    }

    // Gyro degrees (pitch up, yaw right) to rotator units, the fractions kept for the next frame.
    bool apply(double pitch, double yaw) override {
        int32_t r[3] = {};
        if (stage_ != Stage::Ready || !pc_ || !mem::rd(pc_ + g_off.rotation, r)) return false;
        acc_pitch_ += pitch * kUnitsPerDegree;
        acc_yaw_ += yaw * kUnitsPerDegree;
        const int32_t dp = int32_t(acc_pitch_), dy = int32_t(acc_yaw_);
        acc_pitch_ -= dp;
        acc_yaw_ -= dy;
        if (!dp && !dy) return true;
        r[0] = (r[0] + dp) & 0xFFFF;  // the game keeps pitch in 0..65535 and limits it itself
        r[1] += dy;
        return mem::guarded_store(pc_ + g_off.rotation, r, sizeof(int32_t) * 2);
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        int32_t r[3] = {};
        if (stage_ != Stage::Ready || !pc_ || !mem::rd(pc_ + g_off.rotation, r)) return false;
        pitch = int16_t(r[0] & 0xFFFF) / kUnitsPerDegree;
        yaw = r[1] / kUnitsPerDegree;
        camera = pc_;
        return true;
    }

    bool sees_menus() const override { return stage_ != Stage::Failed; }

    std::string status_scene() const override {
        if (stage_ == Stage::Failed)
            return stick_fallback_ ? "ue3: no camera hook, gyro as right stick" : "ue3: no camera hook, gyro off (StickFallback=0)";
        if (stage_ != Stage::Ready) return "ue3: looking for the engine";
        int32_t r[3] = {};
        if (!pc_ || !mem::rd(pc_ + g_off.rotation, r)) return "ue3: no player controller";
        return std::format("ue3: {} rotation pitch {:.1f} yaw {:.1f}", pawn_ ? pawn_name_ : "no pawn",
                           int16_t(r[0] & 0xFFFF) / kUnitsPerDegree, r[1] / kUnitsPerDegree);
    }

private:
    // Every kRetryMs until found (the objects appear as the game loads), the stick fallback after kGiveUpMs.
    void resolve() {
        const ULONGLONG now = GetTickCount64();
        if (!first_try_) first_try_ = now;
        if (last_try_ && now - last_try_ < kRetryMs) return;
        last_try_ = now;
        const auto start = std::chrono::steady_clock::now();
        const bool ok = (g_objects || find_objects()) && (g_class || find_class_field()) && (g_names || find_names()) &&
                        find_members();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (ok) {
            stage_ = Stage::Ready;
            log("ue3: GObjects at %s (%d objects), UObject Outer +0x%llx Name +0x%llx Class +0x%llx, %s at %s (text +0x%llx), "
                "property offset field +0x%llx, SuperField +0x%llx, bool mask +0x%llx, %.0f ms",
                mem::module_offset(g_objects).c_str(), object_count(), (unsigned long long)g_outer, (unsigned long long)g_name,
                (unsigned long long)g_class, g_names_kind == Names::Chunks ? "name chunks" : "GNames",
                mem::module_offset(g_names).c_str(), (unsigned long long)g_name_text, (unsigned long long)g_prop_offset,
                (unsigned long long)g_super_field, (unsigned long long)g_bool_mask, ms);
            log("ue3: GamePlayers +0x%x, Player.Actor +0x%x, Actor.Rotation +0x%x, Controller.Pawn +0x%x, Actor.WorldInfo +0x%x, "
                "WorldInfo.Pauser +0x%x, Paused +0x%x/0x%x, bPlayersOnly +0x%x/0x%x, bIsMenuLevel +0x%x/0x%x, GameEngine %s",
                g_off.game_players, g_off.player_actor, g_off.rotation, g_off.pawn, g_off.world_info, g_off.pauser,
                g_paused.offset, g_paused.mask, g_players_only.offset, g_players_only.mask, g_menu_level.offset,
                g_menu_level.mask, mem::module_offset(g_engine).c_str());
            log("ue3: zoom compensation %s: PlayerCamera +0x%x, CameraCache +0x%x, TPOV.FOV +0x%x, DefaultFOV +0x%x; while "
                "CameraCache.FOV is unset: Camera.FrameDelayedFOV +0x%x against Camera.DefaultFOV +0x%x; with no Camera: "
                "WillowPlayerController.CachedFOVAngle +0x%x",
                (g_off.player_camera && ((g_off.camera_cache && g_off.tpov_fov) || g_off.camera_frame_fov)) ||
                        (g_off.controller_fov && g_off.default_fov)
                    ? "available"
                    : "not available (no Camera.CameraCache.FOV or FrameDelayedFOV)",
                g_off.player_camera, g_off.camera_cache, g_off.tpov_fov, g_off.default_fov, g_off.camera_frame_fov,
                g_off.camera_default_fov, g_off.controller_fov);
        } else if (now - first_try_ > kGiveUpMs) {
            stage_ = Stage::Failed;
            log("ue3: engine not found (GObjects %s, names %s, property offset field %s): %s", g_objects ? "found" : "missing",
                g_names ? "found" : "missing", g_prop_offset ? "found" : "missing",
                stick_fallback_ ? "the gyro goes to the game as right-stick input"
                                : "the gyro turns nothing (StickFallback=0)");
        }
    }

    // The displayed FOV (Camera.CameraCache's TPOV.FOV, else Camera.FrameDelayedFOV; with no Camera object, the
    // controller's CachedFOVAngle) and the unzoomed reference, both vertical degrees for GyroLib.
    // False: the properties weren't found in this game or the values aren't plausible (bypasses this update).
    bool zoom_fov(uintptr_t pc, double& current_vertical, double& reference_vertical) {
        const uintptr_t camera = g_off.player_camera ? mem::rdp(pc + g_off.player_camera) : 0;
        float current = 0, reference = float(zoom_reference_fov_);
        if (!camera) {
            if (!g_off.controller_fov || !mem::rd(pc + g_off.controller_fov, current)) return false;
            if (!fov::is_valid(reference) && (!g_off.default_fov || !mem::rd(pc + g_off.default_fov, reference))) return false;
            return to_vertical(current, reference, current_vertical, reference_vertical);
        }
        // CameraCache's FOV from 5 degrees up: BioShock Infinite leaves 0 or a tiny value there now and then, which
        // against the reference scaled the gyro to almost nothing (the cuts, MODLOG 2026-11-28).
        constexpr float kMinCacheFov = 5;
        if (g_off.camera_cache && g_off.tpov_fov && mem::rd(camera + g_off.camera_cache + g_off.tpov_fov, current) &&
            fov::is_valid(current) && current >= kMinCacheFov) {
            if (!fov::is_valid(reference) && (!g_off.default_fov || !mem::rd(pc + g_off.default_fov, reference))) return false;
        } else {
            if (!g_off.camera_frame_fov || !mem::rd(camera + g_off.camera_frame_fov, current)) return false;
            if (!fov::is_valid(reference) &&
                (!g_off.camera_default_fov || !mem::rd(camera + g_off.camera_default_fov, reference)))
                return false;
        }
        return to_vertical(current, reference, current_vertical, reference_vertical);
    }

    static bool to_vertical(float current, float reference, double& current_vertical, double& reference_vertical) {
        if (!fov::is_valid(current) || !fov::is_valid(reference)) return false;
        const double aspect = fov::game_window_aspect();
        current_vertical = fov::vertical_from_horizontal(current, aspect);
        reference_vertical = fov::vertical_from_horizontal(reference, aspect);
        return fov::is_valid(current_vertical) && fov::is_valid(reference_vertical);
    }

    static bool world_bool(uintptr_t world, const Bool& b) {
        uint32_t word = 0;
        return world && b.mask && mem::rd(world + b.offset, word) && (word & b.mask);
    }

    Stage stage_ = Stage::Waiting;
    bool players_only_ = false, menu_level_ = false, use_menu_level_ = true, stick_fallback_ = true;
    double zoom_reference_fov_ = 0;  // [Unreal3] ZoomReferenceFOV=, horizontal degrees; 0 reads PlayerController.DefaultFOV
    ULONGLONG first_try_ = 0, last_try_ = 0;
    uintptr_t pc_ = 0, pawn_ = 0;
    std::string pawn_name_;
    double acc_pitch_ = 0, acc_yaw_ = 0;
    PitchStop pitch_stop_{"ue3"};
};

}  // namespace

Engine& engine() {
    static Unreal3Engine instance;
    return instance;
}

}  // namespace gyro4all::unreal3
