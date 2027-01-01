// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Mirror's Edge Catalyst. The look angles (floats, radians) live in two entity properties that a small publisher function
// stores at the game's 30 Hz tick (exe+0x2F42EE0 in the build this was found in):
//   publish(this, data, context): store(this+0x188, data+0x10 yaw), store(this+0x190, data+0x14 pitch), ...
// Each store is a virtual call, `store(writer, context+0x40, value)`, to a small helper that asks the engine for the
// property's address (find(context, writer+0x10, true)) and writes the float there.
// - Written from outside, the stored yaw turns the view and the running direction, and many small steps add up smoothly
//   (tested: 250 writes a second for 3 s turned the camera by the sum asked, standing and running). So the gyro's turn
//   goes straight into the two properties, once per gyro frame.
// - The publisher is hooked only to learn the properties' addresses: after the game's code, the same find() the helper
//   uses is called for both writers. The addresses change with the level and the game's run.
// - Found at run time by code (no exe addresses): the publisher's prologue with its first two stores occurs once, and the
//   store helper's bytes are checked before its find() is called. An inline hook (MinHook).
// - Signs: HID gyro yaw grows turning left and the property takes it as is, so the core's yaw (right positive) is
//   subtracted; pitch up is positive in both.
// - Gate: the publisher ran in the last 200 ms, and the game isn't paused. The publisher (like the camera's own updates)
//   keeps running in the pause menu, so the pause is read from the game's counter of what holds it paused
//   (exe+0x25946E4: 0 in play, 1 in the pause menu and its submenus): a UI entity adds to it on entering when its data
//   says so (byte +0x18) and takes it back on leaving. The counter is found from that code; not found: no pause gate.
#include "fb_camera.hpp"

#include "hooks.hpp"
#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <vector>

namespace gyro4all::fb {

namespace {

// The publisher: mov [rsp+18h],rsi; push rdi; sub rsp,30h; mov [rsp+40h],rbx; mov rbx,rcx; mov rcx,[rcx+188h];
// movaps [rsp+20h],xmm6; mov rdi,rdx; lea rsi,[r8+40h]; test rcx,rcx; je +13h; movss xmm2,[rdx+10h]; mov rax,[rcx+20h];
// add rcx,20h; mov rdx,rsi; call [rax+8]; mov rcx,[rbx+190h]; test rcx,rcx; je +13h; mov rax,[rcx+20h];
// movss xmm2,[rdi+14h]. Register-to-register instructions are left open (either encoding).
constexpr char kPublish[] =
    "48 89 74 24 18 57 48 83 EC 30 48 89 5C 24 40 ?? ?? ?? 48 8B 89 88 01 00 00 0F 29 74 24 20 ?? ?? ?? 49 8D 70 40 "
    "?? ?? ?? 74 13 F3 0F 10 52 10 48 8B 41 20 48 83 C1 20 ?? ?? ?? FF 50 08 48 8B 8B 90 01 00 00 ?? ?? ?? 74 13 "
    "48 8B 41 20 F3 0F 10 57 14";
// The store helper: sub rsp,38h; mov rax,rdx; lea rdx,[rcx+10h]; mov r8b,1; mov rcx,rax; movaps [rsp+20h],xmm6;
// movaps xmm6,xmm2; call find; movss [rax],xmm6.
constexpr uint8_t kStore[] = {0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0xD0, 0x48, 0x8D, 0x51, 0x10, 0x41, 0xB0,
                              0x01, 0x48, 0x89, 0xC1, 0x0F, 0x29, 0x74, 0x24, 0x20, 0x0F, 0x28, 0xF2, 0xE8};
constexpr uint8_t kStoreAfter[] = {0xF3, 0x0F, 0x11, 0x30};  // after the call's rel32
// The pause counter's increment: mov rax,[rsi+28h]; cmp byte [rax+18h],0; je; mov eax,[rip+counter]; inc eax;
// mov [rip+counter],eax; cmp eax,1
constexpr char kPause[] = "48 8B 46 28 80 78 18 00 74 ?? 8B 05 ?? ?? ?? ?? FF C0 89 05 ?? ?? ?? ?? 83 F8 01";
constexpr size_t kPauseLoad = 12, kPauseLoadEnd = 16, kPauseStore = 20, kPauseStoreEnd = 24;  // rel32s, their ends
constexpr uintptr_t kYawWriter = 0x188, kPitchWriter = 0x190;  // the publisher's property writers
constexpr uintptr_t kInterface = 0x20;                         // a writer's store interface
constexpr uintptr_t kContext = 0x40;                           // the context find() takes, from publish()'s third argument
constexpr ULONGLONG kRecentMs = 200;
constexpr float kYawSign = -1.0f, kPitchSign = 1.0f;
constexpr float kMaxAngle = 100.0f;  // anything larger isn't one of the angles
constexpr double kDegToRad = 3.14159265358979323846 / 180.0;

using Publish = void* (*)(uintptr_t self, uintptr_t data, uintptr_t context);
using Find = uintptr_t (*)(uintptr_t context, uintptr_t key, bool write);
Publish g_original = nullptr;

std::atomic<uintptr_t> g_yaw{0}, g_pitch{0};
std::atomic<ULONGLONG> g_last{0};
std::atomic<uint32_t> g_calls{0}, g_unresolved{0}, g_changes{0};
uintptr_t g_pause = 0;  // the game's pause counter, 0 = not found (set in resolve, before the camera is used)

bool paused() {
    int32_t count = 0;
    return g_pause && mem::rd(g_pause, count) && count != 0;
}

// The counter the increment's load and store both address, 0 unless the code occurs exactly once.
uintptr_t find_pause(const std::vector<mem::Range>& code) {
    std::vector<uint8_t> bytes, mask;
    mem::parse_pattern(kPause, bytes, mask);
    const auto found = mem::find_pattern(code, bytes.data(), mask.data(), bytes.size());
    int32_t load = 0, store = 0;
    if (found.size() != 1 || !mem::rd(found[0] + kPauseLoad, load) || !mem::rd(found[0] + kPauseStore, store) ||
        found[0] + kPauseLoadEnd + load != found[0] + kPauseStoreEnd + store) {
        log("fb: Catalyst: the pause counter's code found %zu times (needs 1): the gyro stays on in the pause menu",
            found.size());
        return 0;
    }
    return found[0] + kPauseLoadEnd + load;
}

// The find() a writer's store helper calls, 0 when the helper isn't the expected code.
Find find_of(uintptr_t iface) {
    const uintptr_t table = mem::rdp(iface);
    uintptr_t store = table ? mem::rdp(table + 8, 1) : 0;
    uint8_t code[sizeof kStore + 4 + sizeof kStoreAfter] = {};
    for (int hop = 0; hop < 4 && store; ++hop) {  // jmp thunks
        if (!mem::guarded_copy(code, store, sizeof code)) return nullptr;
        if (code[0] != 0xE9) break;
        int32_t rel = 0;
        std::memcpy(&rel, code + 1, 4);
        store += 5 + rel;
    }
    if (!store || std::memcmp(code, kStore, sizeof kStore) != 0 ||
        std::memcmp(code + sizeof kStore + 4, kStoreAfter, sizeof kStoreAfter) != 0)
        return nullptr;
    int32_t rel = 0;
    std::memcpy(&rel, code + sizeof kStore, 4);
    return reinterpret_cast<Find>(store + sizeof kStore + 4 + rel);
}

// The address of the property a publisher's writer stores to, 0 = none.
uintptr_t property(uintptr_t self, uintptr_t writer_offset, uintptr_t context) {
    const uintptr_t writer = mem::rdp(self + writer_offset);
    if (!writer) return 0;
    const uintptr_t iface = writer + kInterface;
    const Find find = find_of(iface);
    if (!find) return 0;
    __try {
        return find(context + kContext, iface + 0x10, true);
    } __except (mem::guard_filter(GetExceptionInformation())) {
        return 0;
    }
}

void* hk_publish(uintptr_t self, uintptr_t data, uintptr_t context) {
    void* const result = g_original(self, data, context);
    ++g_calls;
    const uintptr_t yaw = property(self, kYawWriter, context);
    const uintptr_t pitch = property(self, kPitchWriter, context);
    if (!yaw || !pitch) {
        if (g_unresolved++ == 0) log("fb: Catalyst: a publisher call without both look properties");
        return result;
    }
    const bool changed = yaw != g_yaw.exchange(yaw);
    if ((pitch != g_pitch.exchange(pitch) || changed) && g_changes++ < 20)
        log("fb: Catalyst: look properties: yaw 0x%llX, pitch 0x%llX (publisher 0x%llX, thread %lu)",
            (unsigned long long)yaw, (unsigned long long)pitch, (unsigned long long)self, GetCurrentThreadId());
    g_last = GetTickCount64();
    return result;
}

bool add(uintptr_t at, float delta) {
    float value = 0;
    if (!at || !mem::rd(at, value) || !(std::abs(value) < kMaxAngle)) return false;
    value += delta;
    return mem::guarded_store(at, &value, sizeof value);
}

class MecCamera final : public Camera {
public:
    const char* game() const override { return "Catalyst"; }

    bool resolve(const TypeTable& types, std::string& why) override {
        if (!types.find("PamClientCharacterCameraComponent"))
            return why = "no PamClientCharacterCameraComponent type", false;
        std::vector<uint8_t> bytes, mask;
        mem::parse_pattern(kPublish, bytes, mask);
        const auto exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto found = mem::find_pattern(mem::code_sections(exe), bytes.data(), mask.data(), bytes.size());
        if (found.size() != 1)
            return why = std::format("the look publisher's code found {} times (needs 1)", found.size()), false;
        publish_ = found[0];
        g_pause = find_pause(mem::code_sections(exe));
        if (g_pause) log("fb: Catalyst: pause counter at %s", mem::module_offset(g_pause).c_str());
        return true;
    }

    bool install(std::string& why) override {
        if (!hooks::hook_function(reinterpret_cast<void*>(publish_), reinterpret_cast<void*>(&hk_publish),
                                  reinterpret_cast<void**>(&g_original)))
            return why = "the look publisher could not be hooked", false;
        log("fb: Catalyst: hooked the look publisher at %s", mem::module_offset(publish_).c_str());
        hooked_ = true;
        return true;
    }

    // Degrees, yaw right / pitch up positive -> the properties' radians.
    bool turn(double pitch, double yaw) override {
        if (!hooked_ || paused() || GetTickCount64() - g_last.load(std::memory_order_relaxed) > kRecentMs) return false;
        bool taken = true;
        if (yaw != 0) taken = add(g_yaw.load(), kYawSign * float(yaw * kDegToRad));
        if (pitch != 0) taken = add(g_pitch.load(), kPitchSign * float(pitch * kDegToRad)) && taken;
        return taken;
    }

    CameraFrame read() override {
        CameraFrame f;
        const bool running = GetTickCount64() - g_last.load(std::memory_order_relaxed) <= kRecentMs;
        const bool pause = paused();
        f.in_game = running && !pause;
        f.active = f.in_game;
        f.target = pause     ? std::string("paused")
                   : running ? std::format("look 0x{:X}", g_yaw.load())
                             : std::string(hooked_ ? "no look publisher running" : "not hooked");
        return f;
    }

    uintptr_t watch_address() const override { return g_yaw.load(std::memory_order_relaxed); }

    std::string status() const override {
        float yaw = 0, pitch = 0;
        mem::rd(g_yaw.load(), yaw);
        mem::rd(g_pitch.load(), pitch);
        return std::format("camera: Catalyst, {}; publisher calls {} ({} without both properties), yaw {:.3f} pitch "
                           "{:.3f} rad, {}",
                           hooked_ ? "hooked" : "not hooked", g_calls.load(), g_unresolved.load(), yaw, pitch,
                           !g_pause ? "pause not detected" : paused() ? "paused" : "not paused");
    }

private:
    uintptr_t publish_ = 0;
    bool hooked_ = false;
};

}  // namespace

std::unique_ptr<Camera> make_mec_camera() { return std::make_unique<MecCamera>(); }

}  // namespace gyro4all::fb
