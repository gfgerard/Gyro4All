// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Metal Gear Solid 4: Guns of the Patriots, Master Collection (Steam), mgs4.exe, x64 (MODLOG 2026-12-11). Konami's PC port
// of the PS3 game ("Pela [MPA] x64 BGFX" in version.id); the exe is wrapped in SteamStub, so its code is readable only once
// the game runs. MGSPatriotFix's Ultimate ASI Loader holds winmm.dll, and a version.dll beside the exe never loads (the game
// takes System32's by full path): Gyro4All goes in as an ASI plugin, MGS4\gyro4all.asi, loaded after the game started.
//
// The exe keeps MSVC RTTI with the original class names. Three cameras take the gyro, each found by write tests in game:
// - PL_PLG_CAM_TPS, over the shoulder (L2): angles +0x70 (pitch) and +0x74 (yaw), radians; its input function (vtable
//   slot 11) turns them by the stick's rates (+0x68, +0x6c), clamps them and builds the view. Flags +0x104: bit 2 lets the
//   stick turn the pitch, bit 4 the yaw.
// - PL_SUBCAM_NORMAL, first person (L2 + Triangle): angles +0x30 (pitch) and +0x34 (yaw), radians; its update (vtable
//   slot 4) clamps them and builds the view.
// - KSphericalCamera, the free third-person camera (no aim): int16 angles, 65536 a turn, +0x18c (pitch, grows looking down)
//   and +0x184 (yaw); its update (vtable slot 1) reads its own pad copy, turns them and places the eye around the player.
// All yaws grow turning left, all pitches looking down (tested in game: the free camera raises its eye as +0x18c grows).
// Each hook adds the gyro's turn to its camera's angles right before the game reads them. A camera whose function hasn't
// run for kIdleMs isn't the view (not aiming, paused, a cutscene): the gyro waits. An aiming camera wins over the free one,
// whose update keeps running under it.
//
// The game reads the pad's motion itself while a puppet doll holds someone: the player shakes the controller, and the gyro
// must not shake the view with it (issue #219). Two functions run then: NPC_HUMAN_TLAProc_DamagePuppet's update (vtable
// slot 2, living or dead targets, both dolls; its phase +0x20: 0 = caught, 1 = shaken, 2 and up = let go) and Screaming
// Mantis's own shake reader, called only while she is held. hold_gyro() stops the gyro as long as one of them runs.
#include "mgs4.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace gyro4all::mgs4 {

namespace {

constexpr ULONGLONG kIdleMs = 150;  // a camera not run for this long isn't the view
using Fn = uintptr_t (*)(void*, void*, void*, void*);

struct Camera {
    const char* label;
    const char* rtti_name;
    int slot;
    const char* code;      // read of the angles, inside the function: checks this build is the known one
    uintptr_t code_within;
    uintptr_t pitch, yaw;  // float radians, or int16 with 65536 a turn (int16)
    uintptr_t flags;       // byte: bit 2 = pitch input on, bit 4 = yaw input on (0 = no such byte)
    bool int16 = false;
    double pitch_down = 1;  // +1: the pitch grows looking down, -1: up
    Fn original = nullptr;
    std::atomic<ULONGLONG> last{0};
    std::atomic<uintptr_t> object{0};
    std::atomic<uint8_t> flag_bits{0};
    std::atomic<float> at_pitch{0}, at_yaw{0};  // radians: pitch looking down, yaw left
    double taken_yaw = 0, taken_pitch = 0;      // the gyro's totals this camera has taken (its thread only)
    double rest_yaw = 0, rest_pitch = 0;        // int16 angles: the fraction of a unit not written yet
};

// movss xmm9,[rbx+70h]; movss xmm3,[rbx+74h]; movss xmm0,[rbx+6Ch]; cmp [rbx+0ECh],r12d
Camera g_tps{"over the shoulder", ".?AVPL_PLG_CAM_TPS@@", 11, "F3 44 0F 10 4B 70 F3 0F 10 5B 74 F3 0F 10 43 6C 44 39 A3 EC",
             0x1000, 0x70, 0x74, 0x104};
// movss xmm7,[rbx+30h]; lea rdx,[r11+10h]; movss xmm6,[rbx+34h]
Camera g_first{"first person", ".?AVPL_SUBCAM_NORMAL@@", 4, "F3 0F 10 7B 30 49 8D 53 10 F3 0F 10 73 34", 0x200, 0x30, 0x34, 0};
// The update's start: push rbx; sub rsp,20h; mov rbx,rcx; call <pause flags>; test al,6; jnz; mov rax,[rbx+0D8h]; and
// qword [rax+10h],0FFFFFFFFFFFFF3FFh
Camera g_free{"free", ".?AVKSphericalCamera@@", 1,
              "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? A8 06 0F 85 ?? ?? ?? ?? 48 8B 83 D8 00 00 00 48 81 60 10 FF F3 FF FF",
              1, 0x18c, 0x184, 0, true, 1};

Engine::FrameFn g_frame = nullptr;                // the core's gyro frame (Engine::extra_frames)
std::atomic<double> g_yaw{0}, g_pitch{0};         // the gyro's turn so far (radians: yaw left, pitch looking down)
std::atomic<uintptr_t> g_pause{0};  // the game's pause flags (int; bits 2 and 4 stop the free camera's update), 0 = unknown

// cmp dword [rdi+20h],2; jge; test byte [r13+74h],4: the update's own check of its phase
constexpr const char* kPuppetCode = "83 7F 20 02 0F 8D ?? ?? ?? ?? 41 F6 45 74 04";
constexpr uintptr_t kPuppetPhase = 0x20;
// The start of Screaming Mantis's shake reader, up to its test of +0x5e14
constexpr const char* kMantisCode =
    "48 8B C4 55 41 56 48 8D 68 A1 48 81 EC B8 00 00 00 F3 0F 10 05 ?? ?? ?? ?? 45 33 F6 0F 2F 81 14 5E 00 00";
Fn g_puppet_original = nullptr, g_mantis_original = nullptr;
std::atomic<ULONGLONG> g_shake{0};  // when the game last read a shake for a doll

// The camera's thread, right before the game reads the angles.
void turn(Camera& c, void* self) {
    const auto obj = reinterpret_cast<uintptr_t>(self);
    const ULONGLONG now = GetTickCount64();
    const bool fresh = now - c.last.load(std::memory_order_relaxed) <= kIdleMs && c.object.load() == obj;
    c.last.store(now);
    c.object.store(obj);
    if (g_frame) g_frame();  // the gyro's turn up to now, when this is the thread of the gyro frames
    const double total_yaw = g_yaw.load(), total_pitch = g_pitch.load();
    // A camera back from idle starts from now: what it missed went nowhere.
    double yaw = fresh ? total_yaw - c.taken_yaw : 0, pitch = fresh ? total_pitch - c.taken_pitch : 0;
    c.taken_yaw = total_yaw;
    c.taken_pitch = total_pitch;
    uint8_t bits = 0x6;
    if (c.flags && mem::rd(obj + c.flags, bits)) {
        if (!(bits & 0x2)) pitch = 0;
        if (!(bits & 0x4)) yaw = 0;
    }
    c.flag_bits.store(bits, std::memory_order_relaxed);
    pitch *= c.pitch_down;
    if (c.int16) {
        constexpr double kUnits = 32768 / std::numbers::pi;
        if (!fresh) c.rest_yaw = c.rest_pitch = 0;
        int16_t p = 0, y = 0;
        if (!mem::rd(obj + c.pitch, p) || !mem::rd(obj + c.yaw, y)) return;
        const double up = pitch * kUnits + c.rest_pitch, uy = yaw * kUnits + c.rest_yaw;
        const int ip = int(up), iy = int(uy);
        c.rest_pitch = up - ip;
        c.rest_yaw = uy - iy;
        if (ip != 0 || iy != 0) {
            p = int16_t(p + ip);
            y = int16_t(uint16_t(y) + uint16_t(iy));  // wraps around like the game's own angle
            mem::guarded_store(obj + c.pitch, &p, sizeof p);
            mem::guarded_store(obj + c.yaw, &y, sizeof y);
        }
        c.at_pitch.store(float(p / kUnits * c.pitch_down), std::memory_order_relaxed);
        c.at_yaw.store(float(y / kUnits), std::memory_order_relaxed);
        return;
    }
    float p = 0, y = 0;
    if (!mem::rd(obj + c.pitch, p) || !mem::rd(obj + c.yaw, y)) return;
    if (yaw != 0 || pitch != 0) {
        p += float(pitch);
        y = float(std::remainder(y + yaw, 2 * std::numbers::pi));
        mem::guarded_store(obj + c.pitch, &p, sizeof p);
        mem::guarded_store(obj + c.yaw, &y, sizeof y);
    }
    c.at_pitch.store(p * float(c.pitch_down), std::memory_order_relaxed);
    c.at_yaw.store(y, std::memory_order_relaxed);
}

bool aiming(ULONGLONG now) { return now - g_tps.last.load() <= kIdleMs || now - g_first.last.load() <= kIdleMs; }

uintptr_t hooked_tps(void* self, void* a, void* b, void* d) {
    turn(g_tps, self);
    return g_tps.original(self, a, b, d);
}

uintptr_t hooked_first(void* self, void* a, void* b, void* d) {
    turn(g_first, self);
    return g_first.original(self, a, b, d);
}

// The free camera's update also runs paused (it returns at once then) and while an aiming camera is the view: the gyro
// turns it only when its update goes on and no aiming camera runs.
uintptr_t hooked_free(void* self, void* a, void* b, void* d) {
    uint32_t paused = 0;
    const uintptr_t flags = g_pause.load(std::memory_order_relaxed);
    if (!(flags && mem::rd(flags, paused) && (paused & 0x6)) && !aiming(GetTickCount64())) turn(g_free, self);
    return g_free.original(self, a, b, d);
}

uintptr_t hooked_puppet(void* self, void* a, void* b, void* d) {
    const uintptr_t over = g_puppet_original(self, a, b, d);  // bool: the action is over
    uint32_t phase = 0;
    if (!(over & 0xFF) && mem::rd(reinterpret_cast<uintptr_t>(self) + kPuppetPhase, phase) && phase < 2)
        g_shake.store(GetTickCount64());
    return over;
}

uintptr_t hooked_mantis(void* self, void* a, void* b, void* d) {
    g_shake.store(GetTickCount64());
    return g_mantis_original(self, a, b, d);
}

bool shaking() { return GetTickCount64() - g_shake.load() <= kIdleMs; }

// The free camera's update starts with a call to a getter of the pause flags: mov eax,[rip+X]; ret.
uintptr_t pause_flags(uintptr_t update) {
    int32_t rel = 0, rel2 = 0;
    uint8_t get[7] = {};
    if (!mem::rd(update + 10, rel) || !mem::guarded_copy(get, update + 14 + rel, sizeof get)) return 0;
    if (get[0] != 0x8B || get[1] != 0x05 || get[6] != 0xC3) return 0;
    std::memcpy(&rel2, get + 2, 4);
    return update + 14 + rel + 6 + rel2;
}

std::vector<uintptr_t> find(const char* pattern) {
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(pattern, bytes, mask);
    return mem::find_pattern(mem::code_sections(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))), bytes.data(),
                             mask.data(), bytes.size());
}

// Whether `code` is found in the first `within` bytes of the function: it is the known one.
bool known(uintptr_t function, const char* code, uintptr_t within) {
    for (const uintptr_t hit : find(code))
        if (function && hit >= function && hit - function < within) return true;
    return false;
}

// Patches the camera's vtable slot after checking the function is the known one.
bool hook(Camera& c, const rtti::Image& im, void* replacement) {
    const uintptr_t vtable = rtti::primary_vtable(im, c.rtti_name);
    const uintptr_t function = vtable ? mem::rdp(vtable + c.slot * sizeof(uintptr_t), 1) : 0;
    if (!known(function, c.code, c.code_within)) {
        log("mgs4: %s camera: %s (another build?): no gyro in it", c.label,
            vtable ? std::format("its code at {} isn't the known one", mem::module_offset(function)).c_str()
                   : "class not found");
        return false;
    }
    c.original = reinterpret_cast<Fn>(function);  // before the patch: the game may call it at once
    if (!rtti::patch_slot(vtable, c.slot, replacement)) {
        log("mgs4: %s camera: can't patch its vtable at %s", c.label, mem::module_offset(vtable).c_str());
        return false;
    }
    log("mgs4: %s camera hooked (vtable %s, slot %d, %s)", c.label, mem::module_offset(vtable).c_str(), c.slot,
        mem::module_offset(function).c_str());
    return true;
}

// The two functions that read the pad's shake for a doll.
void hook_shakes(const rtti::Image& im) {
    constexpr int kUpdate = 2;
    const uintptr_t vtable = rtti::primary_vtable(im, ".?AVNPC_HUMAN_TLAProc_DamagePuppet@@");
    const uintptr_t update = vtable ? mem::rdp(vtable + kUpdate * sizeof(uintptr_t), 1) : 0;
    bool puppet = known(update, kPuppetCode, 0x4a0);
    if (puppet) {
        g_puppet_original = reinterpret_cast<Fn>(update);  // before the patch: the game may call it at once
        puppet = rtti::patch_slot(vtable, kUpdate, reinterpret_cast<void*>(&hooked_puppet)) != nullptr;
    }
    const std::vector<uintptr_t> reader = find(kMantisCode);
    const bool mantis = reader.size() == 1 &&
                        hooks::hook_function(reinterpret_cast<void*>(reader[0]), reinterpret_cast<void*>(&hooked_mantis),
                                             reinterpret_cast<void**>(&g_mantis_original));
    log("mgs4: gyro held while a doll is shaken: puppet action %s, Mantis %s", puppet ? "hooked" : "not found (another build?)",
        mantis ? "hooked" : "not found (another build?)");
}

// The view's zoom: the camera manager (one of an array, stride 0x260, from a getter: movsxd rax,ecx; imul rcx,rax,260h;
// lea rax,[rip+X]; add rcx,rax; movss xmm0,[rcx+240h]) blends its source camera's horizontal projection scale
// (cot(horizontal FOV / 2), 1.8 unzoomed at 16:9) into +0x9c, the one the view is drawn with.
constexpr uintptr_t kManagerScale = 0x9c;
uintptr_t find_manager() {
    const std::vector<uintptr_t> hits = find("48 63 C1 48 69 C8 60 02 00 00 48 8D 05 ?? ?? ?? ?? 48 03 C8 F3 0F 10 81 40 02 00 00");
    int32_t rel = 0;
    if (hits.size() != 1 || !mem::rd(hits[0] + 13, rel)) return 0;
    return hits[0] + 17 + rel;
}

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

class Mgs4Engine final : public Engine {
public:
    const char* name() const override { return "MGS4"; }

    // <root>\MGS4\mgs4.exe beside version.id.
    bool detect(const std::wstring& exe_path) const override {
        const size_t slash = exe_path.find_last_of(L"\\/");
        return _wcsicmp(exe_path.c_str() + slash + 1, L"mgs4.exe") == 0 && exists(exe_path.substr(0, slash) + L"\\version.id");
    }

    void extra_frames(FrameFn frame) override { g_frame = frame; }

    // Loaded late by MGSPatriotFix's ASI loader (System32's version.dll is loaded by full path, winmm.dll is the loader's):
    // DllMain runs on the loader's thread, and the game window's thread must become the game thread.
    bool adopt_pump_thread() const override { return true; }

    void configure() override { zoom_reference_ = fov::reference_setting(); }

    void settings_changed() override { zoom_reference_ = fov::reference_setting(); }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    EngineFrame read_frame() override {
        if (!tried_) {  // the first gyro frame: SteamStub has unpacked the code by then
            tried_ = true;
            const rtti::Image im = rtti::exe_image();
            const bool tps = hook(g_tps, im, reinterpret_cast<void*>(&hooked_tps));
            const bool first = hook(g_first, im, reinterpret_cast<void*>(&hooked_first));
            const bool sphere = hook(g_free, im, reinterpret_cast<void*>(&hooked_free));
            if (sphere) {
                g_pause = pause_flags(reinterpret_cast<uintptr_t>(g_free.original));
                if (!g_pause.load()) log("mgs4: free camera: its pause flags not found: the gyro may turn it while paused");
            }
            hooked_ = tps || first || sphere;
            if (hooked_) hook_shakes(im);
            manager_ = find_manager();
            if (manager_) log("mgs4: camera manager at %s: zoom from its projection scale", mem::module_offset(manager_).c_str());
            else log("mgs4: camera manager not found (another build?): no zoom compensation");
        }
        EngineFrame f;
        if (!hooked_) {
            f.in_game = true;
            f.view_id = 1;
            f.no_camera = true;
            f.target = "no camera hook (gyro as right stick)";
            return f;
        }
        const ULONGLONG now = GetTickCount64();
        active_ = nullptr;
        for (Camera* c : {&g_tps, &g_first, &g_free})
            if (!active_ && now - c->last.load() <= kIdleMs) active_ = c;
        if (active_ != logged_) {
            logged_ = active_;
            if (logs_ < 60 && ++logs_) log("mgs4: %s", scene().c_str());
        }
        if (shaking() != shaking_) {
            shaking_ = !shaking_;
            if (shake_logs_ < 60 && ++shake_logs_) log("mgs4: doll shaken: gyro %s", shaking_ ? "held" : "back");
        }
        f.target = scene();
        if (!active_) return f;
        f.in_game = true;
        f.view_id = 1;
        f.zoom_fov = zoom_fov(now);
        return f;
    }

    bool hold_gyro() const override { return shaking_; }

    // Degrees, the gyro's senses: pitch up, yaw right. The totals: yaw left, pitch looking down (each camera's sense: turn()).
    bool apply(double pitch, double yaw) override {
        if (!hooked_ || !active_) return false;
        constexpr double kRad = std::numbers::pi / 180;
        g_yaw.fetch_add(-yaw * kRad);
        g_pitch.fetch_add(-pitch * kRad);
        return true;
    }

    std::string status_scene() const override {
        if (!hooked_) return "view=default (MGS4: no camera hook, gyro as right stick)";
        if (!active_) return "view=none (" + scene() + ")";
        constexpr float kDeg = 180 / std::numbers::pi_v<float>;
        return std::format("view=default {}{} yaw={:.1f} pitch={:.1f} flags={:#x} fov={:.1f} (unzoomed {:.1f})", scene(),
                           shaking_ ? " (gyro held: doll shaken)" : "",
                           active_->at_yaw.load() * kDeg, -active_->at_pitch.load() * kDeg, active_->flag_bits.load(),
                           horizontal_, unzoomed_);
    }

private:
    // The current horizontal FOV against the unzoomed one: ZoomReferenceFOV=, else the last FOV that stood still for
    // kSettledMs with the free camera as the view.
    std::optional<ZoomFov> zoom_fov(ULONGLONG now) {
        constexpr ULONGLONG kSettledMs = 600;
        float scale = 0;
        if (!manager_ || !mem::rd(manager_ + kManagerScale, scale) || !(scale > 0.01f)) return std::nullopt;
        horizontal_ = 2 * std::atan(1.0 / scale) * 180 / std::numbers::pi;
        const bool free = active_ == &g_free;
        if (!free || std::fabs(horizontal_ - settling_) > 0.05) {
            settling_ = horizontal_;
            settling_since_ = now;
        }
        if (free && now - settling_since_ > kSettledMs) unzoomed_ = horizontal_;
        const double aspect = fov::game_window_aspect();
        ZoomFov z;
        z.current_vertical = fov::vertical_from_horizontal(horizontal_, aspect);
        z.reference_vertical = fov::vertical_from_horizontal(zoom_reference_ > 0 ? zoom_reference_ : unzoomed_, aspect);
        if (!fov::is_valid(z.current_vertical) || !fov::is_valid(z.reference_vertical)) return std::nullopt;
        return z;
    }

    std::string scene() const {
        if (!active_) return "no camera of ours runs (paused, a cutscene: the gyro waits)";
        return std::format("{} camera ({})", active_->label, mem::module_offset(active_->object.load()));
    }

    bool tried_ = false, hooked_ = false;
    Camera* active_ = nullptr;
    Camera* logged_ = nullptr;
    int logs_ = 0;
    bool shaking_ = false;  // the game reads the pad's shake for a doll (this frame)
    int shake_logs_ = 0;
    uintptr_t manager_ = 0;      // the camera manager (0: not found)
    double horizontal_ = 0;      // the view's horizontal FOV now (degrees)
    double settling_ = 0;        // the free camera's FOV, unchanged since settling_since_
    ULONGLONG settling_since_ = 0;
    double unzoomed_ = 0;        // the free camera's settled FOV (horizontal degrees; 0: not seen yet)
    double zoom_reference_ = 0;  // ZoomReferenceFOV= (horizontal degrees), 0: unzoomed_
};

}  // namespace

Engine& engine() {
    static Mgs4Engine e;
    return e;
}

}  // namespace gyro4all::mgs4
