// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Godot 4.1+ (64-bit). The camera is the active Camera3D; the gyro turns the node rotations or script variables its game
// turns it through, found by the search (godot_search.cpp) and kept in the game's profile per camera ([Godot], [Godot.N]).
// Until they are found the gyro goes to the game as right-stick input, whose turns teach the search as the player's do.
#include "godot.hpp"

#include "fov.hpp"
#include "godot_api.hpp"
#include "godot_search.hpp"
#include "godot_states.hpp"
#include "host.hpp"
#include "log.hpp"
#include "notice_text.hpp"
#include "notify.hpp"
#include "pitch_stop.hpp"
#include "settings.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <map>

namespace gyro4all::godot {
namespace {

constexpr int kMaxCameras = 16;

class GodotEngine final : public Engine {
public:
    const char* name() const override { return "Godot"; }

    // Godot's Windows export templates have a "pck" section, whether the game's data is embedded there or not.
    bool detect(const std::wstring& exe_path) const override {
        std::ifstream file(exe_path.c_str(), std::ios::binary);
        char head[4096]{};
        file.read(head, sizeof head);
        const size_t n = size_t(file.gcount());
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(head);
        if (n < sizeof(IMAGE_DOS_HEADER) || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0) return false;
        const size_t pe = size_t(dos->e_lfanew);
        if (pe + sizeof(IMAGE_NT_HEADERS) > n) return false;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(head + pe);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
        const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            if (reinterpret_cast<const char*>(section + 1) > head + n) return false;
            if (std::memcmp(section->Name, "pck\0\0\0\0", 8) == 0) return true;
        }
        return false;
    }

    void configure() override { load_settings(); }
    void settings_changed() override { load_settings(); }
    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        gameplay_ = false;
        readable_ = false;
        camera_ = nullptr;
        state_ = api_update();
        if (state_ == ApiState::Waiting) return f;
        f.view_id = 1;
        f.in_game = true;
        f.no_camera = true;
        if (state_ == ApiState::Failed) {
            f.target = "no Godot interface (gyro as right stick)";
            return f;
        }
        Object* tree = call_object(singleton("Engine"), "get_main_loop");
        Variant paused;
        f.paused = call(tree, "is_paused", paused) && paused.boolean();
        // Input.MouseMode: 0 visible, 1 hidden, 2 captured, 3 confined (visible), 4 confined and hidden.
        const int64_t mouse = call_int(singleton("Input"), "get_mouse_mode");
        f.cursor = mouse == 0 || mouse == 3;
        camera_ = active_camera(call_object(tree, "get_root"));
        if (!camera_ || !read_angles(camera_, angles_)) {
            f.no_camera = f.in_game = false;
            f.view_id = 0;
            last_camera_ = 0;
            search_.stop();
            return f;
        }
        readable_ = true;
        const ObjectId id = id_of(camera_);
        const bool same = id == last_camera_;
        double turned = 0;
        if (!same) new_camera(id);
        else yaw_total_ += turned = std::remainder(angles_.yaw - last_angles_.yaw, 360.0);
        last_angles_ = angles_;
        read_menu(f, tree, mouse);
        if (states_) states_frame(camera_, call_object(tree, "get_root"));
        if (look_stale_) load_look();
        const std::string off = failed_condition(camera_, look_);
        if (off != look_off_) {
            look_off_ = off;
            log("godot: Look=: %s", off.empty() ? "all conditions hold" : ("the game doesn't let the player look (" + off + ")").c_str());
        }
        gameplay_ = look_off_.empty() && !f.paused && !f.cursor && !host::panel_open() && host::game_has_focus();
        const bool look = host::mouse_moving() || (host::right_stick_moving() && !host::stick_hidden());
        double state = 0;
        const bool has_state = state_angle(Yaw, state);
        if (same && gameplay_ && look && has_state && have_state_ &&
            look_check_.add(turned, std::remainder(state - last_state_, 360.0))) {
            log("godot: the player turned the camera but not the values the gyro turns: searching again");
            view_ = {};
            look_check_ = {};
            search_.start(camera_, view_);
        }
        have_state_ = has_state;
        last_state_ = state;
        if (search_.frame(camera_, {yaw_total_, angles_.pitch}, gameplay_, look)) {
            view_ = search_.view();
            save_view();
            if (!search_.running()) notify::show(notice::text<notice::Id::ProbeCameraAdded>(), 10);
            search_notice_at_ = GetTickCount64();  // the missing axis is asked for at once
        }
        search_notice();
        const bool yaw = !view_.axis[Yaw].empty(), pitch = !view_.axis[Pitch].empty();
        f.no_camera = !yaw;
        f.no_camera_for_now = true;
        f.stick_pitch = yaw && !pitch;
        f.target = key_;
        if (!look_off_.empty()) f.view_id = 0;
        if (f.no_camera) return f;
        if (test_turn_) run_test_turn();
        read_zoom(f);
        return f;
    }

    bool hold_gyro() const override { return search_.holds_gyro(); }

    // Judged on the value the gyro writes, not on the camera: a game that applies it on its physics steps (60 a second) turns
    // the camera many frames later.
    void limit_turn(double& pitch, double& /*yaw*/) override {
        // Without the yaw the turn goes to the game's stick: the view staying behind it is no limit.
        double state = 0;
        if (!readable_ || view_.axis[Yaw].empty() || !state_angle(Pitch, state)) return;
        pitch = std::clamp(pitch, std::min(0.0, -kPitchEnd - angles_.pitch), std::max(0.0, kPitchEnd - angles_.pitch));
        pitch_stop_.trim(state, pitch);
        // A game that only limits the camera lets the value run past it, and the way back would then start with nothing: a
        // value that moved while the camera stayed goes back to where the camera stopped.
        const ULONGLONG now = GetTickCount64();
        if (std::abs(angles_.pitch - wind_camera_) > 0.05 || !wind_since_) {
            wind_camera_ = angles_.pitch, wind_state_ = state, wind_since_ = now, wind_blocked_ = 0;
        } else if (now - wind_since_ >= 100 && std::abs(state - wind_state_) > 2) {
            wind_blocked_ = state > wind_state_ ? 1 : -1;
            view_.turn(Pitch, wind_state_ - state);
        }
        if (pitch * wind_blocked_ > 0) pitch = 0;
    }

    bool apply(double pitch, double yaw) override {
        if (!camera_ || view_.axis[Yaw].empty()) return false;
        if (yaw != 0 && !view_.turn(Yaw, yaw)) return lost();
        if (pitch != 0 && !view_.axis[Pitch].empty() && !view_.turn(Pitch, pitch)) return lost();
        return true;
    }

    Recenter recenter_support(std::string& detail) override {
        detail = key_ + " (level pitch)";
        return readable_ && !view_.axis[Pitch].empty() ? Recenter::Yes : Recenter::NotYet;
    }
    bool recenter(double fraction) override {
        return readable_ && !view_.axis[Pitch].empty() && view_.turn(Pitch, -angles_.pitch * fraction);
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        if (!readable_ || !state_angle(Yaw, yaw)) return false;
        if (!state_angle(Pitch, pitch)) pitch = angles_.pitch;
        camera = uintptr_t(last_camera_);
        return true;
    }

    std::string status_scene() const override {
        if (state_ != ApiState::Ready) return state_ == ApiState::Failed ? "godot: no interface" : "godot: starting";
        return std::format("camera={} yaw={} pitch={}{}", readable_ ? key_ : "none", targets_text(targets(Yaw)),
                           targets_text(targets(Pitch)), search_.running() ? " searching" : "");
    }

private:
    static constexpr double kPitchEnd = 89;

    void load_settings() {
        zoom_reference_ = fov::reference_setting();
        test_turn_ = settings::get(L"GodotTestTurn", 0) != 0;
        states_ = settings::get(L"GodotStates", 0) != 0;
        look_stale_ = true;  // read for the active camera on the next frame
    }

    void load_look() {
        look_stale_ = false;
        const std::wstring section = find_section(false);
        look_ = section.empty() ? std::vector<Condition>() : parse_conditions(settings::profile_string(section.c_str(), L"Look"));
    }

    // GodotTestTurn=1: once per camera, a 10 degree turn right and 5 towards level through the view, and what the camera
    // did. Checks a profile without a controller.
    void run_test_turn() {
        constexpr int kSteps = 20;
        const ULONGLONG now = GetTickCount64();
        if (tested_ == last_camera_ || !gameplay_ || search_.running()) return;
        if (!test_at_) {
            test_at_ = now + 1500;
            test_step_ = 0;
        }
        if (now < test_at_) return;
        if (test_step_ == 0) test_from_ = {yaw_total_, angles_.pitch}, test_pitch_ = angles_.pitch > 0 ? -5 : 5;
        if (test_step_ < kSteps) {
            ++test_step_;
            view_.turn(Yaw, 10.0 / kSteps);
            view_.turn(Pitch, test_pitch_ / kSteps);
            if (test_step_ == kSteps) test_at_ = now + 700;
            return;
        }
        log("godot: test turn: asked yaw 10.00 pitch %.2f, the camera turned yaw %.2f pitch %.2f", test_pitch_,
            yaw_total_ - test_from_.yaw, angles_.pitch - test_from_.pitch);
        tested_ = last_camera_;
        test_at_ = 0;
    }

    // A menu opened with the pad may neither show the cursor nor pause the scene tree: the player's node (or the camera's)
    // doesn't run then (process_mode), or a control has the pad's focus.
    void read_menu(EngineFrame& f, Object* tree, int64_t mouse) {
        Object* player = view_.axis[Yaw].empty() ? nullptr : from_id(view_.axis[Yaw].front().node);
        Variant runs;
        const bool stopped = call(player ? player : camera_, "can_process", runs) && !runs.boolean();
        bool focus = false;
        for (Object* viewport : {call_object(tree, "get_root"), call_object(camera_, "get_viewport")}) {
            Object* control = call_object(viewport, "gui_get_focus_owner");
            Variant visible;
            focus = focus || (control && !is_class(control, "SubViewportContainer") &&
                              call(control, "is_visible_in_tree", visible) && visible.boolean());
        }
        const int state = int(mouse) * 8 + f.paused * 4 + stopped * 2 + focus;
        if (state != menu_state_ && menu_lines_ < 60) {
            menu_state_ = state;
            ++menu_lines_;
            log("godot: mouse mode %d, tree %s, player %s, %s%s", int(mouse), f.paused ? "paused" : "running",
                stopped ? "stopped" : "running", focus ? "a control has the focus" : "no control has the focus",
                menu_lines_ == 60 ? " (no more of these lines)" : "");
        }
        f.paused = f.paused || stopped;
        f.cursor = f.cursor || focus;
    }

    // The window's active camera; a game that draws its world in a SubViewport (a lower resolution, post-processing) has
    // none there: the camera of the SubViewport nested least in others, the largest of those. Levels bring others, so it is
    // looked for again every second.
    Object* active_camera(Object* root) {
        if (Object* camera = call_object(root, "get_camera_3d")) return camera;
        Object* camera = call_object(from_id(viewport_), "get_camera_3d");
        const ULONGLONG now = GetTickCount64();
        if (now < viewport_search_) return camera;
        viewport_search_ = now + 1000;
        const Variant pattern = Variant::name("*"), type = Variant::name("SubViewport"), yes = Variant::of(int64_t(1)), no = Variant::of(int64_t(0));
        Variant list;
        if (!call(root, "find_children", list, {&pattern, &type, &yes, &no})) return camera;
        const ObjectId root_id = id_of(root), current = viewport_;
        int best_depth = 0;
        double best_area = 0;
        camera = nullptr;
        for (const Variant& entry : items(list)) {
            Object* viewport = entry.object();
            Object* candidate = call_object(viewport, "get_camera_3d");
            Variant rect;
            if (!candidate || !call(viewport, "get_visible_rect", rect)) continue;
            int depth = 0;
            for (Object* parent = call_object(viewport, "get_parent"); parent && depth < 16; ++depth) {
                Object* outer = call_object(parent, "get_viewport");
                if (!outer || id_of(outer) == root_id) break;
                parent = call_object(outer, "get_parent");
            }
            double w = 0, h = 0;
            rect_size(rect, w, h);
            const ObjectId id = id_of(viewport);
            // As good as the one in use: no change.
            const bool better = !camera || depth < best_depth || (depth == best_depth && (w * h > best_area || (w * h == best_area && id == current)));
            if (!better) continue;
            camera = candidate, best_depth = depth, best_area = w * h, viewport_ = id;
        }
        return camera;
    }

    // The angle in the value the gyro turns, in degrees; any zero.
    bool state_angle(int axis, double& degrees) const {
        if (view_.axis[axis].empty()) return false;
        const BoundTarget& b = view_.axis[axis].front();
        double value = 0;
        if (!b.value.read(value)) return false;
        degrees = value / b.target.scale;
        if (axis == Yaw) degrees = std::remainder(degrees, 360.0);
        return true;
    }

    static void rect_size(Variant& rect, double& w, double& h) {
        Variant size;
        Vec3 v;
        // Rect2.get_center() needs no field access: half the size, for a rectangle at 0,0.
        if (call(rect, "get_center", size) && size.vector(v)) w = 2 * v.x, h = 2 * v.y;
    }

    static bool read_angles(Object* camera, Angles& out) {
        Variant transform;
        Vec3 rows[3];
        if (!call(camera, "get_global_transform", transform) || !transform.basis(rows)) return false;
        const double length = std::sqrt(rows[0].z * rows[0].z + rows[1].z * rows[1].z + rows[2].z * rows[2].z);
        if (!(length > 1e-6)) return false;
        out = godot::view_angles(-rows[0].z / length, -rows[1].z / length, -rows[2].z / length);
        return true;
    }

    // The same camera in every level: the scene it was made in and its place there.
    static std::string camera_key(Object* camera) {
        Object* owner = call_object(camera, "get_owner");
        const std::string scene = owner ? call_text(owner, "get_scene_file_path") : std::string();
        const Variant argument = Variant::object(camera);
        Variant path;
        if (!scene.empty() && call(owner, "get_path_to", path, {&argument})) return stable_path(scene + "::" + path.text());
        return stable_path(call_text(camera, "get_path"));
    }

    void new_camera(ObjectId id) {
        last_camera_ = id;
        yaw_total_ = angles_.yaw;
        look_check_ = {};
        have_state_ = false;
        pitch_stop_.reset();
        wind_since_ = 0;
        search_.stop();
        view_ = {};
        key_ = camera_key(camera_);
        look_stale_ = true;
        const std::wstring section = find_section(false);
        for (int axis = 0; axis < 2 && !section.empty(); ++axis)
            for (const Target& target : parse_targets(settings::profile_string(section.c_str(), kKeys[axis]))) {
                BoundTarget bound;
                if (bind(camera_, target, bound)) view_.axis[axis].push_back(bound);
                else if (view_.axis[axis].empty()) break;  // without the value itself, its copies turn nothing
            }
        const bool whole = !view_.axis[Yaw].empty() && !view_.axis[Pitch].empty();
        log("godot: camera %s%s", key_.c_str(), whole ? ": turned through the profile's values" : "");
        if (!whole) search_.start(camera_, view_);
    }

    std::vector<Target> targets(int axis) const {
        std::vector<Target> out;
        for (const BoundTarget& b : view_.axis[axis]) out.push_back(b.target);
        return out;
    }

    static std::wstring wide(const std::string& text) {
        std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()));
        return out;
    }

    // This camera's profile section: [Godot], [Godot.2]... with its Camera=. free: else the first unused one.
    std::wstring find_section(bool free) const {
        std::wstring unused;
        for (int i = 1; i <= kMaxCameras; ++i) {
            const std::wstring section = i == 1 ? L"Godot" : L"Godot." + std::to_wstring(i);
            const std::string camera = stable_path(settings::profile_string(section.c_str(), L"Camera"));
            if (camera == key_ || camera == narrow(wide(key_))) return section;
            if (camera.empty() && unused.empty()) unused = section;
        }
        return free ? unused : std::wstring();
    }

    void save_view() {
        const std::wstring section = find_section(true);
        log("godot: camera %s: yaw %s, pitch %s%s", key_.c_str(), targets_text(targets(Yaw)).c_str(), targets_text(targets(Pitch)).c_str(),
            section.empty() ? " (no free profile section: not saved)" : "");
        if (section.empty()) return;
        const std::wstring& path = settings::profile_path();
        CreateDirectoryW(path.substr(0, path.find_last_of(L"\\/")).c_str(), nullptr);
        std::wstring text = wide(key_);
        for (int axis = 0; axis < 2; ++axis) text += wide(targets_text(targets(axis)));
        if (std::any_of(text.begin(), text.end(), [](wchar_t c) { return c > 127; }) && !settings::make_utf16(path))
            log("godot: the profile couldn't be made UTF-16: this camera's names may not be recognised next time");
        WritePrivateProfileStringW(section.c_str(), L"Camera", wide(key_).c_str(), path.c_str());
        for (int axis = 0; axis < 2; ++axis)
            if (!view_.axis[axis].empty())
                WritePrivateProfileStringW(section.c_str(), kKeys[axis], wide(targets_text(targets(axis))).c_str(), path.c_str());
    }

    // A node of the view was freed under the same camera.
    bool lost() {
        last_camera_ = 0;  // bound again on the next frame
        return false;
    }

    // What the player has to do while the search runs: after a moment of play, then once a minute, three times per camera.
    void search_notice() {
        const ULONGLONG now = GetTickCount64();
        if (!search_.running() || !gameplay_) {
            search_notice_at_ = 0;
            return;
        }
        if (!search_notice_at_) search_notice_at_ = now + 1500;
        if (now < search_notice_at_) return;
        search_notice_at_ = now + 60000;
        const bool pitch_only = !view_.axis[Yaw].empty();
        if (++search_notices_[key_ + (pitch_only ? "|pitch" : "")] > 3) return;
        notify::show(pitch_only ? notice::text<notice::Id::GodotPitchMissing>() : notice::text<notice::Id::GodotSearching>(), 15);
    }

    void read_zoom(EngineFrame& f) {
        if (zoom_reference_ <= 0) return;
        Variant fov;
        double current = 0;
        // Projection 0: perspective. KeepAspect 0: the fov is the horizontal one.
        if (call_int(camera_, "get_projection") != 0 || !call(camera_, "get_fov", fov) || !fov.number(current)) return;
        const double aspect = fov::game_window_aspect();
        if (call_int(camera_, "get_keep_aspect_mode") == 0) current = fov::vertical_from_horizontal(current, aspect);
        const double reference = fov::vertical_from_horizontal(zoom_reference_, aspect);
        if (fov::is_valid(current) && fov::is_valid(reference)) f.zoom_fov = ZoomFov{current, reference};
    }

    static constexpr const wchar_t* kKeys[2] = {L"Yaw", L"Pitch"};

    ApiState state_ = ApiState::Waiting;
    Object* camera_ = nullptr;  // this frame's
    bool readable_ = false, gameplay_ = false;
    ObjectId last_camera_ = 0, viewport_ = 0;
    ULONGLONG viewport_search_ = 0;
    std::string key_;
    Angles angles_, last_angles_;
    double yaw_total_ = 0, last_state_ = 0, zoom_reference_ = 0;
    bool have_state_ = false;
    bool test_turn_ = false, states_ = false, look_stale_ = true;
    std::vector<Condition> look_;
    std::string look_off_;  // the Look= condition that doesn't hold now
    ObjectId tested_ = 0;
    ULONGLONG test_at_ = 0;
    int test_step_ = 0;
    double test_pitch_ = 0;
    Angles test_from_;
    View view_;
    Search search_;
    LookCheck look_check_;
    ULONGLONG search_notice_at_ = 0;
    std::map<std::string, int> search_notices_;  // shown, per camera
    int menu_state_ = -1, menu_lines_ = 0;
    PitchStop pitch_stop_{"godot"};
    double wind_camera_ = 0, wind_state_ = 0;
    ULONGLONG wind_since_ = 0;
    int wind_blocked_ = 0;
};

}  // namespace

Engine& engine() {
    // Never destroyed: its Godot values can't be released after the engine's own shutdown.
    static GodotEngine& instance = *new GodotEngine;
    return instance;
}

}  // namespace gyro4all::godot
