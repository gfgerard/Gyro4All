// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// REDengine 4 (CD Projekt RED): Cyberpunk 2077 (games/Cyberpunk2077/MODDING_PLAN.md). The exe sits in <root>\bin\x64
// with the packed content in <root>\archive\pc\content and the engine data in <root>\engine. The GOG and Steam
// builds have no Denuvo and no anti-cheat, and the game is single player. RED4ext (as winmm.dll) and Cyber Engine
// Tweaks (as an ASI) are common in modded installs, so Gyro4All goes in as version.dll there; this module needs neither.
//
// The scene (patch 2.50, MODLOG 2026-11-04), read without calling any game code:
// - The game's global CGameEngine pointer. Its address comes from cyberpunk2077_addresses.json, CD Projekt's own
//   address file shipped next to the exe and updated with every patch (the one RED4ext uses). It is keyed by stable
//   hashes (0x97F209D6 = CGameEngine), and its "Linker map timestamp" must equal the exe's PE timestamp. The file is
//   about 150 MB, so a thread started in configure() looks the address up while the game starts.
// - CGameEngine +0x348 framework -> +0x10 GameInstance -> +0x38 DynArray<Handle<IScriptable>> of the game systems
//   (RED4ext.SDK's layout). The camera system is the one whose RTTI class is gameCameraSystem.
// - gameCameraSystem keeps the active camera's data, as its natives read it (handlers in the exe: GetActiveCameraData
//   copies it from +0x500, GetActiveCameraFOV reads +0x520, GetActiveCameraForward rotates by +0x510):
//   +0x500 int32[3] world position (fixed point), +0x510 float[4] orientation quaternion (i, j, k, r), +0x520 float FOV.
//   Z up, Y forward.
// - RTTI: every IScriptable has its CClass* at +0x30, or its vtable's first entry (GetNativeType) is a "lea/mov rax,
//   [rip+x]; ret" getter decoded here without calling it. A CClass has its parent at +0x10 and its name at +0x18 as a
//   CName: the FNV-1a 64 hash of the class name, so classes are compared by hash.
//
// The camera kinds (classes from RED4ext.SDK and the exe's RTTI names):
// - on foot: gameFPPCameraComponent on the PlayerPuppet;
// - car / motorcycle in third person: vehicleTPPCameraComponent, owned by the PlayerPuppet, with a handle to its vehicle
//   (vehicleCarBaseObject or another vehicleBaseObject, or vehicleBikeBaseObject); in first person: the player's FPP camera while a vehicle camera exists;
// - turret (also a hacked surveillance camera): the gameCameraComponent of the device the player controls;
// - cinematics: any other active camera (scene cameras, vehicleCinematicCameraComponent, gameWorldSpaceBlendCamera
//   blends, photo mode's free camera): no gyro.
// Which component is active is found by matching: the active camera data's orientation against the world orientation
// stored in each candidate camera component (found by scanning the camera system and the player's components). The
// offsets where each class keeps it are learnt at runtime and logged.
//
// In first person the gyro writes the view's own sources (constants below): on foot the body's yaw and the look node's
// pitch; seated in a vehicle, only with a weapon drawn, the look node's yaw and pitch (off while driving). In the vehicles'
// third-person camera, also only with a weapon drawn, it writes that camera's own yaw and pitch; at a turret, the device's. Nothing turns in cinematics. The look node is written from the game thread while the animation graph runs on worker
// threads, so a frame's turn can rarely be lost to the game's own update of it.
#include "red.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>
#include <psapi.h>

#include <atomic>
#include <cmath>
#include <iterator>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gyro4all::red {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

constexpr uint64_t fnv1a64(std::string_view s) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (const char c : s) h = (h ^ uint8_t(c)) * 0x100000001B3ull;
    return h;
}

// Class names compared by CName hash; the table names them in the log.
struct Known {
    const char* name;
    uint64_t hash;
};
#define RED_CLASS(n) Known{n, fnv1a64(n)}
constexpr Known kClasses[] = {
    RED_CLASS("gameCameraSystem"),
    RED_CLASS("gamePlayerSystem"),
    RED_CLASS("entEntity"),
    RED_CLASS("PlayerPuppet"),
    RED_CLASS("vehicleBaseObject"),
    RED_CLASS("vehicleBikeBaseObject"),
    RED_CLASS("vehicleCarBaseObject"),
    RED_CLASS("entIComponent"),
    RED_CLASS("entBaseCameraComponent"),
    RED_CLASS("gameFPPCameraComponent"),
    RED_CLASS("gameTPPCameraComponent"),
    RED_CLASS("vehicleTPPCameraComponent"),
    RED_CLASS("vehicleCinematicCameraComponent"),
    RED_CLASS("gameCameraComponent"),
    RED_CLASS("gameWorldSpaceBlendCamera"),
    RED_CLASS("gameFreeCameraComponent"),
    RED_CLASS("gamePhotoModeBackgroundCameraComponent"),
    RED_CLASS("entVirtualCameraComponent"),
    RED_CLASS("entAnimatedComponent"),
    RED_CLASS("moveComponent"),
    RED_CLASS("entSlotComponent"),
    RED_CLASS("SecurityTurret"),
    RED_CLASS("SurveillanceCamera"),
};
#undef RED_CLASS
constexpr uint64_t h(std::string_view s) { return fnv1a64(s); }

// CD Projekt's address file: hash of CGameEngine's global pointer (RED4ext.SDK Detail/AddressHashes.hpp).
constexpr uint32_t kHashCGameEngine = 0x97F209D6;

// Layouts (RED4ext.SDK, checked against the 2.50 exe where noted above).
constexpr uintptr_t kEngineFramework = 0x348, kFrameworkGameInstance = 0x10, kGameInstanceSystems = 0x38;
constexpr uintptr_t kScriptableType = 0x30, kClassParent = 0x10, kClassName = 0x18;
constexpr uintptr_t kCameraPosition = 0x500, kCameraOrientation = 0x510, kCameraFov = 0x520;
constexpr uintptr_t kCameraSystemSize = 0x780, kPlayerSystemSize = 0x70, kEntitySize = 0x160;
constexpr uintptr_t kComponentSize = 0x1E0;  // entBaseCameraComponent
// entBaseCameraComponent.fov (its RTTI property, checked on 2.50): the camera's own FOV in the active camera data's
// unit, which the active FOV (+0x520) narrows from while aiming (both 69 at the 90 FOV setting, 56.9 aiming a pistol).
constexpr uintptr_t kComponentFov = 0x128;
// The camera system's zoom factor, applied on top of the FOV: 1 except through scopes (5.25 with a sniper rifle's), where
// the FOV itself stays put. Taken as a focal-length factor: the view is 2 atan(tan(fov / 2) / zoom).
constexpr uintptr_t kCameraZoom = 0x53C;

// The on-foot view's sources (patch 2.50, found with camtrace and write breakpoints, MODLOG 2026-11-04):
// - yaw: the player's body orientation, a quaternion the mover update reads back every frame. PlayerPuppet components
//   (entEntity +0xA0, DynArray<Handle<IComponent>>) -> moveComponent +0x160 (a native object, no RTTI) +0x30 (i, j, k, r).
//   The mover takes it only while moveComponent +0x154 != 0 and +0x140 != 0.
// - pitch: a float in degrees in the state of the player's look node in the animation graph, which the game integrates
//   (state +0x1B0 += input, clamped to the node's limits; exe+0xa93d7c) and the FPP camera reads back through the
//   graph's outputs (gameFPPCameraComponent +0x430). Path: the FPP camera's +0x380 (the player's entAnimatedComponent)
//   +0x240 (another entAnimatedComponent) +0x270 (the graph instance) +0x28 -> pointer -> + 0xDA0 = the state. Checked
//   every frame: state +0x1A8 is the camera's FOV, +0x1B0 matches the FPP camera's +0x430, and +0x1C0 = +0x1B0 + +0x1B8.
constexpr uintptr_t kEntityComponents = 0xA0;
constexpr uintptr_t kMoverActive = 0x140, kMoverMode = 0x154, kMoverBody = 0x160, kBodyOrientation = 0x30;
constexpr uintptr_t kFppAnimated = 0x380, kFppPitchOut = 0x430, kFppPitchMin = 0x3E0, kFppPitchMax = 0x3E4;
constexpr uintptr_t kAnimatedCamera = 0x240, kAnimatedGraph = 0x270, kGraphVariables = 0x28, kLookState = 0xDA0;
constexpr uintptr_t kLookFov = 0x1A8, kLookPitch = 0x1B0, kLookPitchExtra = 0x1B8, kLookPitchTotal = 0x1C0;
// Seated in a vehicle in first person the body follows the vehicle and the look node also turns the head: its yaw
// (+0x1AC, the pitch's twin; 0 on foot) with +0x1BC = +0x1AC + +0x1B4, read back at FPP +0x42C. It goes down to the right,
// stays within +-177.5, and the game brings it back to 0 within about 2 s when the stick is let go. Seated: moveComponent
// +0x158 is 0 (1 on foot) and FPP +0x400 is 1 (0 on foot).
constexpr uintptr_t kLookYaw = 0x1AC, kLookYawExtra = 0x1B4, kLookYawTotal = 0x1BC, kFppYawOut = 0x42C;
constexpr uintptr_t kMoverVehicle = 0x270;  // the vehicle the player is in (read in the Basilisk, 2.51)
constexpr uintptr_t kMoverBodyFollowsInput = 0x158, kFppSeated = 0x400;
// Sitting on a chair (a workspot; sampled in game, MODLOG 2026-11-10): moveComponent +0x158 0 and FPP +0x400 0 (neither
// on foot nor seated in a vehicle), FPP +0x418 1 (also 1 in a vehicle seat, 0 on foot). The look node turns the head
// as in a vehicle seat (yaw +0x1AC, pitch +0x1B0, read back at FPP +0x42C/+0x430), within the FPP camera's limits:
// pitchMin/Max +0x3E0/+0x3E4 (-47.3/58.6 on that chair) and yawMaxLeft/Right +0x3E8/+0x3EC (62.3/-57.7; the yaw grows
// to the left). No recentring. Sitting down and getting up the limits ramp and the camera doesn't follow the look node.
constexpr uintptr_t kFppLookDriven = 0x418, kFppYawMaxLeft = 0x3E8, kFppYawMaxRight = 0x3EC;
constexpr ULONGLONG kChairSettleMs = 300;  // the limits unchanged this long before the chair's view is written
// Any other combination of those flags is written like the chair. Seen: all three 0 as a passenger in a scripted chase
// (MODLOG 2026-12-22), limits -21/80 and +-180, where the stick turns all the way round.
constexpr float kFullCircle = 179.5f;  // yaw limits from here on don't stop the view: it goes on from 180 to -180
// The FPP camera's outputs trail the look node by a frame or two, more than 10 degrees in a fast turn: only a longer
// difference means that the camera doesn't follow the node.
constexpr double kFollowTolerance = 10;
constexpr ULONGLONG kFollowGraceMs = 300;
// The game paused: the look node keeps what we write without taking it, and the view would jump on resuming.
constexpr ULONGLONG kNodeFrozenMs = 150, kNodeRetryMs = 500;
constexpr double kNodeLag = 0.25;  // degrees
constexpr uintptr_t kFppSeatedCombatA = 0x454, kFppSeatedCombatB = 0x460;  // 10 / 50 driving, 0 with a weapon out
// The weapon slot, on foot (patch 2.51, measured with cued draw/holster cycles): the entSlotComponent whose +0x07C is
// 3 with nothing in hand, 4 with one weapon and 5 with two (dual wield); +0x0AC is always exactly one less, which
// checks both offsets against each other on every frame and rejects another entSlotComponent before it is used. The
// state depends on how many weapons are in hand, not on the weapon class (single pistol, dual pistols and a sniper
// rifle all gave 3/4 and 3/5).
constexpr uintptr_t kWeaponSlotState = 0x7C, kWeaponSlotStateMirror = 0xAC;
constexpr int kWeaponSlotEmpty = 3, kWeaponSlotHighest = 5;
// The view the on-foot camera uses while a weapon is in hand (views(), id 4, inheriting the on-foot one).
constexpr uint32_t kWeaponDrawnView = 4;
// The wheels and pop-ups played over the game without a mouse cursor, from the Bools the game's scripts keep in its
// blackboards while they are open (MODLOG 2026-12-22). gameBlackboardSystem +0x48 is a DynArray<Handle<blackboard>>; a
// blackboard has its fields' names (hashes) in the DynArray at +0x48, their values in the one at +0x58 (24-byte variants:
// the type's address with bit 0 set when the value is inline, 0 when never set, then the value) and its own name at +0xD0.
constexpr uintptr_t kSystemBlackboards = 0x48, kBoardFields = 0x48, kBoardValues = 0x58, kBoardName = 0xD0;
constexpr uint32_t kMaxBoardFields = 64;
constexpr ULONGLONG kUnknownCameraMs = 15000;  // an active camera not recognised for this long: not found
constexpr int kBoardRetryFrames = 120;  // between searches for the blackboards while one isn't there
constexpr uint64_t kOverlayBoards[] = {h("UI_QuickSlotsData"), h("UIGameData"), h("UI_ComDevice")};
struct OverlayFlag {
    size_t board;  // in kOverlayBoards
    uint64_t field;
    const char* name;
};
constexpr OverlayFlag kOverlayFlags[] = {
    {0, h("UIRadialContextRequest"), "weapon wheel"},
    {1, h("Popup_Radio_IsShown"), "radio"},
    {1, h("Popup_VehiclesManager_IsShown"), "vehicle call"},
    {2, h("ContactsActive"), "phone contacts"},
    {2, h("SmsMessengerActive"), "phone messages"},
};
// Seated, the FPP camera recentres the look by itself: after +0x3FC seconds without camera input (counted at +0x404; the gyro's
// writes aren't input) it sends its animation graph `input_reset_speed` = +0x3F8, and any input sends 0 (MODLOG 2026-12-23).
constexpr uintptr_t kFppRecentreSpeed = 0x3F8, kFppRecentreDelay = 0x3FC, kFppIdleTime = 0x404;

// vehicleTPPCameraComponent (not reflected; 2.51, matched against the camera while driving, and the code that adds the
// stick to them): the pitch grows downwards and stays within its limits; the yaw grows to the left (-180 to 180) from a
// direction the game moves. kTppOrientation is the resulting world orientation. Stick input also zeroes the idle time and
// the recentring's progress: the game recentres the view once the idle time passes the vehicle's delay (2.9 s). The two
// look-back flags are set while looking back; kTppAiming goes from 0 to 1 while aiming with a weapon.
constexpr uintptr_t kTppVehicle = 0x320, kTppOrientation = 0x3B0, kTppPitch = 0x400, kTppYaw = 0x404;
constexpr uintptr_t kTppIdleTime = 0x4D0, kTppRecentred = 0x500, kTppLookBack = 0x504, kTppLookBackEnding = 0x507;
constexpr uintptr_t kTppPitchMin = 0x538, kTppPitchMax = 0x53C, kTppAiming = 0x278;
constexpr uintptr_t kVehicleRecentreDelay = 0x5BC;  // vehicleBaseObject
constexpr float kTppRecentreDelay = 2.9f;           // when it can't be read
// apply_tpp: a turn is deliberate from this many degrees, net, over about the fade time (some 5 degrees a second).
constexpr double kTppDeliberateTurn = 1.5, kTppTurnFadeMs = 300;
// A device whose camera the player controls (a mounted turret; 2.51, found in game and confirmed with write tests, MODLOG
// 2026-12-24): the PlayerPuppet points to its gameDeviceCameraControlComponent, which has the player, the device's camera
// and its animation feature. The game reads the feature's yaw (grows to the left) and pitch (up), in degrees relative to
// the device's base, adds the stick, limits them and stores them back every frame. Limits in 0 to 360, both 0 for none.
constexpr uintptr_t kPlayerDeviceControl = 0x4F8;
constexpr uintptr_t kControlOwner = 0x50, kControlPlayer = 0xA8, kControlFeature = 0xC0, kControlCamera = 0xE0;
constexpr uintptr_t kControlPitchMin = 0x118, kControlPitchMax = 0x11C;
constexpr uintptr_t kFeatureYaw = 0x40, kFeaturePitch = 0x44;
constexpr uintptr_t kComponentOrientation = 0xF0;  // entIPlacedComponent: the world orientation
constexpr double kDevicePitchLimit = 85;           // without limits of its own
constexpr int kSeatedNudgeFrames = 6;   // stick frames shown when a weapon is drawn in the seat
constexpr float kSeatedNudge = 0.2f;    // their deflection, alternating sides
constexpr float kRecentreMinYaw = 3, kRecentreStep = 0.15f;  // the look yaw going back to 0 on its own (degrees/frame)
constexpr int kNudgeCooldownFrames = 20;
constexpr float kLookYawLimit = 177.5f;

constexpr double kPi = 3.14159265358979323846;

uintptr_t g_base = 0, g_end = 0;  // the exe's image
std::atomic<bool> g_engine_missing{false};    // the address lookup failed: no scene in this session
std::atomic<uintptr_t> g_engine_global{0};  // address of the CGameEngine* global, 0 until resolved (or never)

bool in_exe(uintptr_t p) { return p >= g_base && p < g_end; }

// Reads that never fault. Cyberpunk installs a vectored exception handler (the exe imports AddVectoredExceptionHandler)
// that sees an access violation before any __except does and ends the game with its crash report: the first scan's
// guarded reads of stray pointers crashed it (MODLOG 2026-11-04). So every 4 KB page is checked first: resident, readable
// (or writable, for stores), not a guard page. The check is QueryWorkingSetEx, not VirtualQuery: VirtualQuery walks the
// whole region to report its size, which took 1.3 ms per call on a 1 GB region and 16 ms on 4 GB, and Cyberpunk's
// memory pools are that big. Gyro4All's frames grew to 10 ms and the game's frame rate fell (MODLOG 2026-11-05).
// QueryWorkingSetEx costs about 0.35 us at any region size. A committed page that is paged out reads as not readable.
// The pages checked are cached for one frame only (clear_regions), since the game can free memory between frames.
enum PageAccess : uint8_t { kNoAccess, kReadable, kWritable };
struct PageEntry {
    uintptr_t page;
    uint32_t frame;
    PageAccess access;
};
constexpr unsigned kPageCache = 1024;  // direct-mapped by page number
PageEntry g_pages[kPageCache] = {};
uint32_t g_frame = 1;  // 0 never matches (the cache's initial entries)

void clear_regions() {
    if (++g_frame == 0) g_frame = 1;
}

PageAccess page_access(uintptr_t page) {
    PageEntry& e = g_pages[(page >> 12) % kPageCache];
    if (e.frame == g_frame && e.page == page) return e.access;
    PSAPI_WORKING_SET_EX_INFORMATION w{};
    w.VirtualAddress = reinterpret_cast<void*>(page);
    PageAccess a = kNoAccess;
    if (K32QueryWorkingSetEx(GetCurrentProcess(), &w, sizeof w) && w.VirtualAttributes.Valid) {
        const DWORD prot = DWORD(w.VirtualAttributes.Win32Protection);
        if (!(prot & (PAGE_GUARD | PAGE_NOACCESS))) {
            if (prot & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) a = kWritable;
            else if (prot & (PAGE_READONLY | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_WRITECOPY)) a = kReadable;
        }
    }
    e = {page, g_frame, a};
    return a;
}

bool pages_allow(uintptr_t p, size_t n, PageAccess need) {
    if (!p || n == 0 || p + n < p) return false;
    for (uintptr_t page = p & ~uintptr_t(0xFFF); page < p + n; page += 0x1000)
        if (page_access(page) < need) return false;
    return true;
}

bool readable(uintptr_t p, size_t n) {
    if (!p || n == 0 || p + n < p) return false;
    if (in_exe(p) && in_exe(p + n - 1)) return true;
    return pages_allow(p, n, kReadable);
}

bool copy(void* dst, uintptr_t src, size_t n) { return readable(src, n) && mem::guarded_copy(dst, src, n); }

template <class T>
bool rd(uintptr_t address, T& out) {
    return copy(&out, address, sizeof(T));
}

uintptr_t rdp(uintptr_t address) {
    uintptr_t v = 0;
    return mem::plausible(address) && rd(address, v) && mem::plausible(v) ? v : 0;
}

// Writes go only to resident read-write pages, for the same reason.
bool store(uintptr_t dst, const void* src, size_t n) {
    if (!pages_allow(dst, n, kWritable)) return false;
    return mem::guarded_store(dst, src, n);
}

void init_image() {
    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_base + dos->e_lfanew);
    g_end = g_base + nt->OptionalHeader.SizeOfImage;
}

// --- the address file ---

// The RVA of entry `hash` in cyberpunk2077_addresses.json ("offset": "SSSS:OOOOOOOO", a 1-based section and an offset
// in it), 0 if the file is missing, is for another build or lacks the entry. Plain text search: the file is one long
// JSON line; full parsing isn't needed.
uintptr_t address_from_file(const std::wstring& path, uint32_t hash) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        log("red: %ls not found: no scene (gyro as right stick)", path.c_str());
        return 0;
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    const HANDLE map = size.QuadPart > 0 ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
    const char* text = map ? static_cast<const char*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    uintptr_t rva = 0;
    if (text) {
        const std::string_view all(text, size_t(size.QuadPart));
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_base + dos->e_lfanew);
        // "Linker map timestamp": "6ad55daf (...)" must be the exe's own build.
        char stamp[64];
        snprintf(stamp, sizeof stamp, "\"Linker map timestamp\": \"%08lx", static_cast<unsigned long>(nt->FileHeader.TimeDateStamp));
        if (all.substr(0, 4096).find(stamp) == std::string_view::npos) {
            log("red: %ls is for another build of the game (exe timestamp %08lx): no scene (gyro as right stick)",
                path.c_str(), static_cast<unsigned long>(nt->FileHeader.TimeDateStamp));
        } else {
            char key[48];
            snprintf(key, sizeof key, "\"hash\": \"%lu\",", static_cast<unsigned long>(hash));
            const size_t at = all.find(key);
            const size_t off = at == std::string_view::npos ? at : all.find("\"offset\": \"", at);
            unsigned section = 0, offset = 0;
            if (off != std::string_view::npos && off - at < 512 &&
                sscanf_s(text + off + 11, "%4x:%8x", &section, &offset) == 2 && section >= 1 &&
                section <= nt->FileHeader.NumberOfSections) {
                const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt) + (section - 1);
                rva = sec->VirtualAddress + offset;
            } else {
                log("red: hash %08x not in %ls: no scene (gyro as right stick)", hash, path.c_str());
            }
        }
        UnmapViewOfFile(text);
    }
    if (map) CloseHandle(map);
    CloseHandle(file);
    return rva;
}

DWORD WINAPI resolve_thread(void* param) {
    std::wstring* path = static_cast<std::wstring*>(param);
    const uintptr_t rva = address_from_file(*path, kHashCGameEngine);
    if (rva && in_exe(g_base + rva)) {
        g_engine_global = g_base + rva;
        log("red: CGameEngine global at %s (address file)", mem::module_offset(g_base + rva).c_str());
    }
    delete path;
    if (!g_engine_global) g_engine_missing = true;
    return 0;
}

// --- RTTI ---

const char* class_name(uint64_t hash) {
    for (const Known& k : kClasses)
        if (k.hash == hash) return k.name;
    return nullptr;
}

std::string describe_class(uint64_t hash) {
    if (const char* n = class_name(hash)) return n;
    char buf[32];
    snprintf(buf, sizeof buf, "class %016llx", static_cast<unsigned long long>(hash));
    return buf;
}

// A CClass: its vtable in the exe and a name.
bool is_class(uintptr_t type) {
    uint64_t name = 0;
    return type && mem::plausible(type) && in_exe(rdp(type)) && rd(type + kClassName, name) && name != 0;
}

// What a GetNativeType-style getter returns, decoded from its code without calling it: "lea rax,[rip+d]; ret" (the
// class object) or "mov rax,[rip+d]; ret" (a static pointer to it), through at most one "jmp rel32" thunk.
uintptr_t getter_result(uintptr_t fn) {
    for (int hop = 0; hop < 2 && in_exe(fn); ++hop) {
        uint8_t b[8];
        if (!copy(b, fn, sizeof b)) return 0;
        if (b[0] == 0xE9) {
            int32_t rel;
            memcpy(&rel, b + 1, 4);
            fn = fn + 5 + intptr_t(rel);
            continue;
        }
        if (b[0] == 0x48 && (b[1] == 0x8D || b[1] == 0x8B) && b[2] == 0x05 && b[7] == 0xC3) {
            int32_t d;
            memcpy(&d, b + 3, 4);
            const uintptr_t at = fn + 7 + intptr_t(d);
            return b[1] == 0x8D ? at : rdp(at);
        }
        return 0;
    }
    return 0;
}

// An object's RTTI class (0 = not an IScriptable this module can read). Cached per vtable for objects without their own
// type pointer.
uintptr_t type_of(uintptr_t obj) {
    static std::unordered_map<uintptr_t, uintptr_t> by_vtable;
    if (!obj || !mem::plausible(obj)) return 0;
    const uintptr_t vt = rdp(obj);
    if (!in_exe(vt)) return 0;
    if (const uintptr_t t = rdp(obj + kScriptableType); t && is_class(t)) return t;
    if (const auto it = by_vtable.find(vt); it != by_vtable.end()) return it->second;
    uintptr_t t = getter_result(rdp(vt));
    if (!is_class(t)) t = 0;
    if (by_vtable.size() < 4096) by_vtable.emplace(vt, t);
    return t;
}

uint64_t name_of(uintptr_t type) {
    uint64_t n = 0;
    return type && rd(type + kClassName, n) ? n : 0;
}

// The object's class is `hash` or derives from it.
bool is_a(uintptr_t obj, uint64_t hash) {
    uintptr_t t = type_of(obj);
    for (int depth = 0; t && depth < 32; ++depth) {
        if (name_of(t) == hash) return true;
        t = rdp(t + kClassParent);
        if (t && !is_class(t)) return false;
    }
    return false;
}

uint64_t class_hash(uintptr_t obj) { return name_of(type_of(obj)); }

// Calls f(instance) for each handle of a DynArray<Handle<T>> at `arr` ({entries, capacity, size}); false if `arr` doesn't
// look like one.
template <class F>
bool each_handle(uintptr_t arr, uint32_t max_size, F&& f) {
    const uintptr_t entries = rdp(arr);
    uint32_t cap = 0, size = 0;
    if (!entries || !rd(arr + 8, cap) || !rd(arr + 12, size) || size == 0 || size > cap || size > max_size)
        return false;
    for (uint32_t i = 0; i < size; ++i)
        if (const uintptr_t obj = rdp(entries + 16ull * i)) f(obj);
    return true;
}

// --- the scene ---

uintptr_t game_instance() {
    const uintptr_t global = g_engine_global.load(std::memory_order_relaxed);
    const uintptr_t engine = global ? rdp(global) : 0;
    const uintptr_t framework = engine ? rdp(engine + kEngineFramework) : 0;
    return framework ? rdp(framework + kFrameworkGameInstance) : 0;
}

// The game system of class `hash`, 0 if none (front end before the game instance exists).
uintptr_t game_system(uint64_t hash) {
    const uintptr_t gi = game_instance();
    uintptr_t found = 0;
    if (gi) each_handle(gi + kGameInstanceSystems, 1024, [&](uintptr_t sys) {
        if (!found && class_hash(sys) == hash) found = sys;
    });
    return found;
}

struct ActiveCamera {
    int32_t position[3];
    float q[4];  // i, j, k, r
    float fov;
};

bool read_active(uintptr_t camera_system, ActiveCamera& out) {
    if (!camera_system || !rd(camera_system + kCameraPosition, out.position) ||
        !rd(camera_system + kCameraOrientation, out.q) || !rd(camera_system + kCameraFov, out.fov))
        return false;
    const double n = double(out.q[0]) * out.q[0] + double(out.q[1]) * out.q[1] + double(out.q[2]) * out.q[2] +
                     double(out.q[3]) * out.q[3];
    return std::isfinite(n) && fabs(n - 1.0) < 0.01;
}

// Heading (degrees, grows to the right) and pitch (degrees, up) of the quaternion's forward (+Y).
void angles(const float (&q)[4], double& pitch, double& yaw) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const double fx = 2 * (x * y - w * z), fy = 1 - 2 * (x * x + z * z), fz = 2 * (y * z + w * x);
    pitch = asin(std::fmax(-1.0, std::fmin(1.0, fz))) * 180 / kPi;
    yaw = atan2(fx, fy) * 180 / kPi;
}

// Quaternion dot products: cos(half the angle between them).
constexpr double kSameDot = 0.9995;  // within about 3.6 degrees: the copy may be a frame older than the component
// The camera that matched last frame keeps matching within about 20 degrees: in a fast turn (over 3.6 degrees a frame)
// the one-frame lag failed the strict test, and the view flipped to "cinematic" and back for one frame, with the gyro
// off, up to 32 times a second (MODLOG 2026-11-05). A real switch to another camera still fails it, or fails it soon.
constexpr double kContinueDot = 0.985;
// Plus the turn Gyro4All wrote in the last kOwnTurnWindowMs: a flick stick turn (90 degrees in GyroLib's 150 ms) puts more
// than 20 degrees between the component and the copy, the view read as "cinematic" for one frame, and that frame's
// view 0 ended GyroLib's flick there: flicks stopped after 20-50 degrees (MODLOG 2026-11-10).
constexpr double kContinueDegrees = 20;
constexpr ULONGLONG kOwnTurnWindowMs = 100;

// The dot product of two unit quaternions that are `degrees` apart.
double dot_within(double degrees) { return cos(std::fmin(degrees, 360.0) * 3.14159265358979323846 / 360); }

bool same_orientation(const float (&a)[4], const float (&b)[4], double min_dot = kSameDot) {
    const double dot = double(a[0]) * b[0] + double(a[1]) * b[1] + double(a[2]) * b[2] + double(a[3]) * b[3];
    return fabs(dot) > min_dot;
}

enum class Kind { Unknown, OnFoot, Car, Motorcycle, Device, Cinematic };

const char* kind_name(Kind k) {
    switch (k) {
        case Kind::OnFoot: return "on foot";
        case Kind::Car: return "car";
        case Kind::Motorcycle: return "motorcycle";
        case Kind::Device: return "controlled device";
        case Kind::Cinematic: return "cinematic";
        default: return "unknown";
    }
}

// A camera component the scan found: what it is and who owns it.
struct Candidate {
    uintptr_t component = 0;
    uint64_t cls = 0;
    uintptr_t owner = 0;
    uint64_t owner_cls = 0;
    std::string from;  // where the scan found it, for the log
};

// The entity that owns a component: an entEntity pointer in the component's IComponent part.
uintptr_t owner_of(uintptr_t component) {
    for (uintptr_t off = 0x40; off < 0x90; off += 8) {
        const uintptr_t p = rdp(component + off);
        if (p && p != component && is_a(p, h("entEntity"))) return p;
    }
    return 0;
}

bool cursor_shown() {
    CURSORINFO ci{sizeof ci};
    return GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor;
}

class RedEngine final : public Engine {
public:
    const char* name() const override { return "REDengine"; }

    // Cyberpunk 2077: <root>\bin\x64\<exe> with <root>\archive\pc\content and <root>\engine\config.
    bool detect(const std::wstring& exe_path) const override {
        const std::wstring dir = exe_path.substr(0, exe_path.find_last_of(L"\\/"));
        const std::wstring root = dir + L"\\..\\..";
        return exists(root + L"\\archive\\pc\\content") && exists(root + L"\\engine\\config");
    }

    // The crash reporter next to the exe isn't the game.
    bool is_launcher(const std::wstring& exe_path) const override {
        const std::wstring exe = exe_path.substr(exe_path.find_last_of(L"\\/") + 1);
        return _wcsicmp(exe.c_str(), L"REDEngineErrorReporter.exe") == 0;
    }

    const wchar_t* window_class() const override { return L"W2ViewportClass"; }

    void configure() override {
        init_image();
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring path = exe;
        path = path.substr(0, path.find_last_of(L"\\/")) + L"\\cyberpunk2077_addresses.json";
        auto* param = new std::wstring(path);
        if (HANDLE t = CreateThread(nullptr, 0, &resolve_thread, param, 0, nullptr)) {
            CloseHandle(t);
        } else {
            delete param;
            log("red: can't start the address lookup (error %lu): no scene (gyro as right stick)", GetLastError());
            g_engine_missing = true;
        }
    }

    std::vector<ViewInfo> views() const override {
        return {{1, "On foot", 0, true}, {2, "Vehicle 3rd person aim", 1, true},
                {4, "On foot (weapon drawn)", 1, true}};
    }

    EngineFrame read_frame() override {
        clear_regions();
        EngineFrame f;
        const bool was_cursor = cursor_;
        cursor_ = cursor_shown();
        if (cursor_ != was_cursor) log("red: mouse cursor %s", cursor_ ? "shown (menu)" : "hidden");
        f.cursor = cursor_;
        f.in_game = true;

        camera_system_ = camera_system();
        const bool active = read_active(camera_system_, active_);
        if (active != have_active_) {
            log("red: active camera data %s", active ? "found (camera system +0x500)" : "gone");
            have_active_ = active;
        }
        Kind kind = Kind::Unknown;
        if (active) kind = classify();
        else {
            candidates_.clear();
            device_ = 0;
        }
        if (kind != kind_) {
            log("red: camera %s -> %s%s", kind_name(kind_), kind_name(kind), active_desc_.c_str());
            kind_ = kind;
        }
        switch (kind) {
            case Kind::Cinematic: f.view_id = 0; break;
            case Kind::Car:
            case Kind::Motorcycle: f.view_id = 2; break;
            case Kind::Device: f.view_id = is_a(rdp(device_ + kControlOwner), h("SecurityTurret")) ? kWeaponDrawnView : 1; break;
            default: f.view_id = 1; break;  // on foot, or not identified (yet)
        }
        // On foot with a weapon in hand: a view of its own, which inherits the on-foot one. A player can then give the
        // gyro its own activation there (e.g. off on the empty-handed view, held or always on here). Nothing changes
        // until that view is configured: an inherited view has the on-foot settings.
        if (kind == Kind::OnFoot && on_foot_weapon_drawn()) f.view_id = kWeaponDrawnView;
        // In first person (on foot, or seated in a vehicle) and in the vehicles' third-person camera the gyro writes the
        // view's sources.
        const std::string why = fpp_ ? resolve_sources() : tpp_ ? resolve_tpp() : device_ ? resolve_device()
                                                                               : std::string("not in first person");
        sources_ok_ = why.empty();
        const std::string mode = !sources_ok_ ? why : tpp_ ? "third person" : device_ ? "device" : other_ ? "other" : chair_ ? "chair" : seated_ ? "seated" : "on foot";
        if (mode != sources_why_) {
            if (sources_ok_ && tpp_)
                log("red: writing the view: the vehicle's third-person camera at %s", mem::module_offset(tpp_).c_str());
            else if (sources_ok_ && device_)
                log("red: writing the view: the controlled device's yaw and pitch at %s", mem::module_offset(feature_).c_str());
            else if (sources_ok_ && other_)
                log("red: writing the view: state not known, look yaw and pitch at %s (%.2f) within its limits",
                    mem::module_offset(look_).c_str(), look_pitch());
            else if (sources_ok_ && chair_)
                log("red: writing the view: on a chair, look yaw and pitch at %s (%.2f) within its limits",
                    mem::module_offset(look_).c_str(), look_pitch());
            else if (sources_ok_ && seated_)
                log("red: writing the view: seated, look yaw and pitch at %s (%.2f)", mem::module_offset(look_).c_str(),
                    look_pitch());
            else if (sources_ok_)
                log("red: writing the view: body yaw at %s, look pitch at %s (%.2f)", mem::module_offset(body_).c_str(),
                    mem::module_offset(look_).c_str(), look_pitch());
            else if (fpp_)
                log("red: can't write the first-person view (%s): gyro off", why.c_str());
            else if (tpp_)
                log("red: third-person vehicle camera: gyro off (%s)", why.c_str());
            else if (device_)
                log("red: controlled device: gyro off (%s)", why.c_str());
            sources_why_ = mode;
        }
        f.no_camera = !sources_ok_;
        // The FPP camera is active but its sources can't be written now (sitting down, getting up, a state not known
        // yet): no gyro. The blind stick fallback turned in little steps there and drifted (MODLOG 2026-11-10).
        if (fpp_ && !sources_ok_) {
            f.view_id = 0;
            f.no_camera = false;
        }
        // Seated in a vehicle (first person): no gyro and no stick fallback while driving; with a weapon drawn (aiming
        // from the seat) the look yaw and pitch are written, never the stick.
        // The Basilisk aims its own gun with the view: always on there, and its view has no recentring to hold off (the look
        // yaw goes back to 0 because the hull turns to where the camera points).
        const bool tank = fpp_ && seated_ && is_tank(rdp(mover_ + kMoverVehicle));
        const bool drawn = fpp_ && seated_ && !tank && seated_weapon_drawn(fpp_);
        if (fpp_ && seated_ && (tank != logged_tank_ || drawn != logged_drawn_)) {
            log("red: seated, %s: gyro %s", tank ? "in the Basilisk" : drawn ? "weapon drawn" : "weapon holstered",
                tank || drawn ? "on" : "off");
            logged_tank_ = tank;
            logged_drawn_ = drawn;
            nudge_frames_ = drawn ? kSeatedNudgeFrames : 0;
        }
        // Seated with a weapon drawn, the game never gets to recentre the look: its idle time is kept at 0. A recentring
        // that had already started only stops with stick input: show the game a few frames of it (alternating sides so the
        // view doesn't turn) when the weapon is drawn, and if the yaw still goes back to the centre on its own.
        if (drawn && sources_ok_) {
            hold_recentre();
            float now = 0;
            if (rd(look_ + kLookYaw, now)) {
                if (nudge_cooldown_ > 0) --nudge_cooldown_;
                if (have_last_yaw_ && std::fabs(last_yaw_) > kRecentreMinYaw &&
                    std::fabs(now) < std::fabs(last_yaw_) - kRecentreStep && now * last_yaw_ >= 0 && nudge_frames_ == 0 &&
                    nudge_cooldown_ == 0) {
                    nudge_frames_ = kSeatedNudgeFrames;
                    nudge_cooldown_ = kNudgeCooldownFrames;
                    if (recentre_logs_ < 50) {
                        ++recentre_logs_;
                        log("red: seated aim recentring (look yaw %.2f -> %.2f): stick nudge", last_yaw_, now);
                    }
                }
                last_yaw_ = now;
                have_last_yaw_ = true;
            }
        } else {
            have_last_yaw_ = false;
        }
        if (drawn && sources_ok_ && nudge_frames_ > 0) {
            f.stick_nudge_x = (nudge_frames_ % 2) ? kSeatedNudge : -kSeatedNudge;
            --nudge_frames_;
        }
        // The vehicles' third-person camera without a weapon drawn, or a device's, not written now: no gyro nor stick fallback.
        if ((tpp_ || device_) && !sources_ok_) {
            f.view_id = 0;
            f.no_camera = false;
        }
        if (fpp_ && seated_ && !((drawn || tank) && sources_ok_)) {
            f.view_id = 0;
            f.no_camera = false;
        }
        // The weapon wheel, the radio, the vehicle call and the phone: neither gyro nor stick fallback, which would move
        // their selection.
        const char* overlay = open_overlay();
        if (overlay != overlay_) {
            if (overlay) log("red: %s open: gyro off", overlay);
            else log("red: %s closed", overlay_);
            overlay_ = overlay;
        }
        if (overlay) {
            f.view_id = 0;
            f.no_camera = false;
        }
        // Menus and loading have no camera yet: "camera not found" only when the game's global is missing, or when no camera
        // has been recognised after a while of play (a game update moved something).
        const ULONGLONG now_ms = GetTickCount64();
        if (!active || cursor_ || kind != Kind::Unknown) unknown_since_ = now_ms;
        f.no_camera_for_now = f.no_camera && !g_engine_missing && now_ms - unknown_since_ < kUnknownCameraMs;
        if (kind != Kind::Cinematic)
            if (auto z = zoom_fov()) f.zoom_fov = *z;
        // The weapon drawn view stands in for the on-foot (default) one, so the sensitivity profiles and the manual zoom
        // still apply with a weapon in hand. Set last: the views above that switch the gyro off reset view_id to 0.
        if (f.view_id == kWeaponDrawnView) f.base_view_id = 1;
        f.target = std::string(kind_name(kind)) + active_desc_;
        if (++frames_ % 600 == 0 && active)
            log("red: active camera fov %.2f, %s", active_.fov, f.target.c_str());
        return f;
    }

    // Keeps the pitch within the FPP camera's limits (the look node clamps to its own, the same +-80 in 2.50).
    void limit_turn(double& pitch, double& yaw) override {
        if (!sources_ok_) return;
        if (tpp_) {  // its pitch grows downwards
            float now = 0, lo = 0, hi = 0;
            if (!rd(tpp_ + kTppPitch, now) || !rd(tpp_ + kTppPitchMin, lo) || !rd(tpp_ + kTppPitchMax, hi)) return;
            if (pitch > 0) pitch = std::fmax(0.0, std::fmin(pitch, double(now) - lo));
            else pitch = std::fmin(0.0, std::fmax(pitch, double(now) - hi));
            return;
        }
        if (device_) {  // the game limits it too; here so that a turn never goes past the vertical
            float now = 0, lo = 0, hi = 0;
            if (!rd(feature_ + kFeaturePitch, now)) return;
            double least = -kDevicePitchLimit, most = kDevicePitchLimit;
            if (rd(device_ + kControlPitchMin, lo) && rd(device_ + kControlPitchMax, hi) && half_turn(lo) < half_turn(hi)) {
                least = std::fmax(least, half_turn(lo));
                most = std::fmin(most, half_turn(hi));
            }
            if (pitch > 0) pitch = std::fmax(0.0, std::fmin(pitch, most - now));
            else pitch = std::fmin(0.0, std::fmax(pitch, least - now));
            return;
        }
        if (chair_ && yaw != 0) {
            float now = 0, left = 0, right = 0;  // the yaw grows to the left: a right turn lowers it, down to `right`
            if (rd(look_ + kLookYaw, now) && rd(fpp_ + kFppYawMaxLeft, left) && rd(fpp_ + kFppYawMaxRight, right) &&
                left > 0 && left <= 180 && right < 0 && right >= -180 && !(left >= kFullCircle && right <= -kFullCircle)) {
                if (yaw > 0) yaw = std::fmax(0.0, std::fmin(yaw, double(now) - right));
                else yaw = std::fmin(0.0, std::fmax(yaw, double(now) - left));
            }
        } else if (seated_ && yaw != 0) {
            float now = 0;
            if (rd(look_ + kLookYaw, now)) {  // the yaw goes down to the right
                if (yaw > 0) yaw = std::fmax(0.0, std::fmin(yaw, double(now) + kLookYawLimit));
                else yaw = std::fmin(0.0, std::fmax(yaw, double(now) - kLookYawLimit));
            }
        }
        if (pitch == 0) return;
        float lo = -80, hi = 80;
        if (!rd(fpp_ + kFppPitchMin, lo) || !rd(fpp_ + kFppPitchMax, hi) || !(lo >= -90 && lo < 0 && hi > 0 && hi <= 90))
            lo = -80, hi = 80;
        const double now = look_pitch();
        if (pitch > 0) pitch = std::fmax(0.0, std::fmin(pitch, hi - now));
        else pitch = std::fmin(0.0, std::fmax(pitch, lo - now));
    }

    bool apply(double pitch, double yaw) override {
        if (!sources_ok_) return false;
        if (tpp_) return apply_tpp(pitch, yaw);
        if (device_) return apply_device(pitch, yaw);
        if (chair_ && node_frozen_) return true;  // the turn is dropped (note_node)
        bool ok = true;
        if (yaw != 0 && (seated_ || chair_)) {
            float y = 0;
            ok = rd(look_ + kLookYaw, y);
            if (ok) {
                y = chair_ ? float(half_turn(y - yaw)) : float(y - yaw);
                ok = store(look_ + kLookYaw, &y, sizeof y);
                if (ok) last_yaw_ = y;  // the recentring check compares the next frame against our write
            }
        } else if (yaw != 0) {
            float q[4];
            ok = rd(body_ + kBodyOrientation, q);
            if (ok) {
                // A turn to the right is a negative rotation about Z (up), applied in world space.
                const double half = -yaw * kPi / 360, s = sin(half), c = cos(half);
                double r[4] = {c * q[0] - s * q[1], c * q[1] + s * q[0], c * q[2] + s * q[3], c * q[3] - s * q[2]};
                const double n = sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
                const float out[4] = {float(r[0] / n), float(r[1] / n), float(r[2] / n), float(r[3] / n)};
                ok = n > 0.5 && store(body_ + kBodyOrientation, out, sizeof out);
            }
        }
        if (pitch != 0 && ok) {
            const float p = float(look_pitch() + pitch);
            ok = store(look_ + kLookPitch, &p, sizeof p);
        }
        if (ok) note_own_turn(fabs(yaw) + fabs(pitch));
        return ok;
    }

    // No angles for the core's stick fallback: the sources written are checked here every frame (resolve_sources),
    // and where they aren't found the fallback runs blind anyway. With angles, the frames right after GyroLib's panel
    // closed (the camera data not updated yet) counted as undone writes and moved the on-foot view to the stick for
    // good (MODLOG 2026-11-04).
    bool view_angles(double& /*pitch*/, double& /*yaw*/, uintptr_t& /*camera*/) override { return false; }

    // Only the mouse cursor tells menus apart for now.
    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (cursor_) return "view=menu (cursor)";
        if (overlay_) return std::string("view=") + overlay_ + " (gyro off)";
        return std::string("view=") + kind_name(kind_) + active_desc_ +
               (!sources_ok_ ? (fpp_ || tpp_ || device_ ? " (gyro off: " + sources_why_ + ")" : std::string(" (gyro as right stick)"))
                : tpp_      ? std::string(" (aiming: camera yaw + pitch)")
                : device_   ? std::string(" (device yaw + pitch)")
                : other_    ? std::string(" (state not known: look yaw + pitch)")
                : chair_    ? std::string(" (chair: look yaw + pitch)")
                : seated_   ? std::string(" (seated: look yaw + pitch)")
                            : std::string(" (body yaw + look pitch)"));
    }

private:
    // The camera system, kept while the game instance stays the same and the object is still a gameCameraSystem;
    // otherwise looked up again among the game's systems (a few hundred objects, too many to walk every frame).
    uintptr_t camera_system() {
        const uintptr_t gi = game_instance();
        if (gi && gi == cached_gi_ && cached_camera_system_ && class_hash(cached_camera_system_) == h("gameCameraSystem"))
            return cached_camera_system_;
        cached_gi_ = gi;
        cached_camera_system_ = gi ? game_system(h("gameCameraSystem")) : 0;
        return cached_camera_system_;
    }

    // The wheel or pop-up open over the game (kOverlayFlags), null if none or while that can't be read.
    const char* open_overlay() {
        bool have = cached_gi_ && cached_gi_ == boards_gi_;
        for (size_t i = 0; have && i < std::size(kOverlayBoards); ++i) {
            uint64_t name = 0;
            have = boards_[i] && rd(boards_[i] + kBoardName, name) && name == kOverlayBoards[i];
        }
        if (!have && (cached_gi_ != boards_gi_ || --boards_retry_ <= 0)) {
            boards_gi_ = cached_gi_;
            boards_retry_ = kBoardRetryFrames;
            for (uintptr_t& b : boards_) b = 0;
            if (const uintptr_t system = game_system(h("gameBlackboardSystem")))
                each_handle(system + kSystemBlackboards, 1024, [&](uintptr_t board) {
                    uint64_t name = 0;
                    if (!rd(board + kBoardName, name)) return;
                    for (size_t i = 0; i < std::size(kOverlayBoards); ++i)
                        if (name == kOverlayBoards[i]) boards_[i] = board;
                });
        }
        for (size_t i = 0; i < std::size(kOverlayBoards); ++i) {
            uint64_t name = 0, fields[kMaxBoardFields];
            struct { uint64_t type, value[2]; } values[kMaxBoardFields];
            uint32_t count = 0;
            if (!boards_[i] || !rd(boards_[i] + kBoardName, name) || name != kOverlayBoards[i] ||
                !rd(boards_[i] + kBoardFields + 12, count) || !count || count > kMaxBoardFields ||
                !copy(fields, rdp(boards_[i] + kBoardFields), count * sizeof fields[0]) ||
                !copy(values, rdp(boards_[i] + kBoardValues), count * sizeof values[0]))
                continue;
            for (const OverlayFlag& flag : kOverlayFlags) {
                if (flag.board != i) continue;
                for (uint32_t k = 0; k < count; ++k)
                    if (fields[k] == flag.field && (values[k].type & 1) && uint8_t(values[k].value[0]) == 1) return flag.name;
            }
        }
        return nullptr;
    }

    // The Basilisk.
    static bool is_tank(uintptr_t vehicle) { return vehicle && is_a(vehicle, h("vehicleTankBaseObject")); }

    // Seated with a weapon out: two FPP camera values (not reflected) that are 10 / 50 while driving and 0 with a
    // weapon drawn in the seat (sound-cued sampling, confirmed in game; MODLOG 2026-11-04).
    static bool seated_weapon_drawn(uintptr_t fpp) {
        float a = 1, b = 1;
        return rd(fpp + kFppSeatedCombatA, a) && rd(fpp + kFppSeatedCombatB, b) && a == 0 && b == 0;
    }

    // The vehicles' third-person camera: "" when it can be written, else why not. Whether a weapon is drawn is read from the
    // player's own (first-person) camera, which keeps those values up to date meanwhile.
    std::string resolve_tpp() {
        const uintptr_t owner = owner_of(tpp_);
        if (!is_a(owner, h("PlayerPuppet"))) return "not the player's camera";
        if (owner != tpp_owner_ || class_hash(tpp_player_camera_) != h("gameFPPCameraComponent")) {
            tpp_player_camera_ = 0;
            tpp_owner_ = owner;
            each_handle(owner + kEntityComponents, 2048, [&](uintptr_t c) {
                if (!tpp_player_camera_ && class_hash(c) == h("gameFPPCameraComponent")) tpp_player_camera_ = c;
            });
        }
        uint32_t seated = 0;
        if (!tpp_player_camera_ || !rd(tpp_player_camera_ + kFppSeated, seated)) return "the weapon state can't be read";
        tpp_tank_ = is_tank(rdp(tpp_ + kTppVehicle));
        if (seated != 1 || !(tpp_tank_ || seated_weapon_drawn(tpp_player_camera_))) return "no weapon drawn";
        float pitch = 0, yaw = 0, lo = 0, hi = 0, idle = 0, recentred = 0;
        if (!rd(tpp_ + kTppPitch, pitch) || !rd(tpp_ + kTppYaw, yaw) || !rd(tpp_ + kTppPitchMin, lo) ||
            !rd(tpp_ + kTppPitchMax, hi) || !rd(tpp_ + kTppIdleTime, idle) || !rd(tpp_ + kTppRecentred, recentred))
            return "the camera can't be read";
        if (!(lo >= -90 && lo < hi && hi <= 90 && pitch >= lo - 1 && pitch <= hi + 1 && fabs(yaw) <= 181 && idle >= 0 &&
              recentred >= 0 && recentred <= 1))
            return "the camera's angles aren't where expected";
        // Once per camera, against the orientation the game made of them (a frame older than a stick turn at most).
        if (tpp_ != trusted_tpp_) {
            double camera_pitch, camera_yaw;
            angles(active_.q, camera_pitch, camera_yaw);
            if (!(fabs(camera_pitch + pitch) < 3)) return "the camera's pitch isn't where expected";
            trusted_tpp_ = tpp_;
        }
        return "";
    }

    // The gyro's turn, as the game adds the stick's. The game's recentring while driving stays, except while the player aims
    // with the gyro: with the aim button held, any turn restarts the time to the recentring; without it only a deliberate
    // one does, not the hands' tremor. The Basilisk always aims. Once the recentring is under way, the tremor isn't written either: it would shift the
    // view the game is bringing back.
    bool apply_tpp(double pitch, double yaw) {
        uint8_t back = 0, ending = 0;
        float p = 0, y = 0, aiming = 0, idle = 0, delay = 0;
        if (!rd(tpp_ + kTppLookBack, back) || !rd(tpp_ + kTppLookBackEnding, ending) || !rd(tpp_ + kTppPitch, p) ||
            !rd(tpp_ + kTppYaw, y) || !rd(tpp_ + kTppAiming, aiming) || !rd(tpp_ + kTppIdleTime, idle))
            return false;
        if (back || ending) return true;  // looking back: the turn is dropped
        // The net turn of the last moments (a tremor cancels itself out).
        const ULONGLONG now = GetTickCount64();
        const double fade = exp(-double(now - tpp_turned_at_) / kTppTurnFadeMs);
        tpp_turned_at_ = now;
        tpp_turn_[0] = tpp_turn_[0] * fade + pitch;
        tpp_turn_[1] = tpp_turn_[1] * fade + yaw;
        if (aiming > 0 || tpp_tank_ || hypot(tpp_turn_[0], tpp_turn_[1]) >= kTppDeliberateTurn) {
            const float zero = 0;
            if (!store(tpp_ + kTppIdleTime, &zero, sizeof zero) || !store(tpp_ + kTppRecentred, &zero, sizeof zero)) return false;
        } else {
            const uintptr_t vehicle = rdp(tpp_ + kTppVehicle);
            if (!rd(vehicle + kVehicleRecentreDelay, delay) || !(delay > 0 && delay <= 60)) delay = kTppRecentreDelay;
            if (idle >= delay) return true;
        }
        p = float(p - pitch);
        y = float(half_turn(y - yaw));
        const bool ok = (pitch == 0 || store(tpp_ + kTppPitch, &p, sizeof p)) && (yaw == 0 || store(tpp_ + kTppYaw, &y, sizeof y));
        if (ok) note_own_turn(fabs(yaw) + fabs(pitch));
        return ok;
    }

    // The camera control of the device the player controls now (constants above), 0 if none.
    uintptr_t controlled_device() const {
        for (const Candidate& c : candidates_) {
            if (c.cls != h("gameFPPCameraComponent") || !c.owner) continue;
            const uintptr_t control = rdp(c.owner + kPlayerDeviceControl);
            if (control && class_hash(control) == h("gameDeviceCameraControlComponent") &&
                rdp(control + kControlPlayer) == c.owner)
                return control;
        }
        return 0;
    }

    // The controlled device's yaw and pitch: "" when they can be written, else why not.
    std::string resolve_device() {
        feature_ = rdp(device_ + kControlFeature);
        if (!feature_ || class_hash(feature_) != h("animAnimFeature_DeviceCameraControlled")) return "its angles aren't there";
        float yaw = 0, pitch = 0;
        if (!rd(feature_ + kFeatureYaw, yaw) || !rd(feature_ + kFeaturePitch, pitch)) return "its angles can't be read";
        if (!(fabs(yaw) <= 361 && fabs(pitch) <= 91)) return "its angles aren't where expected";
        return "";
    }

    bool apply_device(double pitch, double yaw) {
        float now[2];  // yaw, pitch
        if (!rd(feature_ + kFeatureYaw, now)) return false;
        const float out[2] = {float(half_turn(now[0] - yaw)), float(now[1] + pitch)};
        if (!store(feature_ + kFeatureYaw, out, sizeof out)) return false;
        note_own_turn(fabs(yaw) + fabs(pitch));
        return true;
    }

    // Keeps the game's timer for recentring the seated look (constants above) from running out. Only while the values look
    // like that timer.
    void hold_recentre() {
        float speed = 0, delay = 0, idle = 0;
        const bool ok = rd(fpp_ + kFppRecentreSpeed, speed) && rd(fpp_ + kFppRecentreDelay, delay) &&
                        rd(fpp_ + kFppIdleTime, idle) && speed >= 0 && speed <= 1000 && delay > 0 && delay <= 60 && idle >= 0 &&
                        idle < 1e6f;
        const float zero = 0;
        const bool held = ok && (idle == 0 || store(fpp_ + kFppIdleTime, &zero, sizeof zero));
        const int state = held ? 1 : 0;
        if (state == recentre_held_) return;
        recentre_held_ = state;
        if (held) log("red: seated aim: the game's recentring held off (speed %.1f after %.1f s without input)", speed, delay);
        else log("red: seated aim: the game's recentring timer isn't where expected (%.2f %.2f %.2f)", speed, delay, idle);
    }

    // Finds the player's weapon slot (constants above): the entSlotComponent whose +0x07C and +0x0AC agree, cached per
    // player entity and re-checked by class every frame. False when it can't be found or read now.
    bool weapon_slot_state(int& state) {
        if (!fpp_owner_) {
            slot_ = slot_owner_ = 0;
            return false;
        }
        if (fpp_owner_ != slot_owner_ || class_hash(slot_) != h("entSlotComponent")) {
            slot_ = 0;
            slot_owner_ = fpp_owner_;
            each_handle(fpp_owner_ + kEntityComponents, 2048, [&](uintptr_t c) {
                if (slot_ || class_hash(c) != h("entSlotComponent")) return;
                int a = 0, b = 0;
                if (rd(c + kWeaponSlotState, a) && rd(c + kWeaponSlotStateMirror, b) && a - b == 1 &&
                    a >= kWeaponSlotEmpty && a <= kWeaponSlotHighest)
                    slot_ = c;
            });
        }
        if (!slot_) return false;
        int a = 0, b = 0;
        if (!rd(slot_ + kWeaponSlotState, a) || !rd(slot_ + kWeaponSlotStateMirror, b)) return false;
        if (a - b != 1 || a < kWeaponSlotEmpty || a > kWeaponSlotHighest) return false;
        state = a;
        return true;
    }

    // On foot with a weapon in hand (3 = nothing in hand, 4 = one weapon, 5 = two). Logged when it changes, including
    // losing the slot; false while it can't be read, so the on-foot view is kept.
    bool on_foot_weapon_drawn() {
        int state = 0;
        const bool readable = weapon_slot_state(state);
        const bool drawn = readable && state != kWeaponSlotEmpty;
        if (drawn != weapon_drawn_ || readable != weapon_readable_) {
            if (readable)
                log("red: on foot, weapon %s (%d): %s", drawn ? "drawn" : "holstered", state,
                    drawn ? "weapon drawn view" : "on foot view");
            else
                log("red: on foot, the weapon slot can't be read: on foot view");
            weapon_drawn_ = drawn;
            weapon_readable_ = readable;
        }
        return drawn;
    }

    float look_pitch() const {
        float p = 0;
        return rd(look_ + kLookPitch, p) ? p : 0;
    }

    // The turn written in the last kOwnTurnWindowMs, in 10 ms buckets (an upper bound of how far the active camera's
    // copy can trail the component it copies because of our own writes).
    void note_own_turn(double degrees) {
        const ULONGLONG slot = GetTickCount64() / 10;
        if (own_turn_slot_[slot % kOwnTurnSlots] != slot) {
            own_turn_slot_[slot % kOwnTurnSlots] = slot;
            own_turn_[slot % kOwnTurnSlots] = 0;
        }
        own_turn_[slot % kOwnTurnSlots] += degrees;
    }
    double own_turn() const {
        const ULONGLONG slot = GetTickCount64() / 10;
        double sum = 0;
        for (size_t i = 0; i < kOwnTurnSlots; ++i)
            if (own_turn_slot_[i] + kOwnTurnSlots > slot) sum += own_turn_[i];
        return sum;
    }

    // Finds and checks the on-foot view's sources (constants above); "" when both can be written, else why not.
    std::string resolve_sources() {
        body_ = look_ = 0;
        seated_ = chair_ = other_ = false;
        if (!fpp_ || !is_a(fpp_owner_, h("PlayerPuppet"))) return "no player FPP camera";
        // Yaw: the mover's body orientation.
        if (fpp_owner_ != mover_owner_ || class_hash(mover_) != h("moveComponent")) {
            mover_ = 0;
            mover_owner_ = fpp_owner_;
            each_handle(fpp_owner_ + kEntityComponents, 2048, [&](uintptr_t c) {
                if (!mover_ && class_hash(c) == h("moveComponent")) mover_ = c;
            });
        }
        if (!mover_) return "no moveComponent";
        uint32_t mode = 0;
        uint8_t mover_on = 0;
        uint32_t follows = 0, seated = 0, look_driven = 0;
        if (!rd(mover_ + kMoverBodyFollowsInput, follows) || !rd(fpp_ + kFppSeated, seated) ||
            !rd(fpp_ + kFppLookDriven, look_driven))
            return "the state can't be read";
        const uintptr_t look = look_node();
        note_state(follows, seated, look_driven, look);
        // On foot (1, 0) and in a vehicle seat (0, 1) are known; all else is written like the chair.
        const bool known = follows <= 1 && seated <= 1 && follows != seated;
        chair_ = !known;
        other_ = chair_ && !(follows == 0 && seated == 0 && look_driven == 1);
        seated_ = known && seated != 0;
        if (!look) return "no animation graph";
        if (chair_) {
            float limits[4] = {};
            if (!rd(fpp_ + kFppPitchMin, limits)) return "the view limits can't be read";
            if (other_ && !(limits[2] > 0 && limits[2] <= 180 && limits[3] < 0 && limits[3] >= -180))
                return "state not known, and the look yaw is locked";
            // Sitting down on a chair or getting up: the limits ramp; written only once they have held still a while. In
            // the chase the limits ramp too (drawing a weapon), but the camera follows the look node meanwhile.
            const ULONGLONG now = GetTickCount64();
            if (memcmp(limits, chair_limits_, sizeof limits) != 0) {
                memcpy(chair_limits_, limits, sizeof limits);
                chair_limits_since_ = now;
            }
            if (!other_ && now - chair_limits_since_ < kChairSettleMs) return "sitting down or getting up";
            float yaw = 0, yaw_extra = 0, yaw_total = 0, pitch = 0, pitch_extra = 0, pitch_total = 0, yaw_out = 0, pitch_out = 0;
            if (!rd(look + kLookYaw, yaw) || !rd(look + kLookYawExtra, yaw_extra) || !rd(look + kLookYawTotal, yaw_total) ||
                !rd(look + kLookPitch, pitch) || !rd(look + kLookPitchExtra, pitch_extra) ||
                !rd(look + kLookPitchTotal, pitch_total) || !rd(fpp_ + kFppYawOut, yaw_out) ||
                !rd(fpp_ + kFppPitchOut, pitch_out))
                return "the look node can't be read";
            if (!(fabs(yaw) <= 181 && fabs(pitch) <= 90)) return "the look node isn't where expected";
            // The game's own values (unaffected by our write): the camera follows the look node.
            if (fabs(half_turn(yaw_total - yaw_out)) < kFollowTolerance && fabs(pitch_total - pitch_out) < kFollowTolerance)
                followed_at_ = now;
            else if (!sources_ok_ || now - followed_at_ >= kFollowGraceMs)
                return "the camera doesn't follow the look node now";
            note_node(look, yaw, yaw_extra, yaw_total, pitch, pitch_extra, pitch_total);
            look_ = look;
            return "";
        }
        if (seated_) {
            float yaw = 0, extra = 0, total = 0, out = 0;
            if (!rd(look + kLookYaw, yaw) || !rd(look + kLookYawExtra, extra) || !rd(look + kLookYawTotal, total) ||
                !rd(fpp_ + kFppYawOut, out))
                return "the look node can't be read";
            if (!(fabs(yaw) <= kLookYawLimit + 1)) return "the look yaw is out of range";
            if (look != trusted_seated_look_) {
                if (!(fabs(yaw + extra - total) < 0.05f && fabs(total - out) < 10)) return "the look yaw isn't where expected";
                trusted_seated_look_ = look;
            }
            if (const std::string why = check_look_pitch(look); !why.empty()) return why;
            look_ = look;
            return "";
        }
        if (!rd(mover_ + kMoverMode, mode) || !rd(mover_ + kMoverActive, mover_on) || !mode || !mover_on)
            return "the mover doesn't take the body orientation now";
        const uintptr_t body = rdp(mover_ + kMoverBody);
        float q[4];
        if (!body || !rd(body + kBodyOrientation, q)) return "no body orientation";
        // The value checks run once per object found: right after our own write the camera (and the FPP pitch below)
        // still hold last frame's view, so checking them every frame failed on every frame we turned the view and
        // flipped between this and the stick each frame. Once trusted, only the structure is checked.
        double body_pitch, body_yaw, cam_pitch, cam_yaw;
        angles(q, body_pitch, body_yaw);
        const double n = double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3];
        if (!(fabs(n - 1) < 0.01) || fabs(body_pitch) > 1) return "the body orientation isn't a heading";
        if (body != trusted_body_) {
            angles(active_.q, cam_pitch, cam_yaw);
            double dyaw = fmod(fabs(body_yaw - cam_yaw), 360.0);
            if (dyaw > 180) dyaw = 360 - dyaw;
            if (dyaw > 5) return "the body doesn't face the camera's way";
            trusted_body_ = body;
        }
        if (const std::string why = check_look_pitch(look); !why.empty()) return why;
        body_ = body;
        look_ = look;
        return "";
    }

    // Whether the look node takes our writes: its totals (yaw + extra) move with them on the game's next frame. When they
    // stay behind (the game is paused), the writes not taken are undone and the turn dropped until the camera moves again,
    // or a new try after a while.
    void note_node(uintptr_t look, float yaw, float yaw_extra, float yaw_total, float pitch, float pitch_extra,
                   float pitch_total) {
        const ULONGLONG now = GetTickCount64();
        const float totals[2] = {yaw_total, pitch_total};
        const bool moved = look != node_ || memcmp(totals, node_totals_, sizeof totals) != 0;
        node_ = look;
        memcpy(node_totals_, totals, sizeof totals);
        if (node_frozen_) {
            if (!moved && memcmp(active_.q, frozen_q_, sizeof frozen_q_) == 0 && now - node_since_ < kNodeRetryMs) return;
            node_frozen_ = false;
            node_since_ = now;
            return;
        }
        if (moved || (fabs(half_turn(yaw + yaw_extra - yaw_total)) < kNodeLag &&
                      fabs(pitch + pitch_extra - pitch_total) < kNodeLag)) {
            node_since_ = now;
            return;
        }
        if (now - node_since_ < kNodeFrozenMs) return;
        const float y = float(half_turn(yaw_total - yaw_extra)), p = pitch_total - pitch_extra;
        store(look + kLookYaw, &y, sizeof y);
        store(look + kLookPitch, &p, sizeof p);
        node_frozen_ = true;
        node_since_ = now;
        memcpy(frozen_q_, active_.q, sizeof frozen_q_);
        if (frozen_logs_ < 20) {
            ++frozen_logs_;
            log("red: the look node doesn't take the turn (game paused?): turn dropped (yaw %.1f of %.1f, pitch %.1f of %.1f)",
                yaw_total, yaw + yaw_extra, pitch_total, pitch + pitch_extra);
        }
    }

    static double half_turn(double degrees) { return std::remainder(degrees, 360.0); }  // -180 to 180

    // Logs the first-person state's flags when they change, so that a user's log tells which state a scene is in.
    void note_state(uint32_t follows, uint32_t seated, uint32_t look_driven, uintptr_t look) {
        const uint32_t now[3] = {follows, seated, look_driven};
        if (memcmp(now, state_, sizeof now) == 0) return;
        memcpy(state_, now, sizeof now);
        if (state_logs_ >= 200) return;
        ++state_logs_;
        float limits[4] = {}, a = 0, b = 0, fov = 0;
        rd(fpp_ + kFppPitchMin, limits);
        rd(fpp_ + kFppSeatedCombatA, a);
        rd(fpp_ + kFppSeatedCombatB, b);
        if (look) rd(look + kLookFov, fov);
        log("red: first-person state: body follows input %u, vehicle seat %u, look driven %u | limits pitch %.1f/%.1f yaw "
            "%.1f/%.1f | +0x454 %.1f +0x460 %.1f | look node fov %.2f, camera %.2f",
            follows, seated, look_driven, limits[0], limits[1], limits[2], limits[3], a, b, fov, active_.fov);
    }

    // The look node's state in the player's animation graph (path above), 0 if not there.
    uintptr_t look_node() const {
        const uintptr_t animated = rdp(fpp_ + kFppAnimated);
        const uintptr_t camera_animated = animated && is_a(animated, h("entAnimatedComponent"))
                                              ? rdp(animated + kAnimatedCamera) : 0;
        if (!camera_animated || !is_a(camera_animated, h("entAnimatedComponent"))) return 0;
        const uintptr_t graph = rdp(camera_animated + kAnimatedGraph);
        const uintptr_t vars = graph ? rdp(graph + kGraphVariables) : 0;
        const uintptr_t base = vars ? rdp(vars) : 0;
        return base ? base + kLookState : 0;
    }

    // The look node's pitch: readable, in range and (once per node) matching the camera; "" when it can be written.
    std::string check_look_pitch(uintptr_t look) {
        float fov = 0, pitch = 0, extra = 0, total = 0, out = 0;
        if (!rd(look + kLookFov, fov) || !rd(look + kLookPitch, pitch) || !rd(look + kLookPitchExtra, extra) ||
            !rd(look + kLookPitchTotal, total) || !rd(fpp_ + kFppPitchOut, out))
            return "the look node can't be read";
        if (!(pitch >= -90 && pitch <= 90)) return "the look pitch is out of range";
        if (look != trusted_look_) {
            if (!(fabs(fov - active_.fov) < 0.5f && fabs(pitch - out) < 2 && fabs(pitch + extra - total) < 0.05f))
                return "the look node isn't where expected";
            trusted_look_ = look;
        }
        return "";
    }

    // Finds the camera components: references in the camera system (pointers, handles and arrays of handles) and the
    // player's own components. Logged when the set changes.
    void scan() {
        std::vector<Candidate> found;
        const auto consider = [&](uintptr_t p, const std::string& from) {
            if (!p || !is_a(p, h("entBaseCameraComponent"))) return;
            for (const Candidate& c : found)
                if (c.component == p) return;
            Candidate c{p, class_hash(p), owner_of(p), 0, from};
            c.owner_cls = class_hash(c.owner);
            found.push_back(c);
        };
        const auto scan_object = [&](uintptr_t obj, uintptr_t size, const char* what) {
            char from[64];
            for (uintptr_t off = 0x40; off + 8 <= size; off += 8) {
                snprintf(from, sizeof from, "%s+0x%llx", what, static_cast<unsigned long long>(off));
                consider(rdp(obj + off), from);
                each_handle(obj + off, 256, [&](uintptr_t e) { consider(e, std::string(from) + "[]"); });
            }
        };
        // The player first (a PlayerPuppet handle in the player system, then its components, an array of handles), so
        // its FPP camera comes first in the list; then the camera system's references.
        player_ = 0;
        if (const uintptr_t ps = game_system(h("gamePlayerSystem"))) {
            for (uintptr_t off = 0x48; off + 8 <= kPlayerSystemSize && !player_; off += 8)
                if (const uintptr_t p = rdp(ps + off); p && is_a(p, h("PlayerPuppet"))) player_ = p;
        }
        if (player_) scan_object(player_, kEntitySize, "player");
        scan_object(camera_system_, kCameraSystemSize, "camera system");

        bool changed = found.size() != candidates_.size();
        for (size_t i = 0; !changed && i < found.size(); ++i) changed = found[i].component != candidates_[i].component;
        if (changed) {
            log("red: %zu camera component(s)%s", found.size(), player_ ? "" : " (no player)");
            for (const Candidate& c : found)
                log("red:   %s at %s, owner %s, from %s", describe_class(c.cls).c_str(), mem::module_offset(c.component).c_str(),
                    c.owner ? describe_class(c.owner_cls).c_str() : "none", c.from.c_str());
        }
        candidates_ = std::move(found);
    }

    // The offset where a component of this class stores the orientation the active camera data copies, learnt by
    // matching (16-byte aligned quaternions in the component); 0 = not found.
    // An offset is kept only once it has matched while the view's heading swept kLearnSweep degrees: the component's
    // local orientation (entIPlacedComponent.localTransform, +0xD0 in the FPP camera, relative to the player) equals the
    // world one (+0xF0) whenever the player faces heading 0, and a first build that kept the first match learnt +0xD0
    // for good on such a frame, so the on-foot view read as a cinematic (gyro off) at every other heading. Until one
    // is kept, every offset that matches this frame counts.
    // The FPP camera learns only on foot: seated, the body follows the vehicle and the head turns, so in a vehicle facing
    // heading 0 the local orientation would follow a head turn as the world one does.
    // A kept offset that stops matching is replaced by another that matches through the same sweep (logged), so a
    // wrong one can't stay for the session; until then the camera doesn't match (no provisional matches once kept).
    static constexpr double kLearnSweep = 10;
    struct Learning {
        uintptr_t off;
        double last_yaw;     // the heading at the last match
        double heading = 0;  // unwrapped, relative to the first match
        double lo = 0, hi = 0;
    };
    uintptr_t orientation_offset(const Candidate& c, bool matched_last_frame = false) {
        // Known for the vehicles' third-person camera. Learning took its local or parent orientation (+0xD0, +0xF0), which
        // only match while it looks straight ahead: the view read as a cinematic everywhere else.
        if (c.cls == h("vehicleTPPCameraComponent")) {
            float q[4];
            const double least = matched_last_frame ? std::fmin(kContinueDot, dot_within(kContinueDegrees + own_turn())) : kSameDot;
            return rd(c.component + kTppOrientation, q) && same_orientation(q, active_.q, least) ? kTppOrientation : 0;
        }
        uintptr_t kept_off = 0;
        if (const auto it = orientation_at_.find(c.cls); it != orientation_at_.end()) {
            float q[4];
            if (it->second && rd(c.component + it->second, q) &&
                same_orientation(q, active_.q,
                                 matched_last_frame ? std::fmin(kContinueDot, dot_within(kContinueDegrees + own_turn()))
                                                    : kSameDot)) {
                if (const auto l = learning_.find(c.cls); l != learning_.end()) learning_.erase(l);
                return it->second;
            }
            kept_off = it->second;
        }
        bool may_learn = true;
        if (c.cls == h("gameFPPCameraComponent")) {
            uint32_t seated = 1;
            may_learn = rd(c.component + kFppSeated, seated) && seated == 0;
        }
        const uintptr_t found = learn(c, kept_off, may_learn);
        if (!kept_off) return found;  // not kept yet: any match counts
        if (const auto it = orientation_at_.find(c.cls); it != orientation_at_.end() && it->second != kept_off)
            return it->second;  // replaced this frame
        return 0;
    }

    // Matches the component's quaternions against the active camera (skipping `skip`) and tracks the heading each
    // matching offset has followed; one that has swept kLearnSweep degrees becomes the class's offset. Returns the
    // first offset that matched this frame, 0 if none.
    uintptr_t learn(const Candidate& c, uintptr_t skip, bool may_learn) {
        double pitch, yaw;
        angles(active_.q, pitch, yaw);
        std::vector<Learning>& learning = learning_[c.cls];
        std::vector<Learning> kept;
        uintptr_t first = 0;
        for (uintptr_t off = 0x90; off + 16 <= kComponentSize; off += 0x10) {
            if (off == skip) continue;
            float q[4];
            if (!rd(c.component + off, q)) break;
            const double n = double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3];
            const Learning* was = nullptr;
            for (const Learning& l : learning)
                if (l.off == off) was = &l;
            if (!(fabs(n - 1.0) < 0.01 && same_orientation(q, active_.q, was ? kContinueDot : kSameDot))) continue;
            if (!first) first = off;
            if (!may_learn) continue;  // the sweep starts again once allowed
            Learning l = was ? *was : Learning{off, yaw};
            double step = fmod(yaw - l.last_yaw, 360.0);
            if (step > 180) step -= 360;
            if (step < -180) step += 360;
            l.last_yaw = yaw;
            l.heading += step;
            l.lo = std::fmin(l.lo, l.heading);
            l.hi = std::fmax(l.hi, l.heading);
            if (l.hi - l.lo >= kLearnSweep) {
                orientation_at_[c.cls] = off;
                learning_.erase(c.cls);
                if (skip)
                    log("red: %s keeps the active camera's orientation at +0x%llx now (matched over a %.0f degree turn; "
                        "+0x%llx stopped matching)", describe_class(c.cls).c_str(), static_cast<unsigned long long>(off),
                        l.hi - l.lo, static_cast<unsigned long long>(skip));
                else
                    log("red: %s keeps the active camera's orientation at +0x%llx (matched over a %.0f degree turn)",
                        describe_class(c.cls).c_str(), static_cast<unsigned long long>(off), l.hi - l.lo);
                return off;
            }
            kept.push_back(l);
        }
        learning = std::move(kept);
        return first;
    }

    // The current and unzoomed FOV for GyroLib's zoom compensation: the active camera data's FOV and the active camera
    // component's own (entBaseCameraComponent.fov). Both are reported as vertical (not verified against the rendered
    // view: the 70-100 FOV setting is not one of them; 80 gives 60 and 90 gives 69). Changes are logged (a few).
    std::optional<ZoomFov> zoom_fov() {
        float reference = 0;
        if (!matched_ || !rd(matched_ + kComponentFov, reference)) return std::nullopt;
        float zoom = 1;
        if (!rd(camera_system_ + kCameraZoom, zoom) || !(zoom >= 1 && zoom <= 100)) zoom = 1;
        const double current = atan(tan(active_.fov * kPi / 360) / zoom) * 360 / kPi;
        if (!fov::is_valid(current) || !fov::is_valid(reference)) return std::nullopt;
        if ((fabs(current - logged_fov_) > 2 || fabs(reference - logged_reference_) > 0.05) && fov_logs_ < 200) {
            ++fov_logs_;
            log("red: FOV %.2f (camera %.2f, zoom x%.2f; unzoomed %.2f)", current, double(active_.fov), double(zoom),
                double(reference));
            logged_fov_ = current;
            logged_reference_ = reference;
        }
        return ZoomFov{current, reference};
    }

    // Which camera is active, by matching its orientation; the scan runs every second and whenever nothing matches.
    Kind classify() {
        if (!scanned_ || frames_ - last_scan_ >= (matched_ ? 60u : 30u)) {
            scan();
            scanned_ = true;
            last_scan_ = frames_;
        }
        device_ = controlled_device();
        if (device_) {
            const uintptr_t camera = rdp(device_ + kControlCamera);
            float q[4];
            const double least =
                camera == matched_ ? std::fmin(kContinueDot, dot_within(kContinueDegrees + own_turn())) : kSameDot;
            if (camera && is_a(camera, h("entBaseCameraComponent")) && rd(camera + kComponentOrientation, q) &&
                same_orientation(q, active_.q, least)) {
                matched_ = camera;
                fpp_ = fpp_owner_ = tpp_ = 0;
                active_desc_ = " (" + describe_class(class_hash(rdp(device_ + kControlOwner))) + ")";
                return Kind::Device;
            }
            device_ = 0;
        }
        const Candidate* hit = nullptr;
        bool vehicle_camera = false;
        for (const Candidate& c : candidates_) {
            // Unverified: a vehicle camera may also be listed while the player is on foot; the log will tell.
            if (c.owner && is_a(c.owner, h("vehicleBaseObject"))) vehicle_camera = true;
            // Cameras that look the same way all match: the first one wins, and the player's are listed first.
            if (!hit && orientation_offset(c, c.component == matched_)) hit = &c;
        }
        matched_ = hit ? hit->component : 0;
        const bool fpp = hit && hit->cls == h("gameFPPCameraComponent");
        fpp_ = fpp ? hit->component : 0;
        fpp_owner_ = fpp ? hit->owner : 0;
        tpp_ = hit && hit->cls == h("vehicleTPPCameraComponent") ? hit->component : 0;
        if (!hit) {
            active_desc_.clear();
            // Until some camera has matched once, an unmatched one is more likely a missing scan than a cinematic.
            return orientation_at_.empty() ? Kind::Unknown : Kind::Cinematic;
        }
        active_desc_ = " (" + describe_class(hit->cls) + (hit->owner ? " on " + describe_class(hit->owner_cls) : "") + ")";
        const auto vehicle_kind = [&](uintptr_t vehicle) {
            return is_a(vehicle, h("vehicleBikeBaseObject")) ? Kind::Motorcycle : Kind::Car;
        };
        if (tpp_) return vehicle_kind(rdp(tpp_ + kTppVehicle));
        if (hit->cls == h("gameFPPCameraComponent")) {
            if (!vehicle_camera) return Kind::OnFoot;
            // First person in a vehicle: the vehicle whose camera is listed.
            for (const Candidate& c : candidates_)
                if (c.owner && is_a(c.owner, h("vehicleBaseObject"))) return vehicle_kind(c.owner);
        }
        return Kind::Cinematic;
    }

    bool cursor_ = false;
    double logged_fov_ = 0, logged_reference_ = 0;
    int fov_logs_ = 0;
    bool have_active_ = false;
    ActiveCamera active_{};
    uintptr_t camera_system_ = 0, player_ = 0, matched_ = 0;
    uintptr_t cached_gi_ = 0, cached_camera_system_ = 0;
    std::vector<Candidate> candidates_;
    std::unordered_map<uint64_t, uintptr_t> orientation_at_;  // class hash -> offset of its world orientation
    std::unordered_map<uint64_t, std::vector<Learning>> learning_;  // offsets matching so far, per class not learnt yet
    Kind kind_ = Kind::Unknown;
    std::string active_desc_;
    uint64_t frames_ = 0, last_scan_ = 0;
    static constexpr size_t kOwnTurnSlots = kOwnTurnWindowMs / 10;
    ULONGLONG own_turn_slot_[kOwnTurnSlots] = {};
    double own_turn_[kOwnTurnSlots] = {};
    bool scanned_ = false;
    // The on-foot sources: the active FPP camera and its owner, the player's mover, the body and the look node state.
    uintptr_t fpp_ = 0, fpp_owner_ = 0, mover_ = 0, mover_owner_ = 0, body_ = 0, look_ = 0;
    uintptr_t trusted_body_ = 0, trusted_look_ = 0, trusted_seated_look_ = 0;
    // The vehicles' third-person camera while active, its player and that player's own camera (resolve_tpp).
    uintptr_t tpp_ = 0, tpp_owner_ = 0, tpp_player_camera_ = 0, trusted_tpp_ = 0;
    uintptr_t device_ = 0, feature_ = 0;  // the controlled device's camera control while its camera is active, and its angles
    double tpp_turn_[2] = {};  // apply_tpp: the recent net turn, pitch and yaw
    ULONGLONG tpp_turned_at_ = 0;
    uintptr_t slot_ = 0, slot_owner_ = 0;                  // the player's weapon slot (weapon_slot_state)
    bool weapon_drawn_ = false, weapon_readable_ = false;  // on foot: the weapon state last logged
    bool logged_drawn_ = false, logged_tank_ = false;
    bool tpp_tank_ = false;  // resolve_tpp: the vehicle is the Basilisk
    int nudge_frames_ = 0, nudge_cooldown_ = 0, recentre_logs_ = 0;
    ULONGLONG unknown_since_ = 0;  // read_frame: since when a camera is active that isn't recognised
    int recentre_held_ = -1;  // hold_recentre: the last result logged
    float last_yaw_ = 0;
    bool have_last_yaw_ = false;
    bool seated_ = false;  // seated in a vehicle in first person: the look node turns the head  // sources whose values matched the camera once
    bool chair_ = false;   // sitting on a chair: the look node turns the head within the FPP camera's limits
    bool other_ = false;   // with chair_: a state not known, written like the chair
    ULONGLONG followed_at_ = 0;  // on the chair: when the camera last matched the look node
    uintptr_t node_ = 0;         // note_node: the look node, its totals and since when they haven't taken our writes
    float node_totals_[2] = {};
    ULONGLONG node_since_ = 0;
    bool node_frozen_ = false;
    float frozen_q_[4] = {};  // the camera's orientation then
    int frozen_logs_ = 0;
    uint32_t state_[3] = {~0u, ~0u, ~0u};  // the state's flags last logged (note_state)
    int state_logs_ = 0;
    float chair_limits_[4] = {};
    ULONGLONG chair_limits_since_ = 0;
    bool sources_ok_ = false;
    uintptr_t boards_[std::size(kOverlayBoards)] = {}, boards_gi_ = 0;  // open_overlay: and the game instance they are of
    int boards_retry_ = 0;
    const char* overlay_ = nullptr;  // the one open
    std::string sources_why_ = "-";  // why the sources can't be written ("" = they can), logged when it changes
};

}  // namespace

Engine& engine() {
    static RedEngine e;
    return e;
}

}  // namespace gyro4all::red
