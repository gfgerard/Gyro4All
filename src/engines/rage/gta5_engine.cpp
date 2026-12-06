// RAGE: Grand Theft Auto V Enhanced (games/GTA5Enhanced/, MODLOG 2026-12-06). Story Mode only, with BattlEye turned off
// in the Rockstar Games Launcher: never GTA Online. The exe's code is encrypted at rest (anti-tamper): no debugger.
//
// No RTTI and no camera director global the gyro could use: the cameras are found by their vtables, read from the exe's
// .rdata (not encrypted, unlike .text), and turned in three ways (radians, heading growing to the left, pitch up):
// - Third person (on foot exe+0x249faa0, aiming exe+0x249e5e0, vehicles exe+0x249fd30, vehicle aim exe+0x249f060 and
//   cover exe+0x249e880, for looking and aiming, and untested relatives): no stored angle, the view is rebuilt each
//   frame. Their base class's slot +0x178 computes the frame's heading and pitch into two floats its caller passes (rdx,
//   r8) from the camera's state and the stick, and the caller (exe+0x1C5918) builds the view from them. The slot is
//   replaced in each vtable: the original runs, then the gyro's turn since the last update is added to both floats.
// - First person on foot (exe+0x249e210, one camera for looking and aiming): its update (slot +0x118, called for every
//   camera by exe+0x1d5620) starts from the camera's own last frame, so it is replaced to turn that frame first.
// - Sniper scope and phone camera (exe+0x249e0d0, one camera for both): the same as first person on foot, with its own
//   update (slot +0x118).
// - First person in vehicles (exe+0x249a950): heading and pitch are stored (+0x43c/+0x44c). It isn't updated through
//   slot +0x118; stubs in its vtable find the live camera, and the turn is added to the stored angles.
// Each kind takes its own share of the turn: in vehicles the game keeps updating the hidden third-person camera while the
// first-person one is shown, and a first-person camera counts as shown while it updates. While no hooked camera
// updates, the gyro goes to the game as right-stick input (the core's blind stick fallback).
//
// A slot is patched only when it holds its known function; if the on-foot camera's doesn't (another build), nothing is.
#include "rage.hpp"

#include "engine.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"

#include <windows.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>

namespace gyro4all::rage {

namespace {

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

constexpr double kPi = 3.14159265358979323846, kRadians = kPi / 180;
// The third-person camera family's heading/pitch update: slot +0x178 of a base class every vtable below shares (the
// shortest has 71 slots), so the same virtual with the same signature in all of them. GTA5_Enhanced.exe as installed on
// 2026-12-06 (Epic); the vtables are read from the exe's unencrypted .rdata (MODLOG 2026-12-06).
constexpr uintptr_t kUpdateAnglesSlot = 0x178;
constexpr ULONGLONG kIdleMs = 150;  // no update for this long: no hooked camera (other camera, menus, loading)

using UpdateAnglesFn = void (*)(void* camera, float* heading, float* pitch);

// The distinct functions found in the slot; each gets its own hook (template below) calling its original.
// exe+0x203cc0 (cover) runs exe+0x1fe7b0 (aim) by a direct call, then may ease the angles toward the cover's.
constexpr uintptr_t kFunctions[] = {0x20a970, 0x1fe7b0, 0x1cb0c0, 0x219b50, 0x203cc0};
constexpr int kFunctionCount = int(std::size(kFunctions));
UpdateAnglesFn g_originals[kFunctionCount] = {};

struct CameraVtable {
    uintptr_t vtable;
    int function;  // index into kFunctions
    uint32_t view;  // 1 = default, 2 = aiming, 3 = first person
    const char* label;
};
// The on-foot camera (write tests), the on-foot aim camera (the camera object that appears while aiming), the vehicle
// camera and vehicle aim (seen in the log in vehicles), the cover camera (the object that appears in cover, looking or
// aiming), MODLOG 2026-12-06. The other vtables with the slot's functions
// are untested relatives (other aim modes?).
constexpr CameraVtable kCameras[] = {
    {0x249faa0, 0, 1, "on-foot"},
    {0x249e5e0, 1, 2, "aim"},
    {0x249fd30, 0, 1, "vehicle"},
    {0x249f060, 1, 2, "vehicle aim"},
    {0x249e880, 4, 1, "cover"},
    {0x249f2f0, 0, 1, "follow 2f0"},
    {0x249f580, 0, 1, "follow 580"},
    {0x249f810, 0, 1, "follow 810"},
    {0x249e350, 1, 2, "aim e350"},
    {0x249daf0, 2, 1, "third-person daf0"},
    {0x249ffc0, 3, 1, "third-person ffc0"},
};
// The gyro's whole turn so far (radians, the game's senses), added by apply on the game thread; each kind of hooked
// camera (on the game's camera thread) takes what it hasn't taken yet. Kinds keep their own share: the game keeps
// updating a hidden third-person camera while a first-person one is shown (in vehicles), and the shown one must get
// the whole turn.
std::atomic<double> g_total_heading{0}, g_total_pitch{0};
enum Kind { kThirdPerson, kFirstPerson, kScope, kVehicleFirstPerson, kKinds };
struct KindState {
    double taken_heading = 0, taken_pitch = 0;  // hook thread only
    std::atomic<ULONGLONG> last_update{0};
    std::atomic<uintptr_t> vtable{0};  // exe-relative vtable of the camera of this kind updated last
};
KindState g_kinds[kKinds];
std::atomic<uint64_t> g_updates{0}, g_turns{0};

float clamp_pitch(float p) { return std::fmax(-1.5f, std::fmin(1.5f, p)); }

uintptr_t g_base = 0;

// A hooked camera updates: records it and returns the gyro's turn its kind hasn't been given yet (radians, the game's
// senses). Called on the game's camera thread only.
bool take_turn(Kind kind, void* camera, double& dh, double& dp) {
    KindState& k = g_kinds[kind];
    const ULONGLONG now = GetTickCount64();
    uintptr_t vtable = 0;
    if (mem::rd(reinterpret_cast<uintptr_t>(camera), vtable)) k.vtable.store(vtable - g_base);
    const ULONGLONG last = k.last_update.exchange(now);
    g_updates.fetch_add(1, std::memory_order_relaxed);
    const double total_h = g_total_heading.load(), total_p = g_total_pitch.load();
    dh = total_h - k.taken_heading;
    dp = total_p - k.taken_pitch;
    k.taken_heading = total_h;
    k.taken_pitch = total_p;
    // A turn made while this kind wasn't updating (or before the camera existed) isn't given all at once.
    if (now - last > kIdleMs || (dh == 0 && dp == 0)) return false;
    g_turns.fetch_add(1, std::memory_order_relaxed);
    return true;
}

bool updating(Kind kind, ULONGLONG now) { return now - g_kinds[kind].last_update.load() <= kIdleMs; }

void after_update(void* camera, float* heading, float* pitch) {
    double dh = 0, dp = 0;
    if (!take_turn(kThirdPerson, camera, dh, dp) || !heading || !pitch) return;
    *heading = float(std::remainder(double(*heading) + dh, 2 * kPi));
    *pitch = clamp_pitch(float(*pitch + dp));
}

// First person (vtable exe+0x249e210): its update (slot +0x118, exe+0x1e24a0) starts from the heading and pitch of the
// camera's own frame of the last update (atan2(-x, y) and asin(z) of the forward row, MODLOG 2026-12-06), so the gyro
// turns that frame just before the update runs: right/forward/up rows at +0x30/+0x40/+0x50, or the copy at
// +0x110/+0x120/+0x130 the update reads instead when (+0x7a4 & 0x20) and +0x18 != 0. No roll is kept: the update rebuilds
// the frame from heading and pitch alone.
constexpr uintptr_t kFirstPersonVtable = 0x249e210, kFirstPersonUpdateSlot = 0x118, kFirstPersonUpdate = 0x1e24a0;
using FirstPersonUpdateFn = uintptr_t (*)(void* camera, void* a2, void* a3, void* a4);
FirstPersonUpdateFn g_first_person_original = nullptr;

void turn_frame(uintptr_t rows, double dh, double dp) {
    float f[9];
    if (!mem::guarded_copy(f, rows, 12) || !mem::guarded_copy(f + 3, rows + 0x10, 12) ||
        !mem::guarded_copy(f + 6, rows + 0x20, 12))
        return;
    const double fx = f[3], fy = f[4], fz = f[5];
    const double len = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (!(len > 0.9 && len < 1.1)) return;  // not a unit forward row: leave it
    const double h = std::atan2(-fx, fy) + dh;
    const double p = std::fmax(-1.5, std::fmin(1.5, std::asin(std::fmax(-1.0, std::fmin(1.0, fz / len))) + dp));
    const double ch = std::cos(h), sh = std::sin(h), cp = std::cos(p), sp = std::sin(p);
    const float right[3] = {float(ch), float(sh), 0.f};
    const float forward[3] = {float(-sh * cp), float(ch * cp), float(sp)};
    const float up[3] = {float(sh * sp), float(-ch * sp), float(cp)};  // right x forward
    mem::guarded_store(rows, right, sizeof right);
    mem::guarded_store(rows + 0x10, forward, sizeof forward);
    mem::guarded_store(rows + 0x20, up, sizeof up);
}

uintptr_t hooked_first_person_update(void* camera, void* a2, void* a3, void* a4) {
    double dh = 0, dp = 0;
    if (take_turn(kFirstPerson, camera, dh, dp)) {
        const auto cam = reinterpret_cast<uintptr_t>(camera);
        uint8_t flags = 0;
        int32_t mode = 0;
        const bool copy = mem::rd(cam + 0x7a4, flags) && mem::rd(cam + 0x18, mode) && (flags & 0x20) && mode != 0;
        turn_frame(cam + (copy ? 0x110 : 0x30), dh, dp);
    }
    return g_first_person_original(camera, a2, a3, a4);
}

// Sniper scope and phone camera (vtable exe+0x249e0d0, the object that appears in both): its update (slot +0x118,
// exe+0x1d7850) reads heading and pitch from the camera's own frame (+0x30/+0x40/+0x50, exe+0x1d6a60), turns them with
// the stick (exe+0x1d5840), clamps them and rebuilds the frame, like first person on foot (MODLOG 2026-12-06).
constexpr uintptr_t kScopeVtable = 0x249e0d0, kScopeUpdate = 0x1d7850;
FirstPersonUpdateFn g_scope_original = nullptr;

uintptr_t hooked_scope_update(void* camera, void* a2, void* a3, void* a4) {
    double dh = 0, dp = 0;
    if (take_turn(kScope, camera, dh, dp)) turn_frame(reinterpret_cast<uintptr_t>(camera) + 0x30, dh, dp);
    return g_scope_original(camera, a2, a3, a4);
}

// First person in vehicles (vtable exe+0x249a950): heading and pitch stored at +0x43c/+0x44c (radians, relative to the
// vehicle, the game clamps them: about +-150 degrees, pitch -8..+15); written +0.3 rad, both kept and the view followed
// (MODLOG 2026-12-06). It isn't updated through slot +0x118 like the others (a hook there never ran), and the turn
// doesn't need its update: every slot but the destructor gets a stub that records the camera (rcx) and counts the call,
// then jumps to the original (any signature). While the count grows the camera is shown, and apply adds the turn to
// +0x43c/+0x44c from the game thread, after checking the object still has this vtable.
constexpr uintptr_t kVehicleFirstPersonVtable = 0x249a950;
constexpr uintptr_t kVehicleHeading = 0x43c, kVehiclePitch = 0x44c;
constexpr int kVehicleSlots = 231;  // code pointers in the vtable (exe .rdata, 2026-12-06)

struct alignas(16) Seen {
    void* camera;     // written by the stubs (rcx)
    uint64_t calls;   // lock inc by the stubs
};
Seen g_vehicle_seen{};

void add_float(uintptr_t at, double delta) {
    float v = 0;
    if (!mem::rd(at, v) || !std::isfinite(v) || std::fabs(v) > 10) return;
    v = float(v + delta);
    mem::guarded_store(at, &v, sizeof v);
}

// A stub per slot in one executable block: mov rax, &seen; mov [rax], rcx; lock inc qword [rax+8]; mov rax, original;
// jmp rax (rax is volatile in the x64 calling convention; the arguments are untouched).
int install_seen_stubs(uintptr_t vtable, int slots, Seen& seen) {
    constexpr size_t kStub = 32;
    auto* block = static_cast<uint8_t*>(VirtualAlloc(nullptr, kStub * slots, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!block) return 0;
    void* originals[256] = {};
    int count = 0;
    for (int i = 1; i < slots && i < 256; ++i) {
        uintptr_t original = 0;
        if (!mem::rd(vtable + uintptr_t(i) * sizeof(void*), original) || !mem::in_module(original)) continue;
        uint8_t* s = block + kStub * i;
        const uint64_t seen_at = reinterpret_cast<uint64_t>(&seen);
        size_t n = 0;
        s[n++] = 0x48; s[n++] = 0xB8; memcpy(s + n, &seen_at, 8); n += 8;            // mov rax, &seen
        s[n++] = 0x48; s[n++] = 0x89; s[n++] = 0x08;                                // mov [rax], rcx
        s[n++] = 0xF0; s[n++] = 0x48; s[n++] = 0xFF; s[n++] = 0x40; s[n++] = 0x08;  // lock inc qword [rax+8]
        s[n++] = 0x48; s[n++] = 0xB8; memcpy(s + n, &original, 8); n += 8;          // mov rax, original
        s[n++] = 0xFF; s[n++] = 0xE0;                                               // jmp rax
        originals[i] = s;
    }
    DWORD old = 0;
    if (!VirtualProtect(block, kStub * slots, PAGE_EXECUTE_READ, &old)) return 0;
    FlushInstructionCache(GetCurrentProcess(), block, kStub * slots);
    for (int i = 1; i < slots && i < 256; ++i)
        if (originals[i] && rtti::patch_slot(vtable, i, originals[i])) ++count;
    return count;
}

template <int N>
void hooked_update_angles(void* camera, float* heading, float* pitch) {
    g_originals[N](camera, heading, pitch);
    after_update(camera, heading, pitch);
}

template <int... N>
constexpr std::array<UpdateAnglesFn, sizeof...(N)> make_hooks(std::integer_sequence<int, N...>) {
    return {&hooked_update_angles<N>...};
}
constexpr auto kHooks = make_hooks(std::make_integer_sequence<int, kFunctionCount>{});

constexpr CameraVtable kFirstPersonCamera = {kFirstPersonVtable, -1, 3, "first person"};
constexpr CameraVtable kVehicleFirstPersonCamera = {kVehicleFirstPersonVtable, -1, 3, "vehicle first person"};
constexpr CameraVtable kScopeCamera = {kScopeVtable, -1, 2, "scope or phone"};

const CameraVtable* camera_of(uintptr_t vtable) {
    for (const CameraVtable& c : kCameras)
        if (c.vtable == vtable) return &c;
    if (vtable == kFirstPersonVtable) return &kFirstPersonCamera;
    if (vtable == kScopeVtable) return &kScopeCamera;
    return vtable == kVehicleFirstPersonVtable ? &kVehicleFirstPersonCamera : nullptr;
}

bool cursor_shown() {
    CURSORINFO ci{sizeof ci};
    return GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor;
}

const wchar_t* exe_name(const std::wstring& path) {
    const size_t at = path.find_last_of(L"\\/");
    return path.c_str() + (at == std::wstring::npos ? 0 : at + 1);
}

class Gta5Engine final : public Engine {
public:
    const char* name() const override { return "GTA5"; }

    // GTA V Enhanced: <root>\GTA5_Enhanced.exe next to common.rpf and x64a.rpf (PlayGTAV.exe is its launcher).
    bool detect(const std::wstring& exe_path) const override {
        const std::wstring dir = exe_path.substr(0, exe_path.find_last_of(L"\\/"));
        return exists(dir + L"\\common.rpf") && exists(dir + L"\\x64a.rpf") && exists(dir + L"\\GTA5_Enhanced.exe");
    }

    bool is_launcher(const std::wstring& exe_path) const override {
        const wchar_t* exe = exe_name(exe_path);
        return _wcsicmp(exe, L"PlayGTAV.exe") == 0 || _wcsicmp(exe, L"GTA5_Enhanced_BE.exe") == 0;
    }

    // The DllMain thread never pumps window messages: another thread pumps the game window (~70 empty pumps a second in
    // play, MODLOG 2026-12-06). Without this no gyro frame ever ran (no GyroLib, no F10 panel).
    bool adopt_pump_thread() const override { return true; }

    void configure() override {}

    // Aiming and first person inherit the default view's settings; GyroLib's panel can give them their own.
    std::vector<ViewInfo> views() const override {
        return {{1, "Default", 0, false}, {2, "Aiming", 1, false}, {3, "First person", 1, false}};
    }

    // The hooked camera's view while one updates; otherwise the gyro as right stick (other cameras), or none while a
    // mouse cursor is shown (menus).
    EngineFrame read_frame() override {
        if (state_ == 0) install();
        EngineFrame f;
        const bool was = cursor_;
        cursor_ = cursor_shown();
        if (cursor_ != was) log("gta5: mouse cursor %s", cursor_ ? "shown (menu)" : "hidden");
        const ULONGLONG now = GetTickCount64();
        // The vehicle first-person camera updates while its methods keep being called (stubs) and it's still alive.
        const uint64_t calls = reinterpret_cast<volatile uint64_t&>(g_vehicle_seen.calls);
        const auto vehicle = reinterpret_cast<uintptr_t>(reinterpret_cast<void* volatile&>(g_vehicle_seen.camera));
        uintptr_t vt = 0;
        const bool alive = vehicle && mem::rd(vehicle, vt) && vt == g_base + kVehicleFirstPersonVtable;
        if (calls != vehicle_calls_) {
            vehicle_calls_ = calls;
            if (alive) {
                g_kinds[kVehicleFirstPerson].last_update = now;
                g_kinds[kVehicleFirstPerson].vtable = kVehicleFirstPersonVtable;
            }
        }
        vehicle_camera_ = alive && ::gyro4all::rage::updating(kVehicleFirstPerson, now) ? vehicle : 0;
        // The shown camera: a first-person one when it updates (the hidden third-person one may update too).
        int shown = -1;
        for (int k : {kScope, kVehicleFirstPerson, kFirstPerson, kThirdPerson})
            if (shown < 0 && state_ > 0 && ::gyro4all::rage::updating(Kind(k), now)) shown = k;
        const bool updating = shown >= 0;
        const uintptr_t vtable = updating ? g_kinds[shown].vtable.load() : 0;
        const CameraVtable* camera = camera_of(vtable);
        if (updating != updating_ || vtable != vtable_) {
            if (updating)
                log("gta5: camera %s (vtable exe+%#llx, view %s) updating: the gyro turns its heading and pitch",
                    camera ? camera->label : "?", static_cast<unsigned long long>(vtable),
                    !camera || camera->view == 1 ? "Default" : camera->view == 2 ? "Aiming" : "First person");
            else
                log("gta5: no hooked camera updating (other camera, menu or loading: gyro as right stick)");
        }
        updating_ = updating;
        vtable_ = vtable;
        f.in_game = true;
        f.cursor = cursor_;
        f.view_id = camera ? camera->view : 1;
        f.no_camera = !updating;
        f.target = updating ? std::string("gta5 camera ") + (camera ? camera->label : "?")
                            : "no hooked camera (gyro as right stick)";
        return f;
    }

    // Degrees, the gyro's senses (pitch up, yaw right), to the game's (radians, heading left, pitch up).
    bool apply(double pitch, double yaw) override {
        if (state_ <= 0) return false;
        g_total_heading.store(g_total_heading.load() - yaw * kRadians);
        g_total_pitch.store(g_total_pitch.load() + pitch * kRadians);
        if (vehicle_camera_) {  // seen this frame (read_frame): its stored angles, the game clamps them
            add_float(vehicle_camera_ + kVehicleHeading, -yaw * kRadians);
            add_float(vehicle_camera_ + kVehiclePitch, pitch * kRadians);
            g_turns.fetch_add(1, std::memory_order_relaxed);
        }
        return true;
    }

    // Only the mouse cursor tells menus apart: GyroLib's "menus only" automatic calibration would never run.
    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (state_ <= 0) return "view=default (gta5: no hook, gyro as right stick)";
        return "view=default gta5: " + std::to_string(g_updates.load()) + " camera updates, " +
               std::to_string(g_turns.load()) + " turned by the gyro" + (cursor_ ? ", cursor shown" : "");
    }

    void status_details() override { g_updates = g_turns = 0; }

private:
    // Replaces the angle update in every known camera vtable, once. Each slot is patched only if it holds its known
    // function (the build check); the on-foot camera's must, or nothing is hooked.
    void install() {
        g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const int slot_index = int(kUpdateAnglesSlot / sizeof(void*));
        int hooked = 0;
        for (const CameraVtable& c : kCameras) {
            const uintptr_t expected = g_base + kFunctions[c.function];
            uintptr_t slot = 0;
            if (!mem::rd(g_base + c.vtable + kUpdateAnglesSlot, slot) || slot != expected) {
                log("gta5: camera %s: vtable exe+%#llx slot +%#llx holds exe+%#llx, not the known exe+%#llx (another "
                    "game build?): not hooked",
                    c.label, static_cast<unsigned long long>(c.vtable),
                    static_cast<unsigned long long>(kUpdateAnglesSlot), static_cast<unsigned long long>(slot - g_base),
                    static_cast<unsigned long long>(kFunctions[c.function]));
                if (c.vtable == kCameras[0].vtable) break;  // not the known build: hook nothing
                continue;
            }
            g_originals[c.function] = reinterpret_cast<UpdateAnglesFn>(expected);
            if (!rtti::patch_slot(g_base + c.vtable, slot_index, reinterpret_cast<void*>(kHooks[c.function]))) {
                log("gta5: camera %s: can't patch vtable exe+%#llx", c.label,
                    static_cast<unsigned long long>(c.vtable));
                if (c.vtable == kCameras[0].vtable) break;
                continue;
            }
            ++hooked;
        }
        state_ = hooked > 0 ? 1 : -1;
        if (hooked > 0)
            log("gta5: angle update (slot +%#llx) hooked in %d of %d camera vtables",
                static_cast<unsigned long long>(kUpdateAnglesSlot), hooked, int(std::size(kCameras)));
        else
            log("gta5: no camera hooked (gyro as right stick)");
        if (hooked > 0) {
            install_update(kFirstPersonVtable, kFirstPersonUpdate, &hooked_first_person_update,
                           g_first_person_original, "first-person camera");
            install_update(kScopeVtable, kScopeUpdate, &hooked_scope_update, g_scope_original,
                           "scope and phone camera");
            const int stubs = install_seen_stubs(g_base + kVehicleFirstPersonVtable, kVehicleSlots, g_vehicle_seen);
            log("gta5: vehicle first-person camera (vtable exe+%#llx): %d of %d slots watched",
                static_cast<unsigned long long>(kVehicleFirstPersonVtable), stubs, kVehicleSlots - 1);
        }
    }

    // A first-person camera (on foot, scope and phone): its update (slot +0x118) is replaced if the slot holds the
    // known function.
    static void install_update(uintptr_t vtable, uintptr_t function, FirstPersonUpdateFn hook,
                               FirstPersonUpdateFn& original, const char* label) {
        uintptr_t slot = 0;
        if (!mem::rd(g_base + vtable + kFirstPersonUpdateSlot, slot) || slot != g_base + function) {
            log("gta5: %s: vtable exe+%#llx slot +%#llx holds exe+%#llx, not the known exe+%#llx: not hooked (gyro as "
                "right stick there)",
                label, static_cast<unsigned long long>(vtable), static_cast<unsigned long long>(kFirstPersonUpdateSlot),
                static_cast<unsigned long long>(slot - g_base), static_cast<unsigned long long>(function));
            return;
        }
        original = reinterpret_cast<FirstPersonUpdateFn>(slot);
        if (!rtti::patch_slot(g_base + vtable, int(kFirstPersonUpdateSlot / sizeof(void*)),
                              reinterpret_cast<void*>(hook))) {
            log("gta5: %s: can't patch its vtable (gyro as right stick there)", label);
            return;
        }
        log("gta5: %s update hooked (vtable exe+%#llx slot +%#llx)", label, static_cast<unsigned long long>(vtable),
            static_cast<unsigned long long>(kFirstPersonUpdateSlot));
    }

    int state_ = 0;  // 0 = not tried, 1 = hooked, -1 = no hook
    bool cursor_ = false;
    bool updating_ = false;
    uintptr_t vtable_ = 0;
    uint64_t vehicle_calls_ = 0;
    uintptr_t vehicle_camera_ = 0;  // the vehicle first-person camera while its stubs keep running (kIdleMs)
};

}  // namespace

Engine& gta5_engine() {
    static Gta5Engine e;
    return e;
}

}  // namespace gyro4all::rage
