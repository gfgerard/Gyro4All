// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "insomniac.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "insomniac_camera.hpp"
#include "log.hpp"
#include "rtti.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>
#include <utility>
#include <windows.h>

namespace gyro4all::insomniac {
namespace {

constexpr auto kViewGetter = std::to_array<uint8_t>({0x4C, 0x8B, 0xD1, 0x44, 0x3B, 0x81, 0xB0, 0, 0, 0, 0x7C, 0x2F});
constexpr auto kActorGetter = std::to_array<uint8_t>({0x44, 0x8B, 0x01, 0x41, 0x8B, 0xD0, 0xC1, 0xEA, 0x14, 0x81, 0xE2, 0xFF, 0x07, 0, 0});
// Sunset Overdrive: CameraSystem's view-to-camera-handle getter (record stride 0x120) and the actor resolver (0xA0).
constexpr auto kSunsetViewGetter = std::to_array<uint8_t>({0x49, 0x63, 0xC0, 0x4C, 0x8D, 0x04, 0xC0, 0x48, 0x8B, 0x41, 0x08, 0x49,
                                                           0xC1, 0xE0, 0x05, 0x41, 0x8B, 0x0C, 0x00, 0x48, 0x8B, 0xC2, 0x89, 0x0A, 0xC3});
constexpr auto kSunsetActorGetter = std::to_array<uint8_t>({0x44, 0x8B, 0x01, 0x41, 0x8B, 0xD0, 0x41, 0x81, 0xE0, 0xFF, 0xFF, 0x0F,
                                                            0x00, 0xC1, 0xEA, 0x14, 0x4B, 0x8D, 0x04, 0x80, 0x48, 0xC1, 0xE0, 0x05});

struct ExecutableBuild {
    std::wstring_view executable;
    const char* name;
    DWORD timestamp;
    DWORD image_size;
    DWORD entry_point;
    uintptr_t view_getter;
    uintptr_t actor_getter;
    const CameraLayout& camera;
    std::span<const uint8_t> view_code = kViewGetter;
    std::span<const uint8_t> actor_code = kActorGetter;
};

constexpr ExecutableBuild kBuilds[] = {
    {L"Spider-Man.exe", "Spider-Man Remastered Steam 4.0630.0.0", 0x6A43CDE7, 0x85FD000, 0x3637C50,
     0x1642040, 0x15A0560, kRemasteredCamera},
    {L"MilesMorales.exe", "Spider-Man: Miles Morales Steam 4.0630.0.0", 0x6A43D053, 0x9016000, 0x3B5EE00,
     0x1B4CBA0, 0x1AA8E20, kMilesMoralesCamera},
    {L"RiftApart.exe", "Ratchet & Clank: Rift Apart Steam 3.630.1.0", 0x6A43E27A, 0x7155000, 0x2D21018,
     0xFC39A0, 0xF1A520, kRiftApartCamera},
    {L"Sunset.exe", "Sunset Overdrive Steam build 3373500", 0x5C096926, 0x4D3D400, 0x23147E8,
     0x19B34F0, 0x17EE710, kSunsetOverdriveCamera, kSunsetViewGetter, kSunsetActorGetter},
};

const ExecutableBuild* build_for_path(std::wstring_view path) {
    const auto basename = path.substr(path.find_last_of(L"\\/") + 1);
    if (basename.empty()) return nullptr;
    for (const auto& build : kBuilds) {
        if (CompareStringOrdinal(basename.data(), static_cast<int>(basename.size()), build.executable.data(),
                                 static_cast<int>(build.executable.size()), TRUE) == CSTR_EQUAL)
            return &build;
    }
    return nullptr;
}

bool matches_build(uintptr_t image, const ExecutableBuild& build) {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    return image && mem::rd(image, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 &&
           dos.e_lfanew < 0x1000 && mem::rd(image + dos.e_lfanew, nt) && nt.Signature == IMAGE_NT_SIGNATURE &&
           nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && nt.FileHeader.TimeDateStamp == build.timestamp &&
           nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC && nt.OptionalHeader.SizeOfImage == build.image_size &&
           nt.OptionalHeader.AddressOfEntryPoint == build.entry_point;
}

bool matches_code(uintptr_t address, std::span<const uint8_t> code) {
    return std::ranges::all_of(code, [&address](uint8_t expected) {
        uint8_t byte = 0;
        return mem::rd(address++, byte) && byte == expected;
    });
}

bool read_angles(uintptr_t mover, const CameraLayout& layout, Angles& angles) {
    return mover && mem::rd(mover + layout.mover_angles, angles) && std::isfinite(angles.yaw) && std::isfinite(angles.pitch) &&
           std::abs(angles.yaw) <= std::numbers::pi + 0.01 && std::abs(angles.pitch) <= std::numbers::pi / 2 + 0.01;
}

constexpr auto kRead = [](uintptr_t address, auto& out) { return mem::rd(address, out); };

class InsomniacEngine final : public Engine {
public:
    const char* name() const override { return "Insomniac"; }
    bool detect(const std::wstring& path) const override { return build_for_path(path) != nullptr; }

    void configure() override {
        wchar_t path[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
        const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* build = length && length < MAX_PATH ? build_for_path({path, length}) : nullptr;
        if (build && matches_build(image, *build)) {
            image_ = image;
            layout_ = &build->camera;
            unverified_ = build;
            settings_changed();
        } else {
            log("insomniac: unsupported executable build; camera writes disabled");
        }
    }

    std::vector<ViewInfo> views() const override {
        return {{.id = 1, .label = "Default", .zoom_available = layout_ && layout_->node_fov}};
    }

    void settings_changed() override { zoom_reference_ = fov::reference_setting(); }

    EngineFrame read_frame() override {
        EngineFrame frame{};
        if (unverified_) verify_code();
        uintptr_t other = 0;
        camera_ = layout_ ? active_camera(image_, *layout_, kRead, &other) : Camera{};
        log_camera(camera_.mover ? camera_.mover : other);
        if (!camera_.mover || !mem::rd(camera_.node + layout_->node_transform, transform_)) {
            camera_ = {};
            last_node_ = 0;
            last_update_ = 0;
            live_ = false;
            return frame;
        }

        const ULONGLONG now = GetTickCount64();
        uint32_t ticks = 0;
        if (layout_->game_ticks) mem::rd(image_ + layout_->game_ticks, ticks);
        const bool moved = layout_->game_ticks ? last_ticks_ != ticks
                                               : last_node_ != camera_.node || last_transform_ != transform_;
        if (last_node_ && moved) last_update_ = now;
        last_node_ = camera_.node;
        last_transform_ = transform_;
        last_ticks_ = ticks;

        CURSORINFO cursor{sizeof cursor};
        frame.cursor = GetCursorInfo(&cursor) && (cursor.flags & CURSOR_SHOWING) && cursor.hCursor;
        frame.in_game = true;
        frame.paused = !last_update_ || now - last_update_ > 150;
        const bool wheel = weapon_wheel_open(image_, *layout_, kRead);
        if (wheel != wheel_) {
            wheel_ = wheel;
            log("insomniac: weapon wheel %s", wheel ? "open: the gyro is off" : "closed");
        }
        game_yaw_turn_ = moved ? read_game_turn() : 0;
        live_ = !frame.paused && !frame.cursor && !wheel;
        frame.view_id = wheel ? 0 : 1;
        frame.zoom_fov = zoom_fov(now);
        frame.target = mover_class_;
        return frame;
    }

    void limit_turn(double& pitch, double& /*yaw*/) override {
        Angles current{};
        if (layout_ && read_angles(camera_.mover, *layout_, current)) pitch = limit_pitch(current.pitch, pitch, range_of(camera_.mover));
    }

    bool apply(double pitch, double yaw) override {
        if (!live_ || !std::isfinite(pitch) || !std::isfinite(yaw)) return false;
        const Camera active = active_camera(image_, *layout_, kRead);
        Angles current{};
        if (active.actor_handle != camera_.actor_handle || active.mover != camera_.mover || !read_angles(active.mover, *layout_, current))
            return false;
        const Angles next = turn(current, pitch, yaw, range_of(active.mover));
        if (!mem::guarded_store(active.mover + layout_->mover_angles, &next, sizeof next)) return false;
        if (pitch != 0 || yaw != 0) {
            const auto write = [](uintptr_t address, const auto& value) { return mem::guarded_store(address, &value, sizeof value); };
            const uintptr_t facing = hold_recentring(image_, *layout_, active.actor, kRead, write);
            if (facing != held_facing_ && facing && hold_logs_ < 5 && ++hold_logs_)
                log("insomniac: the game turns the view along a path (FollowModifierTargetFacing): held off while the gyro turns it");
            held_facing_ = facing;
        }
        return true;
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        if (!live_) return false;
        camera = camera_.mover;
        if (layout_->mover_speed) {  // the mover's own angles, the ones that speed turns: the view adds the game's shakes
            Angles current{};
            if (!read_angles(camera_.mover, *layout_, current)) return false;
            pitch = -current.pitch / kRad;
            yaw = -current.yaw / kRad;
            return true;
        }
        const double x = transform_[8], y = transform_[9], z = transform_[10];
        const double length = std::hypot(x, y, z);
        if (!std::isfinite(length) || length < 0.95 || length > 1.05) return false;
        pitch = std::asin(std::clamp(y / length, -1.0, 1.0)) / kRad;
        yaw = -std::atan2(x, z) / kRad;
        return true;
    }

    double game_yaw_turn() const override { return game_yaw_turn_; }

    std::string status_scene() const override {
        return camera_.mover ? "view=" + mover_class_ : "view=none mover=" + mover_class_;
    }

private:
    // On the first frame, not in configure(): Sunset Overdrive's code is still encrypted while its DLLs load.
    void verify_code() {
        const ExecutableBuild& build = *std::exchange(unverified_, nullptr);
        if (matches_code(image_ + build.view_getter, build.view_code) && matches_code(image_ + build.actor_getter, build.actor_code)) {
            log("insomniac: %s camera layout verified", build.name);
        } else {
            layout_ = nullptr;
            log("insomniac: %s without the expected camera code; camera writes disabled", build.name);
        }
    }

    // The yaw the game turned the mover by itself in its last update (its stick, or its automatic steering), degrees right.
    double read_game_turn() const {
        float speed = 0;
        double seconds = 0;
        if (!layout_->mover_speed || !mem::rd(camera_.mover + layout_->mover_speed, speed) || !std::isfinite(speed) ||
            !mem::rd(image_ + layout_->frame_time, seconds) || !(seconds > 0 && seconds < 0.25))
            return 0;
        return -speed * seconds / kRad;
    }

    PitchRange range_of(uintptr_t mover) const {
        std::array<float, 2> limits{};
        if (!layout_->pitch_limits || !mem::rd(mover + layout_->pitch_limits, limits)) return {};
        return pitch_range(limits[0], limits[1]);
    }

    // The view's FOV (blends included) against the unzoomed one, both vertical. Unzoomed: ZoomReferenceFOV=, else the game's
    // own on-foot FOV where it is known, else the widest the view has held for 2 s. The held ones are logged (not every frame of a zoom's animation).
    std::optional<ZoomFov> zoom_fov(ULONGLONG now) {
        float radians = 0;
        if (!layout_->node_fov || !mem::rd(camera_.node + layout_->node_fov, radians)) return std::nullopt;
        const double degrees = radians / kRad;
        if (!fov::is_valid(degrees)) return std::nullopt;
        if (std::abs(degrees - steady_fov_) > 0.05) {
            steady_fov_ = degrees;
            steady_since_ = now;
        } else if (now - steady_since_ >= 2000) {
            widest_fov_ = std::max(widest_fov_, degrees);
        }
        float on_foot = 0;
        if (layout_->on_foot_fov) mem::rd(image_ + layout_->on_foot_fov, on_foot);
        const double unzoomed = unzoomed_fov(zoom_reference_, on_foot, degrees, widest_fov_);
        const double aspect = fov::game_window_aspect();
        const ZoomFov zoom{fov::vertical_from_horizontal(degrees, aspect), fov::vertical_from_horizontal(unzoomed, aspect)};
        if (!fov::is_valid(zoom.current_vertical) || !fov::is_valid(zoom.reference_vertical)) return std::nullopt;
        if (now - steady_since_ >= 500 && std::abs(degrees - logged_fov_) > 0.2 && fov_logs_ < 200) {
            ++fov_logs_;
            logged_fov_ = degrees;
            log("insomniac: view FOV %.2f degrees horizontal (unzoomed %.2f), vertical %.2f / %.2f", degrees, unzoomed,
                zoom.current_vertical, zoom.reference_vertical);
        }
        return zoom;
    }

    // The view's mover, by its class, when it changes: also the ones the gyro doesn't turn, to see what a part of the
    // game uses.
    void log_camera(uintptr_t mover) {
        if (mover == logged_mover_) return;
        logged_mover_ = mover;
        mover_class_ = mover ? rtti::class_name(mover) : "none";
        if (mover_logs_ < 200 && ++mover_logs_)
            log("insomniac: camera mover %s%s", mover_class_.c_str(), mover && !camera_.mover ? " (not turned)" : "");
    }

    uintptr_t image_ = 0;
    const CameraLayout* layout_ = nullptr;
    const ExecutableBuild* unverified_ = nullptr;  // its code hasn't been checked yet
    Camera camera_{};
    uintptr_t last_node_ = 0;
    ULONGLONG last_update_ = 0;
    std::array<float, 16> transform_{}, last_transform_{};
    uint32_t last_ticks_ = 0;
    uintptr_t logged_mover_ = 0;
    std::string mover_class_ = "none";
    int mover_logs_ = 0;
    double zoom_reference_ = 0;  // ZoomReferenceFOV= (horizontal degrees), 0: unset
    double steady_fov_ = 0, widest_fov_ = 0, logged_fov_ = 0;
    ULONGLONG steady_since_ = 0;
    int fov_logs_ = 0;
    uintptr_t held_facing_ = 0;
    int hold_logs_ = 0;
    bool wheel_ = false;  // the weapon wheel is open
    double game_yaw_turn_ = 0;
    bool live_ = false;
};

}  // namespace

Engine& engine() {
    static InsomniacEngine instance;
    return instance;
}

}  // namespace gyro4all::insomniac
