#include "insomniac.hpp"

#include "engine.hpp"
#include "insomniac_camera.hpp"
#include "log.hpp"

#include <array>
#include <string_view>
#include <windows.h>

namespace gyro4all::insomniac {
namespace {

struct ExecutableBuild {
    std::wstring_view executable;
    const char* name;
    DWORD timestamp;
    DWORD image_size;
    DWORD entry_point;
    uintptr_t view_getter;
    uintptr_t actor_getter;
    const CameraLayout& camera;
};

constexpr ExecutableBuild kBuilds[] = {
    {L"Spider-Man.exe", "Spider-Man Remastered Steam 4.0630.0.0", 0x6A43CDE7, 0x85FD000, 0x3637C50,
     0x1642040, 0x15A0560, kRemasteredCamera},
    {L"MilesMorales.exe", "Spider-Man: Miles Morales Steam 4.0630.0.0", 0x6A43D053, 0x9016000, 0x3B5EE00,
     0x1B4CBA0, 0x1AA8E20, kMilesMoralesCamera},
};

constexpr auto kViewGetter = std::to_array<uint8_t>({0x4C, 0x8B, 0xD1, 0x44, 0x3B, 0x81, 0xB0, 0, 0, 0, 0x7C, 0x2F});
constexpr auto kActorGetter = std::to_array<uint8_t>({0x44, 0x8B, 0x01, 0x41, 0x8B, 0xD0, 0xC1, 0xEA, 0x14, 0x81, 0xE2, 0xFF, 0x07, 0, 0});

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
    std::array<uint8_t, kViewGetter.size()> view{};
    std::array<uint8_t, kActorGetter.size()> actor{};
    return image && mem::rd(image, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 &&
           dos.e_lfanew < 0x1000 && mem::rd(image + dos.e_lfanew, nt) && nt.Signature == IMAGE_NT_SIGNATURE &&
           nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && nt.FileHeader.TimeDateStamp == build.timestamp &&
           nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC && nt.OptionalHeader.SizeOfImage == build.image_size &&
           nt.OptionalHeader.AddressOfEntryPoint == build.entry_point && mem::rd(image + build.view_getter, view) &&
           view == kViewGetter && mem::rd(image + build.actor_getter, actor) && actor == kActorGetter;
}

bool read_angles(uintptr_t mover, Angles& angles) {
    return mover && mem::rd(mover + kMoverAngles, angles) && std::isfinite(angles.yaw) && std::isfinite(angles.pitch) &&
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
            log("insomniac: %s camera layout verified", build->name);
        } else {
            log("insomniac: unsupported executable build; camera writes disabled");
        }
    }

    std::vector<ViewInfo> views() const override { return {{1, "Default"}}; }

    EngineFrame read_frame() override {
        EngineFrame frame{};
        camera_ = layout_ ? active_camera(image_, *layout_, kRead) : Camera{};
        if (!camera_.mover || !mem::rd(camera_.node + kViewTransform, transform_)) {
            camera_ = {};
            last_node_ = 0;
            last_update_ = 0;
            live_ = false;
            return frame;
        }

        const ULONGLONG now = GetTickCount64();
        if (last_node_ && (last_node_ != camera_.node || last_transform_ != transform_)) last_update_ = now;
        last_node_ = camera_.node;
        last_transform_ = transform_;

        CURSORINFO cursor{sizeof cursor};
        frame.cursor = GetCursorInfo(&cursor) && (cursor.flags & CURSOR_SHOWING) && cursor.hCursor;
        frame.in_game = true;
        frame.paused = !last_update_ || now - last_update_ > 150;
        live_ = !frame.paused && !frame.cursor;
        frame.view_id = 1;
        frame.target = "FollowCameraMover";
        return frame;
    }

    void limit_turn(double& pitch, double& /*yaw*/) override {
        Angles current{};
        if (read_angles(camera_.mover, current)) pitch = limit_pitch(current.pitch, pitch);
    }

    bool apply(double pitch, double yaw) override {
        if (!live_ || !std::isfinite(pitch) || !std::isfinite(yaw)) return false;
        const Camera active = active_camera(image_, *layout_, kRead);
        Angles current{};
        if (active.actor_handle != camera_.actor_handle || active.mover != camera_.mover || !read_angles(active.mover, current))
            return false;
        const Angles next = turn(current, pitch, yaw);
        return mem::guarded_store(active.mover + kMoverAngles, &next, sizeof next);
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        if (!live_) return false;
        const double x = transform_[8], y = transform_[9], z = transform_[10];
        const double length = std::hypot(x, y, z);
        if (!std::isfinite(length) || length < 0.95 || length > 1.05) return false;
        pitch = std::asin(std::clamp(y / length, -1.0, 1.0)) / kRad;
        yaw = -std::atan2(x, z) / kRad;
        camera = camera_.mover;
        return true;
    }

    std::string status_scene() const override { return camera_.mover ? "view=FollowCameraMover" : "view=none"; }

private:
    uintptr_t image_ = 0;
    const CameraLayout* layout_ = nullptr;
    Camera camera_{};
    uintptr_t last_node_ = 0;
    ULONGLONG last_update_ = 0;
    std::array<float, 16> transform_{}, last_transform_{};
    bool live_ = false;
};

}  // namespace

Engine& engine() {
    static InsomniacEngine instance;
    return instance;
}

}  // namespace gyro4all::insomniac
