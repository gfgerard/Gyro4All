// RAGE, 32-bit: Max Payne 3 (games/MaxPayne3/MODDING_PLAN.md, MODLOG 2026-11-27). The exe (MaxPayne3.exe) sits in the
// game's root folder next to its .rpf archives (pc.rpf, common.rpf). Story and Arcade only: never multiplayer.
//
// The camera, ported from the notes and MIT-licensed source of a Max Payne 3 gyro mod shared in Gyro4All issue #63
// (its v1.0 and v1.3.2, found in build 1.0.0.276; the same code in 1.0.0.272):
// - Every gameplay camera has camControlHelpers, whose Update(float) turns the stick into this frame's turn, in radians,
//   at helper+0x20 (yaw, growing to the left) and helper+0x24 (pitch, growing up), with the look speed at +0x28 (0..1)
//   and a looking-around bit (0x80) in the flags at +0x41; the camera's orientation step then adds the turn to its
//   angles. Without the look speed and bit, the camera and the character pull the view back toward their own heading.
// - camAim::Update (the aiming cameras, all of them in third person) updates the main helper (vtable +0x10) only for
//   the director's active camera; the other one (the subCam, during blends) turns with its helpers as they are. Each
//   camAim also has four more helpers (camera +0x150/+0x158/+0x15C/+0x160: cover, shootdodge, bullet time) that the
//   orientation may read. camFollowCamera::Update (unarmed) updates its helper at camera +0x144, then negates the pitch
//   when its vtable +0x48 and +0x44 differ.
// - So the gyro's turn goes to every helper of every camera that updates: added after the main helper's Update (it
//   smooths from the previous value), written before the update for the others, and the game's own values put back
//   right after that camera's update, in the same frame (issue #63's v1.3.2: a helper kept to the next frame can be
//   freed in between, on the player's death). Each camera takes the turn made since its own last update (a camera
//   updated twice in one frame turns once), with the look speed of the gyro's rate (full at 45 degrees per second).
// - The camera updates more often than the game thread pumps window messages (~165 against ~100 a second): with the
//   gyro frame only at the end of the pump, one update in three got no turn and the view shook. Each camera update first
//   runs a gyro frame (Engine::extra_frames, game thread only).
// - Zoom: camAim's orientation scales the turn by its FOV against its unzoomed one (curFov [camera+0x60], base
//   [[camera+0x1B8]+0x44] for the third-person camThirdPersonAimMaxPayne, whose vtable +0x4C tells it, else
//   [[camera+0x1B0]+0x44]). The gyro's turn is divided by that factor and both FOVs go to the core, whose zoom
//   compensation (ZoomStrength) then applies, as in other games.
// - Aim assist, always off: with a controller the third-person camera locks on (AcquireLockOn), keeps
//   a sticky-aim blend toward targets ([camera+0x268]) and slows the turn near them (a global factor); Bullet Time
//   forces it even with the game's auto-aim off. Both are bypassed in camThirdPersonAimMaxPayne's aim update the way the
//   game does for the mouse: the lock-on call is skipped, the keyboard-and-mouse check (CControl+0x1DEA) reads as
//   true, the blend is zeroed and the slowdown factor kept at 1. Two jumps patched into that update.
// Code found by pattern (no build offsets): camAim::Update (also giving GetCamManager, camManager::GetActiveCamera and
// the helper Update), camFollowCamera::Update, the aim-assist sites, the slowdown factor, and the pause check
// (IsPauseMenuActive); the third-person camera's vtable by its RTTI name.
#include "rage.hpp"

#include "engine.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <string>

namespace gyro4all::rage {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// camAim::Update: no ped (+0x14C) or helper (+0x150): returns false. Then GetCamManager(), ->GetActiveCamera(0),
// compared with this camera (esi); when it is the active one, its helper (vtable +0x10) gets Update([camera+0x124]).
constexpr const char* kCamAimPattern =
    "56 8B F1 83 BE 4C 01 00 00 00 74 ?? 83 BE 50 01 00 00 00 74 ?? 6A 00 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 3B C6 75 "
    "1A 8B 06 D9 86 24 01 00 00 8B 50 10 51 8B CE D9 1C 24 FF D2 8B C8 E8 ?? ?? ?? ??";
constexpr size_t kGetCamManagerCall = 23, kGetActiveCameraCall = 30, kUpdateCall = 60;
// camFollowCamera::Update: its helper (+0x144) gets Update([camera+0x124]), then vtable +0x48 and +0x44 are compared.
constexpr const char* kFollowPattern =
    "55 8B EC 83 E4 F0 83 EC ?? 53 56 8B F1 83 BE D0 01 00 00 00 57 0F 84 ?? ?? ?? ?? 8B 8E 44 01 00 00 85 C9 0F 84 ?? "
    "?? ?? ?? D9 86 24 01 00 00 51 D9 1C 24 E8 ?? ?? ?? ?? 8B 06 8B 50 48 8B CE FF D2 8A D8 8B 06 8B 50 44 8B CE FF D2 "
    "3A C3";
constexpr size_t kFollowUpdateCall = 51;
// camThirdPersonAimMaxPayne's aim update: `mov ecx, esi; call AcquireLockOn` (+0), the lock-on's result stored and
// checked, then GetCamManager (+41, where skipping the lock-on goes on), GetActiveCControl, and the keyboard-and-mouse
// check `cmp byte [edi+0x1DEA], 0` (+59) whose `je` (+66) takes the controller's aim-assist path.
constexpr const char* kAssistPattern =
    "8B CE E8 ?? ?? ?? ?? 88 44 24 1D C6 44 24 19 01 84 C0 75 15 8D 44 24 20 50 8B CE E8 ?? ?? ?? ?? 84 C0 74 05 C6 44 "
    "24 19 00 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 8B F8 85 FF 74 4B 80 BF EA 1D 00 00 00 74 42";
constexpr size_t kAcquireCall = 2, kAcquireSize = 7, kAcquireSkip = 41, kAssistCheck = 59, kAssistCheckSize = 7;
// The sticky aim's slowdown factor: stored after the camera's own copy (+0x284).
constexpr const char* kSlowdownPattern = "F3 0F 11 8E 84 02 00 00 F3 0F 11 0D ?? ?? ?? ?? 8B 8E 4C 01 00 00";
constexpr size_t kSlowdownAddress = 12;
constexpr uintptr_t kStickyBlend = 0x268;
// IsPauseMenuActive: false in game states 5 and 9, else a flag byte.
constexpr const char* kPausePattern = "A1 ?? ?? ?? ?? 83 F8 05 74 0B 83 F8 09 74 06 A0 ?? ?? ?? ?? C3 32 C0 C3";
constexpr size_t kPauseState = 1, kPauseFlag = 16;

// A helper: this frame's turn (yaw left, pitch up; radians), the look speed (0..1), the flags with the looking-around bit.
constexpr uintptr_t kHelperTurn = 0x20, kHelperFlags = 0x41;
constexpr uint8_t kLooking = 0x80;
// camAim: its ped and helpers; vtable: the main helper. camFollowCamera: its helper; vtable: the pitch negation's pair.
constexpr uintptr_t kAimPed = 0x14C, kAimHelpers[] = {0x150, 0x158, 0x15C, 0x160}, kVtGetHelper = 0x10;
constexpr uintptr_t kFollowHelper = 0x144, kVtNegateA = 0x48, kVtNegateB = 0x44;
// An aiming camera's FOV (vertical degrees), its unzoomed one through its metadata, and the vtable slot that tells the
// third-person camera's metadata.
constexpr uintptr_t kCameraFov = 0x60, kMetaThirdPerson = 0x1B8, kMetaOther = 0x1B0, kMetaBaseFov = 0x44, kVtKind = 0x4C;
// The gyro's rate taken as full look speed (degrees per second), and the least speed raised.
constexpr double kFullLookRate = 45.0, kMinLookSpeed = 0.02;
// No camera update for this long: no gameplay camera (menus, cutscenes, loading).
constexpr ULONGLONG kIdleMs = 100;
// A camera not updated for this long (seconds) gets no turn made meanwhile: it starts again from now.
constexpr double kStaleCamera = 0.1;
constexpr double kRadians = std::numbers::pi / 180.0;

using CameraUpdate_t = uint8_t(__fastcall*)(void* camera, void* edx);
using HelperUpdate_t = void(__fastcall*)(void* helper, void* edx, float fov);
using GetCamManager_t = void*(__cdecl*)();
using GetActiveCamera_t = void*(__fastcall*)(void* manager, void* edx, int filter);
using GetHelper_t = void*(__fastcall*)(void* camera, void* edx);
using Flag_t = uint8_t(__fastcall*)(void* camera, void* edx);

enum class Stage { Waiting, Ready, Failed };
Stage g_stage = Stage::Waiting;
std::string g_why = "not looked for yet";

// The originals (trampolines) and the game's functions.
CameraUpdate_t g_aim_update = nullptr, g_follow_update = nullptr;
HelperUpdate_t g_helper_update = nullptr;
GetCamManager_t g_get_manager = nullptr;
GetActiveCamera_t g_get_active = nullptr;
uintptr_t g_aim_helper_return = 0, g_follow_helper_return = 0;  // the helper Update calls' return addresses
uintptr_t g_pause_state = 0, g_pause_flag = 0;
Engine::FrameFn g_frame = nullptr;  // the core's gyro frame (Engine::extra_frames; game thread only)
uintptr_t g_third_person_vtable = 0, g_third_person_kind = 0;  // camThirdPersonAimMaxPayne's vtable, its +0x4C
// Aim assist: the patched check's return, the slowdown factor.
uintptr_t g_assist_return = 0, g_slowdown = 0;

// Everything below runs on the game thread (the cameras' updates and the core's frames alike).
// The gyro's turn so far (radians, the helpers' senses), and for each camera the part it has taken.
double g_yaw = 0, g_pitch = 0;
struct Camera {
    uintptr_t camera = 0;
    double taken_yaw = 0, taken_pitch = 0;
    LONGLONG counter = 0;  // QueryPerformanceCounter at its last update
};
Camera g_cameras[8];
LONGLONG g_frequency = 1;

// The camera being updated, its turn this frame and look speed, and the helpers written (put back after its update).
struct Written {
    uintptr_t helper;
    float game[3];  // the game's turn and look speed
    uint8_t game_flags;
    uint32_t bits[3];  // what was written
};
struct Step {
    uintptr_t camera = 0;
    bool follow = false;
    float yaw = 0, pitch = 0, speed = 0;  // speed 0: no turn
    Written written[8];
    int count = 0;
} g_step;

// For the log and read_frame.
std::atomic<ULONGLONG> g_last_update{0};
std::atomic<uint32_t> g_aim_updates{0}, g_sub_updates{0}, g_follow_updates{0}, g_turns{0}, g_free_aims{0};
// The active aiming camera's FOV and unzoomed FOV at its last update (0: none valid, or the active camera doesn't aim).
float g_zoom_current = 0, g_zoom_reference = 0;

uintptr_t call_target(uintptr_t call) {
    int32_t rel = 0;
    return mem::rd(call + 1, rel) ? call + 5 + rel : 0;
}

uintptr_t find_one(const char* what, const char* pattern) {
    std::vector<uint8_t> code, mask;
    mem::parse_pattern(pattern, code, mask);
    const std::vector<uintptr_t> hits = mem::find_pattern(
        mem::code_sections(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))), code.data(), mask.data(), code.size());
    if (hits.size() != 1) {
        log("rage: %s matched %zu times; not used", what, hits.size());
        return 0;
    }
    return hits.front();
}

uint32_t bits(float v) {
    uint32_t b;
    std::memcpy(&b, &v, sizeof b);
    return b;
}

// The exe's section of that name (its loaded headers).
mem::Range exe_section(const char* name) {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
        if (std::strncmp(reinterpret_cast<const char*>(section->Name), name, IMAGE_SIZEOF_SHORT_NAME) == 0)
            return {base + section->VirtualAddress, base + section->VirtualAddress + section->Misc.VirtualSize};
    return {0, 0};
}

// Every match of `n` exact bytes in the range.
std::vector<uintptr_t> find_bytes(const mem::Range& range, const void* bytes, size_t n) {
    if (!range.begin) return {};
    const std::vector<uint8_t> mask(n, 0xFF);
    return mem::find_pattern({range}, static_cast<const uint8_t*>(bytes), mask.data(), n);
}

// A class's vtable through its RTTI (MSVC): the type descriptor's name, the complete object locator (signature and
// offset 0) that points to it, and the vtable right after the pointer to that locator. 0 unless each is unique.
uintptr_t find_vtable(const char* mangled) {
    const mem::Range rdata = exe_section(".rdata"), data = exe_section(".data");
    const size_t length = std::strlen(mangled) + 1;  // with its terminating 0: not a longer name's start
    std::vector<uintptr_t> names = find_bytes(data, mangled, length);
    if (names.empty()) names = find_bytes(rdata, mangled, length);
    if (names.size() != 1) return 0;
    const uint32_t descriptor = uint32_t(names.front() - 8);
    uint8_t locator[16] = {};
    std::memcpy(locator + 12, &descriptor, 4);
    std::vector<uint8_t> mask(16, 0xFF);
    std::fill(mask.begin() + 8, mask.begin() + 12, uint8_t(0));  // the constructor displacement: any
    const std::vector<uintptr_t> locators = mem::find_pattern({rdata}, locator, mask.data(), 16);
    if (locators.size() != 1) return 0;
    const uint32_t address = uint32_t(locators.front());
    const std::vector<uintptr_t> slots = find_bytes(rdata, &address, 4);
    return slots.size() == 1 ? slots.front() + 4 : 0;
}

// An aiming camera's FOV and unzoomed FOV (degrees), both sane, else false.
bool camera_fovs(uintptr_t camera, float& current, float& reference) {
    const uintptr_t vtable = mem::rdp(camera);
    const uintptr_t kind = vtable ? mem::rdp(vtable + kVtKind, 1) : 0;
    // The metadata may sit unaligned (pointers such as 0x...3D6: the game reads its +0x44 with an unaligned divss).
    const uintptr_t meta =
        mem::rdp(camera + (kind && kind == g_third_person_kind ? kMetaThirdPerson : kMetaOther), 1);
    const auto sane = [](float f) { return std::isfinite(f) && f >= 1 && f <= 175; };
    current = reference = 0;
    const bool ok = mem::rd(camera + kCameraFov, current) && meta && mem::rd(meta + kMetaBaseFov, reference) &&
                    sane(current) && sane(reference);
    // Logged when it changes (a camera's metadata may come after its first update), at most 40 times.
    static uintptr_t last_camera = 0;
    static bool last_ok = false;
    static int lines = 0;
    if ((camera != last_camera || ok != last_ok) && lines < 40) {
        ++lines;
        uintptr_t raw = 0;
        mem::rd(camera + (kind && kind == g_third_person_kind ? kMetaThirdPerson : kMetaOther), raw);
        log("rage: aiming camera %p (vtable %s): fov %.2f, metadata 0x%08X at +0x%X, unzoomed fov %.2f%s",
            reinterpret_cast<void*>(camera), mem::module_offset(vtable).c_str(), current, unsigned(raw),
            unsigned(kind && kind == g_third_person_kind ? kMetaThirdPerson : kMetaOther), reference,
            ok ? "" : ": not used");
    }
    last_camera = camera;
    last_ok = ok;
    if (!ok) current = reference = 0;
    return ok;
}

// The director's active camera (the game's own getters, guarded).
uintptr_t active_camera() {
    __try {
        void* manager = g_get_manager();
        return manager ? reinterpret_cast<uintptr_t>(g_get_active(manager, nullptr, 0)) : 0;
    } __except (mem::guard_filter(GetExceptionInformation())) {
        return 0;
    }
}

// A camAim's main helper (its vtable +0x10, called only on cameras camAim::Update updates).
uintptr_t main_helper(uintptr_t camera) {
    __try {
        auto* cam = reinterpret_cast<void*>(camera);
        const auto* vt = *static_cast<const uintptr_t* const*>(cam);
        return reinterpret_cast<uintptr_t>(reinterpret_cast<GetHelper_t>(vt[kVtGetHelper / 4])(cam, nullptr));
    } __except (mem::guard_filter(GetExceptionInformation())) {
        return 0;
    }
}

// camFollowCamera::Update negates its helper's pitch after Update when vtable +0x48 and +0x44 differ.
bool follow_negates_pitch(uintptr_t camera) {
    __try {
        auto* cam = reinterpret_cast<void*>(camera);
        const auto* vt = *static_cast<const uintptr_t* const*>(cam);
        return reinterpret_cast<Flag_t>(vt[kVtNegateA / 4])(cam, nullptr) !=
               reinterpret_cast<Flag_t>(vt[kVtNegateB / 4])(cam, nullptr);
    } __except (mem::guard_filter(GetExceptionInformation())) {
        return false;
    }
}

// Starts a camera's update: a gyro frame first (the turn up to now), then the turn since its own last update.
void begin(uintptr_t camera, bool follow) {
    if (g_frame) g_frame();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    Camera* slot = nullptr;
    Camera* oldest = &g_cameras[0];
    for (Camera& c : g_cameras) {
        if (c.camera == camera) {
            slot = &c;
            break;
        }
        if (c.counter < oldest->counter) oldest = &c;
    }
    // A new camera starts from now: no turn made before it existed. So does one not updated for a while (the game
    // alternates several aiming cameras, and a freed camera's address comes back for a new one): the gyro's turn
    // since then went to the other cameras, and giving it all at once made the view jump on the next aim.
    if (!slot) {
        slot = oldest;
        *slot = Camera{camera, g_yaw, g_pitch, 0};
    } else if (double(now.QuadPart - slot->counter) / double(g_frequency) > kStaleCamera) {
        *slot = Camera{camera, g_yaw, g_pitch, 0};
    }
    const double yaw = g_yaw - slot->taken_yaw, pitch = g_pitch - slot->taken_pitch;
    const double dt = slot->counter ? std::clamp(double(now.QuadPart - slot->counter) / double(g_frequency), 0.0002, 0.1)
                                    : 1.0 / 60;
    slot->taken_yaw = g_yaw;
    slot->taken_pitch = g_pitch;
    slot->counter = now.QuadPart;
    g_last_update = GetTickCount64();

    g_step = Step{};
    g_step.camera = camera;
    g_step.follow = follow;
    if (yaw == 0 && pitch == 0) return;
    // An aiming camera scales the turn by its zoom: the gyro's turn divided by it (the core's zoom compensation instead).
    float current = 0, reference = 0;
    const double unzoom = !follow && camera_fovs(camera, current, reference) ? double(reference) / current : 1.0;
    g_step.yaw = float(yaw * unzoom);
    g_step.pitch = float(pitch * unzoom);
    const double speed = std::hypot(yaw, pitch) / kRadians / dt / kFullLookRate;
    g_step.speed = float(std::clamp(speed, kMinLookSpeed, 1.0));
    if (speed <= kMinLookSpeed) g_step.speed = -1;  // a turn, but too slow to raise the look speed
}

// Adds this frame's turn to a helper (once per camera update), noting the game's values to put back.
void add_turn(uintptr_t helper, float pitch) {
    if (!helper || g_step.speed == 0 || g_step.count == int(std::size(g_step.written))) return;
    for (int i = 0; i < g_step.count; ++i)
        if (g_step.written[i].helper == helper) return;
    Written w{helper};
    float v[3];
    if (!mem::guarded_copy(v, helper + kHelperTurn, sizeof v) || !mem::rd(helper + kHelperFlags, w.game_flags)) return;
    std::memcpy(w.game, v, sizeof v);
    v[0] += g_step.yaw;
    v[1] += pitch;
    uint8_t flags = w.game_flags;
    if (g_step.speed > 0) {
        v[2] = std::max(v[2], g_step.speed);
        flags |= kLooking;
    }
    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !mem::guarded_store(helper + kHelperTurn, v, sizeof v)) return;
    mem::guarded_store(helper + kHelperFlags, &flags, 1);
    for (int i = 0; i < 3; ++i) w.bits[i] = bits(v[i]);
    g_step.written[g_step.count++] = w;
}

// After the camera's update (its orientation done): the game's own values back, where the game left ours.
void end() {
    for (int i = 0; i < g_step.count; ++i) {
        const Written& w = g_step.written[i];
        float v[3];
        uint8_t flags = 0;
        if (!mem::guarded_copy(v, w.helper + kHelperTurn, sizeof v) || !mem::rd(w.helper + kHelperFlags, flags)) continue;
        for (int k = 0; k < 3; ++k)
            if (bits(v[k]) == w.bits[k]) v[k] = w.game[k];
        flags = uint8_t((flags & ~kLooking) | (w.game_flags & kLooking));
        mem::guarded_store(w.helper + kHelperTurn, v, sizeof v);
        mem::guarded_store(w.helper + kHelperFlags, &flags, 1);
    }
    if (g_step.count) ++g_turns;
}

void add_to_aim_helpers(uintptr_t camera, uintptr_t main) {
    add_turn(main, g_step.pitch);
    for (const uintptr_t at : kAimHelpers) add_turn(mem::rdp(camera + at), g_step.pitch);
}

// The aim update's keyboard-and-mouse check (the patched `cmp byte [edi+0x1DEA], 0`): always true, the free-aim path;
// the sticky blend and the slowdown factor reset too.
uint8_t __stdcall free_aim(uintptr_t camera) {
    // Every third-person camera (camThirdPersonAimMaxPayne and the classes made from it, e.g. camThirdPersonPedAim, the
    // player's on foot): its vtable +0x4C is camThirdPersonAimMaxPayne's.
    const uintptr_t vtable = mem::rdp(camera);
    if (g_third_person_kind && vtable && mem::rdp(vtable + kVtKind, 1) == g_third_person_kind) {
        const float none = 0;
        mem::guarded_store(camera + kStickyBlend, &none, sizeof none);
    }
    if (g_slowdown) {
        const float full = 1;
        mem::guarded_store(g_slowdown, &full, sizeof full);
    }
    ++g_free_aims;
    return 1;
}

// At the keyboard-and-mouse check (+59, 7 bytes): free_aim(esi camera), its result as the flags the following `je`
// reads (zero: the aim-assist path).
__declspec(naked) void assist_stub() {
    __asm {
        push eax
        push ecx
        push edx
        push esi
        call free_aim
        test al, al
        pop edx
        pop ecx
        pop eax
        jmp dword ptr g_assist_return
    }
}

// A jump to `to` over `size` bytes of code at `at` (the rest NOPs).
bool patch_jump(uintptr_t at, const void* to, size_t size) {
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(at), size, PAGE_EXECUTE_READWRITE, &old)) return false;
    auto* code = reinterpret_cast<uint8_t*>(at);
    code[0] = 0xE9;
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (at + 5));
    std::memcpy(code + 1, &rel, 4);
    std::memset(code + 5, 0x90, size - 5);
    VirtualProtect(reinterpret_cast<void*>(at), size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), size);
    return true;
}

// The aim-assist patches (logged; without them the game's aim assist stays).
void patch_aim_assist() {
    const uintptr_t site = find_one("the aim update's lock-on and aim-assist check", kAssistPattern);
    if (const uintptr_t slowdown = find_one("the sticky aim's slowdown factor", kSlowdownPattern))
        g_slowdown = mem::rdp(slowdown + kSlowdownAddress);
    if (!site) return log("rage: the game's aim assist stays (its code wasn't found)");
    const uintptr_t acquire = call_target(site + kAcquireCall);
    g_assist_return = site + kAssistCheck + kAssistCheckSize;
    // The lock-on call skipped: a jump straight to where its result's checks end.
    if (!acquire || !patch_jump(site, reinterpret_cast<void*>(site + kAcquireSkip), kAcquireSize) ||
        !patch_jump(site + kAssistCheck, reinterpret_cast<void*>(&assist_stub), kAssistCheckSize))
        return log("rage: the game's aim assist stays (the patch failed)");
    log("rage: aim assist off: patched at %s (AcquireLockOn %s skipped, slowdown factor %s)",
        mem::module_offset(site).c_str(), mem::module_offset(acquire).c_str(),
        g_slowdown ? mem::module_offset(g_slowdown).c_str() : "not found");
}

uint8_t __fastcall hk_aim_update(void* camera_ptr, void* edx) {
    const auto camera = reinterpret_cast<uintptr_t>(camera_ptr);
    uintptr_t ped = 0, helper = 0;
    if (!mem::rd(camera + kAimPed, ped) || !ped || !mem::rd(camera + kAimHelpers[0], helper) || !helper)
        return g_aim_update(camera_ptr, edx);  // returns false without turning
    const Step outer = g_step;  // a camera updated from within another's update keeps the outer one's step
    begin(camera, false);
    if (active_camera() == camera) {
        ++g_aim_updates;  // the main helper's Update adds the turn (hk_helper_update)
        if (!camera_fovs(camera, g_zoom_current, g_zoom_reference)) g_zoom_current = g_zoom_reference = 0;
    } else {
        ++g_sub_updates;  // no Update for it: its helpers turn with the values they hold
        add_to_aim_helpers(camera, main_helper(camera));
    }
    const uint8_t result = g_aim_update(camera_ptr, edx);
    end();
    g_step = outer;
    return result;
}

uint8_t __fastcall hk_follow_update(void* camera_ptr, void* edx) {
    const Step outer = g_step;
    begin(reinterpret_cast<uintptr_t>(camera_ptr), true);
    ++g_follow_updates;
    if (active_camera() == reinterpret_cast<uintptr_t>(camera_ptr)) g_zoom_current = g_zoom_reference = 0;
    const uint8_t result = g_follow_update(camera_ptr, edx);
    end();
    g_step = outer;
    return result;
}

void __fastcall hk_helper_update(void* helper_ptr, void* edx, float fov) {
    g_helper_update(helper_ptr, edx, fov);
    const auto helper = reinterpret_cast<uintptr_t>(helper_ptr), from = reinterpret_cast<uintptr_t>(_ReturnAddress());
    if (!g_step.camera || g_step.speed == 0) return;
    if (from == g_aim_helper_return && !g_step.follow) {
        add_to_aim_helpers(g_step.camera, helper);
    } else if (from == g_follow_helper_return && g_step.follow) {
        add_turn(helper, follow_negates_pitch(g_step.camera) ? -g_step.pitch : g_step.pitch);
    }
}

// When the patterns miss: the bytes at both updates' addresses in Steam 1.0.0.276 (meaningless in other builds), and
// any jump from there out of the exe, which names the module that patched them.
void log_known_sites() {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const uintptr_t end = base + nt->OptionalHeader.SizeOfImage;
    const struct { const char* what; uintptr_t rva; size_t size; } sites[] = {
        {"camAim::Update", 0x3A8850, 0x48}, {"camFollowCamera::Update", 0x805B30, 0x40}};
    for (const auto& site : sites) {
        uint8_t code[0x48] = {};
        if (base + site.rva + site.size > end || !mem::guarded_copy(code, base + site.rva, site.size)) continue;
        std::string hex;
        for (size_t i = 0; i < site.size; ++i) hex += std::format("{:02X} ", code[i]);
        log("rage: %s's address in 1.0.0.276 (exe+0x%X) holds: %s", site.what, unsigned(site.rva), hex.c_str());
        for (size_t i = 0; i + 5 <= site.size; ++i) {
            if (code[i] != 0xE9 && code[i] != 0xE8) continue;
            int32_t rel;
            std::memcpy(&rel, code + i + 1, sizeof rel);
            const uintptr_t target = base + site.rva + i + 5 + rel;
            if (target < base || target >= end)
                log("rage:   +0x%zX %s out of the exe, to %s", i, code[i] == 0xE9 ? "jumps" : "calls",
                    mem::module_offset(target).c_str());
        }
    }
}

void fail(std::string why) {
    g_stage = Stage::Failed;
    g_why = std::move(why);
    log("rage: %s; the gyro goes to the game as right-stick input", g_why.c_str());
}

bool hook(uintptr_t target, void* replacement, void* original, const char* what) {
    if (hooks::hook_function(reinterpret_cast<void*>(target), replacement, static_cast<void**>(original))) return true;
    fail(std::format("can't hook {}", what));
    return false;
}

void resolve() {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    g_frequency = frequency.QuadPart;
    const uintptr_t aim = find_one("camAim::Update", kCamAimPattern);
    const uintptr_t follow = find_one("camFollowCamera::Update", kFollowPattern);
    if (!aim || !follow) {
        log_known_sites();
        // The older sidecar gyro mod (issue #63, an ASI loaded by Fusion Fix's ASI loader) patches jumps into both
        // updates (camAim::Update +0x23, camFollowCamera::Update's helper call), so the patterns can't match.
        // Not Gyro4All itself renamed to that name.
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&log_known_sites), &self);
        if (HMODULE other = GetModuleHandleW(L"MaxPayne3.Gyro4All.asi"); other && other != self)
            return fail("camAim::Update or camFollowCamera::Update patched by another gyro mod "
                        "(plugins\\MaxPayne3.Gyro4All.asi): remove it, Gyro4All replaces it");
        return fail("camAim::Update or camFollowCamera::Update not found (another build?)");
    }
    const uintptr_t helper_update = call_target(aim + kUpdateCall);
    g_get_manager = reinterpret_cast<GetCamManager_t>(call_target(aim + kGetCamManagerCall));
    g_get_active = reinterpret_cast<GetActiveCamera_t>(call_target(aim + kGetActiveCameraCall));
    g_aim_helper_return = aim + kUpdateCall + 5;
    g_follow_helper_return = follow + kFollowUpdateCall + 5;
    if (!helper_update || !g_get_manager || !g_get_active || call_target(follow + kFollowUpdateCall) != helper_update)
        return fail("the cameras' helper Update calls don't match");
    if (const uintptr_t pause = find_one("IsPauseMenuActive", kPausePattern)) {
        g_pause_state = mem::rdp(pause + kPauseState, 1);
        g_pause_flag = mem::rdp(pause + kPauseFlag, 1);
        log("rage: IsPauseMenuActive at %s (state %s, flag %s)", mem::module_offset(pause).c_str(),
            mem::module_offset(g_pause_state).c_str(), mem::module_offset(g_pause_flag).c_str());
    }
    g_third_person_vtable = find_vtable(".?AVcamThirdPersonAimMaxPayne@@");
    g_third_person_kind = g_third_person_vtable ? mem::rdp(g_third_person_vtable + kVtKind, 1) : 0;
    log("rage: camThirdPersonAimMaxPayne's vtable %s (its +0x4C %s)",
        g_third_person_vtable ? mem::module_offset(g_third_person_vtable).c_str() : "not found",
        g_third_person_kind ? mem::module_offset(g_third_person_kind).c_str() : "-");
    patch_aim_assist();
    if (!hook(helper_update, reinterpret_cast<void*>(&hk_helper_update), &g_helper_update, "camControlHelper::Update") ||
        !hook(aim, reinterpret_cast<void*>(&hk_aim_update), &g_aim_update, "camAim::Update") ||
        !hook(follow, reinterpret_cast<void*>(&hk_follow_update), &g_follow_update, "camFollowCamera::Update"))
        return;
    g_stage = Stage::Ready;
    g_why.clear();
    log("rage: camAim::Update at %s, camFollowCamera::Update at %s, camControlHelper::Update at %s (all hooked), "
        "GetCamManager %s, GetActiveCamera %s: the gyro turns the gameplay cameras",
        mem::module_offset(aim).c_str(), mem::module_offset(follow).c_str(), mem::module_offset(helper_update).c_str(),
        mem::module_offset(reinterpret_cast<uintptr_t>(g_get_manager)).c_str(),
        mem::module_offset(reinterpret_cast<uintptr_t>(g_get_active)).c_str());
}

bool paused() {
    int32_t state = 0;
    uint8_t flag = 0;
    return g_pause_state && g_pause_flag && mem::rd(g_pause_state, state) && mem::rd(g_pause_flag, flag) && state != 5 &&
           state != 9 && flag != 0;
}

class MaxPayne3Engine final : public Engine {
public:
    const char* name() const override { return "RAGE"; }

    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        const std::wstring dir = exe_path.substr(0, slash), exe = exe_path.substr(slash + 1);
        return _wcsicmp(exe.c_str(), L"MaxPayne3.exe") == 0 && exists(dir + L"\\pc.rpf");
    }

    void configure() override {}

    void extra_frames(FrameFn frame) override { g_frame = frame; }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    // The default view while a gameplay camera updates and the game isn't paused; none in menus, cutscenes and
    // loading. Without the hooks: the gyro as right stick.
    EngineFrame read_frame() override {
        if (g_stage == Stage::Waiting) resolve();
        EngineFrame f;
        if (g_stage == Stage::Failed) {
            f.no_camera = true;
            f.in_game = true;
            f.view_id = 1;
            f.target = "no camera hook (gyro as right stick)";
            return f;
        }
        const ULONGLONG idle = GetTickCount64() - g_last_update.load();
        const bool stepping = idle <= kIdleMs;
        f.in_game = stepping;
        f.paused = paused();
        f.view_id = stepping && !f.paused ? 1 : 0;
        f.target = "camera helpers";
        if (g_zoom_current > 0) f.zoom_fov = ZoomFov{g_zoom_current, g_zoom_reference};
        log_gate(stepping, f.paused, idle);
        return f;
    }

    // Degrees, the gyro's senses (pitch up, yaw right), to the helpers' (radians, yaw left, pitch up).
    bool apply(double pitch, double yaw) override {
        if (g_stage != Stage::Ready) return false;
        g_yaw -= yaw * kRadians;
        g_pitch += pitch * kRadians;
        return true;
    }

    bool sees_menus() const override { return g_pause_state != 0; }

    std::string status_scene() const override {
        if (g_stage != Stage::Ready) return "view=default (rage: " + g_why + ")";
        return std::format("view=default rage: camera updates: aim {}, subCam {}, follow {}; {} turned by the gyro; "
                           "fov {:.1f} of {:.1f}; free aim {}; paused {}",
                           g_aim_updates.load(), g_sub_updates.load(), g_follow_updates.load(), g_turns.load(),
                           g_zoom_current, g_zoom_reference, g_free_aims.load(), paused());
    }

    void status_details() override { g_aim_updates = g_sub_updates = g_follow_updates = g_turns = g_free_aims = 0; }

private:
    // Why the gyro has no gameplay view, logged when the reason changes: no camera update (cutscenes, menus, loading,
    // or a camera these hooks don't see), or the game's pause check (its state and flag values).
    void log_gate(bool stepping, bool is_paused, ULONGLONG idle) {
        const int gate = !stepping ? 1 : is_paused ? 2 : 0;
        if (gate == gate_) return;
        gate_ = gate;
        int32_t state = 0;
        uint8_t flag = 0;
        if (g_pause_state) mem::rd(g_pause_state, state);
        if (g_pause_flag) mem::rd(g_pause_flag, flag);
        if (gate == 1)
            log("rage: no camera update for %llu ms (pause state %d, flag %u)", idle, state, flag);
        else if (gate == 2)
            log("rage: the game reports a pause (state %d, flag %u) while cameras update", state, flag);
        else
            log("rage: cameras update, no pause (state %d, flag %u)", state, flag);
    }

    int gate_ = -1;
};

}  // namespace

Engine& mp3_engine() {
    static MaxPayne3Engine e;
    return e;
}

}  // namespace gyro4all::rage
