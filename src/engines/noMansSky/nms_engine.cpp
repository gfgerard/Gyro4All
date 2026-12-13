#include "nms.hpp"

#include "engine.hpp"
#include "hooks.hpp"
#include "host.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "nms_camera.hpp"
#include "nms_ship.hpp"

#include <array>
#include <atomic>
#include <cstring>
#include <intrin.h>
#include <mutex>
#include <windows.h>

namespace gyro4all::nms {
namespace {

// NMS.exe 187408, Steam build 27085133. The global owns the player and camera manager inline.
constexpr uintptr_t kGame = 0x6F76958;
constexpr uintptr_t kPlayer = 0x72CE90;
constexpr uintptr_t kPlayerVtable = 0x4B23C80;
constexpr uintptr_t kCameraManager = 0x92CE40;
constexpr uintptr_t kCameraManagerVtable = 0x4B22E30;
constexpr uintptr_t kActiveCameraMask = 0x128;
constexpr uintptr_t kFirstPersonPlayer = 0x870;
constexpr uintptr_t kVehicleThirdPerson = 0x1740;
constexpr uintptr_t kVehicleThirdPersonVtable = 0x4B234A8;
constexpr uintptr_t kVehicleCockpitInput = kVehicleThirdPerson + 0x350;
constexpr uintptr_t kVehicleCockpitRange = 0x544;
constexpr uintptr_t kPlayerInVehicle = 0x3160;
constexpr uintptr_t kVehicleCameraState = 0x72B77C;
constexpr uintptr_t kPlayerThirdPerson = 0x1F70;
constexpr uintptr_t kPlayerThirdPersonVtable = 0x4B23550;
constexpr uintptr_t kOrbitAngles = 0x260;
constexpr uintptr_t kGameplayUiState = 0x95D560;
constexpr uintptr_t kYawDirection = 0x3480;
constexpr uintptr_t kPitchDegrees = 0x3494;
constexpr uintptr_t kLocalUp = 0x6000;
constexpr uintptr_t kControlledEntity = 0x168;
constexpr uintptr_t kEntityTable = 0x5480F40;
constexpr uintptr_t kVehicleConfig = 0x30;
constexpr uintptr_t kVehicleType = 0x54;
constexpr uintptr_t kCockpitInput = 0x880;
constexpr uintptr_t kComputeInput = 0x1450750;
constexpr uintptr_t kUpdateCockpit = 0x1453310;
constexpr uintptr_t kCockpitReturn = 0x14534E8;
constexpr uintptr_t kVehicleCockpitReturn = 0x6946D9;

struct Camera {
    uintptr_t owner = 0;
    View view = View::None;
    uintptr_t manager = 0;
    bool operator==(const Camera&) const = default;
};

struct ComponentLayout {
    uintptr_t type;
    uintptr_t vtable;
    uintptr_t secondary_vtable;
};

constexpr ComponentLayout kShip{0x5194BE8, 0x4BD1358, 0x4BD1330};
constexpr ComponentLayout kExocraft{0x5194BD8, 0x4BD43A0, 0x4BD4378};

uintptr_t local_component(uintptr_t image, uintptr_t player, ComponentLayout layout) {
    uint64_t handle = 0;
    uint16_t type = 0;
    if (!mem::rd(player + kControlledEntity, handle) || !handle || (handle >> 32) > 0xFEFF ||
        !mem::rd(image + layout.type, type)) return 0;
    const uintptr_t entity = image + kEntityTable + (handle >> 32) * 0x58;
    uint64_t stored_handle = 0;
    std::array<uint64_t, 4> components{};
    uint32_t count = 0;
    if (!mem::rd(entity + 0x50, stored_handle) || stored_handle != handle ||
        !mem::rd(entity + 0x30, components) || !mem::rd(entity + 0x1C, count)) return 0;
    const auto slot = component_slot(components, type);
    const uintptr_t pointers = mem::rdp(entity + 0x20);
    if (!slot || *slot >= count || !pointers) return 0;
    const uintptr_t component = mem::rdp(pointers + *slot * sizeof(uintptr_t));
    if (component && mem::rdp(component) == image + layout.vtable &&
        mem::rdp(component + 0x28) == image + layout.secondary_vtable) return component;
    return 0;
}

bool orbit_view(View view) {
    return view == View::ThirdPerson || is_exocraft(view);
}

bool cockpit_look(View view) {
    return view == View::ShipFreeLook || view == View::ExocraftCockpit;
}

bool matches_build(uintptr_t image) {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    // cGcPlayer's writes to the horizontal view direction and the pitch accumulator.
    constexpr auto yaw_store = std::to_array<uint8_t>({0x0F, 0x11, 0xAE, 0x80, 0x34, 0x00, 0x00});
    constexpr auto pitch_store = std::to_array<uint8_t>({0xF3, 0x0F, 0x11, 0xB6, 0x94, 0x34, 0x00, 0x00});
    std::array<uint8_t, yaw_store.size()> yaw{};
    std::array<uint8_t, pitch_store.size()> pitch{};
    return image && mem::rd(image, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 &&
           dos.e_lfanew < 0x1000 && mem::rd(image + dos.e_lfanew, nt) && nt.Signature == IMAGE_NT_SIGNATURE &&
           nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && nt.FileHeader.TimeDateStamp == 0x6B0DAD3A &&
           nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC && nt.OptionalHeader.SizeOfImage == 0x7825000 &&
           nt.OptionalHeader.AddressOfEntryPoint == 0x77EB310 && mem::rd(image + 0x14ACC43, yaw) && yaw == yaw_store &&
           mem::rd(image + 0x14ACCAD, pitch) && pitch == pitch_store;
}

bool calls_function(uintptr_t image, uintptr_t ret, uintptr_t target) {
    std::array<uint8_t, 5> call{};
    int32_t displacement = 0;
    if (!mem::rd(image + ret - call.size(), call) || call[0] != 0xE8) return false;
    std::memcpy(&displacement, call.data() + 1, sizeof(displacement));
    return int64_t(ret) + displacement == int64_t(target);
}

class NoMansSkyEngine final : public Engine {
public:
    const char* name() const override { return "NoMansSky"; }
    bool detect(const std::wstring& path) const override {
        const auto basename = path.find_last_of(L"\\/") + 1;
        return _wcsicmp(path.c_str() + basename, L"NMS.exe") == 0;
    }

    void configure() override {
        const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (matches_build(image)) {
            image_ = image;
            vehicle_cockpit_verified_ = calls_function(image, kVehicleCockpitReturn, kUpdateCockpit);
            log("nms: camera layout verified for Steam build 27085133 (187408)");
        } else {
            log("nms: unsupported executable build; camera writes disabled");
        }
    }

    std::vector<ViewInfo> views() const override {
        return {{uint32_t(View::FirstPerson), "First person"},
                {uint32_t(View::ThirdPerson), "Third person", uint32_t(View::FirstPerson)},
                {uint32_t(View::ShipFreeLook), "Ship free look", uint32_t(View::FirstPerson)},
                {uint32_t(View::Minotaur), "Minotaur", uint32_t(View::ThirdPerson)},
                {uint32_t(View::Roamer), "Roamer", uint32_t(View::ThirdPerson)},
                {uint32_t(View::Exocraft), "Exocraft", uint32_t(View::ThirdPerson)},
                {uint32_t(View::ExocraftCockpit), "Exocraft cockpit", uint32_t(View::FirstPerson)}};
    }

    SteamMenuActions steam_menu_actions() const override { return {"pause_menu", "inventory"}; }

    EngineFrame read_frame() override {
        EngineFrame frame{};
        if (image_ && !tried_cockpit_hook_) install_cockpit_hook();
        camera_ = active_camera();

        CURSORINFO cursor{sizeof cursor};
        frame.cursor = camera_.owner && GetCursorInfo(&cursor) && (cursor.flags & CURSOR_SHOWING);
        update_cockpit_frame(frame.cursor);
        if (!camera_.owner) return frame;
        frame.in_game = true;
        frame.view_id = uint32_t(camera_.view);
        switch (camera_.view) {
            case View::ThirdPerson: frame.target = "cGcCameraBehaviourPlayerThirdPerson"; break;
            case View::ShipFreeLook: frame.target = "ship cockpit"; break;
            case View::Minotaur: frame.target = "cGcCameraBehaviourThirdPerson (Minotaur)"; break;
            case View::Roamer: frame.target = "cGcCameraBehaviourThirdPerson (Roamer)"; break;
            case View::Exocraft: frame.target = "cGcCameraBehaviourThirdPerson (Exocraft)"; break;
            case View::ExocraftCockpit: frame.target = "exocraft cockpit"; break;
            default: frame.target = "cGcCameraBehaviourFirstPerson"; break;
        }
        return frame;
    }

    void limit_turn(double& pitch, double& /*yaw*/) override {
        if (cockpit_look(camera_.view)) return;
        if (orbit_view(camera_.view)) {
            OrbitAngles current{};
            if (mem::rd(camera_.owner + kOrbitAngles, current) && valid_orbit(current))
                pitch = limit_orbit_pitch(current.pitch, pitch);
            return;
        }
        float current = 0;
        if (camera_.owner && mem::rd(camera_.owner + kPitchDegrees, current) && valid_pitch(current))
            pitch = limit_pitch(current, pitch);
    }

    bool apply(double pitch, double yaw) override {
        const Camera camera = active_camera();
        if (!camera.owner || camera != camera_) return false;
        if (cockpit_look(camera.view)) return turn_cockpit(camera, pitch, yaw);
        if (orbit_view(camera.view)) {
            const uintptr_t address = camera.owner + kOrbitAngles;
            OrbitAngles current{};
            if (!mem::rd(address, current)) return false;
            const auto next = turn_orbit(current, pitch, yaw, camera.view);
            return next && mem::guarded_store(address, &*next, sizeof *next);
        }
        const auto player = camera.owner;

        Look current{};
        Direction up{};
        if (!mem::rd(player + kYawDirection, current.direction) || !mem::rd(player + kPitchDegrees, current.pitch) ||
            !mem::rd(player + kLocalUp, up)) return false;

        const auto next = turn_look(current, up, pitch, yaw);
        if (!next) return false;
        const bool yaw_written = yaw != 0 && mem::guarded_store(player + kYawDirection, &next->direction, sizeof(Direction));
        const bool pitch_written = next->pitch != current.pitch &&
                                   mem::guarded_store(player + kPitchDegrees, &next->pitch, sizeof(float));
        return yaw_written || pitch_written;
    }

    std::string status_scene() const override {
        switch (camera_.view) {
            case View::FirstPerson: return "view=First person (cGcPlayer)";
            case View::ThirdPerson: return "view=Third person (cGcCameraBehaviourPlayerThirdPerson)";
            case View::ShipFreeLook: return "view=Ship free look (cockpit)";
            case View::Minotaur: return "view=Minotaur (cGcCameraBehaviourThirdPerson)";
            case View::Roamer: return "view=Roamer (cGcCameraBehaviourThirdPerson)";
            case View::Exocraft: return "view=Exocraft (cGcCameraBehaviourThirdPerson)";
            case View::ExocraftCockpit: return "view=Exocraft cockpit (cGcCameraBehaviourThirdPerson)";
            default: return "view=none";
        }
    }

private:
    using ComputeInput = float* (*)(uintptr_t, float*, float, uint8_t, uint32_t, uint64_t);
    struct CockpitFrame {
        Camera camera{};
        ShipAxes offset{};
        uint64_t updated = 0;
        bool accepts_gyro = false;
    };

    void install_cockpit_hook() {
        tried_cockpit_hook_ = true;
        constexpr auto prologue = std::to_array<uint8_t>({0x4C, 0x8B, 0xDC, 0x45, 0x88, 0x4B, 0x20});
        std::array<uint8_t, prologue.size()> bytes{};
        hook_owner_ = this;
        cockpit_hook_ = mem::rd(image_ + kComputeInput, bytes) && bytes == prologue &&
                     calls_function(image_, kCockpitReturn, kComputeInput) &&
                     hooks::hook_function(reinterpret_cast<void*>(image_ + kComputeInput),
                                          reinterpret_cast<void*>(&cockpit_input),
                                          reinterpret_cast<void**>(&original_input_));
        log("nms: cockpit look hook %s", cockpit_hook_ ? "installed" : "unavailable");
    }

    void update_cockpit_frame(bool cursor) {
        if (!cockpit_hook_) return;
        // Keep the exocraft's last head target while the quick menu blocks new turns.
        const Camera cockpit = cockpit_look(camera_.view) && (!cursor || camera_.view == View::ExocraftCockpit) &&
                               host::game_has_focus() && !host::panel_open() ? camera_ : Camera{};
        std::scoped_lock lock(cockpit_mutex_);
        const uint64_t now = GetTickCount64();
        if (cockpit_frame_.camera != cockpit || now - cockpit_frame_.updated > 120) cockpit_frame_ = {};
        cockpit_frame_.camera = cockpit;
        cockpit_frame_.updated = now;
        cockpit_frame_.accepts_gyro = !cursor;
    }

    bool turn_cockpit(const Camera& camera, double pitch, double yaw) {
        if (!std::isfinite(pitch) || !std::isfinite(yaw)) return false;
        float yaw_range = 90, pitch_range = 60;
        if (camera.view == View::ExocraftCockpit) {
            if (!mem::rd(camera.owner + kVehicleCockpitRange, yaw_range) || !valid_cockpit_range(yaw_range))
                return false;
            pitch_range = yaw_range;
        }
        std::scoped_lock lock(cockpit_mutex_);
        if (cockpit_frame_.camera != camera || !cockpit_frame_.accepts_gyro) return false;
        const float bounded_pitch = float(std::clamp(pitch, -30.0, 30.0));
        const float bounded_yaw = float(std::clamp(yaw, -30.0, 30.0));
        cockpit_frame_.offset = advance_cockpit_look(cockpit_frame_.offset, bounded_pitch, bounded_yaw,
                                                     yaw_range, pitch_range);
        return pitch != 0 || yaw != 0;
    }

    static float* cockpit_input(uintptr_t input, float* output, float seconds, uint8_t in_ship,
                                uint32_t mode, uint64_t options) {
        const auto caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
        float* result = original_input_(input, output, seconds, in_ship, mode, options);
        if (caller == hook_owner_->image_ + kCockpitReturn && result && result == output)
            hook_owner_->apply_cockpit_input(input, result);
        return result;
    }

    void apply_cockpit_input(uintptr_t input, float* result) {
        if (!host::game_has_focus()) return;
        const Camera camera = active_camera();
        if (!cockpit_look(camera.view)) return;
        const bool exocraft = camera.view == View::ExocraftCockpit;
        if (input != camera.manager + (exocraft ? kVehicleCockpitInput : kCockpitInput)) return;

        ShipAxes gyro{};
        {
            // The simulation reads after the input pump. The gyro belongs to the pump thread.
            std::scoped_lock lock(cockpit_mutex_);
            if (camera != cockpit_frame_.camera || GetTickCount64() - cockpit_frame_.updated > 120) return;
            gyro = cockpit_frame_.offset;
        }
        if (gyro.yaw == 0 && gyro.pitch == 0) return;
        const auto address = reinterpret_cast<uintptr_t>(result);
        ShipAxes native{};
        if (!mem::rd(address, native)) return;
        const ShipAxes combined = add_ship_input(native, gyro);
        const unsigned log_flag = exocraft ? 2u : 1u;
        if (mem::guarded_store(address, &combined, sizeof combined) &&
            !(cockpit_paths_logged_.fetch_or(log_flag) & log_flag))
            log("nms: gyro reached native %s look input", exocraft ? "exocraft cockpit" : "cockpit");
    }

    Camera active_camera() const {
        const uintptr_t game = image_ ? mem::rdp(image_ + kGame) : 0;
        if (!game) return {};

        const uintptr_t manager = game + kCameraManager;
        const uintptr_t player = game + kPlayer;
        uint32_t camera_mask = 0;
        uint8_t gameplay_ui = 0;
        if (mem::rdp(manager) != image_ + kCameraManagerVtable ||
            !mem::rd(manager + kActiveCameraMask, camera_mask) ||
            mem::rdp(player) != image_ + kPlayerVtable) return {};

        if (camera_mask == (1u << 5)) {
            const uintptr_t vehicle = local_component(image_, player, kExocraft);
            const uintptr_t config = vehicle ? mem::rdp(vehicle + kVehicleConfig) : 0;
            const uintptr_t orbit = manager + kVehicleThirdPerson;
            uint32_t type = 0;
            // The on-foot UI flag also clears while an exocraft is being driven.
            if (config && mem::rd(config + kVehicleType, type) && mem::rdp(orbit) == image_ + kVehicleThirdPersonVtable) {
                const View view = exocraft_view(camera_mask, type);
                if (view == View::None) return {};
                float range = 0;
                if (!mem::rd(orbit + kVehicleCockpitRange, range)) return {};
                if (range <= 0) return {orbit, view};
                uint32_t state = 0;
                uint8_t in_vehicle = 0;
                if (vehicle_cockpit_verified_ && cockpit_hook_ && valid_cockpit_range(range) &&
                    mem::rd(game + kVehicleCameraState, state) && (state == 0 || state == 8) &&
                    mem::rd(player + kPlayerInVehicle, in_vehicle) && in_vehicle)
                    return {orbit, View::ExocraftCockpit, manager};
            }
            return {};
        }

        if (!mem::rd(game + kGameplayUiState, gameplay_ui) || gameplay_ui != 1) return {};
        const uintptr_t ship = local_component(image_, player, kShip);
        if (cockpit_hook_ && cockpit_view(camera_mask, ship != 0)) return {ship, View::ShipFreeLook, manager};
        if (ship) return {};

        const View view = on_foot_view(camera_mask, gameplay_ui);
        if (view == View::ThirdPerson) {
            const uintptr_t behavior = manager + kPlayerThirdPerson;
            if (mem::rdp(behavior) == image_ + kPlayerThirdPersonVtable) return {behavior, view};
        }
        if (view == View::FirstPerson && mem::rdp(manager + kFirstPersonPlayer) == player) return {player, view};
        return {};
    }

    uintptr_t image_ = 0;
    Camera camera_{};
    bool vehicle_cockpit_verified_ = false;
    bool tried_cockpit_hook_ = false;
    std::atomic<bool> cockpit_hook_{false};
    std::mutex cockpit_mutex_;
    CockpitFrame cockpit_frame_{};
    std::atomic<unsigned> cockpit_paths_logged_{0};
    static inline ComputeInput original_input_ = nullptr;
    static inline NoMansSkyEngine* hook_owner_ = nullptr;
};

}  // namespace

Engine& engine() {
    static NoMansSkyEngine instance;
    return instance;
}

}  // namespace gyro4all::nms
