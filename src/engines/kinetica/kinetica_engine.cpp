// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Kinetica (Santa Monica Studio, the engine's name in its Lua and debug strings): God of War (2018), Steam, GoW.exe
// (D3D11, SteamStub only). Found by static reading and write tests (MODLOG 2026-12-10).
//
// The view: the camera blender (class camera::Blender, one global: gCameraBlender) keeps the view's own yaw at +0xF2C
// and pitch at +0xFC8, float degrees. Its update builds the final view matrix (+0xAA0: right, up, back, position; Y up,
// right-handed: row 2 points behind the camera) from them every frame and copies them to +0xB24 (yaw) and +0xB20
// (pitch). A write to +0xF2C/+0xFC8 is kept and the view follows; the copies are rewritten within a frame. Pitch grows
// looking up; yaw grows turning left (the view's heading: the look-at code at GoW.exe+0x650C9C takes atan2(-x, -z) of a
// target in camera space, so straight ahead is -z).
// The blender's global is found by the code that loads it (GoW.exe+0x58E8A1): mov rax,[rip+gCameraBlender];
// cmp byte [rax+84Fh],0; je +0Bh; xorps xmm0,xmm0.
// Pauses and cutscenes: the update doesn't run, so a written yaw or pitch doesn't reach its copies. The window message
// pump (the gyro's frame) runs more often than the camera update, so a write is always ahead of its copies for a frame
// or two: only copies behind for longer than kHoldAfter hold the gyro, until they agree again.
#include "kinetica.hpp"

#include "engine.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "util.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>

namespace gyro4all::kinetica {
namespace {

constexpr uint8_t kBlenderCode[] = {0x48, 0x8B, 0, 0, 0, 0, 0, 0x80, 0xB8, 0x4F, 0x08, 0x00, 0x00, 0x00, 0x74, 0x0B, 0x0F, 0x57, 0xC0};
constexpr uint8_t kBlenderMask[] = {0xFF, 0xFF, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
constexpr size_t kDisp = 3, kInsnEnd = 7;

// camera::Blender: the view's yaw and pitch (degrees), their per-frame copies, its mode (3 after a camera reset) and the
// final view matrix.
constexpr uintptr_t kYaw = 0xF2C, kPitch = 0xFC8, kYawCopy = 0xB24, kPitchCopy = 0xB20, kMode = 0x848, kView = 0xAA0;
// The copies agree with the angles within this (degrees) when the update ran; behind for longer than this (ms): the
// update isn't running.
constexpr float kSame = 0.01f;
constexpr ULONGLONG kHoldAfter = 150;
// The pitch the gyro turns to at most, either way (degrees). The game's own stick limits aren't known yet.
constexpr double kMaxPitch = 70.0;
constexpr int kMaxLogs = 30;

struct Angles {
    float yaw = 0, pitch = 0;
};

uintptr_t exe_base() { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)); }

// The exe address the blender's loading code refers to; 0 unless the pattern matches and all matches agree.
uintptr_t find_blender_global() {
    const uintptr_t base = exe_base();
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const uintptr_t end = base + nt->OptionalHeader.SizeOfImage;
    uintptr_t found = 0;
    int hits = 0;
    for (const uintptr_t at : mem::find_pattern(mem::code_sections(base, true), kBlenderCode, kBlenderMask, sizeof kBlenderCode)) {
        int32_t disp = 0;
        if (!mem::rd(at + kDisp, disp)) continue;
        const uintptr_t target = at + kInsnEnd + disp;
        if (target >= base && target < end && target != found) found = target, ++hits;
    }
    if (hits != 1) {
        log("kinetica: the code that loads the camera blender matched %d different addresses; not used", hits);
        return 0;
    }
    log("kinetica: camera blender global at %s (found by its code)", mem::module_offset(found).c_str());
    return found;
}

bool cursor_shown() {
    CURSORINFO ci{sizeof ci};
    return GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor;
}

bool plausible(const Angles& a) {
    return std::isfinite(a.yaw) && std::isfinite(a.pitch) && std::abs(a.yaw) <= 100000 && std::abs(a.pitch) <= 90.5f;
}

class KineticaEngine final : public Engine {
public:
    const char* name() const override { return "Kinetica"; }

    bool detect(const std::wstring& exe_path) const override {
        const std::wstring_view path = exe_path;
        const auto file = path.substr(path.find_last_of(L"\\/") + 1);
        constexpr std::wstring_view kExe = L"GoW.exe";
        return CompareStringOrdinal(file.data(), int(file.size()), kExe.data(), int(kExe.size()), TRUE) == CSTR_EQUAL;
    }

    void configure() override {}

    std::vector<ViewInfo> views() const override { return {{1, "Default"}}; }

    EngineFrame read_frame() override {
        if (!searched_) searched_ = true, global_ = find_blender_global();
        EngineFrame f;
        const bool was = cursor_;
        cursor_ = cursor_shown();
        if (cursor_ != was) log("kinetica: mouse cursor %s", cursor_ ? "shown (menu)" : "hidden");
        f.cursor = cursor_;
        if (!global_) {
            f.no_camera = true, f.in_game = true, f.view_id = 1;
            f.target = "no camera hook (gyro as right stick)";
            return f;
        }
        const uintptr_t had = blender_;
        blender_ = mem::rdp(global_);
        Angles a{}, copy{};
        if (blender_ && !(read(a) && read_copy(copy))) blender_ = 0;
        if (blender_ != had) log("kinetica: camera blender %s", blender_ ? mem::module_offset(blender_).c_str() : "gone");
        if (!blender_) return f;
        int32_t mode = 0;
        if (mem::rd(blender_ + kMode, mode) && mode != mode_) {
            if (mode_logs_ < kMaxLogs && ++mode_logs_) log("kinetica: blender mode %d -> %d", mode_, mode);
            mode_ = mode;
        }
        // The copies behind the angles for longer than kHoldAfter: the update isn't running (pause, cutscene); hold the
        // gyro until they agree again.
        const ULONGLONG now = GetTickCount64();
        const bool same = std::abs(wrap180(double(a.yaw) - copy.yaw)) < kSame && std::abs(a.pitch - copy.pitch) < kSame;
        if (same) behind_since_ = 0;
        else if (!behind_since_) behind_since_ = now;
        const bool updated = !behind_since_ || now - behind_since_ <= kHoldAfter;
        if (updated != updated_ && hold_logs_ < kMaxLogs && ++hold_logs_)
            log("kinetica: camera update %s", updated ? "running" : "not running (pause or cutscene): gyro held");
        updated_ = updated;
        last_ = a;
        f.in_game = true;
        f.paused = !updated;
        f.view_id = 1;
        f.target = "camera::Blender";
        return f;
    }

    void limit_turn(double& pitch, double& /*yaw*/) override {
        Angles a{};
        if (blender_ && read(a)) pitch = std::clamp(pitch, std::min(0.0, -kMaxPitch - a.pitch), std::max(0.0, kMaxPitch - a.pitch));
    }

    // Gyro senses (pitch up, yaw right, degrees): the game's pitch grows up, its yaw grows left.
    bool apply(double pitch, double yaw) override {
        Angles a{};
        if (!blender_ || !updated_ || !std::isfinite(pitch) || !std::isfinite(yaw) || !read(a)) return false;
        const double p = std::clamp(a.pitch + pitch, std::min<double>(a.pitch, -kMaxPitch), std::max<double>(a.pitch, kMaxPitch));
        return store(float(p), float(wrap180(a.yaw - yaw)));
    }

    Recenter recenter_support(std::string& detail) override {
        Angles a{};
        if (!blender_ || !updated_ || !read(a)) {
            detail = "camera not readable or not updating";
            return Recenter::NotYet;
        }
        detail = std::format("pitch {:.1f}", a.pitch);
        return Recenter::Yes;
    }

    bool recenter(double fraction) override {
        Angles a{};
        if (!blender_ || !updated_ || !read(a)) return false;
        return store(float(a.pitch * (1.0 - fraction)), a.yaw);
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        Angles a{};
        if (!blender_ || !read(a)) return false;
        pitch = a.pitch, yaw = -a.yaw, camera = blender_;
        return true;
    }

    bool sees_menus() const override { return false; }

    std::string status_scene() const override {
        if (!global_) return std::format("kinetica: no camera hook (gyro as right stick), cursor={}", int(cursor_));
        if (!blender_) return std::format("kinetica: no camera blender (loading), cursor={}", int(cursor_));
        return std::format("kinetica: blender yaw {:.1f} pitch {:.1f} (deg), mode {}, update {}, cursor={}", last_.yaw,
                           last_.pitch, mode_, updated_ ? "running" : "held", int(cursor_));
    }

private:
    bool read(Angles& a) const {
        return mem::rd(blender_ + kYaw, a.yaw) && mem::rd(blender_ + kPitch, a.pitch) && plausible(a);
    }
    bool read_copy(Angles& a) const {
        return mem::rd(blender_ + kYawCopy, a.yaw) && mem::rd(blender_ + kPitchCopy, a.pitch) && plausible(a);
    }
    bool store(float pitch, float yaw) {
        return mem::guarded_store(blender_ + kYaw, &yaw, sizeof yaw) && mem::guarded_store(blender_ + kPitch, &pitch, sizeof pitch);
    }

    uintptr_t global_ = 0, blender_ = 0;
    bool searched_ = false, cursor_ = false, updated_ = false;
    ULONGLONG behind_since_ = 0;  // since when the copies are behind the angles (0: they agree)
    Angles last_{};
    int32_t mode_ = -1;
    int mode_logs_ = 0, hold_logs_ = 0;
};

}  // namespace

Engine& engine() {
    static KineticaEngine instance;
    return instance;
}

}  // namespace gyro4all::kinetica
