// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Unit tests for the parts of Gyro4All that need no game: the Unreal module's game profile (ue_profile.cpp), the
// core's Match=Camera choice (camera_match.hpp), FOV conversion (fov.hpp), stick fallback (stick_fallback.cpp,
// stick_response.cpp), stick camera (stick_camera.cpp), sensor-time pacing (sensor_pacer.cpp), the Unity profile and
// aim-camera verdict (unity_profile.cpp, unity_aim.hpp) and zoom compensation (zoom.hpp). Built with Gyro4All (target
// gyro4all_tests); run with tools/test-gyro4all.sh.
#include "settings.hpp"
#include "camera_match.hpp"
#include "com.hpp"
#include "decima.hpp"
#include "fov.hpp"
#include "hid_path.hpp"
#include "fusion_camera.hpp"
#include "godot_match.hpp"
#include "illusion_camera.hpp"
#include "mea_pitch_sign.hpp"
#include "mea_view_lead.hpp"
#include "menu_chord.hpp"
#include "menu_chord_filter.hpp"
#include "re_zoom.hpp"
#include "sensor_pacer.hpp"
#include "stick_camera.hpp"
#include "state_diff.hpp"
#include "moment_log.hpp"
#include "stick_fallback.hpp"
#include "ue_profile.hpp"
#include "ue_surface_turn.hpp"
#include "unzoomed_fov.hpp"
#include "ue_process_event_match.hpp"
#include "ue_update_rotation_match.hpp"
#include "unity_aim.hpp"
#include "unity_candidates.hpp"
#include "unity_profile.hpp"
#include "unity_legacy_keys.hpp"
#include "unity_quat.hpp"
#include "util.hpp"
#include "zoom.hpp"
#if defined(_M_X64)
#include "angle_hold.hpp"
#include "insomniac_camera.hpp"
#include "naughty_dog_camera.hpp"
#include "nms_camera.hpp"
#include "nms_ship.hpp"
#include <cstring>
#include <unordered_map>
#endif

#include <array>
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <sstream>
#include <string>

using namespace gyro4all;
using namespace gyro4all::unreal;

namespace {

int g_failed = 0, g_checks = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        ++g_checks;                                                                \
        if (!(cond)) {                                                             \
            ++g_failed;                                                            \
            std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
        }                                                                          \
    } while (0)

void test_menu_chord() {
    MenuChord chord;
    CHECK(!chord.update(true, true, true));   // already held when input becomes available
    CHECK(!chord.update(true, false, false));
    CHECK(!chord.update(true, true, false));  // one button, or the two buttons on separate controllers
    CHECK(chord.update(true, true, true));
    CHECK(!chord.update(true, true, true));
    CHECK(!chord.update(true, true, false));  // releasing one button does not rearm the shortcut
    CHECK(!chord.update(true, true, true));
    CHECK(!chord.update(true, false, false));
    CHECK(!chord.update(false, false, false)); // device/focus loss or disabled in settings
    CHECK(!chord.update(true, true, true));
    CHECK(!chord.update(true, false, false));
    CHECK(chord.update(true, true, true));
}

void test_menu_chord_filter() {
    using F = MenuChordFilter;
    constexpr uint32_t S = F::kStart, B = F::kBack, both = S | B;
    {  // both inside the window: neither reaches the game, until both are up
        F f;
        CHECK(f.update(B, true, 0).hide == both);
        CHECK(f.update(B, true, 20).hide == both);
        CHECK(f.update(both, true, 21).hide == both);
        CHECK(f.update(S, true, 200).hide == both);  // one released: still the shortcut
        const F::Result up = f.update(0, true, 210);
        CHECK(up.hide == 0 && up.tap == 0);          // no tap after a combo
        CHECK(f.update(0, true, 230).tap == 0);
    }
    {  // a lone short press: held back, then given as a tap
        F f;
        CHECK(f.update(S, true, 0).hide == both);
        CHECK(f.update(0, true, 30).tap == S);
        CHECK(f.update(0, true, 79).tap == S);
        CHECK(f.update(0, true, 80).tap == 0);
    }
    {  // a lone long press: through after the window, and the partner then doesn't hide it
        F f;
        CHECK(f.update(B, true, 0).hide == both);
        CHECK(f.update(B, true, 39).hide == both);
        CHECK(f.update(B, true, 40).hide == 0);
        CHECK(f.update(both, true, 60).hide == 0);
        CHECK(f.update(0, true, 100).tap == 0);
    }
    {  // disabled: untouched, and state dropped
        F f;
        CHECK(f.update(S, true, 0).hide == both);
        const F::Result off = f.update(both, false, 10);
        CHECK(off.hide == 0 && off.tap == 0);
        CHECK(f.update(0, true, 20).tap == 0);
    }
}

#if defined(_M_X64)
void test_nms_camera() {
    std::printf("No Man's Sky: camera gate, local yaw axis and pitch limits\n");
    using namespace gyro4all::nms;
    using View = gyro4all::nms::View;
    const auto fallback = stick_fallback_frame(false);
    CHECK(fallback.in_game && fallback.view_id == 1 && fallback.no_camera);
    CHECK(!fallback.no_camera_for_now && !fallback.cursor);
    CHECK(stick_fallback_frame(true).cursor);

    CHECK(on_foot_view(16, 1) == View::FirstPerson);
    CHECK(on_foot_view(16, 0) == View::None);
    CHECK(on_foot_view(16, 2) == View::None);
    CHECK(on_foot_view(64, 1) == View::ThirdPerson);
    CHECK(on_foot_view(32, 1) == View::None); // ship camera
    CHECK(on_foot_view(64, 0) == View::None);
    CHECK(on_foot_view(16 | 64, 1) == View::None);

    constexpr std::array<uint64_t, 3> types{0x0000A00000005208, 0x800010000A000000, 0x0000008000000180};
    CHECK(component_slot(types, 136) == 11u);
    CHECK(!component_slot(types, 139));
    CHECK(!component_slot(types, 192));
    CHECK(cockpit_view(16, true));
    CHECK(!cockpit_view(32, true));
    CHECK(!cockpit_view(16, false));
    CHECK(!cockpit_view(16 | 32, true));
    CHECK(!cockpit_view(64, true));

    CHECK(exocraft_view(32, 0) == View::Roamer);
    CHECK(exocraft_view(32, 6) == View::Minotaur);
    for (uint32_t type = 1; type <= 5; ++type) CHECK(exocraft_view(32, type) == View::Exocraft);
    CHECK(exocraft_view(32, 7) == View::None);
    CHECK(exocraft_view(16, 6) == View::None);
    CHECK(exocraft_view(64, 6) == View::None);

    const auto mixed = add_ship_input({0.75f, -0.5f}, {0.5f, 0.25f});
    CHECK(mixed.yaw == 1.0f && mixed.pitch == -0.25f);
    CHECK(add_ship_input({0.25f, 1.5f}, {0.0f, 0.5f}).pitch == 1.5f);
    const auto look_up = advance_cockpit_look({0.25f, 0.5f}, 45.0f, 45.0f, 90, 60);
    CHECK(look_up.yaw == 0.75f && look_up.pitch == 1.0f);
    const auto look_down = advance_cockpit_look({0.0f, -0.5f}, -45.0f, 0.0f, 90, 60);
    CHECK(look_down.pitch == -1.0f);
    const auto exocraft_look = advance_cockpit_look({}, 5.0f, -10.0f, 20, 20);
    CHECK(exocraft_look.yaw == -0.5f && exocraft_look.pitch == 0.25f);
    CockpitFrame cockpit;
    const gyro4all::nms::Camera exocraft_camera{1, View::ExocraftCockpit, 2};
    cockpit.update(exocraft_camera, false);
    cockpit.offset = exocraft_look;
    cockpit.update(exocraft_camera, true);
    CHECK(!cockpit.accepts_gyro && cockpit.offset.yaw == exocraft_look.yaw);
    cockpit.update(exocraft_camera, false);
    CHECK(cockpit.accepts_gyro && cockpit.offset.pitch == exocraft_look.pitch);
    cockpit.update({3, View::ShipFreeLook, 2}, false);
    CHECK(cockpit.offset.yaw == 0 && cockpit.offset.pitch == 0);
    cockpit.offset = exocraft_look;
    cockpit.update({}, false);
    CHECK(!cockpit.accepts_gyro && cockpit.offset.yaw == 0 && cockpit.offset.pitch == 0);

    const auto held_look = advance_cockpit_look(exocraft_look, 0.0f, 0.0f, 20, 20);
    CHECK(held_look.yaw == exocraft_look.yaw && held_look.pitch == exocraft_look.pitch);
    const auto exocraft_limit = advance_cockpit_look(exocraft_look, 30.0f, -30.0f, 20, 20);
    CHECK(exocraft_limit.yaw == -1.0f && exocraft_limit.pitch == 1.0f);
    CHECK(!valid_cockpit_range(0) && !valid_cockpit_range(181));

    const auto orbit = turn_orbit({30, -10}, 5, 8);
    CHECK(orbit && orbit->yaw == 38 && orbit->pitch == -5);
    for (const View vehicle : {View::Minotaur, View::Roamer, View::Exocraft}) {
        const auto vehicle_orbit = turn_orbit({30, -10}, 5, 8, vehicle);
        CHECK(vehicle_orbit && vehicle_orbit->yaw == 22 && vehicle_orbit->pitch == -5);
    }
    const auto at_top = turn_orbit({350, 88}, 5, 15);
    CHECK(at_top && at_top->yaw == 5 && at_top->pitch == 89);
    const auto at_bottom = turn_orbit({30, -88}, -5, 0);
    CHECK(at_bottom && at_bottom->pitch == -89);

    constexpr Direction up{0, 0, 1};
    const Look current{{1, 0, 0}, 3};
    const auto turn = turn_look(current, up, 8, 90);
    CHECK(turn.has_value());
    if (turn) {
        CHECK(std::abs(turn->direction.x) < 0.00001f);
        CHECK(std::abs(turn->direction.y + 1) < 0.00001f);
        CHECK(turn->direction.z == 0);
        CHECK(turn->pitch == -5);
    }
    CHECK(limit_pitch(3, 100) == 68);
    CHECK(limit_pitch(3, -100) == -81);
    CHECK(!turn_look(current, Direction{0, 0, 0}, 0, 8));
    CHECK(!turn_look({{0, 0, 1}, 3}, up, 0, 8));
}

void test_naughty_dog() {
    using namespace gyro4all::naughtyDog;
    // Synthetic camera curves: the eye stays one metre behind the target and
    // moves vertically from -1 to +1, so pitch is atan2(-height, 1).
    PitchCurves curves{};
    for (size_t i = 0; i < 7; ++i) {
        curves.eye[i] = {1.0f, static_cast<float>(double(i) / 3.0 - 1.0)};
        curves.target[i] = {0, 0};
    }
    CHECK(curve_top(curves, 0, 1) == 0.0);
    const auto middle = curve_pitch(curves, 0.5);
    CHECK(middle && std::abs(*middle) < 1e-5);
    const auto raised = turn_pitch(curves, 0.5f, 0, 1, 25);
    CHECK(raised && *raised < 0.5);
    if (raised) {
        const auto angle = curve_pitch(curves, *raised);
        CHECK(angle && std::abs(*angle - 25) < 1e-4);
    }
    auto upper = turn_pitch(curves, 0.5f, 0.1f, 0.9f, 90);
    CHECK(upper && std::abs(*upper - 0.1) < 1e-5);
    auto lower = turn_pitch(curves, 0.5f, 0.1f, 0.9f, -90);
    CHECK(lower && std::abs(*lower - 0.9) < 1e-5);
    CHECK(!turn_pitch(curves, 0.95f, 0.1f, 0.9f, -1));
    auto invalid_curve = curves;
    invalid_curve.eye[6].y = -2;
    CHECK(!curve_top(invalid_curve, 0, 1));
    curves.eye[3].x = std::numeric_limits<float>::quiet_NaN();
    CHECK(!curve_top(curves, 0, 1));
    // The camera held by an animation: yaw right and pitch up on screen, stopping at the game's limits.
    {
        const AnimatedTurn hanging{14.86f, 2.17f, 75, -75, 35, -70};
        const auto turned = turn_animated(hanging, 10, 5);
        CHECK(turned && std::abs((*turned)[0] - 19.86) < 1e-4 && std::abs((*turned)[1] + 7.83) < 1e-4);
        const auto stopped = turn_animated(hanging, 100, 100);
        CHECK(stopped && (*stopped)[0] == 75 && (*stopped)[1] == -70);
        const auto other = turn_animated(hanging, -100, -100);
        CHECK(other && (*other)[0] == -75 && (*other)[1] == 35);
        // Which way the angles go depends on how the view is rolled in the frame they turn about.
        const std::array<float, 4> upright{0, 0, 0, 1}, upside{0, 0, 1, 0}, behind{0, 1, 0, 0};
        const float half = static_cast<float>(std::sqrt(0.5));
        const auto goes = [](const std::optional<AnimatedAxes>& a, double yr, double yu, double pr, double pu) {
            return a && std::abs(a->yaw_right - yr) < 1e-5 && std::abs(a->yaw_up - yu) < 1e-5 &&
                   std::abs(a->pitch_right - pr) < 1e-5 && std::abs(a->pitch_up - pu) < 1e-5;
        };
        CHECK(goes(animated_axes(upright, upright), -1, 0, 0, 1));
        CHECK(goes(animated_axes(upright, upside), 1, 0, 0, -1));   // hanging from the rope
        CHECK(goes(animated_axes(upside, upside), -1, 0, 0, 1));
        CHECK(goes(animated_axes(upright, behind), -1, 0, 0, -1));  // looking back at the frame
        CHECK(goes(animated_axes(upright, {0, 0, half, half}), 0, -1, -1, 0));  // on its side
        CHECK(goes(animated_axes({half, 0, 0, half}, upright), -1, 0, 0, 1));  // yaw only rolls the view
        CHECK(!animated_axes({0, 0, 0, 0}, upright));
        CHECK(!animated_axes(upright, {0, 0, 0, std::numeric_limits<float>::quiet_NaN()}));
        const auto lying = turn_animated({0.33f, 4, 24, -24, 4, -9}, -3, 5, *animated_axes(upright, upright));
        CHECK(lying && std::abs((*lying)[0] + 4.67) < 1e-4 && (*lying)[1] == 1);
        CHECK(!turn_animated({0, 0, -75, 75, 35, -70}, 1, 1));  // limits the wrong way round: not this layout
        CHECK(!turn_animated({std::numeric_limits<float>::quiet_NaN(), 0, 75, -75, 35, -70}, 1, 1));
    }
    // The diving camera's curve rises from 37.21 to 37.76 degrees before it falls.
    {
        const PitchCurves dive{{{{1.2f, -0.92f}, {1.076f, -1.004f}, {1.791f, -0.45f}, {1.79f, 0.55f}, {1.789f, 1.21f},
                                 {1.22f, 1.568f}, {1.23f, 1.57f}}},
                               {{{-0.42f, 0.31f}, {-0.42f, 0.31f}, {-0.18f, 0.41f}, {-0.18f, 0.41f}, {-0.18f, 0.41f},
                                 {-0.254f, 0.607f}, {-0.27f, 0.56f}}}};
        const auto top = curve_top(dive, 0, 1);
        CHECK(top && *top > 0.03 && *top < 0.06);
        const double highest = *curve_pitch(dive, top.value_or(0)), lowest = *curve_pitch(dive, 1);
        bool turned = true;
        for (int i = 0; i <= 100; ++i) {  // from anywhere, the rising part included
            const float t = i / 100.0f;
            const double from = *curve_pitch(dive, t);
            for (const double delta : {-50.0, -3.0, -0.05, 0.05, 3.0, 50.0}) {
                const auto next = turn_pitch(dive, t, 0, 1, delta);
                turned = turned && next && *next >= 0 && *next <= 1 &&
                         std::abs(*curve_pitch(dive, *next) - std::clamp(from + delta, lowest, highest)) < 1e-3;
            }
        }
        CHECK(turned);
    }

    std::array<float, 4> yaw{-179, -178, -177, -176};
    const auto turned_yaw = turn_yaw(yaw, 6);
    CHECK(turned_yaw && (*turned_yaw)[0] == 175 && (*turned_yaw)[3] == 178);
    yaw[0] = 900;
    CHECK(!turn_yaw(yaw, 6));

    // The aim's limits: the safety limit without the game's, else the game's, the override first.
    const PitchRange aim_range = aim_pitch_range({});
    CHECK(aim_range.low == -85 && aim_range.high == 85);
    const PitchRange native_range = aim_pitch_range({-1, 90, 80, true, true});
    CHECK(native_range.low == -80 && native_range.high == 85);
    const PitchRange override_range = aim_pitch_range({30, 90, 80, true, true});
    CHECK(override_range.low == -30 && override_range.high == 30);
    const PitchRange invalid_range = aim_pitch_range({-1, std::numeric_limits<float>::quiet_NaN(), -5, true, true});
    CHECK(invalid_range.low == -85 && invalid_range.high == 85);

    AimDirections directions{{0, 0, 1, -3}, {0, 0, 1, 7}};
    const auto turned = turn_aim(directions, 0, 6, 6, aim_range);
    CHECK(turned && (*turned).first.w == -3 && (*turned).second.w == 7);
    if (turned) {
        const auto angles = aim_angles(*turned, 0);
        CHECK(angles && std::abs(angles->yaw - 6) < 1e-4 && std::abs(angles->pitch - 6) < 1e-4);
    }
    const auto yaw_only = turn_aim(directions, 0, 0, 6, aim_range);
    if (yaw_only) {
        const auto angles = aim_angles(*yaw_only, 0);
        CHECK(angles && std::abs(angles->yaw - 6) < 1e-4 && std::abs(angles->pitch) < 1e-4);
    }
    CHECK(yaw_only.has_value());
    auto up = turn_aim(directions, 0, 90, 0, aim_range);
    if (up) {
        const auto angles = aim_angles(*up, 0);
        CHECK(angles && std::abs(angles->pitch - 85) < 1e-3);
    }
    CHECK(up.has_value());
    const auto down = turn_aim(directions, 0, -90, 0, native_range);
    CHECK(down.has_value());
    if (down) {
        const auto angles = aim_angles(*down, 0);
        CHECK(angles && std::abs(angles->pitch + 80) < 1e-3);
    }
    directions.second = {1, 0, 0, 4};
    const auto blended = aim_angles(directions, 0.5);
    CHECK(blended && std::abs(blended->yaw + 45) < 1e-5);
    const auto turned_blend = turn_aim(directions, 0.5, -12, 10, aim_range);
    if (turned_blend) {
        const auto angles = aim_angles(*turned_blend, 0.5);
        CHECK(angles && std::abs(angles->yaw + 35) < 1e-4 && std::abs(angles->pitch + 12) < 1e-4);
        CHECK((*turned_blend).second.w == 4);
        const auto first = unit_direction(turned_blend->first), second = unit_direction(turned_blend->second);
        CHECK(first && second && std::abs(dot(*first, *second)) < 1e-6);
    }
    CHECK(turned_blend.has_value());
    CHECK(!aim_angles(directions, -0.5));
    directions.second = {0, 0, 0, 4};
    CHECK(!turn_aim(directions, 0, 1, 1, aim_range));

    // The verified TLOU projection is horizontal FOV in degrees, with its own aspect ratio.
    const auto free_projection = projection_fov(75, -1.303225, 2.316845);
    const auto aim_projection = projection_fov(60, -1.732051, 3.079202);
    CHECK(free_projection && std::abs(free_projection->vertical - 46.692124) < 1e-4);
    CHECK(aim_projection && std::abs(aim_projection->vertical - 35.983395) < 1e-4);
    if (free_projection && aim_projection) {
        CHECK(std::abs(free_projection->aspect - 16.0 / 9) < 1e-5);
        CHECK(std::abs(zoom_scale(aim_projection->vertical, free_projection->vertical) - 0.752418) < 1e-5);
        const auto ultrawide = projection_fov(75, -1.303225, 1.303225 * 21 / 9);
        CHECK(ultrawide && std::abs(ultrawide->vertical - fov::vertical_from_horizontal(75, 21.0 / 9)) < 1e-4);
        CHECK(!projection_fov(60, -1.303225, 2.316845)); // mixed frames during a blend
        CHECK(!projection_fov(75, 0, 2.316845));
        CHECK(!projection_fov(0, -1.303225, 2.316845));
        CHECK(!projection_fov(75, -1.303225, std::numeric_limits<double>::quiet_NaN()));

        // What a view gives once it has been held for a time.
        uint64_t clock = 1000;
        const auto held = [&clock](ZoomReference& r, uint64_t ms, const Camera& c, const ProjectionFov& p, double nominal,
                                   double scale, double configured) {
            r.observe(c, p, nominal, scale, configured, clock);
            return r.observe(c, p, nominal, scale, configured, clock += ms);
        };
        // UNCHARTED: the displayed FOV alone, with the window's aspect.
        const auto window_free = window_fov(73.74, 16.0 / 9), window_aim = window_fov(55.5, 16.0 / 9);
        CHECK(window_free && std::abs(window_free->vertical - 45.75) < 0.02);
        CHECK(!window_fov(0, 16.0 / 9) && !window_fov(73.74, 0));
        if (window_free && window_aim) {
            ZoomReference window_reference;
            CHECK(held(window_reference, 6000, {0x50000, 13, Mode::free, 0x20000, 1}, *window_free, 73.73, 1, 0) == 73.73);
            CHECK(held(window_reference, 6000, {0x60000, 14, Mode::aim, 0x20000, 1}, *window_aim, 0, 1, 0) == 73.73);
        }

        ZoomReference reference;
        const Camera free_view{0x50000, 13, Mode::free, 0x20000, 1};
        const Camera aim_view{0x60000, 14, Mode::aim, 0x20000, 1};
        CHECK(held(reference, 6000, aim_view, *aim_projection, 75, 1, 0) == 0);
        CHECK(held(reference, 6000, free_view, *aim_projection, 75, 1, 0) == 0); // transition not settled
        CHECK(held(reference, 6000, free_view, *free_projection, 75, 1, 0) == 75);
        CHECK(held(reference, 6000, aim_view, *aim_projection, 60, 1, 0) == 75);
        CHECK(held(reference, 6000, free_view, *aim_projection, 75, 1, 0) == 75);
        CHECK(held(reference, 6000, aim_view, *aim_projection, 60, 1, 90) == 90);
        CHECK(held(reference, 6000, aim_view, *aim_projection, 60, 1, 0) == 75);
        // A strafe camera zoomed in by itself keeps the reference; a slightly narrower or a wider one becomes it.
        const auto strafe = [](double fov) {
            const double x = 1 / std::tan(fov * kRad / 2);
            return *projection_fov(fov, x, x * 16 / 9);
        };
        ZoomReference strafes;
        CHECK(held(strafes, 6000, free_view, strafe(53), 53, 1, 0) == 53);  // started zoomed in: until a wider one shows
        CHECK(held(strafes, 6000, free_view, strafe(75), 75, 1, 0) == 75);
        CHECK(held(strafes, 6000, free_view, strafe(53), 53, 1, 0) == 75);
        CHECK(held(strafes, 6000, free_view, strafe(72), 72, 1, 0) == 72);
        CHECK(held(strafes, 6000, free_view, strafe(88), 88, 1, 0) == 88);
        CHECK(held(strafes, 6000, free_view, strafe(74.5), 74.5, 1, 0) == 74.5);  // back from the widest one
        // A scene ends on a wide strafe camera for a tenth of a second: not the usual FOV, which is learned next.
        ZoomReference after_scene;
        CHECK(held(after_scene, 100, free_view, strafe(95.06), 95.06, 1, 0) == 0);
        CHECK(held(after_scene, 600, free_view, strafe(73.73), 73.73, 1, 0) == 73.73);
        CHECK(held(after_scene, 4000, free_view, strafe(65), 65, 1, 0) == 73.73);    // zoomed in for a moment
        CHECK(held(after_scene, 4000, free_view, strafe(82), 82, 1, 0) == 73.73);    // a rope swing
        CHECK(held(after_scene, 6000, free_view, strafe(95.06), 95.06, 1, 0) == 95.06);
        CHECK(held(after_scene, 6000, free_view, strafe(73.73), 73.73, 1, 0) == 95.06);
        CHECK(held(after_scene, 21000, free_view, strafe(73.73), 73.73, 1, 0) == 73.73);  // never stuck on the wide one
        CHECK(held(after_scene, 6000, aim_view, strafe(65), 65, 1, 0) == 73.73);
        auto new_manager = aim_view;
        ++new_manager.manager_generation;
        CHECK(held(reference, 6000, new_manager, *aim_projection, 60, 1, 0) == 0);
        new_manager.mode = Mode::free;
        CHECK(held(reference, 6000, new_manager, *aim_projection, 60, 1, 0) == 60);
        // The game can multiply the configured 75 degrees by its global FOV scale (1.05 in a live save).
        const auto scaled_free = projection_fov(78.75, -1.2185036, 2.1662285);
        CHECK(scaled_free);
        if (scaled_free) {
            ZoomReference scaled_reference;
            CHECK(std::abs(held(scaled_reference, 6000, free_view, *scaled_free, 75, 1.05, 0) - 78.75) < 1e-8);
            CHECK(std::abs(held(scaled_reference, 6000, aim_view, *aim_projection, 60, 1.05, 0) - 78.75) < 1e-8);
            CHECK(held(scaled_reference, 6000, aim_view, *aim_projection, 60, 1, 0) == 75);
            CHECK(held(scaled_reference, 6000, aim_view, *aim_projection, 60, 1.05, 90) == 90);
            CHECK(held(scaled_reference, 6000, aim_view, *aim_projection, 60, 0, 0) == 0);
        }
    }

    // A blend between two cameras: both get the same turn, whichever the game updates first.
    {
        const Camera aiming{0x60000, 14, Mode::aim, 0x20000, 1}, free_again{0x50000, 13, Mode::free, 0x20000, 1};
        TurnLedger ledger;
        ledger.add(1, 2);
        CHECK(ledger.take(free_again, 900, 100, true).yaw == 0);
        CHECK(ledger.take(aiming, 1000, 100, true).yaw == 0);  // new, after another camera had that turn: not its own
        ledger.add(3, 4);
        const Turn first = ledger.take(aiming, 1010, 100, true);
        CHECK(first.pitch == 3 && first.yaw == 4);
        CHECK(ledger.take(aiming, 1011, 100, true).yaw == 0);  // once
        CHECK(ledger.take(free_again, 1012, 100, true).yaw == 0);  // new again (not updated for too long)
        ledger.add(0, 5);
        CHECK(ledger.take(free_again, 1020, 100, true).yaw == 5);
        CHECK(ledger.take(aiming, 1020, 100, true).yaw == 5);
        ledger.add(0, 6);
        CHECK(ledger.take(aiming, 1030, 100, false).yaw == 0);  // paused: dropped, not kept for later
        CHECK(ledger.take(aiming, 1031, 100, true).yaw == 0);
        CHECK(ledger.take(free_again, 1200, 100, true).yaw == 0);  // not updated for too long
        auto reused = aiming;
        ++reused.generation;
        ledger.add(0, 7);
        CHECK(ledger.take(reused, 1201, 200, true).yaw == 0);  // another camera in the same memory
        auto moved = reused;
        moved.object += 0x1380;
        ledger.add(0, 9);
        CHECK(ledger.take(moved, 1202, 200, true).yaw == 16);  // the same camera, moved in memory; with the turn it started without
        for (uint32_t i = 0; i < 20; ++i) ledger.take({0x70000 + i * 8, 1, Mode::free, 0x20000, 1}, 1300 + i, 100, true);
        ledger.add(0, 8);
        CHECK(ledger.take({0x70000 + 19 * 8, 1, Mode::free, 0x20000, 1}, 1330, 100, true).yaw == 8);

        // Aiming starts: the new camera is updated first and takes the direction from before this frame's turn. It must
        // end up as far as the camera it blends from, which had every turn.
        TurnLedger start;
        start.take(free_again, 2000, 100, true);
        start.add(1, 6);
        CHECK(start.take(free_again, 2016, 100, true).yaw == 6);
        start.add(2, 8);
        CHECK(start.take(aiming, 2033, 100, true).yaw == 0);
        CHECK(start.take(free_again, 2033, 100, true).yaw == 8);
        start.add(0, 9);
        const Turn caught_up = start.take(aiming, 2050, 100, true);
        CHECK(caught_up.yaw == 17 && caught_up.pitch == 2);
        CHECK(start.take(free_again, 2050, 100, true).yaw == 9);
        auto second = aiming;
        second.generation += 5;
        start.add(0, 3);
        CHECK(start.take(second, 2066, 100, false).yaw == 0);  // new while held by the game: nothing kept
        start.add(0, 4);
        CHECK(start.take(second, 2083, 100, true).yaw == 4);
    }

    // Part I: the topmost active entry must win even if it is an unsupported camera.
    const Layout& L = kPart1;
    constexpr uintptr_t image = 0x140000000, manager = 0x20000, holder = 0x30000,
                        entries = 0x40000, cam1 = 0x50000, cam2 = 0x60000,
                        handle1 = 0x70000, handle2 = 0x80000, typeinfo = 0x90000;
    std::unordered_map<uintptr_t, uint64_t> memory{
        {image + L.manager_slot, holder}, {image + L.manager_slot + 8, 1},
        {holder + 8, manager}, {manager + 0x98, 1}, {manager, image + L.manager_vtable},
        {manager + 0x188, 0}, {manager + 0x190, entries}, {image + L.control_type_index, 13},
        {entries + 0x32, 1}, {entries + 0x34, 0xFFFF},
        {entries + 0x38, handle1}, {entries + 0x38 + 8, 13},
        {entries + 0x38 + 0x32, 0xFFFF}, {entries + 0x38 + 0x34, 2},
        {entries + 0x70, handle2}, {entries + 0x70 + 8, 14},
        {entries + 0x70 + 0x32, 0xFFFF}, {entries + 0x70 + 0x34, 0xFFFF},
        {handle1 + 8, cam1}, {handle2 + 8, cam2}, {cam1 + 0x98, 13}, {cam2 + 0x98, 14},
        {cam1, image + L.strafe_vtable}, {cam2, image + L.zoom_vtable},
        {cam1 + 0x50, typeinfo}, {cam2 + 0x50, typeinfo}, {typeinfo + 0x28, 1ull << 13},
        {cam1 + 0x2B8, 1}, {cam2 + 0x2B8, 2},
    };
    const auto read = [&memory](uintptr_t address, auto& out) {
        const auto it = memory.find(address);
        if (it == memory.end()) return false;
        std::memcpy(&out, &it->second, sizeof out);
        return true;
    };
    CHECK(active_camera(image, L, read) == (Camera{cam2, 14, Mode::aim, manager, 1}));
    {
        const Camera hint{cam2, 14, Mode::aim, manager, 1};
        CHECK(!game_holds_view(hint, L, read));  // unreadable
        memory[cam2 + L.zoom_kind] = L.hint_kind;
        memory[cam2 + L.stick_ignored] = 1;
        CHECK(game_holds_view(hint, L, read));
        // The turn goes on to the next active camera or the same one moved, but never to one the game holds.
        const Camera walking{cam1, 13, Mode::free, manager, 1};
        CHECK(!turn_carries(walking, hint, L, read));
        CHECK(turn_carries(hint, walking, L, read));
        CHECK(turn_carries(walking, Camera{cam1 + 0x1380, 13, Mode::free, manager, 1}, L, read));
        CHECK(!turn_carries({}, walking, L, read) && !turn_carries(walking, {}, L, read));
        CHECK(!turn_carries(walking, Camera{cam1, 13, Mode::free, manager, 2}, L, read));
        memory[cam2 + L.stick_ignored] = 0;  // control given back, the camera still there
        CHECK(!game_holds_view(hint, L, read));
        memory[cam2 + L.stick_ignored] = 1;
        memory[cam2 + L.zoom_kind] = 0;  // a normal aim
        CHECK(!game_holds_view(hint, L, read));
        memory[cam2 + L.zoom_kind] = L.hint_kind;
        CHECK(!game_holds_view({cam2, 14, Mode::free, manager, 1}, L, read));
    }
    memory[cam2] = image + L.animated_vtable;
    CHECK(active_camera(image, L, read) == (Camera{cam2, 14, Mode::animated, manager, 1}));
    for (const uintptr_t swim : L.swim_vtables) {
        memory[cam2] = image + swim;
        CHECK(active_camera(image, L, read) == (Camera{cam2, 14, Mode::free, manager, 1}));
    }
    memory[cam2] = image + 0x1234;
    CHECK(!active_camera(image, L, read).object);
    memory[cam2] = image + L.zoom_vtable;
    memory[cam2 + 0x2B8] = 4;
    memory[cam1 + 0x2B8] = 2;
    CHECK(active_camera(image, L, read) == (Camera{cam1, 13, Mode::free, manager, 1}));
    memory[cam1 + 0x98] = 99;
    CHECK(!active_camera(image, L, read).object);
    memory[cam1 + 0x98] = 13;
    memory[typeinfo + 0x28] = 0;
    CHECK(!active_camera(image, L, read).object);
    memory[typeinfo + 0x28] = 1ull << 13;
    memory[manager + 0x188] = 0xFFFF;
    CHECK(!active_camera(image, L, read).object);
    memory[manager + 0x188] = 0;
    memory[manager + 0x98] = 99;
    CHECK(!active_camera(image, L, read).object);
    CHECK(!active_camera(image, kPart2, read).object);  // the other game's layout finds nothing there

    // Part II: the manager's circular list of camera handles; the first camera neither starting (1) nor ending (4) decides.
    {
        const Layout& P = kPart2;
        constexpr uintptr_t head = 0xA0000, node1 = 0xA1000, node2 = 0xA2000, node3 = 0xA3000, cam3 = 0xB0000, handle3 = 0xB1000;
        std::unordered_map<uintptr_t, uint64_t> list{
            {image + P.manager_slot, holder}, {image + P.manager_slot + 8, 1},
            {holder + 8, manager}, {manager + 0x94, 1}, {manager, image + P.manager_vtable},
            {manager + 0x108, head}, {head + 8, node1}, {node1 + 8, node2}, {node2 + 8, node3}, {node3 + 8, head},
            {node1 + 0x10, handle1}, {node1 + 0x18, 13}, {node2 + 0x10, handle2}, {node2 + 0x18, 14},
            {node3 + 0x10, handle3}, {node3 + 0x18, 15},
            {handle1 + 8, cam1}, {handle2 + 8, cam2}, {handle3 + 8, cam3},
            {cam1 + 0x94, 13}, {cam2 + 0x94, 14}, {cam3 + 0x94, 15},
            {cam1, image + P.zoom_vtable}, {cam2, image + P.strafe_vtable}, {cam3, image + P.animated_vtable},
            {cam1 + 0x2E8, 1}, {cam2 + 0x2E8, 2}, {cam3 + 0x2E8, 2},
        };
        const auto read2 = [&list](uintptr_t address, auto& out) {
            const auto it = list.find(address);
            if (it == list.end()) return false;
            std::memcpy(&out, &it->second, sizeof out);
            return true;
        };
        CHECK(active_camera(image, P, read2) == (Camera{cam2, 14, Mode::free, manager, 1}));  // cam1 is still starting
        list[cam2 + 0x2E8] = 4;
        CHECK(active_camera(image, P, read2) == (Camera{cam3, 15, Mode::animated, manager, 1}));
        for (const uintptr_t swim : P.swim_vtables) {
            list[cam3] = image + swim;
            CHECK(active_camera(image, P, read2) == (Camera{cam3, 15, Mode::free, manager, 1}));
        }
        for (const uintptr_t like : P.strafe_like_vtables) {
            list[cam3] = image + like;
            CHECK(like && active_camera(image, P, read2) == (Camera{cam3, 15, Mode::free, manager, 1}));
        }
        list[cam3] = image + P.auto_vtable;
        CHECK(active_camera(image, P, read2) == (Camera{cam3, 15, Mode::strafe_auto, manager, 1}));
        CHECK(camera_mode(image, kPart1, image) == Mode::none);  // no auto camera known in Part I's layout
        list[cam1 + 0x2E8] = 2;
        CHECK(active_camera(image, P, read2) == (Camera{cam1, 13, Mode::aim, manager, 1}));
        list[cam1] = image + 0x1234;  // an unknown camera on top: no gyro, not the one below
        CHECK(!active_camera(image, P, read2).object);
        list[cam1] = image + P.zoom_vtable;
        list[cam1 + 0x2E8] = 3;  // the first decides even when it isn't active
        CHECK(!active_camera(image, P, read2).object);
        list[cam1 + 0x2E8] = 1;
        list[cam3 + 0x94] = 99;  // a stale handle is skipped
        CHECK(!active_camera(image, P, read2).object);
        list[cam3 + 0x94] = 15;
        list[cam3 + 0x2E8] = 4;
        list[node3 + 8] = node3;  // a list that never comes back to its head
        CHECK(!active_camera(image, P, read2).object);
        list[node3 + 8] = head;
        list[cam3 + 0x2E8] = 2;
        CHECK(active_camera(image, P, read2).object == cam3);
        list[manager] = image + kPart1.manager_vtable;
        CHECK(!active_camera(image, P, read2).object);
        list[manager] = image + P.manager_vtable;
        CHECK(!active_camera(image, kPart1, read2).object);
        const Camera hint{cam1, 13, Mode::aim, manager, 1};
        list[cam1 + P.zoom_kind] = P.hint_kind;
        list[cam1 + P.stick_ignored] = 1;
        CHECK(game_holds_view(hint, P, read2));
        CHECK(!game_holds_view(hint, kPart1, read2));

        // UNCHARTED 4: the same list with its head at +0x100, generation +0xBC and state +0x1B0; a hint told by its kind alone.
        const Layout& U = kUncharted4;
        std::unordered_map<uintptr_t, uint64_t> u4{
            {image + U.manager_slot, holder}, {image + U.manager_slot + 8, 1},
            {holder + 8, manager}, {manager + 0xBC, 1}, {manager, image + U.manager_vtable},
            {manager + 0x100, head}, {head + 8, node1}, {node1 + 8, node2}, {node2 + 8, head},
            {node1 + 0x10, handle1}, {node1 + 0x18, 13}, {node2 + 0x10, handle2}, {node2 + 0x18, 14},
            {handle1 + 8, cam1}, {handle2 + 8, cam2}, {cam1 + 0xBC, 13}, {cam2 + 0xBC, 14},
            {cam1, image + U.zoom_vtable}, {cam2, image + U.strafe_vtable}, {cam1 + 0x1B0, 1}, {cam2 + 0x1B0, 2},
        };
        const auto read3 = [&u4](uintptr_t address, auto& out) {
            const auto it = u4.find(address);
            if (it == u4.end()) return false;
            std::memcpy(&out, &it->second, sizeof out);
            return true;
        };
        CHECK(active_camera(image, U, read3) == (Camera{cam2, 14, Mode::free, manager, 1}));
        u4[cam1 + 0x1B0] = 2;
        CHECK(active_camera(image, U, read3) == (Camera{cam1, 13, Mode::aim, manager, 1}));
        const Camera u4_zoom{cam1, 13, Mode::aim, manager, 1};
        CHECK(!game_holds_view(u4_zoom, U, read3));  // unreadable
        u4[cam1 + U.zoom_kind] = 4;                  // aiming a weapon
        CHECK(!game_holds_view(u4_zoom, U, read3));
        u4[cam1 + U.zoom_kind] = 0x1C;
        CHECK(game_holds_view(u4_zoom, U, read3));
        CHECK(!game_holds_view(Camera{cam1, 13, Mode::free, manager, 1}, U, read3));
        CHECK(!active_camera(image, kPart2, read3).object);
        CHECK(camera_mode(image, U, image) == Mode::none);  // no auto camera in its layout
        CHECK(U.uncharted() && !kPart1.uncharted() && !kPart2.uncharted());
        // The Lost Legacy: the same cameras, told apart by their own vtables.
        const Layout& T = kLostLegacy;
        CHECK(T.uncharted() && T.list_head == U.list_head && T.timer_ticks == U.timer_ticks && T.hint_kind == U.hint_kind);
        const std::array<std::pair<uintptr_t, Mode>, 10> tll{{{T.strafe_vtable, Mode::free}, {T.zoom_vtable, Mode::aim},
            {T.animated_vtable, Mode::animated}, {T.spline_vtable, Mode::spline}, {T.edge_vtable, Mode::free},
            {T.photo_vtable, Mode::photo}, {T.cover_vtable, Mode::cover}, {T.swim_vtables[0], Mode::free},
            {T.strafe_like_vtables[2], Mode::free}, {T.strafe_like_vtables[4], Mode::free}}};
        for (const auto& [vtable, mode] : tll) {
            CHECK(camera_mode(image, T, image + vtable) == mode);
            CHECK(camera_mode(image, U, image + vtable) == Mode::none);
        }
    }

    // UNCHARTED's strafe pitch: the accumulator whose pitch, by the game's falling curve, is the current one plus the turn.
    {
        const auto curve = [](float t) { return 47.4 - 100.0 * t; };  // 47.4 up at 0, 52.6 down at 1
        const auto u4_up = invert_pitch(curve, 0.5f, 10.0);
        CHECK(u4_up && std::abs(curve(*u4_up) - 7.4) < 0.01);
        const auto u4_down = invert_pitch(curve, 0.5f, -20.0);
        CHECK(u4_down && std::abs(curve(*u4_down) + 22.6) < 0.01);
        const auto top = invert_pitch(curve, 0.1f, 90.0);  // stops at the curve's top
        CHECK(top && *top < 1e-6f);
        CHECK(invert_pitch(curve, 0.3f, 0.0) == 0.3f);
        CHECK(!invert_pitch(curve, 1.5f, 1.0));
        CHECK(!invert_pitch([](float t) { return 10.0 * t; }, 0.5f, 1.0));  // a rising curve isn't the strafe camera's
    }

    // UNCHARTED's strafe yaw: a horizontal direction, turned as the zoom camera's directions are (right = positive yaw).
    {
        const Direction ahead{0, 0, 1, 0};
        const auto right = turn_heading(ahead, 90);
        const auto aimed = turn_aim({ahead, ahead}, 0, 0, 90, {-85, 85});
        CHECK(right && aimed && std::abs(right->x - aimed->first.x) < 1e-6f && std::abs(right->z - aimed->first.z) < 1e-6f);
        CHECK(right && std::abs(std::hypot(right->x, right->z) - 1) < 1e-6f && right->y == 0);
        CHECK(!turn_heading(Direction{0, 0.5f, 0.866f, 0}, 1));  // not horizontal
        const auto pitched = turn_direction(ahead, 10, 0, {-85, 85});
        CHECK(pitched && std::abs(std::asin(pitched->y) / kRad - 10) < 1e-4);
    }

    // UNCHARTED's rope camera: right lowers the yaw offset, up lowers the pitch offset, which stops at the limit.
    {
        const auto rope_turn = turn_spline({15, 5}, 10, 20);
        CHECK(rope_turn && (*rope_turn)[0] == -5 && (*rope_turn)[1] == -5);
        const auto stopped = turn_spline({0, -65}, 10, 0);
        CHECK(stopped && (*stopped)[1] == -kSplinePitchLimit);
        CHECK(!turn_spline({0, std::nanf("")}, 0, 0));
        CHECK(camera_mode(0x140000000, kUncharted4, 0x140000000 + kUncharted4.spline_vtable) == Mode::spline);
        CHECK(camera_mode(0x140000000, kUncharted4, 0x140000000 + kUncharted4.strafe_like_vtables[0]) == Mode::free);
        CHECK(camera_mode(0x140000000, kUncharted4, 0x140000000 + kUncharted4.strafe_like_vtables[4]) == Mode::free);
        CHECK(camera_mode(0x140000000, kUncharted4, 0x140000000 + kUncharted4.edge_vtable) == Mode::free);
        // Its animated-stick camera in play: upright in its frame, right lowers the yaw and up raises the pitch.
        const AnimatedTurn held{4, -8, 20, -20, 20, -20};
        const auto axes = animated_axes({0.017f, 0.947f, 0.016f, -0.319f}, {0.007f, 0.976f, -0.039f, -0.214f});
        CHECK(axes && axes->yaw_right < -0.99 && axes->pitch_up > 0.97);
        const auto flipped = turn_animated(held, 5, 10, {-1, 0, 0, 1});
        CHECK(flipped && (*flipped)[0] == -6 && (*flipped)[1] == -3);
        // Orbiting in the view's own frame (lying on the ground): up lowers the pitch.
        const auto orbit = turn_animated(held, 5, 10, {-1, 0, 0, -1});
        CHECK(orbit && (*orbit)[0] == -6 && (*orbit)[1] == -13);
        CHECK(camera_mode(0x140000000, kUncharted4, 0x140000000 + kUncharted4.animated_vtable) == Mode::animated);
        // The phone camera's target: right raises the yaw, up lowers the pitch, both stop at the controller's limits.
        PhotoTurn phone{-45, 45, -35, 35, {}, {}, 2, -5};
        const auto aimed = turn_photo(phone, 5, 10);
        CHECK(aimed && (*aimed)[0] == 12 && (*aimed)[1] == -10);
        const auto edge = turn_photo(phone, 100, 100);
        CHECK(edge && (*edge)[0] == 45 && (*edge)[1] == -35);
        phone.pitch_min = 40;  // limits the wrong way round: not this layout
        CHECK(!turn_photo(phone, 1, 1));
        CHECK(camera_mode(0x140000000, kUncharted4, 0x140000000 + kUncharted4.photo_vtable) == Mode::photo);
        // The cover camera's target pitch: up raises it, within kCoverPitchLimit (the game clamps it further).
        CHECK(turn_cover_pitch(-6.5f, 10) == 3.5f);
        CHECK(turn_cover_pitch(80, 20) == static_cast<float>(kCoverPitchLimit));
        CHECK(!turn_cover_pitch(std::nanf(""), 0));
        CHECK(camera_mode(0x140000000, kUncharted4, 0x140000000 + kUncharted4.cover_vtable) == Mode::cover);
    }
}

void test_insomniac_camera(const insomniac::CameraLayout& layout, const insomniac::CameraLayout& fixture,
                           const insomniac::CameraLayout& other) {
    constexpr uintptr_t image = 0x140000000;
    const uintptr_t views = image + fixture.view_table;
    const uintptr_t pool_count = image + fixture.actor_pool_count;
    constexpr uintptr_t table = 0x20000, node = 0x30000, pool = 0x40000, mover = 0x50000;
    constexpr uintptr_t actor = pool + 0xC0 * 2, slots = 0x60000;
    const uintptr_t descriptor = image + fixture.mover_descriptor;
    const uintptr_t slot = slots + 16 * ((descriptor >> 4) & 3);
    std::unordered_map<uintptr_t, uint64_t> memory{
        {views, table}, {views + 0xB0, 1}, {views + 0x106, 0}, {table, node},
        {node, image + fixture.camera_node_vtable}, {node + 8, 1}, {node + fixture.node_handle, 0x00300002},
        {image + fixture.actor_pool_pointer, pool}, {pool_count, 3}, {actor + fixture.actor_generation, 3},
        {actor + 0x80, slots}, {actor + 0x88, 4}, {slot, descriptor}, {slot + 8, mover},
        {mover, image + fixture.mover_vtables[0]},
    };
    const auto read = [&memory](uintptr_t address, auto& out) {
        const auto it = memory.find(address);
        if (it == memory.end()) return false;
        std::memcpy(&out, &it->second, sizeof out);
        return true;
    };
    CHECK(insomniac::active_camera(image, layout, read).mover == mover);
    CHECK(!insomniac::active_camera(image, other, read).mover);
    memory[actor + fixture.actor_generation] = 4;
    CHECK(!insomniac::active_camera(image, layout, read).mover);
    memory[actor + fixture.actor_generation] = 3;
    memory[pool_count] = 2;
    CHECK(!insomniac::active_camera(image, layout, read).mover);
    memory[pool_count] = 3;
    memory[views + 0x106] = 1;
    CHECK(!insomniac::active_camera(image, layout, read).mover);
    memory[views + 0x106] = 0;
    memory[node + 8] = 2;
    CHECK(!insomniac::active_camera(image, layout, read).mover);
    memory[node + 8] = 1;
    memory[mover] = image + other.mover_vtables[0];
    uintptr_t unlisted = 0;
    CHECK(!insomniac::active_camera(image, layout, read, &unlisted).mover);
    CHECK(unlisted == mover);
    memory[mover] = image + fixture.mover_vtables[0];
    CHECK(insomniac::active_camera(image, layout, read).mover == mover);

    // A blend: the mover is the target camera's, the view stays the blend node's.
    constexpr uintptr_t blend = 0x70000;
    memory[table] = blend;
    memory[blend] = image + 0x1000;
    memory[blend + 8] = 2;
    memory[blend + 0x100] = node;
    const auto blended = insomniac::active_camera(image, layout, read);
    CHECK(blended.mover == (fixture.blend_target ? mover : 0));
    CHECK(blended.node == (fixture.blend_target ? blend : 0));
    memory[blend + 0x100] = blend;  // a cycle ends
    CHECK(!insomniac::active_camera(image, layout, read).mover);
}

// Sunset Overdrive: one record per view in a flat array, its camera actor's handle first.
void test_insomniac_view_array() {
    constexpr insomniac::CameraLayout layout = insomniac::kSunsetOverdriveCamera;
    constexpr uintptr_t image = 0x140000000, views = image + 0x37ABED0;
    constexpr uintptr_t record = 0x30000, pool = 0x40000, mover = 0x50000, components = 0x60000;
    constexpr uintptr_t actor = pool + 0xA0 * 2;
    std::unordered_map<uintptr_t, uint64_t> memory{
        {views + 8, record}, {views + 0x18, 1}, {record, 0x00300002}, {image + 0x4278FD0, pool}, {image + 0x4278FEC, 3},
        {actor + 0x10, 3}, {actor + 0x88, 0}, {actor + 0x68, components}, {actor + 0x70, 1},
        {components, image + 0x3C8DD30}, {components + 8, mover}, {mover, image + 0x24E3380},
    };
    const auto read = [&memory](uintptr_t address, auto& out) {
        const auto it = memory.find(address);
        if (it == memory.end()) return false;
        std::memcpy(&out, &it->second, sizeof out);
        return true;
    };
    const auto camera = insomniac::active_camera(image, layout, read);
    CHECK(camera.mover == mover);
    CHECK(camera.node == record);
    CHECK(camera.actor_handle == 0x00300002);
    CHECK(camera.actor == actor);
    memory[components] = image + 0x3C8DB10;  // the list has StrafeCameraMover under its own class, not LookCameraMover's
    CHECK(insomniac::active_camera(image, layout, read).mover == mover);
    memory[mover] = image + 0x24E1170;  // another component
    CHECK(!insomniac::active_camera(image, layout, read).mover);
    memory[mover] = image + 0x24E3380;
    memory[views + 0x18] = 2;  // split views
    CHECK(!insomniac::active_camera(image, layout, read).mover);
    memory[views + 0x18] = 1;
    memory[record] = 0;  // title screen: no camera actor
    CHECK(!insomniac::active_camera(image, layout, read).mover);

    constexpr uintptr_t hud = 0x70000;
    CHECK(!insomniac::weapon_wheel_open(image, layout, read));  // no HUD yet
    memory[image + 0x420F1C8] = hud;
    memory[hud + 0x1528] = hud;
    memory[hud + 0x1534] = 0;
    CHECK(!insomniac::weapon_wheel_open(image, layout, read));
    memory[hud + 0x1534] = 1;
    CHECK(insomniac::weapon_wheel_open(image, layout, read));
    CHECK(!insomniac::weapon_wheel_open(image, insomniac::kRiftApartCamera, read));
    memory[hud + 0x1528] = 0;  // not that control
    CHECK(!insomniac::weapon_wheel_open(image, layout, read));
}

void test_insomniac_recentring() {
    constexpr insomniac::CameraLayout layout = insomniac::kSunsetOverdriveCamera;
    constexpr uintptr_t image = 0x140000000, actor = 0x30000, list = 0x40000, follower = 0x50000, facing = 0x60000;
    std::unordered_map<uintptr_t, uint8_t> memory;
    const auto write = [&memory](uintptr_t address, const auto& value) {
        for (size_t i = 0; i < sizeof value; ++i) memory[address + i] = reinterpret_cast<const uint8_t*>(&value)[i];
        return true;
    };
    const auto read = [&memory](uintptr_t address, auto& out) {
        for (size_t i = 0; i < sizeof out; ++i) {
            const auto it = memory.find(address + i);
            if (it == memory.end()) return false;
            reinterpret_cast<uint8_t*>(&out)[i] = it->second;
        }
        return true;
    };
    const auto number = [&read](uintptr_t address) {
        float value = NAN;
        read(address, value);
        return value;
    };
    write(actor + 0x68, list);
    write(actor + 0x70, uint16_t{2});
    write(list + 8, follower);
    write(list + 24, facing);
    write(image + 0x427CE88, 100.0);
    write(follower, image + 0x24E23B8);
    write(follower + 0x10C, 20.0f);
    write(facing, image + 0x24E20F8);
    write(facing + 0x7C, 1.5f);
    write(facing + 0x80, 0.5f);
    write(facing + 0x98, 0.0f);
    write(facing + 0x9C, 90.0f);
    write(facing + 0xC1, uint8_t{0});
    write(facing + 0xC2, uint8_t{1});
    CHECK(insomniac::hold_recentring(image, layout, actor, read, write) == 0);  // the stick wouldn't stop it
    CHECK(number(facing + 0x9C) == 90 && number(facing + 0x7C) == 1.5f);
    CHECK(std::abs(number(follower + 0x10C) - 100.05f) < 0.001f);
    write(follower + 0x10C, 103.0f);  // the game's own longer wait
    write(facing + 0xC1, uint8_t{1});
    CHECK(insomniac::hold_recentring(image, layout, actor, read, write) == facing);
    CHECK(number(follower + 0x10C) == 103);
    CHECK(number(facing + 0x98) == 0.5f && number(facing + 0x9C) == 100 && number(facing + 0x7C) == 0 && number(facing + 0x80) == 0);
    write(facing + 0x98, 2.0f);
    CHECK(insomniac::hold_recentring(image, layout, actor, read, write) == facing && number(facing + 0x98) == 2);
    CHECK(insomniac::hold_recentring(image, insomniac::kRiftApartCamera, actor, read, write) == 0);
}

void test_insomniac() {
    std::printf("Insomniac: the primary player view must own a live FollowCameraMover\n");
    constexpr insomniac::CameraLayout remastered{0x60444D0, 0x7A44380, 0x7A4439C, 0x6D04170, 0x3CF3730, {0x3871FD8}};
    constexpr insomniac::CameraLayout miles{0x6A4B920, 0x83FA000, 0x83FA01C, 0x7763C20, 0x43E9A00, {0x3DC8708}};
    test_insomniac_camera(insomniac::kRemasteredCamera, remastered, insomniac::kMilesMoralesCamera);
    test_insomniac_camera(insomniac::kMilesMoralesCamera, miles, insomniac::kRemasteredCamera);
    test_insomniac_camera(insomniac::kRiftApartCamera, insomniac::kRiftApartCamera, insomniac::kRemasteredCamera);

    test_insomniac_view_array();
    test_insomniac_recentring();

    CHECK(insomniac::unzoomed_fov(0, 69, 77, 77) == 77);   // traversal: not zoomed
    CHECK(insomniac::unzoomed_fov(0, 69, 69, 77) == 69);   // on foot, after a traversal
    CHECK(insomniac::unzoomed_fov(0, 69, 50, 77) == 69);   // aiming
    CHECK(insomniac::unzoomed_fov(0, 0, 50, 77) == 77);    // no on-foot FOV: the widest held
    CHECK(insomniac::unzoomed_fov(80, 69, 77, 77) == 80);  // ZoomReferenceFOV=

    const auto turned = insomniac::turn({0, 0}, 5, 6);
    CHECK(std::abs(turned.yaw + 0.10472f) < 0.00001f);
    CHECK(std::abs(turned.pitch + 0.08727f) < 0.00001f);
    const auto clamped = insomniac::turn({-3.1f, 0}, -95, 10);
    CHECK(clamped.yaw > 3.0f);
    CHECK(std::abs(clamped.pitch - 1.48353f) < 0.00001f);

    const auto range = insomniac::pitch_range(-0.6981317f, 1.2217305f);  // Rift Apart on foot: 40 up, 70 down
    CHECK(std::abs(insomniac::limit_pitch(0, 90, range) - 40) < 0.001);
    CHECK(std::abs(insomniac::limit_pitch(0, -90, range) + 70) < 0.001);
    CHECK(insomniac::pitch_range(0, 0).up == insomniac::kPitchLimit);
    CHECK(insomniac::pitch_range(NAN, 1).down == -insomniac::kPitchLimit);
}
#endif

std::wstring temp_profile(const wchar_t* name) {
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    std::wstring path = std::wstring(dir) + L"gyro4all_tests_" + name + L".ini";
    DeleteFileW(path.c_str());
    return path;
}

void write_file(const std::wstring& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

std::string read_file(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

std::string ini_value(const std::wstring& path, const wchar_t* section, const wchar_t* key) {
    wchar_t buffer[512];
    GetPrivateProfileStringW(section, key, L"", buffer, 512, path.c_str());
    char out[512];
    WideCharToMultiByte(CP_UTF8, 0, buffer, -1, out, 512, nullptr, nullptr);
    return out;
}

const View* by_id(const std::vector<View>& views, uint32_t id) {
    for (const View& v : views)
        if (v.id == id) return &v;
    return nullptr;
}

// ---------------------------------------------------------------- CameraMatch

CameraMatch::Event step(CameraMatch& m, uint64_t now, double yaw, double moved, bool look = false,
                        bool write_failed = false, int rewritten = -1) {
    CameraMatch::Frame f;
    f.yaw = yaw, f.moved = moved, f.look = look, f.write_failed = write_failed, f.rewritten = rewritten;
    return m.frame(f, now);
}

// A simulated game, frame by frame (10 ms), driven the way ue_engine.cpp drives CameraMatch: the gyro writes `gyro` degrees
// of yaw into the current member's rotation; the camera follows only `driver` (0 = a cutscene). A member in
// `rewritten_by_game` that isn't the driver gets its old value put back by the game a frame later (an output, like
// PAYDAY 3's ControlRotation in a clamped action); any other non-driver keeps the write but the camera ignores it.
struct Sim {
    CameraMatch m;
    uint64_t now = 1000;
    uint32_t driver = 1;
    std::vector<uint32_t> rewritten_by_game;
    double value[16] = {};  // each member's rotation (yaw)
    uint32_t last_view = 0;
    double before = 0, after = 0, written = 0;
    double carried = 0;       // gyro handed over on switches
    double camera_moved = 0;  // total camera rotation
    CameraMatch::Event last = CameraMatch::None;

    explicit Sim(std::vector<uint32_t> members) { m.select(members); }

    bool rewrites(uint32_t id) const {
        return id != driver && std::find(rewritten_by_game.begin(), rewritten_by_game.end(), id) != rewritten_by_game.end();
    }
    // Runs `ms` milliseconds; returns the last non-None event.
    CameraMatch::Event run(uint64_t ms, double gyro = 0.3, double pitch = 0) {
        last = CameraMatch::None;
        for (uint64_t end = now + ms; now < end; now += 10) {
            const uint32_t id = m.current();
            // The game's frame: an output member gets its old value back.
            if (last_view && rewrites(last_view)) value[last_view] = before;
            int verdict = -1;
            if (last_view == id) verdict = CameraMatch::rewritten(before, after, value[id], written);
            before = value[id];
            value[id] += gyro;
            after = value[id];
            written = gyro;
            last_view = id;
            const double moved = id == driver ? gyro : 0;
            camera_moved += moved;
            CameraMatch::Frame f;
            f.yaw = gyro, f.pitch = pitch, f.moved = moved, f.rewritten = verdict;
            const CameraMatch::Event e = m.frame(f, now);
            if (e == CameraMatch::Switched) {
                carried += std::abs(m.carry_yaw());
                if (m.current() == driver) camera_moved += std::abs(m.carry_yaw());
                last_view = 0;
            }
            if (e != CameraMatch::None) last = e;
        }
        return last;
    }
};

void test_rewritten_helper() {
    std::puts("match: rewritten() tells a put-back write from a kept one");
    CHECK(CameraMatch::rewritten(10, 10.5, 10.5, 0.5) == 0);          // kept
    CHECK(CameraMatch::rewritten(10, 10.5, 10.0, 0.5) == 1);          // put back
    CHECK(CameraMatch::rewritten(10, 10.5, 10.02, 0.5) == 1);         // put back, almost exactly
    CHECK(CameraMatch::rewritten(10, 10.01, 10.0, 0.01) == -1);       // too small to tell
    CHECK(CameraMatch::rewritten(10, 10.5, 13.0, 0.5) == -1);         // moved for other reasons
    CHECK(CameraMatch::rewritten(179.8, -179.7, 179.8, 0.5) == 1);    // across +-180
    CHECK(CameraMatch::rewritten(179.8, -179.7, -179.7, 0.5) == 0);
    CHECK(CameraMatch::rewritten(10, 9.5, 10.0, -0.5) == 1);          // negative writes
}

void test_match_single_member() {
    std::puts("match: one member never switches");
    Sim s({1});
    s.driver = 0;
    CHECK(s.run(5000) == CameraMatch::None);
    CHECK(s.m.current() == 1);
    CHECK(!s.m.active());
}

void test_match_base_follows() {
    std::puts("match: the base view stays while the camera follows it");
    Sim s({1, 5});
    CHECK(s.m.active());
    CHECK(s.run(4000) == CameraMatch::None);
    CHECK(s.m.current() == 1);
    CHECK(s.carried == 0);
}

void test_match_fast_path() {
    std::puts("match: a base view the game rewrites is dropped within a few frames, its gyro carried over");
    Sim s({1, 5});
    s.rewritten_by_game = {1, 5};
    s.run(1000);
    s.driver = 5;  // the clamped action starts: ControlRotation becomes an output
    const uint64_t start = s.now;
    CameraMatch::Event e = CameraMatch::None;
    while (s.now < start + 1000 && e != CameraMatch::Switched) e = s.run(10);
    CHECK(e == CameraMatch::Switched);
    CHECK(s.m.reason() == CameraMatch::Rewritten);
    CHECK(s.now - start <= 60);
    CHECK(s.m.current() == 5);
    CHECK(s.carried > 0.8 && s.carried < 1.6);  // the 3-4 writes that were put back
    CHECK(s.run(500) == CameraMatch::Follows);
    CHECK(s.m.current() == 5);
}

void test_match_slow_path() {
    std::puts("match: a rotation the camera ignores without rewriting is dropped by the camera check, carried over");
    Sim s({1, 5});
    s.run(1000);
    s.driver = 5;  // ControlRotation keeps the writes, but the camera now ignores it
    const uint64_t start = s.now;
    CameraMatch::Event e = CameraMatch::None;
    while (s.now < start + 1000 && e != CameraMatch::Switched) e = s.run(10);
    CHECK(e == CameraMatch::Switched);
    CHECK(s.m.reason() == CameraMatch::Ignored);
    CHECK(s.now - start >= CameraMatch::kJudgeMinMs && s.now - start <= 400);
    CHECK(s.carried >= CameraMatch::kJudgeDegrees);
    CHECK(s.m.current() == 5);
}

void test_match_scene_round_trip() {
    std::puts("match: normal play -> clamped action -> normal play, no gyro lost");
    Sim s({1, 5});
    s.rewritten_by_game = {1};
    s.run(2000);
    CHECK(s.m.current() == 1);
    s.driver = 5;
    CHECK(s.run(1000) == CameraMatch::Follows);
    CHECK(s.m.current() == 5);
    s.driver = 1;  // the action ends; the modifier's rotation is just ignored now
    CHECK(s.run(1000) == CameraMatch::Follows);
    CHECK(s.m.current() == 1);
    CHECK(s.run(2000) == CameraMatch::None);
    // Everything written reached the camera, directly or carried over, and no more (to a frame or two).
    const double total = 0.3 * 600;
    CHECK(std::abs(s.camera_moved - total) < 0.7);
    CHECK(s.carried > 1);
}

void test_match_single_rewrite_doesnt_switch() {
    std::puts("match: one write put back (recoil, a clamp) doesn't drop the view");
    CameraMatch m;
    m.select({1, 5});
    uint64_t now = 1000;
    CHECK(step(m, now, 0.3, 0.3, false, false, 1) == CameraMatch::None);
    CHECK(step(m, now += 10, 0.3, 0.3, false, false, 1) == CameraMatch::None);
    CHECK(step(m, now += 10, 0.3, 0.3, false, false, 0) == CameraMatch::None);  // kept: streak over
    CHECK(step(m, now += 10, 0.3, 0.3, false, false, 1) == CameraMatch::None);
    CHECK(m.current() == 1);
}

void test_match_lagging_camera_follows() {
    std::puts("match: a camera that follows with lag isn't taken as ignoring the gyro");
    CameraMatch m;
    m.select({1, 5});
    const uint64_t now = 1000;
    CHECK(step(m, now, 3, 0) == CameraMatch::None);
    for (int i = 1; i <= 15; ++i) CHECK(step(m, now + i * 10, 0, 0.2) == CameraMatch::None);
    CHECK(step(m, now + 210, 0, 0) == CameraMatch::None);
    CHECK(m.current() == 1);
}

void test_match_needs_enough_gyro_and_time() {
    std::puts("match: no camera-check verdict below 2 degrees or before 200 ms");
    CameraMatch m;
    m.select({1, 5});
    const uint64_t now = 1000;
    for (int i = 0; i < 15; ++i) CHECK(step(m, now + i * 10, 0.1, 0) == CameraMatch::None);  // 1.5 degrees
    CHECK(m.current() == 1);
    CameraMatch f;
    f.select({1, 5});
    CHECK(step(f, now, 5, 0) == CameraMatch::None);
    CHECK(step(f, now + 100, 0, 0) == CameraMatch::None);
    CHECK(step(f, now + 210, 0, 0) == CameraMatch::Switched);
    CHECK(f.carry_yaw() == 5);
}

void test_match_look_input_resets() {
    std::puts("match: stick or mouse input prevents a verdict");
    CameraMatch m;
    m.select({1, 5});
    const uint64_t now = 1000;
    for (int i = 0; i < 200; ++i) CHECK(step(m, now + i * 10, 0.3, 0, true, false, 1) == CameraMatch::None);
    CHECK(m.current() == 1);
}

void test_match_cutscene() {
    std::puts("match: a cutscene ignores every view -> base view, rest, nothing carried; then found again");
    Sim s({1, 5, 6});
    s.driver = 0;
    const uint64_t start = s.now;
    CameraMatch::Event e = CameraMatch::None;
    while (s.now < start + 3000 && e != CameraMatch::AllIgnored) e = s.run(10);
    CHECK(e == CameraMatch::AllIgnored);
    CHECK(s.m.current() == 1);
    CHECK(s.m.carry_yaw() == 0);
    const double carried = s.carried;
    CHECK(s.run(CameraMatch::kRestMs - 400) == CameraMatch::None);  // resting
    CHECK(s.carried == carried);
    s.driver = 5;
    CHECK(s.run(2000) == CameraMatch::Follows);
    CHECK(s.m.current() == 5);
}

void test_match_write_failed() {
    std::puts("match: a view whose object is missing is dropped at once, with that frame's gyro carried over");
    CameraMatch m;
    m.select({1, 5});
    uint64_t now = 1000;
    for (int i = 0; i < 30; ++i) step(m, now += 10, 0.3, 0);
    CHECK(m.current() == 5);
    for (int i = 0; i < 30; ++i) step(m, now += 10, 0.3, 0.3);
    CHECK(step(m, now += 10, 0.4, 0, false, true) == CameraMatch::Switched);
    CHECK(m.reason() == CameraMatch::Missing);
    CHECK(m.current() == 1);
    CHECK(m.carry_yaw() == 0.4);
    CameraMatch n;
    n.select({1, 5});
    CHECK(step(n, now, 0.3, 0, false, true) == CameraMatch::Switched);
    CHECK(step(n, now, 0.3, 0, false, true) == CameraMatch::AllIgnored);
    CHECK(n.current() == 1);
    CHECK(n.carry_yaw() == 0);
}

void test_match_carry_limit() {
    std::puts("match: at most 45 degrees per axis are carried over");
    CameraMatch m;
    m.select({1, 5});
    CHECK(step(m, 1000, 80, 0) == CameraMatch::None);
    CHECK(step(m, 1300, 0, 0) == CameraMatch::Switched);
    CHECK(m.carry_yaw() == CameraMatch::kMaxCarryYaw);
}

void test_match_pitch_limit() {
    std::puts("match: pushing pitch against the limit (camera still) is no camera change");
    Sim s({1, 5});
    s.rewritten_by_game = {1};
    s.driver = 5;
    CHECK(s.run(1000) == CameraMatch::Follows);
    CHECK(s.m.current() == 5);
    // Looking straight up and still pushing: only pitch is written, the camera doesn't move.
    CHECK(s.run(3000, 0, 0.5) == CameraMatch::None);
    CHECK(s.m.current() == 5);
    // Pushing up while turning sideways: the yaw still follows.
    CHECK(s.run(3000, 0.3, 1.0) == CameraMatch::None);
    CHECK(s.m.current() == 5);
}

void test_match_all_ignored_keeps_followed() {
    std::puts("match: when every view is ignored, the one followed last stays (a yaw limit in the clamped action)");
    Sim s({1, 5});
    s.rewritten_by_game = {1};
    s.driver = 5;
    CHECK(s.run(1000) == CameraMatch::Follows);
    s.driver = 0;  // held at its yaw limit: the clamp view is ignored, the base view is still rewritten
    const uint64_t start = s.now;
    CameraMatch::Event e = CameraMatch::None;
    while (s.now < start + 3000 && e != CameraMatch::AllIgnored) e = s.run(10);
    CHECK(e == CameraMatch::AllIgnored);
    CHECK(s.m.current() == 5);
    s.driver = 5;  // back inside the limits: no switch needed
    CHECK(s.run(3000) == CameraMatch::Follows);  // confirmed again, no switch
    CHECK(s.m.current() == 5);
}

void test_match_pitch_carry_limit() {
    std::puts("match: at most 10 degrees of pitch are carried over");
    CameraMatch m;
    m.select({1, 5});
    CameraMatch::Frame f;
    f.yaw = 3, f.pitch = 30;
    CHECK(m.frame(f, 1000) == CameraMatch::None);
    CHECK(step(m, 1300, 0, 0) == CameraMatch::Switched);
    CHECK(m.carry_yaw() == 3);
    CHECK(m.carry_pitch() == CameraMatch::kMaxCarryPitch);
}

void test_match_members_change() {
    std::puts("match: new members (view target or profile changed) start over at the base view");
    Sim s({1, 5});
    s.driver = 5;
    s.run(500);
    CHECK(s.m.current() == 5);
    CHECK(s.m.select({1, 5, 7}) == 1);
    CHECK(s.m.select({2}) == 2);
}

// ---------------------------------------------------------------- FOV

void test_fov_conversion() {
    std::puts("fov: horizontal FOV converts to vertical with the camera aspect ratio");
    CHECK(std::abs(fov::vertical_from_horizontal(90, 1) - 90) < 1e-9);
    CHECK(std::abs(fov::vertical_from_horizontal(90, 16.0 / 9) - 58.7155) < 0.0001);
    CHECK(fov::vertical_from_horizontal(0, 16.0 / 9) == 0);
    CHECK(fov::vertical_from_horizontal(179, 16.0 / 9) == 0);
    CHECK(fov::vertical_from_horizontal(90, 0) == 0);
    CHECK(fov::vertical_from_horizontal(90, -1) == 0);
    CHECK(!fov::is_valid(179));
}

// ---------------------------------------------------------------- profile

void test_xinput_path() {
    using gyro4all::hid::as_xinput_path;
    int vendor = 0, product = 0;
    // USB, Bluetooth, then paths left alone: an XInput device's, not a HID one, no IDs, cut short.
    CHECK(as_xinput_path(LR"(\\?\hid#vid_054c&pid_0ce6&mi_03#7&abc&0&0000#{4d1e55b2})", vendor, product) ==
          LR"(\\?\hid#vid_054c&pid_0ce6&ig_00#7&abc&0&0000#{4d1e55b2})");
    CHECK(vendor == 0x054C && product == 0x0CE6);
    CHECK(as_xinput_path(LR"(\\?\HID#{00001124-0000}_VID&0002057e_PID&2009#8&Def&0#{4d1e55b2})", vendor, product) ==
          LR"(\\?\hid#vid_057e&pid_2009&ig_00#8&Def&0#{4d1e55b2})");
    CHECK(vendor == 0x057E && product == 0x2009);
    CHECK(as_xinput_path(LR"(\\?\hid#vid_045e&pid_028e&ig_00#8&abc#{4d1e55b2})", vendor, product).empty());
    CHECK(as_xinput_path(LR"(\\?\usb#vid_054c&pid_0ce6#1#{a5dcbf10})", vendor, product).empty());
    CHECK(as_xinput_path(LR"(\\?\hid#converteddevice#1#{4d1e55b2})", vendor, product).empty());
    CHECK(as_xinput_path(LR"(\\?\hid#vid_054c&pid_0ce6)", vendor, product).empty());
    CHECK(as_xinput_path(L"", vendor, product).empty());
}

void test_load_missing() {
    std::puts("profile: a missing file gives the default view alone");
    const std::wstring path = temp_profile(L"missing");
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 1);
    CHECK(views[0].id == 1);
    CHECK(views[0].label == "Exploration");
    CHECK(!has_views(path));
}

void test_load_views() {
    std::puts("profile: ViewTargetClass and Match=Camera views load, invalid ones are skipped");
    const std::wstring path = temp_profile(L"load");
    write_file(path,
               "[Gyro4All]\r\nViews=InCar, Clamp, Bad, Dup\r\n\r\n"
               "[View.Default]\r\nLabel=On foot\r\nObject=Camera.@BendPlayerCamFollow_C\r\nOffsets=0x120\r\nMatrix=1\r\n"
               "ZoomReferenceFOV=90\r\nZoomReference=PC.HipfireFOV\r\n\r\n"
               "[View.InCar]\r\nId=2\r\nViewTargetClass=BP_Car_C\r\nProperty=CamRot\r\nZoomReferenceFOV=50\r\n"
               "ZoomReference=HipfireFOV\r\n\r\n"
               "[View.Clamp]\r\nId=3\r\nMatch=camera\r\nObject=Camera.@SBZClampCameraRotationModifier\r\nOffsets=0x68\r\n"
               "RotatorSize=24\r\n\r\n"
               "[View.Bad]\r\nId=4\r\nMatch=Camera\r\n\r\n"
               "[View.Dup]\r\nId=3\r\nMatch=Camera\r\nProperty=X\r\n");
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 3);
    CHECK(views[0].label == "On foot");
    CHECK(views[0].matrix && views[0].offsets.size() == 1 && views[0].offsets[0] == 0x120);
    CHECK(views[0].zoom_reference_fov == 90);
    CHECK(views[0].zoom_reference_object == std::vector<std::string>{"PC"} &&
          views[0].zoom_reference_property == "HipfireFOV");
    const View* car = by_id(views, 2);
    CHECK(car && car->view_target_class == "BP_Car_C" && !car->match_camera && car->property == "CamRot");
    CHECK(car && car->zoom_reference_fov == 50);
    CHECK(car && car->zoom_reference_object.empty() && car->zoom_reference_property.empty());  // no object: ignored
    const View* clamp = by_id(views, 3);
    CHECK(clamp && clamp->match_camera && clamp->view_target_class.empty());
    CHECK(clamp && clamp->object.size() == 2 && clamp->object[1] == "@SBZClampCameraRotationModifier");
    CHECK(clamp && clamp->offsets.size() == 1 && clamp->offsets[0] == 0x68 && clamp->rotator_size == 24);
    CHECK(clamp && clamp->label == "Clamp" && clamp->parent == 1);
    CHECK(has_views(path));
}

void test_load_active_list_views() {
    std::puts("profile: ActiveList views (one camera object per mode) load without ViewTargetClass or Match");
    const std::wstring path = temp_profile(L"active_list");
    write_file(path,
               "[Gyro4All]\r\nViews=Vehicle, Aim\r\n\r\n"
               "[View.Default]\r\nObject=Camera.@BendPlayerCamFollow_C|BendCamMelee\r\nOffsets=0x120\r\nMatrix=1\r\n"
               "OutputMatrix=0x80\r\nActiveList=0x35D0\r\nActiveListSkip=BendCamTransition\r\n\r\n"
               "[View.Vehicle]\r\nId=2\r\nObject=Camera.@BendVehicleCamFollow_C\r\nOffsets=0x120\r\nMatrix=1\r\n"
               "ActiveList=0x35D0\r\n\r\n"
               "[View.Aim]\r\nId=3\r\nObject=Camera.@BendCamManualAim\r\nOffsets=0x120\r\nMatrix=1\r\n");
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 2);  // Aim has no ActiveList, ViewTargetClass or Match: skipped
    CHECK(views[0].active_list == 0x35D0 && views[0].output_matrix == 0x80 && views[0].active_skip.size() == 1 &&
          views[0].active_skip[0] == "BendCamTransition");
    CHECK(views[0].object.size() == 2 && views[0].object[1] == "@BendPlayerCamFollow_C|BendCamMelee");
    const View* vehicle = by_id(views, 2);
    CHECK(vehicle && vehicle->active_list == 0x35D0 && vehicle->output_matrix < 0 && vehicle->parent == 1);
}

void test_load_direction_view() {
    std::puts("profile: Direction=1 views turn raw float forward vectors, ActiveWhen= selects a view on its own");
    const std::wstring path = temp_profile(L"direction");
    write_file(path,
               "[Gyro4All]\r\nViews=Aim, Bad\r\n\r\n"
               "[View.Default]\r\nMatch=Camera\r\nObject=Pawn.CameraBoom\r\nProperty=RelativeRotation\r\nControlYaw=1\r\n\r\n"
               "[View.Aim]\r\nId=2\r\nActiveWhen=Pawn.@SBCameraComponent.bCurrentCameraTPSMode\r\nObject=Pawn\r\n"
               "Offsets=0x1534,0x154C\r\nDirection=1\r\n\r\n"
               "[View.Bad]\r\nId=3\r\nActiveWhen=Nowhere.bFlag\r\nObject=Pawn\r\nOffsets=0x10\r\n");
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 2);
    CHECK(!views[0].direction && !views[0].has_active_when && views[0].control_yaw);
    const View* aim = by_id(views, 2);
    CHECK(aim && aim->direction && !aim->matrix && !aim->match_camera && aim->has_active_when);
    CHECK(aim && aim->active_when.object.size() == 2 && aim->active_when.object[1] == "@SBCameraComponent" &&
          aim->active_when.property == "bCurrentCameraTPSMode" && aim->active_when.op == Condition::Op::NonZero);
    CHECK(!by_id(views, 3));  // a malformed ActiveWhen and no other selector: skipped
    CHECK(aim && aim->offsets.size() == 2 && aim->offsets[0] == 0x1534 && aim->offsets[1] == 0x154C);
}

void test_load_screen_point_view() {
    std::puts("profile: ScreenPoint= views move a raw float screen point, one value sets both spans");
    const std::wstring path = temp_profile(L"screen");
    write_file(path,
               "[Gyro4All]\r\nViews=Range, Square, Bad\r\n\r\n"
               "[View.Range]\r\nId=2\r\nActiveWhen=Pawn.TPSModeType==2\r\nObject=Pawn\r\nOffsets=0x159C\r\nScreenPoint=60, 34\r\n\r\n"
               "[View.Square]\r\nId=3\r\nActiveWhen=Pawn.bFlag\r\nObject=Pawn\r\nOffsets=0x10\r\nScreenPoint=40\r\n\r\n"
               "[View.Bad]\r\nId=4\r\nActiveWhen=Pawn.bFlag\r\nObject=Pawn\r\nOffsets=0x10\r\nScreenPoint=-5,10\r\n");
    const std::vector<View> views = load_views(path);
    const View* range = by_id(views, 2);
    CHECK(range && range->screen_width == 60 && range->screen_height == 34 && !range->direction);
    CHECK(range && range->active_when.op == Condition::Op::Eq && range->active_when.value == 2);
    const View* square = by_id(views, 3);
    CHECK(square && square->screen_width == 40 && square->screen_height == 40);
    const View* bad = by_id(views, 4);
    CHECK(bad && bad->screen_width == 0 && bad->screen_height == 0);  // not a screen point: a raw rotator view
    CHECK(views[0].screen_width == 0);
}

void test_load_function_view() {
    std::puts("profile: Function= turns the view through a reflected function, Property= still reads it");
    const std::wstring path = temp_profile(L"function");
    write_file(path,
               "[View.Default]\r\nLabel=Ship\r\nObject=Pawn.CollisionRoot0\r\nProperty=RelativeRotation\r\n"
               "Function=K2_AddLocalRotation\r\nRecenter=0\r\n");
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 1);
    CHECK(views[0].function == "K2_AddLocalRotation" && views[0].property == "RelativeRotation" && !views[0].recenter);
    CHECK(views[0].object.size() == 2 && views[0].object[1] == "CollisionRoot0");
}

void test_process_event_shape() {
    std::puts("profile: ProcessEvent is told by its FUNC_Native and FUNC_HasOutParms tests of FunctionFlags");
    using gyro4all::unreal::kFuncHasOutParms;
    using gyro4all::unreal::kFuncNative;
    using gyro4all::unreal::looks_like_process_event;
    using gyro4all::unreal::tests_function_flag;
    // test dword [rdx+0xB0], 0x400 ; test dword [rdx+0xB0], 0x400000
    const std::vector<uint8_t> dword_form = {0x48, 0x89, 0x5C, 0x24, 0x08,               // mov [rsp+8], rbx
                                             0xF7, 0x82, 0xB0, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00,
                                             0x74, 0x10,                                 // je
                                             0xF7, 0x82, 0xB0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00,
                                             0xC3, 0xCC, 0xCC, 0xCC};
    CHECK(looks_like_process_event(dword_form.data(), dword_form.size(), 0xB0));
    CHECK(!looks_like_process_event(dword_form.data(), dword_form.size(), 0xB4));  // other offset
    // test byte [r8+0xB1], 4 (FUNC_Native's byte) ; test byte [rdi+0xB2], 0x40 (FUNC_HasOutParms's)
    const std::vector<uint8_t> byte_form = {0x41, 0xF6, 0x80, 0xB1, 0x00, 0x00, 0x00, 0x04, 0x90,
                                            0xF6, 0x87, 0xB2, 0x00, 0x00, 0x00, 0x40, 0xC3, 0xCC, 0xCC, 0xCC};
    CHECK(tests_function_flag(byte_form.data(), byte_form.size(), 0xB0, kFuncNative));
    CHECK(tests_function_flag(byte_form.data(), byte_form.size(), 0xB0, kFuncHasOutParms));
    CHECK(looks_like_process_event(byte_form.data(), byte_form.size(), 0xB0));
    // Only one of the two flags: not ProcessEvent.
    const std::vector<uint8_t> one_flag = {0xF7, 0x82, 0xB0, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xC3, 0xCC, 0xCC};
    CHECK(!looks_like_process_event(one_flag.data(), one_flag.size(), 0xB0));
    // test eax, imm (no memory operand) and a SIB form are not matched.
    const std::vector<uint8_t> other = {0xA9, 0x00, 0x04, 0x00, 0x00,
                                        0xF7, 0x84, 0x24, 0xB0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0xC3, 0xCC};
    CHECK(!looks_like_process_event(other.data(), other.size(), 0xB0));
}

LearnedView clamp_view() {
    LearnedView l;
    l.object = "Camera.@SBZClampCameraRotationModifier";
    l.offsets = {0x68};
    l.rotator_size = 24;
    l.label = "SBZClampCameraRotationModifier";
    l.note = "Learned by a test.\nSecond line.";
    return l;
}

// Hand-assembled function starts (x64, this in rcx), padded with int3 so the decoder never reads past the end.
std::vector<uint8_t> code(std::initializer_list<uint8_t> bytes) {
    std::vector<uint8_t> v(bytes);
    v.resize(v.size() + 32, 0xCC);
    return v;
}

void test_update_rotation_shape() {
    std::puts("update rotation: a function that reads RotationInput first is recognized by its shape");
    // mov r11, rsp; push rbp; sub rsp, 0x150; mov eax, [rcx+0x460]; movsd xmm0, [rcx+0x458]: Dead Island 2's
    // UpdateRotation starts like this (roll, then pitch and yaw).
    const auto whole = code({0x4C, 0x8B, 0xDC, 0x55, 0x48, 0x81, 0xEC, 0x50, 0x01, 0x00, 0x00, 0x8B, 0x81, 0x60, 0x04, 0x00, 0x00,
                             0xF2, 0x0F, 0x10, 0x81, 0x58, 0x04, 0x00, 0x00});
    CHECK(reads_this_field_first(whole.data(), whole.size(), 0x458, 12));
    CHECK(!reads_this_field_first(whole.data(), whole.size(), 0x2C0, 12));  // another field
    // movups xmm0, [rcx+0x458]; movsd xmm1, [rcx+0x468] (UE5's double rotator: 24 bytes).
    const auto wide = code({0x0F, 0x10, 0x81, 0x58, 0x04, 0x00, 0x00, 0xF2, 0x0F, 0x10, 0x89, 0x68, 0x04, 0x00, 0x00});
    CHECK(reads_this_field_first(wide.data(), wide.size(), 0x458, 24));
    // One component, then a call: AddYawInput (Dead Island 2: movss xmm6, [rcx+0x45C]; call ...) isn't UpdateRotation.
    const auto one = code({0x53, 0x48, 0x8B, 0xD9, 0xF3, 0x0F, 0x10, 0xB1, 0x5C, 0x04, 0x00, 0x00, 0xE8, 0, 0, 0, 0,
                           0xF3, 0x0F, 0x10, 0x83, 0x5C, 0x04, 0x00, 0x00});
    CHECK(!reads_this_field_first(one.data(), one.size(), 0x458, 12));
    // The same component twice isn't the whole rotator either.
    const auto twice = code({0x8B, 0x81, 0x5C, 0x04, 0x00, 0x00, 0x8B, 0x91, 0x5C, 0x04, 0x00, 0x00});
    CHECK(!reads_this_field_first(twice.data(), twice.size(), 0x458, 12));
    // A store isn't a read: mov [rcx+0x458], rax (the tick zeroing RotationInput).
    const auto store = code({0x48, 0x89, 0x81, 0x58, 0x04, 0x00, 0x00});
    CHECK(!reads_this_field_first(store.data(), store.size(), 0x458, 12));
    // After a call: not the first statement.
    const auto after_call = code({0xE8, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x81, 0x60, 0x04, 0x00, 0x00, 0xF2, 0x0F, 0x10, 0x81, 0x58,
                                  0x04, 0x00, 0x00});
    CHECK(!reads_this_field_first(after_call.data(), after_call.size(), 0x458, 12));
    // rcx replaced first (mov rcx, [rcx+8]): the read is on another object.
    const auto other_object = code({0x48, 0x8B, 0x49, 0x08, 0x8B, 0x81, 0x60, 0x04, 0x00, 0x00, 0xF2, 0x0F, 0x10, 0x81, 0x58, 0x04,
                                    0x00, 0x00});
    CHECK(!reads_this_field_first(other_object.data(), other_object.size(), 0x458, 12));
    // Another base register (rdx): not this.
    const auto rdx = code({0x8B, 0x82, 0x60, 0x04, 0x00, 0x00});
    CHECK(!reads_this_field_first(rdx.data(), rdx.size(), 0x458, 12));

}

void test_add_view_new_file() {
    std::puts("profile: add_view creates the profile and the view reads back");
    const std::wstring path = temp_profile(L"new");
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "PAYDAY3-Win64-Shipping", clamp_view(), {1001, 1002, 1003}, id, key) == AddResult::Added);
    CHECK(id == 2);
    CHECK(key == "Auto2");
    CHECK(ini_value(path, L"Gyro4All", L"Views") == "Auto2");
    const std::string text = read_file(path);
    CHECK(text.find("; Gyro4All profile for PAYDAY3-Win64-Shipping") == 0);
    CHECK(text.find("; Learned by a test.\r\n; Second line.\r\n[View.Auto2]") != std::string::npos);
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 2);
    const View* v = by_id(views, 2);
    CHECK(v && v->match_camera && v->parent == 1 && v->label == "SBZClampCameraRotationModifier");
    CHECK(v && v->offsets.size() == 1 && v->offsets[0] == 0x68 && v->rotator_size == 24);
    CHECK(v && v->object.size() == 2 && v->object[0] == "Camera");
    // The default view stays ControlRotation.
    CHECK(views[0].object.empty() && views[0].property.empty() && views[0].offsets.empty());
    CHECK(v && v->pitch_view == 0);
}

void test_add_view_yaw_only() {
    std::puts("profile: a yaw-only learned view reads back with PitchView=1 (Dead Island 2's capsule)");
    const std::wstring path = temp_profile(L"yawonly");
    LearnedView capsule;
    capsule.object = "Pawn.CollisionCylinder";
    capsule.offsets = {0x200, 0x220};
    capsule.rotator_size = 12;
    capsule.pitch_view = 1;
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "DeadIsland-Win64-Shipping", capsule, {}, id, key) == AddResult::Added);
    const View* v = nullptr;
    const std::vector<View> views = load_views(path);
    v = by_id(views, id);
    CHECK(v && v->pitch_view == 1 && v->offsets.size() == 2 && v->rotator_size == 12);
    CHECK(views[0].pitch_view == 0);
}

void test_pitch_rotation_keys() {
    std::puts("profile: PitchObject=/PitchProperty= and PitchOffsets= read back (Amid Evil's camera component)");
    const std::wstring path = temp_profile(L"pitchkeys");
    write_file(path,
               "[View.Default]\r\nLabel=Exploration\r\nPitchObject=Pawn.Camera\r\nPitchProperty=RelativeRotation\r\n"
               "[Gyro4All]\r\nViews=Raw,Bad\r\n"
               "[View.Raw]\r\nId=2\r\nViewTargetClass=Car\r\nProperty=Look\r\nRotatorSize=12\r\nPitchOffsets=0x40,0x60\r\n"
               "PitchFunction=K2_AddLocalRotation\r\n"
               "[View.Bad]\r\nId=3\r\nViewTargetClass=Boat\r\nProperty=Look\r\nPitchObject=Pawn.Camera\r\n");
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 3);
    const View& def = views[0];
    CHECK(def.has_pitch_rotation() && def.pitch_property == "RelativeRotation");
    CHECK(def.pitch_object.size() == 2 && def.pitch_object[0] == "Pawn" && def.pitch_object[1] == "Camera");
    CHECK(def.property.empty() && def.offsets.empty());  // the yaw stays ControlRotation
    const View* raw = by_id(views, 2);
    CHECK(raw && raw->has_pitch_rotation() && raw->pitch_object.empty() && raw->pitch_offsets.size() == 2 &&
          raw->pitch_offsets[1] == 0x60 && raw->pitch_rotator_size == 12);  // PitchRotatorSize defaults to RotatorSize
    CHECK(def.pitch_function.empty() && raw && raw->pitch_function.empty());  // PitchFunction needs PitchProperty
    const View* bad = by_id(views, 3);
    CHECK(bad && !bad->has_pitch_rotation());  // PitchObject alone: ignored
}

void test_set_pitch_rotation() {
    std::puts("profile: set_pitch_rotation writes the default view's pitch and keeps the rest");
    const std::wstring path = temp_profile(L"setpitch");
    write_file(path, "; keep me\r\n[Gyro4All]\r\nNotices=0\r\n");
    LearnedView pitch;
    pitch.pitch_object = "Pawn.Camera";
    pitch.pitch_property = "RelativeRotation";
    CHECK(set_pitch_rotation(path, "Default", pitch));
    CHECK(ini_value(path, L"View.Default", L"Label") == "Exploration");
    CHECK(ini_value(path, L"Gyro4All", L"Notices") == "0");
    CHECK(read_file(path).find("; keep me") == 0);
    std::vector<View> views = load_views(path);
    CHECK(views.size() == 1 && views[0].pitch_property == "RelativeRotation" && views[0].pitch_object.size() == 2);
    CHECK(views[0].pitch_function.empty());
    // A component turned through the engine (Roboquest's spring arm).
    pitch.pitch_function = "K2_AddLocalRotation";
    CHECK(set_pitch_rotation(path, "Default", pitch));
    views = load_views(path);
    CHECK(views[0].pitch_function == "K2_AddLocalRotation" && views[0].function.empty());
    CHECK(pitch_keys_text(pitch, "\n") ==
          "PitchObject=Pawn.Camera\nPitchProperty=RelativeRotation\nPitchFunction=K2_AddLocalRotation\n");
    // Raw pitch replaces the property and its function, and PitchView goes.
    WritePrivateProfileStringW(L"View.Default", L"PitchView", L"4", path.c_str());
    LearnedView raw;
    raw.pitch_object = "Pawn";
    raw.pitch_offsets = {0x500};
    raw.pitch_rotator_size = 12;
    CHECK(set_pitch_rotation(path, "Default", raw));
    views = load_views(path);
    CHECK(views[0].pitch_property.empty() && views[0].pitch_offsets.size() == 1 && views[0].pitch_offsets[0] == 0x500);
    CHECK(views[0].pitch_rotator_size == 12 && views[0].pitch_view == 0);
    CHECK(ini_value(path, L"View.Default", L"PitchFunction").empty());
    CHECK(!set_pitch_rotation(path, "Default", LearnedView{}));  // nothing to write
}

void test_add_view_with_pitch() {
    std::puts("profile: a learned view with a pitch rotation writes PitchObject= instead of PitchView=");
    const std::wstring path = temp_profile(L"addpitch");
    LearnedView v;
    v.object = "Pawn.CollisionCylinder";
    v.offsets = {0x200};
    v.rotator_size = 12;
    v.pitch_view = 1;
    v.pitch_object = "Pawn.Camera";
    v.pitch_property = "RelativeRotation";
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "Game", v, {}, id, key) == AddResult::Added);
    const std::vector<View> views = load_views(path);
    const View* learned = by_id(views, id);
    CHECK(learned && learned->match_camera && learned->pitch_view == 0 && learned->pitch_property == "RelativeRotation");
    CHECK(pitch_keys_text(v, "\n") == "PitchObject=Pawn.Camera\nPitchProperty=RelativeRotation\n");
}

void test_add_view_keeps_profile() {
    std::puts("profile: add_view keeps the existing views and settings, takes a free id");
    const std::wstring path = temp_profile(L"existing");
    write_file(path,
               "; hand-written profile\r\n[Gyro4All]\r\nViews=InCar\r\nDualSenseAsDualShock4=1\r\n\r\n"
               "[View.Default]\r\nLabel=On foot\r\n\r\n"
               "[View.InCar]\r\nId=2\r\nViewTargetClass=BP_Car_C\r\nProperty=CamRot\r\n");
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "Game", clamp_view(), {1001, 1002, 1003}, id, key) == AddResult::Added);
    CHECK(id == 3);
    CHECK(ini_value(path, L"Gyro4All", L"Views") == "InCar,Auto3");
    CHECK(ini_value(path, L"Gyro4All", L"DualSenseAsDualShock4") == "1");
    CHECK(read_file(path).find("; hand-written profile") == 0);
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 3);
    CHECK(views[0].label == "On foot");
    CHECK(by_id(views, 2) && by_id(views, 2)->property == "CamRot");
    CHECK(by_id(views, 3) && by_id(views, 3)->match_camera);
}

void test_add_view_legacy_profile() {
    std::puts("profile: a GyroUE profile ([GyroUE] Views=) keeps its views when add_view writes [Gyro4All] Views=");
    const std::wstring path = temp_profile(L"legacy");
    write_file(path,
               "[GyroUE]\r\nViews=InCar\r\nDualSenseAsDualShock4=1\r\n\r\n"
               "[View.InCar]\r\nId=2\r\nViewTargetClass=BP_Car_C\r\nProperty=CamRot\r\n");
    CHECK(has_views(path));
    CHECK(load_views(path).size() == 2);
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "Game", clamp_view(), {1001, 1002, 1003}, id, key) == AddResult::Added);
    CHECK(id == 3);
    CHECK(ini_value(path, L"Gyro4All", L"Views") == "InCar,Auto3");
    CHECK(ini_value(path, L"GyroUE", L"Views") == "InCar");  // left as it was; [Gyro4All] wins
    CHECK(ini_value(path, L"GyroUE", L"DualSenseAsDualShock4") == "1");
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 3);
    CHECK(by_id(views, 2) && by_id(views, 2)->property == "CamRot");
    CHECK(by_id(views, 3) && by_id(views, 3)->match_camera);
}

void test_add_view_duplicate() {
    std::puts("profile: the same rotation isn't added twice");
    const std::wstring path = temp_profile(L"dup");
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "Game", clamp_view(), {}, id, key) == AddResult::Added);
    const std::string before = read_file(path);
    CHECK(add_view(path, "Game", clamp_view(), {}, id, key) == AddResult::Duplicate);
    CHECK(id == 2 && key == "Auto2");
    CHECK(read_file(path) == before);
    // ControlRotation is the default view already.
    LearnedView control;
    control.object = "PC";
    control.property = "ControlRotation";
    CHECK(add_view(path, "Game", control, {}, id, key) == AddResult::Duplicate);
    CHECK(id == 1);
    // A different raw offset of the same object is another rotation.
    LearnedView other = clamp_view();
    other.offsets = {0x80};
    CHECK(add_view(path, "Game", other, {}, id, key) == AddResult::Added);
    CHECK(id == 3);
}

void test_add_view_reserved_ids() {
    std::puts("profile: reserved ids (sensitivity profiles) and ids in use are skipped");
    const std::wstring path = temp_profile(L"reserved");
    write_file(path, "[Gyro4All]\r\nViews=A\r\n[View.A]\r\nId=3\r\nViewTargetClass=X\r\nProperty=Y\r\n");
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "Game", clamp_view(), {2, 4}, id, key) == AddResult::Added);
    CHECK(id == 5);
}

void test_load_trailing_tab() {
    std::puts("profile: a hand-edited Views= with a trailing space and tab still finds its view");
    const std::wstring path = temp_profile(L"tab");
    write_file(path, "[View.Default]\r\nLabel=Exploration\r\n[View.Clamp]\r\nId=2\r\nLabel=Clamp Camera\r\nMatch=Camera\r\n"
                     "Object=Camera.@SBZClampCameraRotationModifier\r\nOffsets=0x68\r\n[Gyro4All]\r\nViews=Clamp \t\r\n");
    const std::vector<View> views = load_views(path);
    CHECK(views.size() == 2);
    CHECK(by_id(views, 2) && by_id(views, 2)->label == "Clamp Camera");
}

void test_add_view_property() {
    std::puts("profile: a reflected rotation is written as Property (with WorldRotation)");
    const std::wstring path = temp_profile(L"property");
    LearnedView l;
    l.object = "Pawn.CameraComponent";
    l.property = "RelativeRotation";
    l.world_rotation = true;
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "Game", l, {}, id, key) == AddResult::Added);
    const std::vector<View> views = load_views(path);
    const View* v = by_id(views, id);
    CHECK(v && v->property == "RelativeRotation" && v->world_rotation && v->offsets.empty());
    CHECK(v && v->label == key);  // no label given: the section key
}

void test_add_view_rejects_empty() {
    std::puts("profile: a learned view without a rotation is refused");
    const std::wstring path = temp_profile(L"empty");
    LearnedView l;
    l.object = "Camera";
    uint32_t id = 0;
    std::string key;
    CHECK(add_view(path, "Game", l, {}, id, key) == AddResult::Failed);
    CHECK(GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES);
}

void test_pause_conditions() {
    std::puts("profile: PauseConditions= parses each form and rejects bad ones");
    Condition c;
    std::string error;
    CHECK(parse_condition(" Pawn.CharacterMovement.MovementMode == 5 ", c, error));
    CHECK(c.text == "Pawn.CharacterMovement.MovementMode == 5" && c.property == "MovementMode");
    CHECK(c.object.size() == 2 && c.object[0] == "Pawn" && c.object[1] == "CharacterMovement");
    CHECK(c.op == Condition::Op::Eq && c.value == 5 && c.holds(5) && !c.holds(1));
    CHECK(parse_condition("PC.bCinematicMode", c, error));
    CHECK(c.op == Condition::Op::NonZero && c.object.size() == 1 && c.holds(1) && !c.holds(0));
    CHECK(parse_condition("Camera.@BlendCam_C.Weight>=0.5", c, error));
    CHECK(c.op == Condition::Op::Ge && c.object.size() == 2 && c.object[1] == "@BlendCam_C" && c.holds(0.5) && !c.holds(0.4));
    CHECK(parse_condition("ViewTarget.bHidden != TRUE", c, error) && c.op == Condition::Op::Ne && c.value == 1);
    CHECK(parse_condition("Pawn.Mode<2", c, error) && c.op == Condition::Op::Lt && c.holds(1) && !c.holds(2));
    CHECK(parse_condition("Pawn.Mode<=2", c, error) && c.op == Condition::Op::Le && c.holds(2));
    CHECK(parse_condition("Pawn.Mode > -1", c, error) && c.op == Condition::Op::Gt && c.holds(0));
    CHECK(parse_condition("Pawn.bFlag==false", c, error) && c.value == 0 && c.holds(0));
    for (const char* bad : {"", "   ", "Pawn", "Pawn.", ".Pawn.X", "Pawn..X", "Actor.X", "Pawn.X = 5", "Pawn.X ==",
                            "Pawn.X == five", "Pawn.X == 5abc", "Pawn.X Y", "Pawn.@Class", "Pawn.X =< 5", "Pawn.X !5"}) {
        error.clear();
        const bool ok = parse_condition(bad, c, error);
        CHECK(!ok && !error.empty());
        if (ok) std::printf("  accepted '%s'\n", bad);
    }

    std::puts("profile: PauseConditions= list from [Gyro4All], else [GyroUE]; bad items skipped");
    const std::wstring path = temp_profile(L"pause_conditions");
    write_file(path, "[Gyro4All]\r\nPauseConditions=Pawn.CharacterMovement.MovementMode==5, Actor.X, Pawn.IsInScene\r\n");
    std::vector<Condition> list = load_pause_conditions(path);
    CHECK(list.size() == 2 && list[0].value == 5 && list[1].property == "IsInScene");
    write_file(path, "[GyroUE]\r\nPauseConditions=PC.bCinematicMode\r\n");
    list = load_pause_conditions(path);
    CHECK(list.size() == 1 && list[0].object[0] == "PC");
    write_file(path, "[Gyro4All]\r\nViews=\r\n");
    CHECK(load_pause_conditions(path).empty());
    DeleteFileW(path.c_str());
}

void test_split() {
    std::puts("profile: split trims and drops empty items");
    const std::vector<std::string> parts = split(" a, b ,,c ", ',');
    CHECK(parts.size() == 3 && parts[0] == "a" && parts[1] == "b" && parts[2] == "c");
    CHECK(split("", ',').empty());
    const std::vector<std::string> tabs = split("Clamp \t", ',');
    CHECK(tabs.size() == 1 && tabs[0] == "Clamp");
}

// A profile with names outside the system's code page keeps them, and what it already had.
void test_make_utf16() {
    const std::wstring path = temp_profile(L"utf16");
    write_file(path, "; note\r\n[Gyro4All]\r\nXInput=0\r\n");
    const wchar_t camera[] = L"res://\u73a9\u5bb6.tscn::\u5934/Camera3D";
    for (int i = 0; i < 2; ++i) {  // twice: already UTF-16
        CHECK(settings::make_utf16(path));
        CHECK(WritePrivateProfileStringW(L"Godot", L"Camera", camera, path.c_str()));
        wchar_t read[128] = {};
        GetPrivateProfileStringW(L"Godot", L"Camera", L"", read, 128, path.c_str());
        CHECK(std::wstring(read) == camera);
        CHECK(GetPrivateProfileIntW(L"Gyro4All", L"XInput", 5, path.c_str()) == 0);
    }
    DeleteFileW(path.c_str());
    CHECK(settings::make_utf16(path));  // no file yet
    CHECK(WritePrivateProfileStringW(L"Godot", L"Camera", camera, path.c_str()));
    wchar_t read[128] = {};
    GetPrivateProfileStringW(L"Godot", L"Camera", L"", read, 128, path.c_str());
    CHECK(std::wstring(read) == camera);
}

void test_godot_match() {
    using namespace gyro4all::godot;
    constexpr double rad = 3.14159265358979323846 / 180;
    const Angles right = godot::view_angles(1, 0, 0), up = godot::view_angles(0, 1, 0);
    CHECK(std::abs(right.yaw - 90) < 1e-9 && std::abs(right.pitch) < 1e-9 && std::abs(up.pitch - 90) < 1e-9);
    // A node's rotation.y: radians, left positive; it may wrap.
    CHECK(follow_scale(Yaw, 20, -20 * rad) == -rad);
    CHECK(follow_scale(Yaw, 20, (360 - 20) * rad) == -rad);
    CHECK(follow_scale(Pitch, 20, (360 + 20) * rad) == 0);
    CHECK(follow_scale(Yaw, -15, -15) == 1);
    CHECK(follow_scale(Yaw, 20, 0) == 0);
    CHECK(follow_scale(Yaw, 360, 0) == 0);  // a full turn says nothing
    CHECK(follow_scale(Yaw, 3, 3) == 0);    // too small
    Follower f;
    f.add(Yaw, 20, -20 * rad);
    CHECK(!f.follows());
    f.add(Yaw, 0.1, 0);
    f.add(Yaw, -30, 30 * rad);
    CHECK(f.follows() && f.scale == -rad);
    f.add(Yaw, 0, 1);  // moved while the camera didn't
    CHECK(!f.follows());
    // Godot's automatic names: the number changes between sessions.
    CHECK(stable_path("/root/Main/@Camera3D@23") == "/root/Main/@Camera3D@*");
    CHECK(stable_path("/root/@Node3D@7/Head/Camera3D") == "/root/@Node3D@*/Head/Camera3D");
    CHECK(stable_path("res://a.tscn::@Node3D@7/@Camera3D@8") == "res://a.tscn::@Node3D@*/@Camera3D@*");
    CHECK(stable_path(stable_path("/root/@Camera3D@23")) == "/root/@Camera3D@*");
    CHECK(stable_path("res://me@home@2.tscn::Head/Camera3D2") == "res://me@home@2.tscn::Head/Camera3D2");
    CHECK(stable_path("/root/@Odd@name/@") == "/root/@Odd@name/@" && stable_path("").empty());
    LookCheck menu, wrong;
    for (int i = 0; i < 100; ++i) CHECK(!menu.add(0, 5));  // only the value moves: no evidence
    for (int i = 0; i < 100; ++i) CHECK(!menu.add(5, 5));
    bool rejected = false;
    for (int i = 0; i < 8; ++i) rejected = wrong.add(5, 0);
    CHECK(rejected);
    const std::string text = "../..|rotation|y|-0.0174532925;.|state:yaw|-|1";
    const std::vector<Target> targets = parse_targets(text);
    CHECK(targets.size() == 2 && targets[0].component == 1 && targets[1].member == "state:yaw" && targets[1].component == -1);
    CHECK(targets_text(targets) == text);
    CHECK(parse_targets("..|rotation|z|1").empty() && parse_targets("..|rotation|y|0").empty() && parse_targets("").empty());
}

}  // namespace

// ---- stick fallback: a simulated game whose camera turns by the gyro's writes (unless it undoes them) and by its own
// right stick, 60 frames/s. Its stick: an axial or radial dead zone, a curve, a top speed per axis, read `lag` frames
// late and smoothed (seconds, first order), pitch inverted or clamped.
constexpr double kPi = 3.14159265358979;

struct StickSim {
    StickFallback fb;
    double pitch = 0, yaw = 0;
    bool undoes = false;       // the game rebuilds the angles: writes don't last
    bool reads_stick = true;   // the game reads the controller through a path Gyro4All changes
    bool radial = false;
    bool learn = true;         // the engine lets the fallback learn from this camera (EngineFrame::stick_unlike)
    double deadzone = 0.12, gamma = 1, speed = 81, speed_pitch = 81;
    double smooth = 0;
    double pitch_limit = 1e9;
    int lag = 0;
    bool inverted = false;
    // Frame time: 1/fps, varied by up to `jitter` (share) each frame. Past `edge` the stick's speed grows by edge_gain per
    // second held there (id Tech's acceleration). Motion that isn't ours: `noise` degrees per frame at most on both
    // axes, and a recoil kick of `recoil` degrees up every second.
    double fps = 60, jitter = 0, dt = 1.0 / 60;
    double edge = 2, edge_gain = 0, held = 0;
    double noise = 0, recoil = 0;
    int frames = 0;
    uint32_t seed = 12345;
    uintptr_t camera = 1;
    uint64_t t = 1;
    float x = 0, y = 0;  // the stick given this frame
    double fx = 0, fy = 0;
    float hx[16] = {}, hy[16] = {};

    double random() {  // -1..1
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) / double(1u << 23) - 1;
    }
    // A frame of gyro speeds (degrees/s) over this frame's time.
    void move(double pitch_speed, double yaw_speed) { frame(pitch_speed * dt, yaw_speed * dt); }

    void frame(double gyro_pitch, double gyro_yaw, bool player_stick = false, double player_yaw = 0) {
        fb.frame(true, pitch, yaw, camera, player_stick, t, 0, learn);
        bool written = false;
        if (fb.direct() && (gyro_pitch || gyro_yaw)) {
            written = true;
            if (!undoes) pitch += gyro_pitch, yaw += gyro_yaw;
        }
        if (gyro_pitch || gyro_yaw) fb.turn(gyro_pitch, gyro_yaw, written);
        if (!fb.stick(x, y)) x = y = 0;
        for (int i = 15; i > 0; --i) hx[i] = hx[i - 1], hy[i] = hy[i - 1];
        hx[0] = x, hy[0] = y;
        const double k = dt / (smooth + dt);
        fx += (hx[lag] - fx) * k, fy += (hy[lag] - fy) * k;
        double sx = 0, sy = 0;
        const auto share = [&](double m) { return m <= deadzone ? 0.0 : std::pow(std::min(1.0, (m - deadzone) / (1 - deadzone)), gamma); };
        if (radial) {
            const double m = std::hypot(fx, fy);
            if (m > 0) sx = fx / m * share(m), sy = fy / m * share(m);
        } else {
            sx = std::copysign(share(std::abs(fx)), fx);
            sy = std::copysign(share(std::abs(fy)), fy);
        }
        held = std::max(std::abs(fx), std::abs(fy)) >= edge ? held + dt : 0;
        const double boost = 1 + edge_gain * held;
        if (reads_stick) {
            yaw += sx * speed * boost * dt;
            pitch += sy * speed_pitch * boost * dt * (inverted ? -1 : 1);
        }
        yaw += player_yaw;
        if (noise) yaw += noise * random(), pitch += noise * random();
        if (recoil && ++frames % int(fps) == 0) pitch += recoil;
        pitch = std::clamp(pitch, -pitch_limit, pitch_limit);
        t += uint64_t(dt * 1e9);
        dt = 1 / fps * (1 + jitter * random());
    }
};

StickSim forced_sim() {
    StickSim s;
    s.undoes = true;  // the game rebuilds the angles: only the stick turns the camera
    s.fb.force(true);
    return s;
}

// A player aiming: turns of every speed on both axes, slow and fast, `seconds` long.
void aim(StickSim& s, double seconds) {
    for (double t = 0; t < seconds; t += s.dt) {
        const double envelope = 0.2 + 0.8 * std::abs(std::sin(2 * kPi * t / 9));
        const double yaw = (100 * std::sin(2 * kPi * t / 2.1) + 15 * std::sin(2 * kPi * t / 0.7)) * envelope;
        const double pitch = 35 * std::sin(2 * kPi * t / 2.9) * (0.3 + 0.7 * std::abs(std::sin(2 * kPi * t / 6.5)));
        s.move(pitch, yaw);
    }
}

// Steady gyro speeds (degrees/s) for `seconds`; returns the camera's turn over them (yaw, pitch).
std::pair<double, double> hold(StickSim& s, double pitch, double yaw, double seconds) {
    const double from_yaw = s.yaw, from_pitch = s.pitch;
    for (double t = 0; t < seconds; t += s.dt) s.move(pitch, yaw);
    return {s.yaw - from_yaw, s.pitch - from_pitch};
}

// The camera's turn over a second of steady gyro speed (after half a second to settle), over the gyro's (measured
// against the gyro's own turn, at any frame rate); then back.
double yaw_ratio(StickSim& s, double yaw) {
    hold(s, 0, yaw, 0.5);
    double gyro = 0;
    const double from = s.yaw;
    for (double t = 0; t < 1; t += s.dt) gyro += yaw * s.dt, s.move(0, yaw);
    const double r = (s.yaw - from) / gyro;
    hold(s, 0, -yaw, 1.5);
    return r;
}

double pitch_ratio(StickSim& s, double pitch) {
    hold(s, pitch, 0, 0.5);
    double gyro = 0;
    const double from = s.pitch;
    for (double t = 0; t < 1; t += s.dt) gyro += pitch * s.dt, s.move(pitch, 0);
    const double r = (s.pitch - from) / gyro;
    hold(s, -pitch, 0, 1.5);
    return r;
}

// Learns for `seconds`, then: the camera turns at the gyro's speed within `tolerance` (shares) on both axes, and
// stands still with the gyro (no drift).
void check_learns(StickSim& s, double seconds, double tolerance, const char* name) {
    aim(s, seconds);
    CHECK(s.fb.learnt());
    s.noise = s.recoil = 0;  // learnt with them; measured without (they aren't the stick's)
    std::string ratios;
    for (double speed : {8.0, 20.0, 45.0}) {
        const double r = yaw_ratio(s, speed);
        ratios += std::format(" yaw {:.0f}: {:.2f}", speed, r);
        CHECK(std::abs(r - 1) < tolerance);
    }
    for (double speed : {8.0, 25.0}) {
        const double r = pitch_ratio(s, speed);
        ratios += std::format(" pitch {:.0f}: {:.2f}", speed, r);
        CHECK(std::abs(r - 1) < tolerance);
    }
    std::printf("stick fallback, %s:\n  learnt %s\n  camera/gyro at deg/s:%s\n", name, s.fb.model().describe().c_str(),
                ratios.c_str());
    // No drift: the gyro stops, the stick centres and the camera stops (what is left of the last turn goes out within a
    // moment; a game with motion of its own still moves by that).
    hold(s, 0, 0, 1);
    const double yaw = s.yaw, pitch = s.pitch;
    bool centred = true;
    for (double t = 0; t < 10; t += s.dt) s.move(0, 0), centred = centred && s.x == 0 && s.y == 0;
    CHECK(centred);
    if (!s.noise && !s.recoil) CHECK(std::abs(s.yaw - yaw) < 1e-3 && std::abs(s.pitch - pitch) < 1e-3);
}

void test_stick_model() {
    StickModel m;
    m.radial = false, m.deadzone = 0.15, m.curve = 2.25, m.yaw_speed = 84.5, m.pitch_speed = -90, m.lag = 3;
    StickModel back;
    CHECK(back.parse(m.serialize()));
    CHECK(!back.radial && back.deadzone == 0.15 && back.curve == 2.25 && back.yaw_speed == 84.5 && back.pitch_speed == -90 &&
          back.lag == 3);
    CHECK(!back.parse("round,0.1,1,100,100,2") && !back.parse("") && !back.parse("radial,0.1,1"));
    // The deflection for a speed turns the camera at that speed, axial and radial, inverted pitch included.
    for (bool radial : {false, true}) {
        m.radial = radial;
        for (double yaw : {-60.0, 5.0, 30.0})
            for (double pitch : {-20.0, 0.0, 45.0}) {
                float x, y;
                m.deflection(yaw, pitch, x, y);
                double ty, tp;
                m.speeds(x, y, ty, tp);
                CHECK(std::abs(ty - yaw) < 1e-3 && std::abs(tp - pitch) < 1e-3);
            }
    }
}

void test_stick_fallback_not_when_writes_last() {
    StickSim s;
    for (int i = 0; i < 200; ++i) s.frame(0.3, 1.0);
    CHECK(!s.fb.active());
    CHECK(std::abs(s.yaw - 200.0) < 1e-6);
    CHECK(s.x == 0 && s.y == 0);
}

void test_stick_fallback_not_at_pitch_limit() {
    StickSim s;
    for (int i = 0; i < 200; ++i) {
        s.frame(1.0, 0.2);
        s.pitch = std::min(s.pitch, 30.0);  // the game's pitch limit stops the pitch part of each write
    }
    CHECK(!s.fb.active());
    for (int i = 0; i < 100; ++i) {
        s.frame(1.0, 0);  // pitch only, against the limit: no verdict
        s.pitch = std::min(s.pitch, 30.0);
    }
    CHECK(!s.fb.active());
}

void test_stick_fallback_starts_the_right_way() {
    StickSim s;
    s.undoes = true;
    for (int i = 0; i < StickFallback::kUndoneFrames; ++i) s.frame(0, 0.5);
    CHECK(!s.fb.active());
    s.frame(0, 0.5);  // the last undone write is judged on the next frame
    CHECK(s.fb.active());
    // Before anything is learnt (the default model), the camera already turns the gyro's way.
    const double yaw = s.yaw, pitch = s.pitch;
    for (int i = 0; i < 60; ++i) s.frame(0.2, 0.5);
    CHECK(s.yaw - yaw > 10 && s.pitch - pitch > 3);
}

// The game steers the camera against a slow gyro turn by about as much (Sunset Overdrive: 0.1 degrees a frame each).
void test_stick_fallback_game_steering() {
    const auto starts = [](bool keeps_writes, bool told) {
        StickFallback fb;
        double yaw = 0;
        uint64_t t = 1;
        for (int i = 0; i < 60; ++i) {
            t += 6'000'000;
            fb.frame(true, 0, yaw, 1, false, t, told ? 0.11 : 0);
            fb.turn(0, -0.12, true);
            yaw += 0.11 + (keeps_writes ? -0.12 : 0);
        }
        return fb.active();
    };
    CHECK(starts(true, false));   // unknown steering passes for undone writes
    CHECK(!starts(true, true));
    CHECK(starts(false, true));   // writes really undone
}

void test_stick_fallback_ends_when_writes_last_again() {
    StickSim s;
    s.undoes = true;
    for (int i = 0; i < 20; ++i) s.frame(0, 0.5);
    CHECK(s.fb.active());
    s.undoes = false;
    for (int i = 0; i < StickFallback::kProbeFrames + 2; ++i) s.frame(0, 0.5);
    CHECK(!s.fb.active());
}

// The verdicts the engine gets, the undone writes kept for the log, and whether the camera follows the stick.
// MarkKey='s summary: steps of 100 ms, sums of the turns, the camera's turn from its angles, the frames' modes.
void test_moment_log() {
    MomentLog m;
    const uint64_t ms = 1'000'000;
    for (int i = 0; i < 40; ++i) {  // 400 ms at 100 FPS: written frames, then stick frames the camera didn't take
        MomentFrame f;
        f.ns = 10'000 * ms + uint64_t(i) * 10 * ms;
        f.gyro_yaw = 1;
        f.known = true;
        f.cam_yaw = i < 20 ? float(179.5 + i) : float(179.5 + 20);  // crosses 180: the turn is still +1 a frame
        if (i < 20) f.wrote_yaw = 1, f.mode = 'D';
        else f.stick_yaw = 1, f.mode = 'Y';
        m.add(f);
    }
    const auto lines = m.summary(10'000 * ms + 399 * ms, 0.4, 100);
    CHECK(lines.size() == 4);
    if (lines.size() == 4) {
        CHECK(lines[0].find("gyro +10.00") != std::string::npos && lines[0].find("frames D10") != std::string::npos);
        CHECK(lines[0].find("camera turned +9.00") != std::string::npos);  // 9 steps between 10 frames
        CHECK(lines[1].find("camera turned +10.00") != std::string::npos);
        CHECK(lines[3].find("stick +10.00") != std::string::npos && lines[3].find("camera turned +0.00") != std::string::npos);
        CHECK(lines[3].find("frames Y10") != std::string::npos);
    }
    CHECK(m.summary(10'000 * ms + 399 * ms, 0.1, 100).size() == 1);
    CHECK(MomentLog{}.summary(5 * ms).empty());
}

void test_stick_fallback_verdicts() {
    StickSim s;
    s.frame(0.1, 0.5);
    CHECK(s.fb.take_verdict() == WriteVerdict::None);
    s.frame(0.1, 0.5);
    CHECK(s.fb.take_verdict() == WriteVerdict::Kept);
    CHECK(s.fb.take_verdict() == WriteVerdict::None);
    s.undoes = true;
    s.frame(0.1, 0.5);  // judges the last write that lasted
    CHECK(s.fb.take_verdict() == WriteVerdict::Kept);
    const double yaw = s.yaw;
    for (int i = 1; i < StickFallback::kUndoneFrames; ++i) {
        s.frame(0.1, 0.5);
        CHECK(s.fb.take_verdict() == WriteVerdict::Undone);
    }
    s.frame(0.1, 0.5);
    CHECK(s.fb.active() && s.fb.take_verdict() == WriteVerdict::Started);
    for (const auto& w : s.fb.undone_writes()) {
        CHECK(w.yaw == yaw && w.found_yaw == yaw && w.gyro_yaw == 0.5 && w.gyro_pitch == 0.1);
        CHECK(std::abs(w.ms - 1000.0 / 60) < 0.1);
    }
    CHECK(!s.fb.followed());
    // Turns back and forth through the stick: a free camera follows it.
    for (int i = 0; i < 200; ++i) s.frame(0, i % 20 < 10 ? 0.8 : -0.8);
    CHECK(s.fb.active() && s.fb.followed().value_or(0) > 0.8);
    s.undoes = false;
    WriteVerdict last = WriteVerdict::None;
    for (int i = 0; i < StickFallback::kProbeFrames && s.fb.active(); ++i) {
        s.frame(0, 0.5);
        last = s.fb.take_verdict();
    }
    CHECK(!s.fb.active() && last == WriteVerdict::KeptAgain);
}

void test_stick_fallback_verdict_another_camera() {
    StickSim s;
    s.undoes = true;
    s.reads_stick = false;
    s.noise = 0.01;  // it moves a little by itself, not by the stick
    for (int i = 0; i <= StickFallback::kUndoneFrames; ++i) s.frame(0, 0.5);
    CHECK(s.fb.take_verdict() == WriteVerdict::Started);
    for (int i = 0; i < 400; ++i) s.frame(0, i % 20 < 10 ? 0.5 : -0.5);
    CHECK(s.fb.active());
    CHECK(s.fb.followed().value_or(1) < 0.3);
    s.camera = 2;
    s.frame(0, 0.5);
    CHECK(!s.fb.active() && s.fb.take_verdict() == WriteVerdict::Ended);
    // Forced on: no start or end of its own.
    StickSim f = forced_sim();
    for (int i = 0; i < 20; ++i) f.frame(0, 0.5);
    f.camera = 2;
    f.frame(0, 0.5);
    CHECK(f.fb.take_verdict() != WriteVerdict::Ended && f.fb.take_verdict() != WriteVerdict::Started);
}

// ---- copies of a game object compared (engines/rage/state_diff.hpp).
template <class T>
void put(rage::Bytes& bytes, size_t at, T value) {
    std::memcpy(bytes.data() + at, &value, sizeof value);
}

void test_state_diff() {
    using namespace gyro4all::rage;
    std::vector<Bytes> kept, undone, back;
    for (uint32_t i = 0; i < 9; ++i) {
        Bytes b(0x60);
        const bool u = i >= 3 && i < 6;
        put<uint32_t>(b, 0x00, 7);                                     // the same everywhere
        put<uint32_t>(b, 0x08, u ? 1 : 0);                             // a flag
        put<uint32_t>(b, 0x10, i * 77 + 1);                            // a counter
        b[0x18] = u ? 2 : 1, b[0x19] = uint8_t(i + 1);                 // a flag byte beside a noisy one
        put<float>(b, 0x20, i < 3 ? 1.5f : 2.5f);                      // changed, and stayed so
        put<uint64_t>(b, 0x28, u ? 0x1F0'1234'5670ull : 0ull);         // a pointer
        put<uint32_t>(b, 0x30, u && i == 4 ? 1 : 0);                   // not in every copy
        (i < 3 ? kept : u ? undone : back).push_back(b);
    }
    const auto changes = stable_changes(kept, undone);
    CHECK(changes.size() == 4);
    if (changes.size() != 4) return;
    CHECK(changes[0].kind == Change::Kind::Flag && changes[0].offset == 0x08 && changes[0].before == 0 && changes[0].after == 1);
    CHECK(changes[1].offset == 0x18 && changes[1].size == 1 && changes[1].before == 1 && changes[1].after == 2);
    CHECK(changes[2].kind == Change::Kind::Pointer && changes[2].offset == 0x28);
    CHECK(changes[3].kind == Change::Kind::Float && text(changes[3]) == "+0x20 1.5->2.5");
    CHECK(text(changes[1]) == "+0x18 (byte) 0x1->0x2");
    const auto returned = came_back(changes, back);
    CHECK(returned.size() == 3 && returned[2].offset == 0x28);
    CHECK(stable_changes({}, undone).empty() && came_back(changes, {}).empty());
    undone[1].resize(0x0c);  // a copy that couldn't be read whole: only what all of them have
    CHECK(stable_changes(kept, undone).empty());
}

void test_state_diff_view_fields() {
    using namespace gyro4all::rage;
    const auto object = [](double heading, double pitch) {
        Bytes b(0x80);
        put<float>(b, 0x10, float(-std::sin(heading) * std::cos(pitch)));
        put<float>(b, 0x14, float(std::cos(heading) * std::cos(pitch)));
        put<float>(b, 0x18, float(std::sin(pitch)));
        put<float>(b, 0x30, float(heading));
        put<float>(b, 0x34, float(pitch));
        put<float>(b, 0x50, float(-heading * 180 / kPi));
        put<float>(b, 0x60, 0.7f);
        return b;
    };
    const auto a = view_fields(object(0.7, 0.2), 0.7, 0.2), b = view_fields(object(2.0, -0.3), 2.0, -0.3);
    CHECK(a.size() == 4 && b.size() == 3);  // 0.7 at +0x60 only by chance
    const auto both = in_both(a, b);
    CHECK(both.size() == 3);
    if (both.size() != 3) return;
    CHECK(both[0] == (ViewField{0x10, "direction"}));
    CHECK(both[1] == (ViewField{0x30, "heading in radians, pitch at +0x34"}));
    CHECK(both[2] == (ViewField{0x50, "-heading in degrees"}));
    CHECK(view_fields(object(0.0, 0.2), 0.0, 0.2).size() == 1);  // zeros aren't a heading
}

void test_stick_fallback_ends_on_another_camera() {
    StickSim s;
    s.undoes = true;
    for (int i = 0; i < 20; ++i) s.frame(0, 0.5);
    CHECK(s.fb.active());
    s.camera = 2;
    s.frame(0, 0.5);
    CHECK(!s.fb.active());
}

void test_stick_fallback_gives_up_without_effect() {
    StickSim s;
    s.undoes = true;
    s.reads_stick = false;
    for (int i = 0; i < 20; ++i) s.frame(0, 2.0);
    CHECK(s.fb.active());
    for (int i = 0; i < StickFallback::kEffectFrames + 10; ++i) s.frame(0, 2.0);
    CHECK(!s.fb.active());
    for (int i = 0; i < 100; ++i) s.frame(0, 2.0);  // not again on that camera
    CHECK(!s.fb.active());
    s.camera = 2;  // another camera: detection again
    for (int i = 0; i < StickFallback::kUndoneFrames + 2; ++i) s.frame(0, 2.0);
    CHECK(s.fb.active());
}

void test_stick_fallback_leaves_player_stick_alone() {
    StickSim s;
    s.undoes = true;
    for (int i = 0; i < 40; ++i) s.frame(0, 0.5);
    for (int i = 0; i < 30; ++i) s.frame(0, 0);
    CHECK(s.fb.active());
    const double before = s.yaw;
    for (int i = 0; i < 30; ++i) s.frame(0, 0, true, 2.0);  // the player turns 60 deg with the stick, gyro still
    CHECK(s.fb.active());
    CHECK(s.x == 0);  // the fallback doesn't push back
    CHECK(std::abs(s.yaw - before - 60) < 1e-6);
}

void test_stick_fallback_forced() {
    StickSim s = forced_sim();
    s.frame(0, 0);
    CHECK(s.fb.active());
    for (int i = 0; i < 300; ++i) s.frame(0, 0.5);
    CHECK(s.fb.active());  // no probe write ends it, though the game keeps the writes
    s.fb.force(false);
    CHECK(!s.fb.active());
}

// No camera hook (EngineFrame::no_camera): the gyro always goes to the stick, never to the camera, from the first
// gameplay frame; off out of gameplay; a camera hook ends it.
void test_stick_fallback_blind() {
    std::puts("stick fallback: blind without a camera hook");
    StickFallback fb;
    uint64_t t = 1;
    float x = 0, y = 0;
    fb.frame_blind(true, t);
    CHECK(fb.active() && fb.blind() && !fb.direct());
    bool turned_right = false, turned_up = false;
    for (int i = 0; i < 60; ++i) {
        t += 16'666'667;
        fb.frame_blind(true, t);
        CHECK(!fb.direct());
        fb.turn(0.5, 1.0, false);
        CHECK(fb.stick(x, y));
        turned_right = turned_right || x > 0;
        turned_up = turned_up || y > 0;
    }
    CHECK(turned_right && turned_up);
    // A still gyro: a centred stick (nothing owed builds up forever).
    for (int i = 0; i < 30; ++i) {
        t += 16'666'667;
        fb.frame_blind(true, t);
        CHECK(fb.stick(x, y));
    }
    CHECK(x == 0 && y == 0);
    fb.frame_blind(false, t);  // menus, pause, no focus
    CHECK(!fb.active() && fb.direct() && !fb.stick(x, y));
    fb.frame_blind(true, t);
    CHECK(fb.active());
    fb.frame(true, 0, 0, 1, false, t);  // the engine has a camera hook now: detection as usual
    CHECK(!fb.active() && !fb.blind());
}

void test_stick_fallback_learns_linear_axial() {
    StickSim s = forced_sim();
    check_learns(s, 30, 0.12, "linear axial, dead zone 0.12, 81 deg/s");
    CHECK(!s.fb.model().radial && std::abs(s.fb.model().deadzone - 0.12) < 0.04);
}

void test_stick_fallback_learns_curved_radial_late() {
    // Like id Tech's: radial dead zone, power curve, slower pitch, two frames late and smoothed.
    StickSim s = forced_sim();
    s.radial = true, s.deadzone = 0.2, s.gamma = 2.2, s.speed = 85, s.speed_pitch = 70, s.lag = 2, s.smooth = 0.08;
    check_learns(s, 40, 0.2, "radial, dead zone 0.2, curve 2.2, 85/70 deg/s, 2 frames late, smoothed");
    CHECK(s.fb.model().radial);
}

void test_stick_fallback_learns_fast_axial() {
    // Like UE's default: axial dead zone 0.25, linear, fast.
    StickSim s = forced_sim();
    s.deadzone = 0.25, s.speed = 220, s.speed_pitch = 150, s.lag = 1;
    check_learns(s, 30, 0.12, "axial, dead zone 0.25, 220/150 deg/s, 1 frame late");
}

void test_stick_fallback_learns_with_noise_and_recoil() {
    // Motion that isn't the stick's (noise, a recoil kick every second) doesn't throw the model off.
    StickSim s = forced_sim();
    s.noise = 0.05, s.recoil = 1.5;
    check_learns(s, 40, 0.12, "linear axial with camera noise and recoil");
}

void test_stick_fallback_edge_acceleration() {
    // id Tech-like: radial, curved, and the speed triples after a second at the edge (90%): the model is learnt from
    // the rest, and no runaway or drift comes from the edge.
    StickSim s = forced_sim();
    s.radial = true, s.deadzone = 0.2, s.gamma = 2, s.speed = 90, s.speed_pitch = 90, s.edge = 0.9, s.edge_gain = 2;
    check_learns(s, 40, 0.15, "radial, curve 2, edge acceleration");
}

void test_stick_fallback_high_frame_rate() {
    // 144 frames/s with uneven frame times, the stick read 2 frames late.
    StickSim s = forced_sim();
    s.fps = 144, s.jitter = 0.3, s.dt = 1.0 / 144, s.lag = 2;
    check_learns(s, 30, 0.1, "linear axial at 144 frames/s, uneven, 2 frames late");
}

void test_stick_fallback_learns_inverted_pitch() {
    StickSim s = forced_sim();
    s.inverted = true;
    check_learns(s, 30, 0.12, "linear axial, inverted pitch");
    CHECK(s.fb.model().pitch_speed < 0 && s.fb.model().yaw_speed > 0);
}

// Data no game's stick gives (10 deg/s at full stick: in TNO, a game that didn't take the deflection) never becomes the
// model, and isn't saved.
void test_stick_fallback_rejects_implausible() {
    StickSim s = forced_sim();
    s.speed = s.speed_pitch = 10;
    aim(s, 30);
    std::string text;
    CHECK(!s.fb.learnt() && !s.fb.take_save(text));
    StickModel m;
    CHECK(!m.parse("radial,0.350,1.00,7.0,-5.0,0"));
}

void test_stick_fallback_learns_lag() {
    StickSim s = forced_sim();
    s.lag = 4;
    aim(s, 30);
    CHECK(s.fb.learnt() && std::abs(s.fb.model().lag - 4) <= 1);
}

void test_stick_fallback_pitch_limit() {
    // The pitch stops at +-6 degrees: pushing into the limit isn't a slow stick.
    StickSim s = forced_sim();
    s.pitch_limit = 6;
    aim(s, 40);
    CHECK(s.fb.learnt());
    std::printf("stick fallback, pitch limit: %s\n", s.fb.model().describe().c_str());
    CHECK(std::abs(s.fb.model().pitch_speed / 81 - 1) < 0.25);
    CHECK(std::abs(yaw_ratio(s, 30) - 1) < 0.12);
}

// A turn slower than the smallest deflection past the dead zone still turns the camera (pulses), and about right.
void test_stick_fallback_slow_aim() {
    StickSim s = forced_sim();
    aim(s, 30);
    const double yaw = s.yaw;
    for (int i = 0; i < 600; ++i) s.frame(0, 0.01);  // 0.6 deg/s for 10 s
    CHECK(std::abs(s.yaw - yaw - 6) < 1);
}

// The model saved for this game is used from the start: right speed at once, before anything is learnt.
void test_stick_fallback_restored_model() {
    StickSim s = forced_sim();
    s.deadzone = 0.25, s.speed = 220, s.speed_pitch = 150;
    CHECK(s.fb.restore("axial,0.250,1.00,220.0,150.0,0"));
    s.frame(0, 0);
    CHECK(!s.fb.learnt());
    CHECK(std::abs(yaw_ratio(s, 30) - 1) < 0.05);
    // Once learnt, it is offered for saving once, then again only when it changes.
    aim(s, 30);
    std::string text;
    if (s.fb.learnt() && s.fb.take_save(text)) {
        StickModel m;
        CHECK(m.parse(text));
    }
    CHECK(!s.fb.take_save(text));
}

// With a saved model, one learnt from motion it explains badly doesn't replace it.
void test_stick_fallback_keeps_saved_over_poor_fit() {
    StickSim s = forced_sim();
    s.deadzone = 0.25, s.speed = 220, s.speed_pitch = 150;
    CHECK(s.fb.restore("axial,0.250,1.00,220.0,150.0,0"));
    s.noise = 1.5;  // the camera moves by itself far more than the stick turns it
    s.frame(0, 0);
    aim(s, 30);
    CHECK(s.fb.learner_fit() > 0.4 && s.fb.learner_fit() < 0.65);  // a model the learner would use without a saved one
    CHECK(!s.fb.learnt());
}

// With a saved model, a learnt one from a few seconds of motion doesn't replace it, however well it fits them.
void test_stick_fallback_keeps_saved_over_little_data() {
    StickSim s = forced_sim();
    s.radial = true, s.deadzone = 0.25, s.gamma = 1.5, s.speed = 290, s.speed_pitch = 110;
    CHECK(s.fb.restore("radial,0.330,1.00,246.0,124.0,0"));
    s.frame(0, 0);
    aim(s, 1.5);
    CHECK(!s.fb.learnt());
    aim(s, 60);
    CHECK(s.fb.learnt());
}

// A camera the game's stick turns otherwise (EngineFrame::stick_unlike) teaches the fallback nothing.
void test_stick_fallback_no_learning_when_unlike() {
    StickSim s = forced_sim();
    s.learn = false;
    s.deadzone = 0.1, s.gamma = 1.75, s.speed = 40, s.speed_pitch = 40;
    s.frame(0, 0);
    aim(s, 60);
    CHECK(!s.fb.learnt());
    std::string text;
    CHECK(!s.fb.take_save(text));
}

// Without a saved model, the default turns the camera the right way in a game unlike it (slow, steep, late).
void test_stick_fallback_default_model_any_game() {
    StickSim s = forced_sim();
    s.radial = true, s.deadzone = 0.3, s.gamma = 2.5, s.speed = 60, s.speed_pitch = 60, s.lag = 3;
    s.frame(0, 0);
    const double yaw = s.yaw;
    for (int i = 0; i < 60; ++i) s.frame(0, 1.0);
    CHECK(s.yaw - yaw > 5);
}

// Stick camera: frames of 1/60 s; returns the yaw and pitch turned over them.
struct StickRun {
    StickCamera cam;
    uint64_t t = 1'000'000'000;
    double pitch = 0, yaw = 0;
    explicit StickRun(StickCamera::Settings s = {}) { cam.configure(s); }
    void frames(int n, float x, float y, uint64_t step_ns = 16'666'667) {
        for (int i = 0; i < n; ++i) {
            double p = 0, w = 0;
            cam.turn(x, y, t, p, w);
            pitch += p, yaw += w;
            t += step_ns;
        }
    }
};

StickCamera::Settings linear_no_edge() {
    StickCamera::Settings s;
    s.curve = 1;
    s.edge = 1;
    s.edge_speed = s.speed;
    return s;
}

void test_stick_camera_deadzone() {
    StickRun r;
    r.frames(120, 0.09f, 0.0f);
    CHECK(r.yaw == 0 && r.pitch == 0);
}

void test_stick_camera_full_speed() {
    StickRun r(linear_no_edge());
    r.frames(1, 1, 0);  // the first frame has no frame time
    CHECK(r.yaw == 0);
    r.frames(60, 1, 0);
    CHECK(std::abs(r.yaw - 360) < 1e-3);
    CHECK(r.pitch == 0);
    StickRun up(linear_no_edge());
    up.frames(61, 0, 1);
    CHECK(std::abs(up.pitch - 200) < 1e-3);
}

void test_stick_camera_diagonal() {
    StickRun axis(linear_no_edge()), diagonal(linear_no_edge());
    axis.frames(61, 1, 0);
    diagonal.frames(61, 1, 1);  // a square gate: past 1 on the diagonal
    CHECK(diagonal.yaw < axis.yaw);
    CHECK(std::abs(diagonal.yaw - 360 / std::sqrt(2.0)) < 1e-3);
}

void test_stick_camera_curve() {
    StickRun r;  // curve 2, deadzone 10 %: half way past the deadzone gives a quarter of the speed
    r.frames(61, 0.55f, 0);
    CHECK(std::abs(r.yaw - 90) < 0.5);
}

void test_stick_camera_edge_ramp() {
    StickCamera::Settings s = linear_no_edge();
    s.edge = 0.9;
    s.edge_speed = 720;
    s.edge_ramp_ms = 400;
    StickRun r(s);
    r.frames(1, 1, 0);
    r.frames(30, 1, 0);  // 0.5 s: past the ramp
    const double before = r.yaw;
    r.frames(60, 1, 0);  // one second at the edge speed
    CHECK(std::abs(r.yaw - before - 720) < 1e-3);
    CHECK(before > 180 && before < 360);  // ramping up during the first half second
    // Leaving the edge starts the ramp over.
    r.frames(1, 0.5f, 0);
    const double back = r.yaw;
    r.frames(1, 1, 0);
    CHECK(r.yaw - back < 7);  // about 360 / 60, not 720 / 60
}

void test_stick_camera_dt_cap() {
    StickRun r(linear_no_edge());
    r.frames(1, 1, 0);
    r.frames(1, 1, 0, 2'000'000'000);  // one frame, then a 2 s stall: the next frame turns at most kMaxDt
    r.frames(1, 1, 0);
    CHECK(std::abs(r.yaw - 360 * (1.0 / 60 + StickCamera::kMaxDt)) < 1e-3);
    r.cam.reset();
    const double before = r.yaw;
    r.frames(1, 1, 0);
    CHECK(r.yaw == before);  // after a reset, no frame time again
}

void test_stick_camera_invert_y() {
    StickCamera::Settings s = linear_no_edge();
    s.invert_y = true;
    StickRun r(s);
    r.frames(61, 0, 1);
    CHECK(std::abs(r.pitch + 200) < 1e-3);
}

// Sensor-time pacing: a controller turning at `rate` deg/s (yaw) whose reports come at uneven intervals (as the
// DualSense's over USB, MODLOG 2026-10-29) and are read at each frame, all stamped with the read time as SDL does;
// GyroLib's turn for a frame = rate times the sensor time of the reports read in it.
struct PacerRun {
    SensorPacer pacer;
    uint64_t sensor = 1'000'000'000, next_report = 0;  // host time of the next report's measurement
    uint64_t now = 5'000'000'000, last_read_sensor = 0;
    size_t step = 0;
    double rate = 0, input = 0, output = 0;
    std::vector<double> turns;  // yaw per frame
    explicit PacerRun(SensorPacer::Settings s = {}) {
        pacer.configure(s);
        next_report = now;
    }
    // One frame of frame_ns: reports measured up to now - latency are read.
    void frame(uint64_t frame_ns, bool burst_output = false) {
        static constexpr uint64_t kIntervals[] = {1'300'000, 1'900'000, 2'500'000, 3'100'000, 1'300'000, 2'500'000, 1'900'000, 3'800'000};
        static constexpr uint64_t kLatency[] = {300'000, 800'000, 1'500'000, 400'000, 2'200'000};
        now += frame_ns;
        double gl = 0;
        while (next_report + kLatency[step % 5] <= now) {
            const uint64_t interval = kIntervals[step % 8];
            sensor += interval;
            next_report += interval;
            pacer.sample(sensor, now - 13'000);
            if (last_read_sensor) gl += rate * double(sensor - last_read_sensor) * 1e-9;
            last_read_sensor = sensor;
            ++step;
        }
        if (burst_output) gl += 1.0;
        input += gl;
        double pitch = 0, yaw = gl;
        pacer.frame(now, pitch, yaw);
        output += yaw;
        turns.push_back(yaw);
    }
    void frames(int n, uint64_t frame_ns) {
        for (int i = 0; i < n; ++i) frame(frame_ns);
    }
    // Largest relative deviation of the last n turns from rate * frame time.
    double worst(int n, uint64_t frame_ns) const {
        double w = 0;
        const double expect = rate * double(frame_ns) * 1e-9;
        for (size_t i = turns.size() - n; i < turns.size(); ++i) w = std::max(w, std::abs(turns[i] / expect - 1));
        return w;
    }
};

void test_pacer_steady_turn_even() {
    PacerRun off(SensorPacer::Settings{false, -1});
    off.rate = 100;
    off.frames(300, 10'000'000);
    PacerRun r;
    r.rate = 100;
    r.frames(300, 10'000'000);
    // Without pacing the turn per frame follows the reports read (here up to ~30% off); paced, within a few percent.
    std::printf("sensor pacing, 100 deg/s at 100 FPS: worst frame off by %.0f%% unpaced, %.1f%% paced (delay %.2f ms)\n",
                100 * off.worst(200, 10'000'000), 100 * r.worst(200, 10'000'000), r.pacer.delay_ms());
    CHECK(off.worst(200, 10'000'000) > 0.15);
    CHECK(r.worst(200, 10'000'000) < 0.05);
    CHECK(r.pacer.delay_ms() > 0 && r.pacer.delay_ms() < 4);
}

void test_pacer_variable_frames() {
    // VRR between 165 and 100 FPS: each frame turns by its own length.
    PacerRun r;
    r.rate = 200;
    r.frames(200, 8'000'000);
    double w = 0;
    for (int i = 0; i < 300; ++i) {
        const uint64_t frame_ns = (i % 3 == 0) ? 6'000'000 : (i % 3 == 1) ? 10'000'000 : 7'500'000;
        r.frame(frame_ns);
        if (i > 10) w = std::max(w, std::abs(r.turns.back() / (r.rate * double(frame_ns) * 1e-9) - 1));
    }
    std::printf("sensor pacing, 200 deg/s at 100-165 FPS: worst frame off by %.1f%%\n", 100 * w);
    CHECK(w < 0.12);
}

void test_pacer_stop_keeps_total_no_step_back() {
    PacerRun r;
    r.rate = 150;
    r.frames(200, 10'000'000);
    r.rate = 0;
    r.frames(50, 10'000'000);
    bool back = false;
    for (double t : r.turns) back |= t < 0;
    CHECK(!back);
    // Whatever an extrapolation overshot stays owed (paid back on the next motion): at most a few ms of motion.
    CHECK(std::abs(r.output - r.input) < 150 * 0.005);
    // Turning again the same way, the overshoot is paid back without a stop.
    r.rate = 150;
    r.frames(100, 10'000'000);
    CHECK(std::abs(r.output - r.input) < 150 * 0.003);
    bool stalled = false;
    for (size_t i = r.turns.size() - 90; i < r.turns.size(); ++i) stalled |= r.turns[i] <= 0;
    CHECK(!stalled);
}

void test_pacer_reverse() {
    PacerRun r;
    r.rate = 150;
    r.frames(100, 10'000'000);
    r.rate = -150;
    r.frames(100, 10'000'000);
    CHECK(r.worst(80, 10'000'000) < 0.05);
    CHECK(std::abs(r.output - r.input) < 150 * 0.003);
}

void test_pacer_burst_passthrough_and_off() {
    // GyroLib's turn without new reports (its burst delivery): what is owed goes out with it, and GyroLib's turn goes
    // through unpaced for a second.
    PacerRun r;
    r.rate = 100;
    r.frames(50, 10'000'000);
    double pitch = 0.5, yaw = 1.0;
    r.now += 100'000;
    r.pacer.frame(r.now, pitch, yaw);
    r.input += 1.0;
    r.output += yaw;
    // Owed (either way: the delay behind, an extrapolation ahead): at most a couple of ms of motion.
    CHECK(pitch == 0.5 && std::abs(yaw - 1.0) < 100 * 0.002);
    CHECK(std::abs(r.output - r.input) < 1e-9);
    const double before = r.input;
    r.frame(10'000'000);
    CHECK(std::abs(r.turns.back() - (r.input - before)) < 1e-12);
    uint32_t paced = 0, extrapolated = 0, bursts = 0, stalls = 0;
    r.pacer.take_counts(paced, extrapolated, bursts, stalls);
    CHECK(paced == 50 && bursts == 2);
    // A second after the last of them, pacing again.
    r.frames(110, 10'000'000);
    r.pacer.take_counts(paced, extrapolated, bursts, stalls);
    CHECK(paced > 0 && bursts > 90);
    // Off: untouched.
    SensorPacer off;
    off.configure({false, -1});
    off.sample(1'000'000, 2'000'000);
    pitch = 0.25, yaw = -2;
    off.frame(3'000'000, pitch, yaw);
    CHECK(pitch == 0.25 && yaw == -2);
}

void test_pacer_stall_at_once() {
    // A 140 ms stall in the middle of a turn: its turn (and what was owed) goes out in that frame, not spread over the
    // next ones (MODLOG 2026-10-29: a stall's 13.5 deg took another 100+ ms to catch up).
    PacerRun r;
    r.rate = 100;
    r.frames(100, 6'300'000);
    r.frame(140'000'000);
    CHECK(std::abs(r.output - r.input) < 1e-9);
    uint32_t paced = 0, extrapolated = 0, bursts = 0, stalls = 0;
    r.pacer.take_counts(paced, extrapolated, bursts, stalls);
    CHECK(stalls == 1 && bursts == 0);
    r.frames(100, 6'300'000);
    CHECK(r.worst(90, 6'300'000) < 0.06);
}

void test_pacer_spread_turn_no_jump() {
    // GyroLib spreading bursts gives each update a whole frame's turn, however few reports came with it. The last report
    // before a gap, 1.3 ms after the one before, made that a turn of 45 degrees (MODLOG, The Last of Us Part I).
    PacerRun r;
    r.rate = 200;
    r.frames(100, 16'700'000);
    const double each = 200 * 0.0167;
    r.now += 16'700'000;
    r.sensor += 1'300'000;
    r.last_read_sensor = r.sensor;
    r.pacer.sample(r.sensor, r.now - 13'000);
    double pitch = 0, yaw = each;
    r.pacer.frame(r.now, pitch, yaw);
    CHECK(pitch == 0 && yaw > 0 && yaw < each * 1.6);
}

void test_pacer_fixed_delay() {
    SensorPacer::Settings s;
    s.delay_ns = 4'000'000;
    PacerRun r(s);
    r.rate = 100;
    r.frames(300, 10'000'000);
    CHECK(std::abs(r.pacer.delay_ms() - 4) < 1e-9);
    CHECK(r.worst(200, 10'000'000) < 0.05);
}

// Zoom compensation (zoom.hpp), with Mass Effect 3 LE's fields of view (MODLOG 2026-10-30): 100 degrees horizontal
// unzoomed at 16:9, 10 through the Black Widow's scope, 39.43 aiming the Shuriken, 120 sprinting.

// The unzoomed FOV of games that set the camera's FOV themselves, learnt from play (Witchfire's numbers: 90 unzoomed, 99
// and 103.5 sprinting, 60 aiming).
void test_unreal_unzoomed_fov() {
    std::puts("unreal: the unzoomed FOV is the one play stays at the longest");
    uint64_t now = 1000;
    const auto hold = [&now](fov::UnzoomedFov& u, double fov, uint64_t ms) {
        for (const uint64_t end = now + ms; now < end; now += 10) u.observe(fov, now);
    };
    const auto blend = [&now](fov::UnzoomedFov& u, double from, double to) {
        for (int i = 0; i <= 20; ++i, now += 10) u.observe(from + (to - from) * i / 20, now);
    };
    fov::UnzoomedFov u;
    hold(u, 90, 1000);
    CHECK(u.value() == 0);  // not yet
    hold(u, 90, 500);
    CHECK(u.value() == 90);
    // Fights: more time aiming and sprinting than at rest, none of them three times as long.
    for (int i = 0; i < 40; ++i) {
        blend(u, 90, 60), hold(u, 60, 2500), blend(u, 60, 90), hold(u, 90, 2000);
        blend(u, 90, 99), hold(u, 99, 2500), blend(u, 99, 90), hold(u, 90, 500);
        CHECK(std::abs(u.value() - 90) < 1e-9);
    }
    hold(u, 60, 45000);  // a long look through the scope
    CHECK(u.value() == 90);
    hold(u, 90, 60000);
    // Menus and loading don't count, whatever the FOV before and after them.
    now += 600000;
    hold(u, 60, 5000);
    CHECK(u.value() == 90);
    // A menu without a change: aiming right after it, and going back to 90, leaves 90.
    u.menu();
    hold(u, 60, 8000), hold(u, 90, 1000), hold(u, 60, 20000);
    CHECK(u.value() == 90);
    // Aiming for longer than that right after a menu misleads it, until 90 is back.
    hold(u, 90, 5000);
    u.menu();
    hold(u, 60, 14000);
    CHECK(u.value() == 60);
    hold(u, 90, 500);
    CHECK(u.value() == 90);
    hold(u, 60, 20000);  // and what was learnt before the menu counts again
    CHECK(u.value() == 90);
    // The FOV option changed in a menu, with some aiming and sprinting after it: learnt in seconds.
    hold(u, 90, 60000);
    u.menu();
    hold(u, 105, 5000), hold(u, 70, 3000), hold(u, 105, 4000), hold(u, 115.5, 3000);
    CHECK(u.value() == 90);
    hold(u, 105, 5000);
    CHECK(u.value() == 105);
    hold(u, 70, 20000);
    CHECK(u.value() == 105);
    // Changed back: the same.
    hold(u, 105, 60000);
    u.menu();
    hold(u, 90, 13000);
    CHECK(u.value() == 90);
    // A changed FOV no menu was seen for: learnt within a few minutes of play.
    hold(u, 90, 120000);
    hold(u, 105, 300000);
    CHECK(u.value() == 105);
    // Started while aiming: the unzoomed one takes over soon.
    fov::UnzoomedFov aiming;
    hold(aiming, 60, 3000);
    CHECK(aiming.value() == 60);
    hold(aiming, 90, 12000);
    CHECK(aiming.value() == 90);
    // Never settled or not a FOV: nothing.
    fov::UnzoomedFov none;
    none.menu();
    for (int i = 0; i < 1000; ++i, now += 10) none.observe(60 + i % 40, now);
    hold(none, 0, 5000);
    CHECK(none.value() == 0);
}

// The scale is GyroLib's tan ratio, wider fields of view included, and the same for horizontal and vertical FOVs.
void test_zoom_scale() {
    std::puts("zoom: the scale is the tan ratio, the same in horizontal and vertical degrees");
    CHECK(std::abs(zoom_scale(10, 100) - 0.0734) < 1e-3);
    CHECK(std::abs(zoom_scale(39.43, 100) - 0.300) < 1e-3);
    CHECK(std::abs(zoom_scale(120, 100) - 1.453) < 1e-3);
    CHECK(zoom_scale(100, 100) == 1);
    CHECK(zoom_scale(10, 0) == 1);
    CHECK(zoom_scale(0, 100) == 1);
    for (const double aspect : {4.0 / 3, 16.0 / 9, 21.0 / 9})
        for (const double f : {5.0, 10.0, 39.43, 90.0, 120.0})
            CHECK(std::abs(zoom_scale(fov::vertical_from_horizontal(f, aspect), fov::vertical_from_horizontal(100, aspect)) -
                           zoom_scale(f, 100)) < 1e-9);
}

// ZoomStrength: the scale raised to strength / 100, and the FOV reported for it gives GyroLib exactly that scale.
void test_zoom_hold() {
    std::puts("zoom: a frame without a FOV reading keeps the last FOVs, not for long");
    constexpr uint64_t kFrame = 12'600'000, kStart = 5'000'000'000;
    ZoomHold hold;
    CHECK(!hold.step({}, kStart));  // nothing read yet
    const auto read = hold.step(ZoomHold::Fovs{4.0, 48.5}, kStart + kFrame);
    CHECK(read && read->current == 4.0 && !read->held);
    for (uint64_t i = 2; i <= 3; ++i) {  // two frames in a row, as recorded
        const auto kept = hold.step({}, kStart + i * kFrame);
        CHECK(kept && kept->current == 4.0 && kept->reference == 48.5 && kept->held);
    }
    const auto next = hold.step(ZoomHold::Fovs{8.0, 48.5}, kStart + 4 * kFrame);
    CHECK(next && next->current == 8.0 && !next->held);
    CHECK(hold.step({}, kStart + 4 * kFrame + ZoomHold::kHoldNs));
    CHECK(!hold.step({}, kStart + 4 * kFrame + ZoomHold::kHoldNs + 1));
    CHECK(!hold.step({}, kStart + 4 * kFrame + 2 * ZoomHold::kHoldNs));  // a held one doesn't extend itself
}

void test_zoom_strength() {
    std::puts("zoom: ZoomStrength raises the scale; the reported FOV gives GyroLib that scale");
    const double full = zoom_scale(10, 100);
    CHECK(std::abs(zoom_scale(10, 100, 0.75) - std::pow(full, 0.75)) < 1e-12);
    CHECK(zoom_scale(10, 100, 0) == 1);
    CHECK(zoom_scale(120, 100, 0) == 1);
    // How much faster a zoom feels than at 100: its magnification^(1 - strength); 75%: the scope 1.92x, a 4x zoom 1.41x.
    CHECK(std::abs(zoom_scale(10, 100, 0.75) / full - 1.92) < 0.01);
    CHECK(std::abs(std::pow(0.25, 0.75) / 0.25 - 1.414) < 0.001);
    for (const double strength : {0.0, 0.5, 0.75, 1.0, 1.5})
        for (const double f : {5.0, 10.0, 39.43, 100.0, 120.0, 150.0}) {
            const double reported = strengthened_fov(f, 100, strength);
            CHECK(std::abs(std::tan(reported * kHalfDegree) / std::tan(100 * kHalfDegree) - zoom_scale(f, 100, strength)) <
                  1e-9);
            CHECK(fov::is_valid(reported));
        }
    CHECK(std::abs(strengthened_fov(10, 100, 1) - 10) < 1e-9);
    CHECK(std::abs(fov_for_scale(60, 1) - 60) < 1e-9);
    CHECK(fov_for_scale(60, 0) == 0.1);  // clamped inside what GyroLib takes
}

// Manual zoom levels: hold and toggle, cycling with wrap, aiming ends on release and on lost gameplay.
void test_zoom_levels_basic() {
    std::puts("zoom: manual levels, hold and toggle, cycle and wrap, reset on release and on lost gameplay");
    ZoomLevels z;
    z.configure({3, false, false});
    CHECK(z.update(true, false, false, false) == 0);
    CHECK(z.update(true, true, false, false) == 1);   // aim held
    CHECK(z.update(true, true, true, false) == 2);    // cycle press
    CHECK(z.update(true, true, true, false) == 2);    // still held: no new press
    CHECK(z.update(true, true, false, false) == 2);
    CHECK(z.update(true, true, true, false) == 3);
    CHECK(z.update(true, true, false, false) == 3);
    CHECK(z.update(true, true, true, false) == 1);    // after the last, back to the first
    CHECK(z.update(true, false, false, false) == 0);  // released
    CHECK(z.update(true, true, false, false) == 1);   // a new aim starts at the first level
    CHECK(z.update(false, true, false, false) == 0);  // gameplay interrupted
    CHECK(z.update(true, false, true, false) == 0);   // cycle without aiming does nothing
    CHECK(z.update(true, false, false, false) == 0);

    z.configure({2, true, false});  // toggle
    CHECK(z.update(true, true, false, false) == 1);
    CHECK(z.update(true, false, false, false) == 1);  // stays on after the release
    CHECK(z.update(true, false, true, false) == 2);
    CHECK(z.update(true, false, false, false) == 2);
    CHECK(z.update(true, true, false, false) == 0);   // the second press turns it off
    CHECK(z.update(true, false, false, false) == 0);
    CHECK(z.update(true, true, false, false) == 1);
    CHECK(z.update(false, false, false, false) == 0);  // a toggle is dropped when gameplay is interrupted
    CHECK(z.update(true, false, false, false) == 0);

    z.configure({1, false, false});  // one level: the cycle button changes nothing
    CHECK(z.update(true, true, false, false) == 1);
    CHECK(z.update(true, true, true, false) == 1);
    z.configure({0, false, false});  // no levels: off
    CHECK(z.update(true, true, false, false) == 0);
}

// ZoomRememberLevel and ZoomResetButtons.
void test_zoom_levels_remember() {
    std::puts("zoom: the remembered level, and the reset button while aiming and while not");
    ZoomLevels z;
    z.configure({3, false, true});
    CHECK(z.update(true, true, false, false) == 1);
    CHECK(z.update(true, true, true, false) == 2);
    CHECK(z.update(true, false, false, false) == 0);
    CHECK(z.update(true, true, false, false) == 2);   // the next aim starts where the last one ended
    CHECK(z.update(true, true, false, true) == 1);    // reset while aiming: back to the first level now
    CHECK(z.update(true, true, true, false) == 2);
    CHECK(z.update(true, false, false, false) == 0);
    CHECK(z.update(true, false, false, true) == 0);   // reset while not aiming (a weapon switch)
    CHECK(z.update(true, false, false, false) == 0);
    CHECK(z.update(true, true, false, false) == 1);   // ... the next aim starts at the first level
    CHECK(z.update(true, false, false, false) == 0);
    CHECK(z.update(false, false, false, true) == 0);  // a reset button outside gameplay (menus) doesn't count
    z.update(true, true, false, false);
    z.update(true, true, true, false);
    CHECK(z.level() == 2);
    z.update(true, false, false, false);
    CHECK(z.update(false, false, false, true) == 0);
    CHECK(z.update(true, true, false, false) == 2);

    z.configure({3, false, false});  // without remember, a reset only matters while aiming
    z.update(true, true, false, false);
    CHECK(z.update(true, true, true, false) == 2);
    CHECK(z.update(true, true, false, true) == 1);
}

// The manual zoom's ramp: linear in log-scale, every change takes the ramp's time, back to 1 the same way.
// SurfaceUp= (ue_surface_turn.hpp): on the floor the turn is the world's; on a wall the yaw goes around the wall's up and
// reads back as that yaw relative to the surface (the stick fallback's check), not as the world pitch it moves.
bool surface_near(double a, double b, double eps = 1e-6) { return std::abs(std::remainder(a - b, 360.0)) < eps; }

bool up_row_is(double p, double y, double r, const double u[3], double eps = 1e-6) {
    double a[3][3];
    surface::axes_of(p, y, r, a);
    return std::abs(a[2][0] - u[0]) < eps && std::abs(a[2][1] - u[1]) < eps && std::abs(a[2][2] - u[2]) < eps;
}

void test_surface_turn_floor() {
    const double up[3] = {0, 0, 1};
    double p = 10, y = 30, r = 0;
    CHECK(surface::turn(p, y, r, 2, 5, up));
    CHECK(surface_near(p, 12) && surface_near(y, 35) && surface_near(r, 0));
    surface::Angles angles;
    double sp = 0, sy = 0;
    CHECK(angles.read(p, y, r, up, sp, sy) && surface_near(sp, 12) && surface_near(sy, 35));
    const double short_up[3] = {0, 0, 0.1};
    CHECK(!surface::turn(p, y, r, 0, 1, short_up));
}

void test_surface_turn_wall() {
    // On a wall whose up is world +X, looking along world +Y: rotator (0, 90, -90).
    const double up[3] = {1, 0, 0};
    double p = 0, y = 90, r = -90;
    CHECK(up_row_is(p, y, r, up));
    surface::Angles angles;
    double sp = 0, sy = 0;
    CHECK(angles.read(p, y, r, up, sp, sy) && surface_near(sp, 0) && surface_near(sy, 90));
    // A yaw of 10 around the wall's up moves the world pitch, not the world yaw...
    CHECK(surface::turn(p, y, r, 0, 10, up));
    CHECK(surface_near(p, 10) && surface_near(y, 90) && up_row_is(p, y, r, up));
    // ...and reads back as that yaw relative to the surface, the pitch above it unchanged.
    CHECK(angles.read(p, y, r, up, sp, sy) && surface_near(sp, 0) && surface_near(sy, 100));
    CHECK(surface::turn(p, y, r, 5, 0, up));
    CHECK(angles.read(p, y, r, up, sp, sy) && surface_near(sp, 5) && surface_near(sy, 100));
    angles.reset();
    CHECK(angles.read(p, y, r, up, sp, sy) && surface_near(sy, y));
}

void test_surface_turn_pitch_limit() {
    const double up[3] = {0, 0, 1};
    // Held by the game beyond the turn's limit: a yaw-only turn leaves it there, a turn further out is stopped, one back
    // is taken.
    double p = 88, y = 0, r = 0;
    CHECK(surface::turn(p, y, r, 0, 10, up) && surface_near(p, 88) && surface_near(y, 10));
    CHECK(surface::turn(p, y, r, 3, 0, up) && surface_near(p, 88));
    CHECK(surface::turn(p, y, r, -3, 0, up) && surface_near(p, 85));
    CHECK(surface::turn(p, y, r, 10, 0, up) && surface_near(p, 85));
    CHECK(surface::turn(p, y, r, -200, 0, up) && surface_near(p, -85));
}

void test_surface_turn_straight_up_a_wall() {
    // On a wall whose up is world +X, looking straight up it (world pitch near 90, where world yaw and roll are near
    // degenerate): turns keep the wall's up as the view's up, and the yaw relative to the surface adds up.
    const double up[3] = {1, 0, 0};
    double p = 89.99999, y = 0, r = 180;
    CHECK(up_row_is(p, y, r, up, 1e-5));
    surface::Angles angles;
    double sp = 0, sy = 0, start = 0;
    CHECK(angles.read(p, y, r, up, sp, start) && surface_near(sp, 0, 1e-4));
    for (int i = 0; i < 100; ++i) CHECK(surface::turn(p, y, r, 0, i % 2 ? -0.05 : 0.07, up));
    CHECK(up_row_is(p, y, r, up, 1e-5));
    CHECK(angles.read(p, y, r, up, sp, sy) && surface_near(sp, 0, 1e-4) && surface_near(sy, start + 1.0, 1e-4));
}

void test_zoom_ramp() {
    std::puts("zoom: the ramp reaches each target in ZoomRampMs, linear in log-scale");
    constexpr uint64_t ms = 1'000'000;
    ZoomRamp r;
    CHECK(r.value() == 1);
    CHECK(r.step(1, 0, 150 * ms) == 1);
    CHECK(std::abs(r.step(0.25, 10 * ms, 150 * ms) - 1) < 1e-12);           // the change starts the ramp
    CHECK(std::abs(r.step(0.25, 85 * ms, 150 * ms) - 0.5) < 1e-9);          // halfway in log-scale: sqrt(0.25)
    CHECK(std::abs(r.step(0.25, 160 * ms, 150 * ms) - 0.25) < 1e-12);
    CHECK(std::abs(r.step(0.25, 500 * ms, 150 * ms) - 0.25) < 1e-12);
    CHECK(std::abs(r.step(1, 600 * ms, 150 * ms) - 0.25) < 1e-12);          // and back
    CHECK(std::abs(r.step(1, 675 * ms, 150 * ms) - 0.5) < 1e-9);
    CHECK(std::abs(r.step(0.25, 675 * ms, 150 * ms) - 0.5) < 1e-9);         // turned around mid-ramp: from there
    CHECK(std::abs(r.step(0.25, 825 * ms, 150 * ms) - 0.25) < 1e-12);
    CHECK(std::abs(r.step(1, 900 * ms, 0) - 1) < 1e-12);                    // no ramp: at once
}

void test_unity_legacy_keys() {
    using gyro4all::unity::legacy_key_button;
    CHECK(legacy_key_button(330) == 0x1000);  // JoystickButton0 = A
    CHECK(legacy_key_button(331) == 0x2000);  // JoystickButton1 = B
    CHECK(legacy_key_button(337) == 0x0010);  // JoystickButton7 = Start
    CHECK(legacy_key_button(339) == 0x0080);  // JoystickButton9 = right stick
    CHECK(legacy_key_button(340) == 0);       // no button 10 on an Xbox controller
    CHECK(legacy_key_button(350) == 0x1000);  // Joystick1Button0 = A
    CHECK(legacy_key_button(370) == 0);       // Joystick2Button0: another joystick
    CHECK(legacy_key_button(329) == 0);       // a mouse button
    CHECK(legacy_key_button(13) == 0);        // Return
}

#if defined(_M_X64)
// 007 First Light's camera, frame by frame: the gyro turn, then what the game sets, then its orbit update.
void test_angle_hold() {
    using glacier::AngleHold;
    using glacier::OrbitAngles;
    constexpr double kTurn = 2 * 3.14159265358979323846;
    auto near_to = [&](double a, double b) { return std::abs(std::remainder(a - b, kTurn)) < 1e-5; };
    AngleHold hold;
    OrbitAngles a{3.0f, 0.2f};
    auto turn = [&](float yaw, float pitch) {
        a = {float(std::remainder(a.yaw + yaw, kTurn)), a.pitch + pitch};
        hold.turned(a);
    };
    auto update = [&] {
        const bool write = hold.before_update(a);
        hold.updated(a);
        return write;
    };
    hold.updated(a);
    // The game keeps the turn: nothing to do.
    turn(0.1f, 0.01f);
    CHECK(!update() && !hold.held() && near_to(a.yaw, 3.1) && near_to(a.pitch, 0.21));
    // The game puts back what the last frame left: every frame's turn counts, across +-pi too.
    for (int i = 1; i <= 10; ++i) {
        const OrbitAngles left = a;
        turn(0.02f, 0.01f);
        a = left;
        CHECK(update() && hold.held());
        CHECK(near_to(a.yaw, 3.1 + 0.02 * i) && near_to(a.pitch, 0.21 + 0.01 * i));
    }
    // A frame without a turn, or with one of the yaw only.
    CHECK(!update() && !hold.held() && near_to(a.yaw, 3.3));
    const OrbitAngles before = a;
    turn(0.02f, 0);
    a = before;
    CHECK(update() && near_to(a.yaw, 3.32) && a.pitch == before.pitch);
    // The game turns the yaw and puts the pitch back: only the pitch takes the turn.
    for (int i = 1; i <= 10; ++i) {
        const OrbitAngles left = a;
        turn(0.01f, 0.01f);
        a = {1.0f - 0.03f * i, left.pitch};
        CHECK(update() && near_to(a.yaw, 1.0 - 0.03 * i) && near_to(a.pitch, 0.31 + 0.01 * i));
    }
    // A cut: the game's angles.
    turn(0.01f, 0.01f);
    a = {-1.0f, 0};
    CHECK(!update() && hold.held() && a.yaw == -1.0f && a.pitch == 0);
}
#endif

void test_unity_quaternions() {
    using namespace gyro4all::unity;
    auto near_angle = [](double a, double b) { return std::abs(wrap180(a - b)) < 1e-9; };
    ViewAngles a = view_angles(from_euler(0, 0));
    CHECK(near_angle(a.pitch, 0) && near_angle(a.yaw, 0));
    a = view_angles(from_euler(30, 40));
    CHECK(near_angle(a.pitch, -30) && near_angle(a.yaw, 40));  // Unity +X looks down; the engine interface pitches up
    a = view_angles(add_turn(from_euler(0, 170), 0, 25));
    CHECK(near_angle(a.pitch, 0) && near_angle(a.yaw, -165));
    a = view_angles(add_turn(from_euler(0, 0), 20, 0));
    CHECK(near_angle(a.pitch, 20) && near_angle(a.yaw, 0));
    // A body's yaw around an up: the world's for an upright frame, the planet's for a body on its side.
    a = view_angles(add_yaw_about(from_euler(0, 170), up_of(Quaternion{}), 25));
    CHECK(near_angle(a.pitch, 0) && near_angle(a.yaw, -165));
    const Quaternion tilted = from_euler(0, 0, 90);  // up is the world's -X: a body on the side of a planet
    const Vector3 tilted_up = up_of(tilted);
    CHECK(std::abs(tilted_up.x + 1) < 1e-9 && std::abs(tilted_up.y) < 1e-9 && std::abs(tilted_up.z) < 1e-9);
    const Quaternion yawed = add_yaw_about(tilted, tilted_up, 30);
    const Vector3 u1 = up_of(yawed);
    CHECK(std::abs(u1.x - tilted_up.x) < 1e-9 && std::abs(u1.y - tilted_up.y) < 1e-9 && std::abs(u1.z - tilted_up.z) < 1e-9);
    CHECK(std::abs(yaw_between_about(tilted, yawed, tilted_up) - 30) < 1e-9);
    CHECK(std::abs(yaw_between_about(yawed, tilted, tilted_up) + 30) < 1e-9);
    // A pitched head under an upright parent (PowerWash Simulator's HeadTurn): the parent's up gives a plain world yaw, and
    // the pitch it carries adds no yaw.
    const Quaternion head = from_euler(-20, 40);
    a = view_angles(add_yaw_about(head, up_of(Quaternion{}), 10));
    CHECK(near_angle(a.pitch, 20) && near_angle(a.yaw, 50));
    CHECK(std::abs(yaw_between_about(head, add_yaw_about(head, up_of(Quaternion{}), 10), up_of(Quaternion{})) - 10) < 1e-9);
    CHECK(std::abs(yaw_between_about(from_euler(0, 40), head, up_of(Quaternion{}))) < 1e-9);
    // A root body (Outer Wilds' Player_Body) turns around its own up: the same as a local yaw, q * Ry.
    for (const Quaternion& q : {tilted, head, from_euler(33, -120, 47)}) {
        const Quaternion world = add_yaw_about(q, up_of(q), 17), local = normalize(multiply(q, from_euler(0, 17)));
        CHECK(std::abs(world.x * local.x + world.y * local.y + world.z * local.z + world.w * local.w) > 1 - 1e-12);
        CHECK(std::abs(yaw_between_about(q, local, up_of(local)) - 17) < 1e-9);
    }
    CHECK(yaw_up_from_parent(head, Quaternion{}));                     // a pitched head: its parent's up
    CHECK(yaw_up_from_parent(from_euler(0, 40), Quaternion{}));        // upright: either is the same
    CHECK(!yaw_up_from_parent(tilted, Quaternion{}));                  // on a planet's side, under a world-aligned frame
    CHECK(!yaw_up_from_parent(from_euler(-20, 40, 15), Quaternion{})); // rolled: not a pitch alone
    // The probe's angles in a body's frame: the world's for an upright body, the look's own for a tilted one.
    {
        const Quaternion upright = from_euler(0, 70), look = from_euler(-25, 15);  // the camera's turn on the body
        const ViewAngles world = view_angles(multiply(upright, look));
        const ViewAngles in_body = angles_in_body(upright, 70, multiply(upright, look));
        CHECK(near_angle(in_body.pitch, world.pitch) && near_angle(in_body.yaw, world.yaw));
        const ViewAngles own = view_angles(look);
        for (const Quaternion& body : {tilted, from_euler(33, -120, 47)}) {
            const ViewAngles a2 = angles_in_body(body, 10, multiply(body, look));
            CHECK(near_angle(a2.pitch, own.pitch) && near_angle(a2.yaw, own.yaw + 10));
            // The body yawed around its own up by 30 (body yaw added up to 40): the camera's yaw 30 more, pitch unchanged.
            const Quaternion turned = add_yaw_about(body, up_of(body), 30);
            const ViewAngles a3 = angles_in_body(turned, 10 + yaw_between_about(body, turned, up_of(turned)), multiply(turned, look));
            CHECK(near_angle(a3.pitch, own.pitch) && near_angle(a3.yaw, own.yaw + 40));
        }
    }
    const Quaternion combined = multiply(from_euler(10, 20, 30), from_euler(-5, 15, -10));
    CHECK(std::isfinite(combined.x) && std::isfinite(combined.y) && std::isfinite(combined.z) &&
          std::isfinite(combined.w));
}

void test_unity_turn_preserves_roll_and_levels() {
    using namespace gyro4all::unity;
    const Quaternion original = from_euler(15, 60, 25);
    const Quaternion turned = add_turn(original, 5, 10);
    const Quaternion expected = multiply(multiply(from_euler(0, 10), original), from_euler(-5, 0));
    const double dot = std::abs(turned.x * expected.x + turned.y * expected.y + turned.z * expected.z +
                                turned.w * expected.w);
    CHECK(dot > 1 - 1e-12);
    CHECK(std::abs(view_angles(level(original)).pitch) < 1e-9);
    CHECK(std::abs(wrap180(view_angles(level(original)).yaw - 60)) < 1e-9);
    const Quaternion almost_vertical = add_turn(from_euler(0, 0), 89.9, 30);
    CHECK(std::isfinite(almost_vertical.x) && std::isfinite(almost_vertical.y) && std::isfinite(almost_vertical.z) &&
          std::isfinite(almost_vertical.w));
}

void test_unity_profile() {
    using gyro4all::unity::load_unity_profile;
    const std::wstring missing = temp_profile(L"unity_missing");
    CHECK(!load_unity_profile(missing).enabled());
    CHECK(!load_unity_profile(missing).probe);
    const std::wstring path = temp_profile(L"unity_profile");
    write_file(path, "[Unity]\r\nObjectType=RoR2.CameraRigController\r\nCameraField=sceneCam\r\n"
                     "PitchYawPath=_cameraMode.DebugGetInstanceData(@).pitchYaw\r\n"
                     "PitchLimit=85\r\nProbe=1\r\n");
    const auto profile = load_unity_profile(path);
    CHECK(profile.enabled());
    CHECK(profile.object_type == "RoR2.CameraRigController" && profile.camera_field == "sceneCam");
    CHECK(profile.path.size() == 3 && profile.path[1] == "DebugGetInstanceData(@)" && profile.path[2] == "pitchYaw");
    CHECK(profile.pitch_limit == 85);
    CHECK(profile.zoom_camera_field.empty());
    CHECK(profile.probe);
    CHECK(profile.pitch_per_degree == -1 && profile.yaw_per_degree == 1);  // Unity's Euler convention by default
    // Two separate floats, with their own units; the camera is optional.
    const std::wstring floats = temp_profile(L"unity_floats");
    write_file(floats, "[Unity]\r\nObjectType=Look\r\nYawObjectType=Body\r\nPitchPath=_pitch\r\nYawPath=state.yaw\r\n"
                       "PitchPerDegree=0.0174533\r\nYawPerDegree=-1\r\n");
    const auto separate = load_unity_profile(floats);
    CHECK(separate.enabled() && separate.camera_field.empty() && separate.yaw_object_type == "Body");
    CHECK(separate.pitch_path.size() == 1 && separate.yaw_path.size() == 2 && separate.yaw_path[1] == "yaw");
    CHECK(std::abs(separate.pitch_per_degree - 0.0174533) < 1e-9 && separate.yaw_per_degree == -1);
    CHECK(!(separate == profile) && load_unity_profile(floats) == separate);
    write_file(floats, "[Unity]\r\nObjectType=Look\r\nPitchPath=_pitch\r\nYawPath=_yaw\r\nZoomCameraField=worldCam\r\n");
    CHECK(load_unity_profile(floats).zoom_camera_field == "worldCam");
    write_file(floats, "[Unity]\r\nObjectType=Look\r\nYawObjectType=Body\r\nPitchPath=_pitch\r\nYawPath=state.yaw\r\n"
                       "PitchPerDegree=0.0174533\r\nYawPerDegree=-1\r\n");
    CHECK(!separate.pitch_transform && !separate.yaw_from_camera);
    // Valheim keeps pitch in degrees and yaw in a UnityEngine.Quaternion on the same player.
    write_file(floats, "[Unity]\r\nObjectType=Player\r\nPitchPath=m_lookPitch\r\nYawQuaternionPath=m_lookYaw\r\n"
                       "ObjectCondition=IsOwner()\r\nLook=TakeInput()\r\n");
    const auto valheim = load_unity_profile(floats);
    CHECK(valheim.enabled() && valheim.yaw_quaternion && valheim.yaw_path == std::vector<std::string>{"m_lookYaw"});
    CHECK(valheim.object_condition.size() == 1 && valheim.object_condition[0].path[0] == "IsOwner()");
    CHECK(valheim.look.size() == 1 && valheim.look[0].path[0] == "TakeInput()" && separate.object_condition.empty());
    CHECK(!separate.yaw_quaternion && !profile.yaw_quaternion);
    {
        using namespace gyro4all::unity;
        Quaternion heading;
        CHECK(!unpack_unit_rotation({}, heading));
        CHECK(!unpack_unit_rotation({0, NAN, 0, 1}, heading));
        CHECK(unpack_unit_rotation({0, 0, 0, 1.05f}, heading));
        CHECK(unpack_unit_rotation(to_native(from_euler(-15, 179, 11)), heading));
        const auto angles = view_angles(from_native(to_native(add_turn(heading, 0, 3))));
        CHECK(std::abs(angles.yaw + 178) < 1e-4 && std::abs(angles.pitch - 15) < 1e-4);
    }
    // A yaw relative to a body the game turns itself, through a LinkedList (Firewatch's camera mode stack).
    write_file(floats, "[Unity]\r\nObjectType=vgCameraController\r\nPitchPath=cameraModeStack[vgCameraModeInstance].localOffset.y\r\n"
                       "PitchPerDegree=1\r\nYawPath=cameraModeStack[vgCameraModeInstance].localOffset.x\r\nYawFromCamera=1\r\n");
    const auto relative = load_unity_profile(floats);
    CHECK(relative.enabled() && relative.yaw_from_camera && relative.yaw_path.size() == 3 &&
          relative.yaw_path[0] == "cameraModeStack[vgCameraModeInstance]");
    // The body's yaw with a pitch float the game copies to the camera only on look input (The Planet Crafter).
    write_file(floats, "[Unity]\r\nObjectType=SpaceCraft.PlayerLookable\r\nPitchPath=_pitch\r\nYawParent=1\r\n"
                       "PitchTransform=1\r\nPitchLimit=80\r\n");
    const auto body = load_unity_profile(floats);
    CHECK(body.enabled() && body.yaw_parent == 1 && body.pitch_transform && body.pitch_limit == 80);
    // One float alone, or a zero scale, doesn't make a usable view.
    write_file(floats, "[Unity]\r\nObjectType=Look\r\nPitchPath=_pitch\r\nYawPerDegree=0\r\n");
    CHECK(!load_unity_profile(floats).enabled());
    CHECK(load_unity_profile(floats).yaw_per_degree == 1);
    // Both axes on Transforms the player script holds, the game's Look action as the gate, its own unzoomed FOV (MOUSE).
    write_file(floats, "[Unity]\r\nObjectType=Player\r\nPitchObject=cameraRigController\r\nYawObject=characterController\r\n"
                       "Look=gameObject.activeInHierarchy, inputs._controls.m_Player_Look.enabled\r\n"
                       "ZoomReference=cameraFovController._baseVerticalFOV\r\n");
    const auto objects = load_unity_profile(floats);
    CHECK(objects.enabled() && objects.pitch_on_object() && objects.yaw_on_object() && objects.has_view());
    CHECK(objects.pitch_object.size() == 1 && objects.yaw_object[0] == "characterController");
    CHECK(objects.look.size() == 2 && !objects.look[0].negate && objects.look[1].path.size() == 4 &&
          objects.look[1].path[3] == "enabled");
    CHECK(objects.zoom_reference.size() == 2 && objects.zoom_reference_value == 0 &&
          objects.zoom_axis == gyro4all::unity::FovAxis::Auto);
    // A float wins over an object for the same axis; YawParent too; ZoomReference= may be a number.
    write_file(floats, "[Unity]\r\nObjectType=Look\r\nPitchPath=_pitch\r\nPitchObject=rig\r\nYawParent=1\r\nYawObject=body\r\n"
                       "ZoomReference=60\r\nZoomReferenceAxis=horizontal\r\nLook=!paused\r\n");
    const auto mixed = load_unity_profile(floats);
    CHECK(mixed.enabled() && !mixed.pitch_on_object() && !mixed.yaw_on_object() && mixed.zoom_reference_value == 60);
    CHECK(mixed.zoom_axis == gyro4all::unity::FovAxis::Horizontal);
    CHECK(mixed.look.size() == 1 && mixed.look[0].negate && mixed.look[0].path[0] == "paused");
    // An object alone for one axis is no view; a malformed Look= is dropped whole.
    write_file(floats, "[Unity]\r\nObjectType=Player\r\nPitchObject=cameraRigController\r\nLook=a..b, c\r\nZoomReference=500\r\n");
    const auto half = load_unity_profile(floats);
    CHECK(!half.enabled() && half.look.empty() && half.zoom_reference_value == 0 && half.zoom_reference.empty());
    std::vector<gyro4all::unity::LookCondition> look;
    CHECK(gyro4all::unity::parse_look("", look) && look.empty());
    CHECK(gyro4all::unity::parse_look(" a.b , ,! c ", look) && look.size() == 2 && look[1].negate && look[1].path[0] == "c");
    CHECK(!gyro4all::unity::parse_look("a b", look) && look.empty());
    CHECK(!gyro4all::unity::parse_look("!", look));
}

// ZoomReference='s axis: Camera.fieldOfView is vertical; MOUSE's _baseVerticalFOV holds 105, its horizontal at 16:9 (72.5).
void test_unity_zoom_reference_axis() {
    using namespace gyro4all::unity;
    std::puts("unity: ZoomReference's axis told from the camera's FOV, and the probe's pick of the unzoomed FOV");
    constexpr double wide = 16.0 / 9;
    const double v105 = gyro4all::fov::vertical_from_horizontal(105, wide);
    CHECK(std::abs(v105 - 72.45) < 0.1);
    CHECK(parse_fov_axis("Vertical") == FovAxis::Vertical && parse_fov_axis("h") == FovAxis::Horizontal &&
          parse_fov_axis("") == FovAxis::Auto && parse_fov_axis("diagonal") == FovAxis::Auto);
    CHECK(fov_axis_seen(105, v105, wide) == FovAxis::Horizontal);
    CHECK(fov_axis_seen(72.5, 72.5, wide) == FovAxis::Vertical);
    CHECK(fov_axis_seen(105, 40, wide) == FovAxis::Auto);  // zoomed: neither
    CHECK(fov_axis_seen(90, 90, 1.0) == FovAxis::Auto);    // a square window: both
    // Unzoomed frames decide it; zoomed ones don't count, and a few matching the other axis don't override it.
    FovAxisVote vote;
    for (int i = 0; i < 100; ++i) CHECK(vote.add(105, 40, wide) == FovAxis::Auto);
    for (int i = 0; i < 5; ++i) vote.add(105, 105, wide);
    for (int i = 0; i < FovAxisVote::kVotes - 1; ++i) CHECK(vote.add(105, v105, wide) == FovAxis::Auto);
    CHECK(vote.add(105, v105, wide) == FovAxis::Horizontal);
    CHECK(vote.add(105, 105, wide) == FovAxis::Horizontal);  // decided: stays
    vote.reset();
    CHECK(vote.decided() == FovAxis::Auto);
    for (int i = 0; i < FovAxisVote::kVotes; ++i) vote.add(60, 60, wide);
    CHECK(vote.decided() == FovAxis::Vertical);
    // The probe's pick: named for a FOV, not a zoom or a speed, equal to the camera's in one axis; base and the like first.
    const auto mouse = fov_reference_match("_baseVerticalFOV", 105, v105, wide);
    CHECK(mouse && mouse->axis == FovAxis::Horizontal && mouse->score == 3);
    const auto plain = fov_reference_match("settings.fov", v105, v105, wide);
    CHECK(plain && plain->axis == FovAxis::Vertical && plain->score == 1);
    CHECK(!fov_reference_match("_zoomFov", 105, v105, wide) && !fov_reference_match("currentFov", v105, v105, wide));
    CHECK(!fov_reference_match("fovLerpSpeed", 105, v105, wide) && !fov_reference_match("_baseHeight", 105, v105, wide));
    CHECK(!fov_reference_match("_baseFov", 90, v105, wide));  // not the camera's in either axis
}

void test_unity_aim_check() {
    using gyro4all::unity::AimCheck;
    using gyro4all::unity::look_motion;
    AimCheck aim;
    // Three windows of look input with a still camera park it; two answering windows bring it back.
    aim.window(0, true);
    aim.window(0, true);
    CHECK(!aim.unresponsive());
    aim.window(0, true);
    CHECK(aim.unresponsive());
    aim.window(20, true);
    CHECK(aim.unresponsive());  // one answering window isn't enough yet
    aim.window(20, true);
    CHECK(!aim.unresponsive());
    // Skipped windows (menus, pause, the mod's own camera writes) keep the streaks as they are.
    aim.window(0, true);
    aim.window(0, true);
    aim.window(0, false);
    aim.window(0, true);
    CHECK(aim.unresponsive());
    aim.reset();
    CHECK(!aim.unresponsive());
    // Look input turning a still camera answers; a pan that goes on by itself at the same speed doesn't, however far it goes.
    CHECK(look_motion(30, 1000, 0) == 30);
    CHECK(look_motion(30, 1000, 10) == 30);
    CHECK(look_motion(10, 1000, 10) == 0);
    CHECK(look_motion(40, 2000, 15) == 0);
    CHECK(look_motion(5, 0, 0) == 0);
}

void test_unity_pitch_clamp() {
    using gyro4all::unity::limit_pitch_turn;
    using gyro4all::unity::PitchClamp;
    PitchClamp clamp;
    // A write the game keeps teaches nothing, however far it goes.
    for (int i = 0; i < 10; ++i) CHECK(!clamp.observe(70, 70));
    CHECK(clamp.up == 89);
    // Pulled back to the same pitch frame after frame: the limit. One frame isn't enough (a scripted moment).
    CHECK(!clamp.observe(80, 60));
    CHECK(!clamp.observe(80, 60.2));
    CHECK(clamp.observe(80, 60.1));
    CHECK(std::abs(clamp.up - 60.1) < 1e-9 && clamp.down == -89);
    // Downwards likewise, and a different pull restarts the count.
    CHECK(!clamp.observe(-70, -50));
    CHECK(!clamp.observe(-70, -40));
    CHECK(!clamp.observe(-70, -40));
    CHECK(clamp.observe(-70, -40));
    CHECK(clamp.down == -40);
    // Small pitches never teach a limit, and the camera seen past a limit gives it up.
    for (int i = 0; i < 10; ++i) CHECK(!clamp.observe(30, 10));
    clamp.observe(0, 75);
    CHECK(clamp.up == 75);
    // The turn stops at the limit; past it, the camera stays until the turn comes back.
    CHECK(limit_pitch_turn(50, 20, -60, 60) == 10);
    CHECK(limit_pitch_turn(50, 5, -60, 60) == 5);
    CHECK(limit_pitch_turn(-59, -5, -60, 60) == -1);
    CHECK(limit_pitch_turn(70, 5, -60, 60) == 0);
    CHECK(limit_pitch_turn(70, -5, -60, 60) == -5);
}

void test_unity_discovery() {
    using namespace gyro4all::unity;
    // Words, so that a short excluded word can't hit inside a name.
    CHECK((name_words("m_HorizontalAxis.Value") == std::vector<std::string>{"m", "horizontal", "axis", "value"}));
    CHECK((name_words("_cinemachineTargetPitch") == std::vector<std::string>{"cinemachine", "target", "pitch"}));
    CHECK((name_words("xRotation") == std::vector<std::string>{"x", "rotation"}));
    CHECK((name_words("rotX") == std::vector<std::string>{"rot", "x"}));
    // The names look states go by, and the settings and effects that aren't.
    CHECK(discovery_score("PlayerHeadRotation", "pitch", false) > 0);
    CHECK(discovery_score("Game.Foo", "_yaw", false) > 0);
    CHECK(discovery_score("Cinemachine.CinemachinePOV", "m_HorizontalAxis.Value", false) > 0);
    CHECK(discovery_score("Game.Mover", "m_Input", false) == 0);
    // Outer Wilds' pitch: a look word ("degrees") on a camera class, on the camera's rig, ahead of a bare "y" there.
    CHECK(discovery_score("PlayerCameraController", "_degreesY", true) > discovery_score("PlayerCameraController", "_offsetY", true));
    CHECK(discovery_score("PlayerCameraController", "_degreesY", true) >= 12);
    CHECK(discovery_score("PlayerCamera", "maxPitch", true) == 0);
    CHECK(discovery_score("PlayerCamera", "pitchSpeed", true) == 0);
    CHECK(discovery_score("PlayerCamera", "recoilPitch", true) == 0);
    CHECK(discovery_score("PlayerCamera", "lastYaw", true) == 0);
    // A bare x or y is nothing unless the script has to do with the camera.
    CHECK(discovery_score("Game.Enemy", "target.x", false) == 0);
    CHECK(discovery_score("PlayerLook", "look.x", false) > 0);
    CHECK(discovery_score("Game.Enemy", "health", false) == 0);
    CHECK(discovery_score("Game.Rig", "whatever", true) > 0);
    // On the camera's rig and with the right word first.
    CHECK(discovery_score("Game.Rig", "pitch", true) > discovery_score("Game.Rig", "pitch", false));
    CHECK(discovery_score("Game.Foo", "pitch", false) > discovery_score("Game.Foo", "rotationY", false));
    // A container's class name says nothing about the value inside it.
    CHECK(discovery_score("RoR2.CameraRigController", "_cameraMode.camToRawInstanceData[InstanceData].pitchYaw.pitch", true) > 8);
    CHECK(discovery_score("Game.Rig", "modes[SpeedData].pitch", false) > 0);
    CHECK(discovery_score("Game.Rig", "modes[Look].pitchSpeed", false) == 0);
    CHECK(camera_class_name("RoR2.CameraRigController") && camera_class_name("PlayerHeadRotation") && !camera_class_name("Game.Chair"));
    // A nudge's units: degrees, radians, reversed, and a value that turns both axes isn't a view axis.
    CHECK(std::abs(nudge_per_degree(0.25, 0.25, 0) - 1) < 1e-9);
    CHECK(std::abs(nudge_per_degree(0.25, -0.25, 0.01) + 1) < 1e-9);
    CHECK(std::abs(snap_per_degree(nudge_per_degree(0.25, 14.32, 0)) - 0.0174533) < 1e-4);
    CHECK(nudge_per_degree(0.25, 0.02, 0) == 0);
    CHECK(nudge_per_degree(0.25, 1, 0.8) == 0);
    // Viewfinder's PlayerMovement._lookInputVector: no angle does this with a nudge.
    CHECK(nudge_per_degree(0.25, 49.08, 0.32) == 0);
    CHECK(nudge_per_degree(0.25, 21.91, 0.26) == 0);
    // The body's Transform in the profile, with or without a pitch float.
    ProbeResult body;
    body.yaw_parent = 2;
    body.automatic = true;
    auto keys = profile_keys(body);
    CHECK(keys.size() == 2 && keys[0].first == "YawParent" && keys[0].second == "2" && keys[1].first == "Source");
    body.pitch_class = "Game.Look";
    body.pitch_path = "xRotation";
    body.pitch_per_degree = -1;
    keys = profile_keys(body);
    CHECK(keys[0].first == "ObjectType" && keys[1].first == "PitchPath");
    for (const auto& key : keys) CHECK(key.first != "YawPath" && key.first != "YawPerDegree");
    CHECK(std::none_of(keys.begin(), keys.end(), [](const auto& k) { return k.first == "PitchTransform"; }));
    body.pitch_transform = true;
    keys = profile_keys(body);
    CHECK(std::any_of(keys.begin(), keys.end(), [](const auto& k) { return k.first == "PitchTransform" && k.second == "1"; }));
    // The pitch's neighbours (Firewatch's camera mode offset), and a yaw found relative to the body.
    const auto siblings = sibling_components("cameraModeStack[vgCameraModeInstance].localOffset.y");
    CHECK(siblings.size() == 2 && siblings[0] == "cameraModeStack[vgCameraModeInstance].localOffset.x" &&
          siblings[1] == "cameraModeStack[vgCameraModeInstance].localOffset.z");
    CHECK(sibling_components("_pitch").empty() && sibling_components("look.w").empty() && sibling_components("a.yy").empty());
    ProbeResult relative_yaw;
    relative_yaw.pitch_class = relative_yaw.yaw_class = "vgCameraController";
    relative_yaw.pitch_path = "offset.y", relative_yaw.yaw_path = "offset.x";
    relative_yaw.pitch_per_degree = relative_yaw.yaw_per_degree = 1;
    keys = profile_keys(relative_yaw);
    CHECK(std::none_of(keys.begin(), keys.end(), [](const auto& k) { return k.first == "YawFromCamera"; }));
    relative_yaw.yaw_from_camera = true;
    keys = profile_keys(relative_yaw);
    CHECK(std::any_of(keys.begin(), keys.end(), [](const auto& k) { return k.first == "YawFromCamera" && k.second == "1"; }));
    // A search waits for a camera nobody is turning.
    ViewStillness pan;  // the title shot of Risk of Rain 2: under a degree a second
    bool settled = false;
    for (int ms = 0; ms <= 5000; ms += 100) settled = pan.add(1000 + ms, 127.5 + 0.85 * ms / 1000, -13.5, 1500) || settled;
    CHECK(!settled);
    ViewStillness sway;  // idle sway around one spot
    for (int ms = 0; ms < 1500; ms += 100) CHECK(!sway.add(1000 + ms, ms % 200 ? 0.2 : -0.2, 0.1, 1500));
    CHECK(sway.add(2500, 0.2, 0.1, 1500));
    ViewStillness seam;  // yaw crossing the +-180 seam isn't a turn
    CHECK(!seam.add(1000, 179.9, 0, 1500));
    CHECK(seam.add(2500, -179.9, 0, 1500));
    seam.reset();  // another camera: from the start
    CHECK(!seam.add(2600, -179.9, 0, 1500));
    // Gameplay for the search by itself: the player turned the camera with look input.
    PlayerTurnGate gate;
    for (int i = 0; i < 20; ++i) CHECK(!gate.add(0.01, 0, 16, false));  // a still splash camera, idle 320 ms
    for (int i = 0; i < 10; ++i) CHECK(!gate.add(1, 0, 16, true));      // turned, but its own motion isn't known yet
    for (int i = 0; i < 50; ++i) gate.add(0.01, 0, 16, false);
    CHECK(gate.add(1, 0, 16, true) && gate.turned());
    PlayerTurnGate title_pan;  // a title camera that pans by itself turns as fast with look input as without
    for (int i = 0; i < 100; ++i) title_pan.add(0.5, 0, 16, false);
    for (int i = 0; i < 40; ++i) CHECK(!title_pan.add(0.5, 0, 16, true));
    PlayerTurnGate still;  // a camera that doesn't answer the stick never passes
    for (int i = 0; i < 100; ++i) CHECK(!still.add(0, 0, 16, i % 2 == 0));
    PlayerTurnGate shot_cut;  // a shot cut during look input isn't a turn; the seam isn't either
    for (int i = 0; i < 100; ++i) shot_cut.add(0, 0, 16, false);
    CHECK(!shot_cut.add(90, 0, 16, true) && !shot_cut.add(359.5, 0, 16, true));
    // The first real turns judge a view found by itself.
    LookStateCheck check;
    CHECK(check.add(10, 10) == LookStateCheck::Verdict::None);
    CHECK(check.add(10, 10) == LookStateCheck::Verdict::Follows);
    CHECK(check.add(19, 0) == LookStateCheck::Verdict::None);  // decided: no more verdicts
    LookStateCheck ignored;
    CHECK(ignored.add(15, 0) == LookStateCheck::Verdict::None);
    CHECK(ignored.add(15, 0) == LookStateCheck::Verdict::None);
    CHECK(ignored.add(15, 0) == LookStateCheck::Verdict::None);
    CHECK(ignored.add(15, 0) == LookStateCheck::Verdict::Rejected);
    LookStateCheck cut;
    for (int i = 0; i < 4; ++i) CHECK(cut.add(90, 0) == LookStateCheck::Verdict::None);  // a shot cut isn't a turn
    // The profile's keys come back.
    const std::wstring path = temp_profile(L"unity_body");
    WritePrivateProfileStringW(L"Unity", L"ObjectType", L"Game.Look", path.c_str());
    WritePrivateProfileStringW(L"Unity", L"PitchPath", L"xRotation", path.c_str());
    CHECK(!load_unity_profile(path).enabled());
    WritePrivateProfileStringW(L"Unity", L"YawParent", L"1", path.c_str());
    WritePrivateProfileStringW(L"Unity", L"Source", L"auto", path.c_str());
    const auto loaded = load_unity_profile(path);
    CHECK(loaded.enabled() && loaded.yaw_parent == 1 && loaded.auto_found && loaded.has_view());
    const std::wstring alone = temp_profile(L"unity_body_alone");
    WritePrivateProfileStringW(L"Unity", L"YawParent", L"99", alone.c_str());
    CHECK(!load_unity_profile(alone).has_view());
    WritePrivateProfileStringW(L"Unity", L"YawParent", L"2", alone.c_str());
    CHECK(!load_unity_profile(alone).enabled() && load_unity_profile(alone).has_view());
}

void test_unity_probe_candidates() {
    using namespace gyro4all::unity;
    // A degree-valued float that runs with the yaw, against the two axes' samples.
    SlotStats yaw_value, pitch_down, unrelated, seldom;
    double yaw2 = 0, pitch2 = 0;
    const double yaw[] = {2, 3, -1, 4, 2, -3, 5, 1}, pitch[] = {1, -1, 2, 1, -1, 2, -1, -1};
    for (int i = 0; i < 8; ++i) {
        yaw2 += yaw[i] * yaw[i], pitch2 += pitch[i] * pitch[i];
        yaw_value.add(yaw[i], yaw[i], pitch[i]);
        pitch_down.add(-pitch[i], yaw[i], pitch[i]);
        unrelated.add(i % 2 ? 1.5 : -1.5, yaw[i], pitch[i]);
        seldom.add(i == 0 ? yaw[0] : 0, yaw[i], pitch[i]);
    }
    const AxisFit yaw_fit = fit_axis(yaw_value.value_yaw, yaw_value.value2, yaw2);
    CHECK(std::abs(yaw_fit.correlation - 1) < 1e-9 && std::abs(yaw_fit.per_degree - 1) < 1e-9);
    const AxisFit yaw_other = fit_axis(yaw_value.value_pitch, yaw_value.value2, pitch2);
    CHECK(candidate_score(yaw_fit, yaw_other, yaw_value.moved) > 1);
    // Pitch that counts downwards: the same, negative.
    const AxisFit pitch_fit = fit_axis(pitch_down.value_pitch, pitch_down.value2, pitch2);
    CHECK(std::abs(pitch_fit.correlation + 1) < 1e-9 && std::abs(pitch_fit.per_degree + 1) < 1e-9);
    CHECK(candidate_score(pitch_fit, fit_axis(pitch_down.value_yaw, pitch_down.value2, yaw2), pitch_down.moved) > 1);
    // What doesn't follow the axis, what follows both, or what moved too seldom is no candidate.
    CHECK(candidate_score(fit_axis(unrelated.value_yaw, unrelated.value2, yaw2),
                          fit_axis(unrelated.value_pitch, unrelated.value2, pitch2), unrelated.moved) == 0);
    CHECK(candidate_score({1, 1}, {0.9, 1}, 10) == 0);
    CHECK(candidate_score(fit_axis(seldom.value_yaw, seldom.value2, yaw2), {}, seldom.moved) == 0);
    CHECK(fit_axis(1, 0, 1).per_degree == 0 && fit_axis(1, 1, 0).per_degree == 0);
    // Real angles first: degrees over radians over a 0..1 axis, which still qualifies.
    const double degrees = candidate_score({0.95, 1}, {}, 10), radians = candidate_score({0.95, 0.0174}, {}, 10);
    const double axis01 = candidate_score({0.95, 0.008}, {}, 10);
    CHECK(degrees > radians && radians > axis01 && axis01 > 0);
    CHECK(snap_per_degree(-1.02) == -1 && snap_per_degree(0.5) == 0.5);
    CHECK(std::abs(snap_per_degree(0.0172) - 0.01745329) < 1e-6);
    // The live test: the camera turned as asked, and only on that axis.
    CHECK(turn_followed(3, 2.5, 0.2));
    CHECK(!turn_followed(3, 0, 0));
    CHECK(!turn_followed(3, 3, 3));
    CHECK(turn_followed(0, 0.5, -0.5));
    // What a verified result writes.
    ProbeResult r{"Game.Look", "pitch", "Game.Look", "state.yaw", "cam", -1.01, 0.0175};
    auto keys = profile_keys(r);
    const auto value = [&](const char* key) {
        for (const auto& k : keys)
            if (k.first == key) return k.second;
        return std::string("(none)");
    };
    CHECK(value("ObjectType") == "Game.Look" && value("YawObjectType") == "(none)" && value("CameraField") == "cam");
    CHECK(value("PitchPath") == "pitch" && value("YawPath") == "state.yaw");
    CHECK(value("PitchPerDegree") == "-1" && value("YawPerDegree") == "0.01745329");
    r.yaw_class = "Game.Body";
    r.camera_field.clear();
    keys = profile_keys(r);
    CHECK(value("YawObjectType") == "Game.Body" && value("CameraField") == "(none)");
    CHECK(value("PitchObject") == "(none)" && value("YawObject") == "(none)");
    CHECK(value("ObjectName") == "(none)" && value("YawObjectName") == "(none)");
    // Two instances of one class, one per axis (Neon White's MouseLook): told apart by their GameObjects.
    ProbeResult two{"MouseLook", "rotationY", "MouseLook", "rotationX", "", 1, 1};
    two.pitch_owner_name = "PlayerCamera";
    two.yaw_owner_name = "Player";
    keys = profile_keys(two);
    CHECK(value("ObjectType") == "MouseLook" && value("YawObjectType") == "MouseLook" && value("ObjectName") == "PlayerCamera" &&
          value("YawObjectName") == "Player");
    two.yaw_owner_name = "PlayerCamera";  // same name: nothing to tell them apart with
    keys = profile_keys(two);
    CHECK(value("YawObjectType") == "(none)" && value("ObjectName") == "(none)");
    // Transforms a script holds: no floats, no units.
    ProbeResult t;
    t.pitch_class = t.yaw_class = "Player";
    t.pitch_object = "cameraRigController";
    t.yaw_object = "characterController";
    keys = profile_keys(t);
    CHECK(value("ObjectType") == "Player" && value("YawObjectType") == "(none)" && value("PitchObject") == "cameraRigController" &&
          value("YawObject") == "characterController" && value("PitchPath") == "(none)" && value("PitchPerDegree") == "(none)" &&
          value("YawPath") == "(none)" && value("YawPerDegree") == "(none)");
    t.yaw_class = "Body";
    t.automatic = true;
    keys = profile_keys(t);
    CHECK(value("YawObjectType") == "Body" && value("Source") == "auto");
    // A pitch on an object with the body's yaw above the camera.
    t.yaw_object.clear();
    t.yaw_class.clear();
    t.yaw_parent = 2;
    keys = profile_keys(t);
    CHECK(value("YawParent") == "2" && value("YawObjectType") == "(none)" && value("YawObject") == "(none)");
    CHECK(value("ZoomReference") == "(none)" && value("ZoomReferenceAxis") == "(none)");
    // The unzoomed FOV found, with the axis the camera showed it in.
    t.zoom_reference = "cameraFovController._baseVerticalFOV";
    t.zoom_axis = gyro4all::unity::FovAxis::Horizontal;
    keys = profile_keys(t);
    CHECK(value("ZoomReference") == "cameraFovController._baseVerticalFOV" && value("ZoomReferenceAxis") == "Horizontal");
    t.pitch_class.clear();  // no ObjectType: nothing for the path to start from
    keys = profile_keys(t);
    CHECK(value("ZoomReference") == "(none)");
    // A Transform turns about one degree per degree, the same way; names put the body before a head for yaw.
    CHECK(transform_score({0.99, 1.0}, {}, 10) > 0);
    CHECK(transform_score({0.99, -1.0}, {}, 10) == 0 && transform_score({0.99, 0.0174}, {}, 10) == 0);
    CHECK(transform_score({0.99, 1.0}, {0.9, 1}, 10) == 0);
    CHECK(transform_discovery_score("Player", "characterController", false) >
          transform_discovery_score("Player", "cameraRigController", false));
    CHECK(transform_discovery_score("Player", "cameraRigController", true) > 0);
    CHECK(transform_discovery_score("Player", "characterController", true) == 0);
    CHECK(transform_discovery_score("Enemy", "target", false) == 0 && transform_discovery_score("Player", "weaponPivot", true) == 0);
    CHECK(object_rejection("Player", "cameraRigController") == "Player @cameraRigController");
}

// The game's own pitch float, found by matching the camera's pitch after the player's turns.
void test_unity_pitch_state() {
    using gyro4all::unity::PitchStateMatch;
    // 0: The Planet Crafter's _pitch (degrees, down); 1: a constant 0; 2: radians up; 3: an Euler angle kept in 0..360;
    // 4: a copy that lags a smoothed camera by one sample; 5: unreadable.
    PitchStateMatch match;
    match.reset(6);
    const double turns[] = {0, -12, -25, 8, 30, 15, -5, 40, 22, -30};
    double last = 0;
    for (double pitch : turns) {
        const float euler = float(pitch > 0 ? 360 - pitch : -pitch);
        match.add({float(-pitch), 0.0f, float(pitch * PitchStateMatch::kRadian), euler, float(-last), NAN}, pitch);
        last = pitch;
    }
    const auto found = match.found();
    auto has = [&](size_t index, double per_degree) {
        return std::any_of(found.begin(), found.end(),
                           [&](const auto& f) { return f.index == index && std::abs(f.per_degree - per_degree) < 1e-9; });
    };
    CHECK(has(0, -1));
    CHECK(has(2, PitchStateMatch::kRadian));
    CHECK(has(3, -1));
    CHECK(found.size() == 3);  // not the constant, the lagging copy or the unreadable one
    CHECK(!match.hopeless());
    // Too little of the range yet: nothing.
    PitchStateMatch small;
    small.reset(1);
    for (double pitch : {0.0, 1.0, 2.0, 3.0, 4.0, 5.0}) small.add({float(-pitch)}, pitch);
    CHECK(small.found().empty());
    // Nothing on the rig follows: hopeless, and an empty rig is too.
    PitchStateMatch none;
    none.reset(2);
    for (double pitch : turns) none.add({1.5f, float(pitch * 2)}, pitch);
    CHECK(none.found().empty() && none.hopeless());
    PitchStateMatch empty;
    empty.reset(0);
    CHECK(empty.hopeless());
}

// A slot hook set aside right after it is patched (overlay.cpp's patch_swapchain_slot inside a swapchain creation): a
// hooker reading the vtable meanwhile sees the original, and what it writes there becomes our original afterwards.
void test_slot_set_aside() {
    int original = 0, hook = 0, foreign = 0;
    void* vtable[2] = {&original, &original};
    void* object = vtable;  // a COM object: its first field points to the vtable
    void* saved = nullptr;
    CHECK(com::patch_slot(vtable, 0, &hook, &saved) && saved == &original && vtable[0] == &hook);
    CHECK(com::unhook_slot(&vtable[0], &hook) && vtable[0] == &original);
    CHECK(!com::unhook_slot(&vtable[0], &hook));  // aside already
    CHECK(com::rehook_slot(&vtable[0], &hook) == nullptr && vtable[0] == &hook);
    CHECK(com::original_of(&object, 0, static_cast<void*>(nullptr)) == &original);
    CHECK(com::unhook_slot(&vtable[0], &hook));
    vtable[0] = &foreign;
    CHECK(com::rehook_slot(&vtable[0], &hook) == &foreign && vtable[0] == &hook);
    CHECK(com::original_of(&object, 0, static_cast<void*>(nullptr)) == &foreign);
}

// An object with a private vtable whose shared slot holds our hook too, and another hooker's over it, which calls ours as
// its original (GOG Galaxy's overlay after a D3D11 swapchain of its own): our hook must go on to the saved original, not
// back to the other hook. A shared slot we never patched keeps running the other hooker's hook.
int slot_original() { return 1; }
int slot_hook() { return 2; }
int slot_foreign() { return 3; }
void test_private_vtable_foreign_hook() {
    void* const original = reinterpret_cast<void*>(&slot_original);
    void* const hook = reinterpret_cast<void*>(&slot_hook);
    void* const foreign = reinterpret_cast<void*>(&slot_foreign);
    static void* shared[3] = {original, original, nullptr};
    static void* object = shared;
    void* saved = nullptr;
    CHECK(com::patch_slot(shared, 0, hook, &saved) && saved == original);
    shared[0] = foreign;
    const com::SlotHook hooks[] = {{0, hook}, {1, hook}};
    CHECK(com::make_private(&object, hooks, 2) && com::is_private_vtable(com::vtable_of(&object)));
    CHECK(com::vtable_of(&object)[0] == hook && shared[0] == foreign);
    CHECK(com::original_of(&object, 0, static_cast<void*>(nullptr)) == original);
    CHECK(com::original_of(&object, 1, static_cast<void*>(nullptr)) == original);
    shared[1] = foreign;
    CHECK(com::original_of(&object, 1, static_cast<void*>(nullptr)) == foreign);
}

// Illusion (Mafia II): which player camera modes zoom, and the yaw kept in [-pi, pi].
void test_illusion_camera() {
    using namespace gyro4all::illusion;
    for (uint32_t mode : {1u, 3u, 5u, 7u, 9u, 10u, 11u, 12u}) CHECK(is_aim_mode(mode));
    for (uint32_t mode : {0u, 2u, 4u, 6u, 8u, 13u, 14u, 15u, 0xFFFFFFFFu}) CHECK(!is_aim_mode(mode));
    CHECK(is_reference_mode(0) && is_reference_mode(2) && !is_reference_mode(8) && !is_reference_mode(9));
    const auto item = [](const char* text) {
        char raw[32] = {};
        memcpy(raw, text, std::min(strlen(text), sizeof raw));
        return item_name(raw);
    };
    CHECK(is_weapon(item("Remington 870")) && !is_weapon(item("Prazdne ruce")) && !is_weapon(item("")));
    CHECK(item("Colt 1911") == "Colt 1911" && item("\x01junk").empty());
    CHECK(item("0123456789abcdef0123456789abcdefXX") == "0123456789abcdef0123456789abcdef");  // no terminator: 32 bytes
    CHECK(wrap_pi(1.0f) == 1.0f && wrap_pi(-3.0f) == -3.0f);
    CHECK(std::fabs(wrap_pi(3.2f) - (3.2f - 6.2831853f)) < 1e-5f);
    CHECK(std::fabs(wrap_pi(-3.2f) - (6.2831853f - 3.2f)) < 1e-5f);
}

// Fusion (Mafia: Definitive Edition): turning the camera's stored direction.
void test_fusion_camera() {
    using namespace gyro4all::fusion;
    const auto near_to = [](const float (&d)[3], float x, float y, float z) {
        return std::fabs(d[0] - x) < 1e-5f && std::fabs(d[1] - y) < 1e-5f && std::fabs(d[2] - z) < 1e-5f;
    };
    float d[3] = {0, 1, 0};
    CHECK(turn_direction(d, 1.5707963f, 0) && near_to(d, 1, 0, 0));           // right: from y towards x
    CHECK(turn_direction(d, 0, 0.5235988f) && near_to(d, 0.8660254f, 0, 0.5f));  // the eye rises
    CHECK(turn_direction(d, 3.1415927f, -0.5235988f) && near_to(d, -1, 0, 0));
    CHECK(turn_direction(d, 0, 9) && d[2] < 1 && d[2] > 0.999f && d[0] < 0);  // never over the pole
    float none[3] = {0, 0, 0}, bad[3] = {NAN, 1, 0};
    CHECK(!turn_direction(none, 1, 1) && !turn_direction(bad, 1, 1) && near_to(none, 0, 0, 0));
    float point[3] = {10, 5, 2};  // ahead of the pivot (the direction runs back from it): turned right around it
    const float pivot[3] = {10, 15, 2};
    CHECK(turn_point(point, pivot, 1.5707963f, 0) && near_to(point, 0, 15, 2));
    // Two modes blending: each takes the whole turn; one new or idle for a while starts from now.
    TurnShares shares;
    float yaw = 9, pitch = 9;
    const auto takes = [&](uintptr_t mode, double total_yaw, double total_pitch, uint64_t now, float y, float p) {
        shares.take(mode, total_yaw, total_pitch, now, 150, yaw, pitch);
        return std::fabs(yaw - y) < 1e-6f && std::fabs(pitch - p) < 1e-6f;
    };
    CHECK(takes(0x1000, 5, 2, 1000, 0, 0) && takes(0x1000, 5.5, 1.75, 1010, 0.5f, -0.25f));
    CHECK(takes(0x2000, 5.5, 1.75, 1010, 0, 0));
    CHECK(takes(0x1000, 6, 2, 1020, 0.5f, 0.25f) && takes(0x2000, 6, 2, 1020, 0.5f, 0.25f));
    CHECK(takes(0x2000, 7, 2, 1030, 1, 0) && takes(0x1000, 8, 2, 1180, 0, 0) && takes(0x1000, 8.5, 2, 1190, 0.5f, 0));
    for (uintptr_t mode = 0x3000; mode < 0x3007; ++mode) CHECK(takes(mode, 9, 2, 1200, 0, 0));  // 0x1000 stays
    CHECK(takes(0x1000, 9, 2, 1210, 0.5f, 0) && takes(0x2000, 9, 2, 1210, 0, 0));
}

void run_profile_trigger_tests(int& checks, int& failed);
void run_trigger_trace_tests(int& checks, int& failed);
void run_update_rotation_x86_tests(int& checks, int& failed);  // update_rotation_x86_tests.cpp
void run_hooks_tests(int& checks, int& failed);  // hooks_tests.cpp
void run_gamebryo_tests(int& checks, int& failed);  // gamebryo_tests.cpp
void run_creation_tests(int& checks, int& failed);  // creation_tests.cpp

// RE Engine zoom compensation (re_zoom.hpp).
// Andromeda's camera: the pitch input shows in the view through a delay (updates at 30 Hz) and a spring.
struct MeaView {
    double gain, tau;
    int delay;
    double target = 0, view = 0;
    std::vector<double> past;
    float step(double input) {  // the view's pitch as the update that puts the input in reads it
        const float seen = float(view);
        target += gain * input;
        past.push_back(target);
        const double shown = int(past.size()) > delay ? past[past.size() - 1 - delay] : 0.0;
        view += (tau > 0 ? 1 - std::exp(-1.0 / 30 / tau) : 1.0) * (shown - view);
        return seen;
    }
};

void test_mea_pitch_sign() {
    // Shaken up and down at any speed, whatever the lag, a camera never reads as its opposite.
    for (const double gain : {1.0, -1.0})
        for (const double tau : {0.0, 0.05, 0.1})
            for (const int delay : {0, 1, 2})
                for (const double hz : {0.25, 0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 7.0})
                    for (const double degrees : {3.0, 8.0, 20.0}) {
                        fb::PitchSign sign;
                        MeaView camera{gain, tau, delay};
                        bool wrong = false;
                        for (int k = 0; k < 600; ++k) {
                            const auto at = [&](int i) { return degrees * std::sin(2 * 3.14159265358979 * hz * i / 30); };
                            const double input = at(k + 1) - at(k);
                            sign.update(float(input), camera.step(input), uint64_t(5000 + k * 100 / 3));
                            wrong = wrong || sign.relation() == (gain > 0 ? -1 : 1);
                        }
                        CHECK(!wrong);
                    }
    // An inverted camera (the scanner) is learned within half a second of tilting one way; so is one that comes back
    // at the address of an upright camera, after a pause.
    fb::PitchSign sign;
    uint64_t now = 5000;
    const auto tilt = [&](MeaView& camera, double input, int updates) {
        for (int k = 0; k < updates; ++k, now += 33) sign.update(float(input), camera.step(input), now);
    };
    MeaView upright{1, 0.05, 1}, scanner{-1, 0.05, 1};
    tilt(upright, 0.5, 15);
    CHECK(sign.relation() == 1);
    now += 2000;
    tilt(scanner, 0.5, 15);
    CHECK(sign.relation() == -1);
    // Stuck at the pitch limit the view doesn't move: nothing is unlearned.
    for (int k = 0; k < 90; ++k, now += 33) sign.update(1.0f, 60.0f, now);
    CHECK(sign.relation() == -1);
}

void test_mea_view_lead() {
    using fb::Turn;
    // Turning at any speed, the frame's own view plus the lead is the turn so far, whatever the fraction.
    fb::ViewLead lead;
    CHECK(!lead.lead(9, 10, 0.5f, {}));  // no tick known
    CHECK(!lead.taken(10));
    const auto total = [](double t) { return Turn{40 * t + 5 * std::sin(9 * t), 12 * std::sin(20 * t)}; };
    for (uint32_t id = 10; id < 60; ++id) {
        lead.tick(id, total(id / 30.0));
        if (id < 12) continue;
        for (const float fraction : {0.01f, 0.3f, 0.99f}) {
            const Turn a = total((id - 1) / 30.0), b = total(id / 30.0), now = total((id + fraction) / 30.0);
            const auto l = lead.lead(id - 1, id, fraction, now);
            CHECK(l && std::abs(a.yaw + fraction * (b.yaw - a.yaw) + l->yaw - now.yaw) < 1e-6 &&
                  std::abs(a.pitch + fraction * (b.pitch - a.pitch) + l->pitch - now.pitch) < 1e-6);
        }
    }
    // A menu: two camera updates per tick, for some ticks in a row; one uneven tick isn't one.
    fb::MenuPace pace;
    bool menu = false;
    for (uint32_t id = 100; id < 110; ++id) {
        menu = pace.update(id);
        if (id == 105) menu = pace.update(id);
        CHECK(!menu);
    }
    for (uint32_t id = 110; id < 116; ++id) pace.update(id), menu = pace.update(id);
    CHECK(menu);
    for (uint32_t id = 116; id < 122; ++id) menu = pace.update(id);
    CHECK(!menu);
    // The lead stops at the camera's pitch limits; a view outside them isn't pulled in.
    CHECK(fb::pitch_within(9, 58, -75, 60) == 2 && fb::pitch_within(9, 20, -75, 60) == 9);
    CHECK(fb::pitch_within(9, 61, -75, 60) == 0 && fb::pitch_within(-9, 61, -75, 60) == -9);
    CHECK(fb::pitch_within(-9, -70, -75, 60) == -5 && fb::pitch_within(-9, -76, -75, 60) == 0);
    // A camera that starts in tick 60 has the turn of tick 59's view.
    const auto taken = lead.taken(59);
    CHECK(taken && taken->yaw == total(59 / 30.0).yaw && taken->pitch == total(59 / 30.0).pitch);
    // At a fraction of exactly 0 the game shows the newest tick.
    const auto newest = lead.lead(58, 59, 0, total(59 / 30.0));
    CHECK(newest && std::abs(newest->yaw) < 1e-9 && std::abs(newest->pitch) < 1e-9);
    // Weapon out: the camera's yaw follows the body, 1 tick late walking and 2 standing, and starts and stops doing so; its pitch
    // never is late. Whatever the delay, the frame's own view plus the lead is the turn so far. The stick's turn, just as late,
    // isn't added.
    for (const bool with_stick : {false, true}) {
        fb::ViewLead body;
        const auto gyro = [](uint32_t id) { return Turn{300 * std::sin(id / 7.0), 25 * std::sin(id / 5.0)}; };
        const auto stick = [&](uint32_t id) { return with_stick ? 4.0 * id : 0.0; };
        const auto late = [](uint32_t id) { return id < 40 ? 0u : id < 80 ? 1u : id < 120 ? 2u : id < 160 ? 1u : 0u; };
        // Which update's yaw tick id's view shows, never going back to an older one.
        const auto shown = [&](uint32_t id) { return id - std::min(late(id), late(id - 1) + 1); };
        double worst = 0, worst_pitch = 0;
        for (uint32_t id = 20; id < 200; ++id) {
            body.tick(id, gyro(id), stick(id) - stick(id - 1));
            body.seen(id, fb::TickView{1, std::remainder(gyro(shown(id)).yaw + stick(shown(id)), 360.0)}, 2);
            body.seen(id, fb::TickView{1, 0}, 2);  // a second one for the same tick doesn't count
            if (id < 24) continue;
            for (const float fraction : {0.1f, 0.9f}) {
                const double yaw = std::lerp(gyro(shown(id - 1)).yaw, gyro(shown(id)).yaw, fraction);
                const double pitch = std::lerp(gyro(id - 1).pitch, gyro(id).pitch, fraction);
                const auto l = body.lead(id - 1, id, fraction, gyro(id));
                worst = l ? std::max(worst, std::abs(yaw + l->yaw - gyro(id).yaw)) : 999;
                worst_pitch = l ? std::max(worst_pitch, std::abs(pitch + l->pitch - gyro(id).pitch)) : 999;
            }
        }
        CHECK(worst < 0.7);  // a delay is only told apart once its turn differs by 0.3 degrees
        CHECK(worst_pitch < 1e-6);
    }
    // The point the view goes round moves with the character: between the two ticks like the view.
    {
        fb::ViewLead walk;
        CHECK(!walk.pivot(9, 10, 0.5f));
        walk.seen(10, fb::TickView{1, 0, {{1, 2, 3}}}, 0);
        walk.seen(11, fb::TickView{1, 0, {{2, 2, 5}}}, 0);
        const auto mid = walk.pivot(10, 11, 0.25f), newest_one = walk.pivot(10, 11, 0);
        CHECK(mid && (*mid)[0] == 1.25f && (*mid)[1] == 2 && (*mid)[2] == 3.5f);
        CHECK(newest_one && (*newest_one)[0] == 2);  // at exactly 0 the game shows the newest tick
        walk.seen(12, fb::TickView{2, 0, {{50, 2, 5}}}, 0);
        const auto other = walk.pivot(11, 12, 0.25f);
        CHECK(other && (*other)[0] == 50);  // another camera's point isn't mixed in
        walk.seen(13, std::nullopt, 0);
        CHECK(!walk.pivot(12, 13, 0.5f));
    }
    // The delay grows from 1 tick to 2 little by little while the turn speeds up (degrees per tick as recorded in game). A wrong
    // pick on the way doesn't last as long as the turn.
    {
        const double steps[] = {0.48, 1.35, 1.65, 1.73, 1.93, 2.57, 5.42, 8.49, 10.14, 7.83, 5.11, 2.76, 0.21};
        fb::ViewLead body;
        double given[64] = {}, worst = 0;
        for (uint32_t id = 1; id < 60; ++id) {
            given[id] = given[id - 1] + (id >= 30 && id < 43 ? steps[id - 30] : 0);
            body.tick(id, {given[id], 0});
            if (id < 4) continue;
            const double part = std::clamp((id - 31.0) / 8, 0.0, 1.0);  // of the second tick
            const double view = given[id - 1] * (1 - part) + given[id - 2] * part;
            body.seen(id, fb::TickView{1, view}, 2);
            const auto l = body.lead(id - 1, id, 1, {given[id], 0});
            if (id >= 30) worst = l ? std::max(worst, std::abs(view + l->yaw - given[id])) : 999;
        }
        CHECK(worst < 2);
    }
    // A camera that is never late stays so, whatever else turns its view; another camera's view isn't compared.
    fb::ViewLead plain;
    for (uint32_t id = 10; id < 30; ++id) {
        plain.tick(id, {5.0 * id, 0});
        plain.seen(id, fb::TickView{1, 0}, 0);
        CHECK(plain.late() == 0);
    }
    plain.tick(30, {150, 0});
    plain.seen(30, fb::TickView{2, 0}, 2);
    CHECK(plain.late() == 0);
    // Held still, nothing is left to add, a tick without an update included; long after the last one, nothing is known.
    const Turn still = total(59 / 30.0);
    const auto rest = lead.lead(59, 60, 0.5f, still);
    CHECK(rest && std::abs(rest->yaw) < 1e-9 && std::abs(rest->pitch) < 1e-9);
    CHECK(!lead.lead(80, 81, 0.5f, still));

    // The camera measured in game: 2.7 m behind and 0.25 m above the point it goes round. 14 degrees right and back.
    const float pivot[3] = {-148.426f, 513.594f, -617.547f};
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, pivot[0], pivot[1] + 0.25f, pivot[2] + 2.7f, 0};
    float start[16], shift[3];
    std::copy(m, m + 16, start);
    fb::turn_view(m, {14, 0}, pivot, shift);
    CHECK(m[8] < 0 && std::abs(m[8] + std::sin(14 * 3.14159265 / 180)) < 1e-5);  // back points left: the view went right
    CHECK(std::abs(m[12] - pivot[0] + 2.7 * std::sin(14 * 3.14159265 / 180)) < 1e-3 && std::abs(m[13] - start[13]) < 1e-3);
    fb::turn_view(m, {0, 10}, pivot, shift);
    CHECK(std::abs(-std::asin(m[9]) * 57.29578 - 10) < 1e-3);  // looks 10 degrees up
    CHECK(m[13] < start[13]);                                    // from lower down
    fb::turn_view(m, {0, -10}, pivot, shift);
    fb::turn_view(m, {-14, 0}, pivot, shift);
    for (int k = 0; k < 16; ++k) CHECK(std::abs(m[k] - start[k]) < 1e-3);
    // Without a pivot it turns where it stands.
    fb::turn_view(m, {5, 5}, nullptr, shift);
    CHECK(m[12] == start[12] || std::abs(m[12] - start[12]) < 1e-3);
    CHECK(shift[0] == 0 && shift[1] == 0 && shift[2] == 0);
}

void test_re_zoom() {
    using namespace gyro4all::re;
    SettledFov settled;
    CHECK(settled.update(68, 0, 250) == 0 && settled.update(68, 249, 250) == 0);  // not settled yet
    CHECK(settled.update(68.005, 250, 250) == 68);  // settled after the hold
    CHECK(settled.update(60, 260, 250) == 0 && settled.update(60, 500, 250) == 0);  // a change starts it again
    CHECK(settled.update(0, 900, 250) == 0 && settled.update(60, 901, 250) == 0);  // another camera starts it again

    // A wider view counts as unzoomed.
    // A lens: RE4's scope at 41 degrees looks like 30, and an unreadable FOV stays unreadable.
    CHECK(std::abs(through_lens(41, 1.39) - 30.1) < 0.1 && std::abs(through_lens(41, 1) - 41) < 1e-9);
    CHECK(through_lens(0, 1.39) == 0);

    CHECK(without_widening(70, 60) == 60 && without_widening(30, 60) == 30 && without_widening(70, 0) == 70);
}

int main() {
    test_re_zoom();
    test_mea_pitch_sign();
    test_mea_view_lead();
    test_godot_match();
    test_make_utf16();
    test_menu_chord();
    test_menu_chord_filter();
    test_slot_set_aside();
    test_private_vtable_foreign_hook();
    test_illusion_camera();
    test_fusion_camera();
    test_unreal_unzoomed_fov();
    CHECK(decima::is_hzd_remastered_executable(L"HorizonZeroDawnRemastered.exe"));
    CHECK(decima::is_hzd_remastered_executable(L"games\\HORIZONZERODAWNREMASTERED.EXE"));
    CHECK(!decima::is_hzd_remastered_executable(L"games/HorizonZeroDawn.exe"));
    CHECK(!decima::is_hzd_remastered_executable(L"HorizonZeroDawnRemastered.exe/Other.exe"));
    CHECK(!decima::is_hzd_remastered_executable(L"HorizonZeroDawnRemasteredLauncher.exe"));
#if defined(_M_X64)
    test_insomniac();
    test_naughty_dog();
    test_nms_camera();
#endif
    test_unity_pitch_state();
    test_unity_profile();
    test_unity_aim_check();
    test_unity_pitch_clamp();
    test_unity_probe_candidates();
    test_unity_zoom_reference_axis();
    test_unity_discovery();
#if defined(_M_X64)
    test_angle_hold();
#endif
    test_unity_quaternions();
    test_unity_legacy_keys();
    test_unity_turn_preserves_roll_and_levels();
    test_rewritten_helper();
    test_match_single_member();
    test_match_base_follows();
    test_match_fast_path();
    test_match_slow_path();
    test_match_scene_round_trip();
    test_match_single_rewrite_doesnt_switch();
    test_match_lagging_camera_follows();
    test_match_needs_enough_gyro_and_time();
    test_match_look_input_resets();
    test_match_cutscene();
    test_match_write_failed();
    test_match_carry_limit();
    test_match_members_change();
    test_match_pitch_limit();
    test_match_all_ignored_keeps_followed();
    test_match_pitch_carry_limit();
    test_fov_conversion();
    test_load_missing();
    test_load_views();
    test_load_active_list_views();
    test_load_direction_view();
    test_load_screen_point_view();
    test_load_function_view();
    test_update_rotation_shape();
    test_process_event_shape();
    test_add_view_new_file();
    test_add_view_yaw_only();
    test_pitch_rotation_keys();
    test_set_pitch_rotation();
    test_add_view_with_pitch();
    test_add_view_keeps_profile();
    test_add_view_legacy_profile();
    test_add_view_duplicate();
    test_add_view_reserved_ids();
    test_load_trailing_tab();
    test_add_view_property();
    test_add_view_rejects_empty();
    test_pause_conditions();
    test_split();
    test_stick_model();
    test_stick_fallback_not_when_writes_last();
    test_stick_fallback_not_at_pitch_limit();
    test_stick_fallback_starts_the_right_way();
    test_stick_fallback_game_steering();
    test_stick_fallback_ends_when_writes_last_again();
    test_stick_fallback_ends_on_another_camera();
    test_moment_log();
    test_stick_fallback_verdicts();
    test_stick_fallback_verdict_another_camera();
    test_state_diff();
    test_state_diff_view_fields();
    test_stick_fallback_gives_up_without_effect();
    test_stick_fallback_leaves_player_stick_alone();
    test_stick_fallback_forced();
    test_stick_fallback_blind();
    test_stick_fallback_learns_linear_axial();
    test_stick_fallback_learns_curved_radial_late();
    test_stick_fallback_learns_fast_axial();
    test_stick_fallback_learns_with_noise_and_recoil();
    test_stick_fallback_edge_acceleration();
    test_stick_fallback_high_frame_rate();
    test_stick_fallback_learns_inverted_pitch();
    test_stick_fallback_rejects_implausible();
    test_stick_fallback_learns_lag();
    test_stick_fallback_pitch_limit();
    test_stick_fallback_slow_aim();
    test_stick_fallback_restored_model();
    test_stick_fallback_keeps_saved_over_poor_fit();
    test_stick_fallback_keeps_saved_over_little_data();
    test_stick_fallback_no_learning_when_unlike();
    test_stick_fallback_default_model_any_game();
    test_stick_camera_deadzone();
    test_stick_camera_full_speed();
    test_stick_camera_diagonal();
    test_stick_camera_curve();
    test_stick_camera_edge_ramp();
    test_stick_camera_dt_cap();
    test_stick_camera_invert_y();
    test_pacer_steady_turn_even();
    test_pacer_variable_frames();
    test_pacer_stop_keeps_total_no_step_back();
    test_pacer_reverse();
    test_pacer_burst_passthrough_and_off();
    test_pacer_stall_at_once();
    test_pacer_spread_turn_no_jump();
    test_pacer_fixed_delay();
    test_zoom_scale();
    test_zoom_hold();
    test_zoom_strength();
    test_zoom_levels_basic();
    test_zoom_levels_remember();
    test_zoom_ramp();
    test_surface_turn_floor();
    test_surface_turn_wall();
    test_surface_turn_pitch_limit();
    test_surface_turn_straight_up_a_wall();
    test_xinput_path();
    run_profile_trigger_tests(g_checks, g_failed);
    run_trigger_trace_tests(g_checks, g_failed);
    run_update_rotation_x86_tests(g_checks, g_failed);
    run_hooks_tests(g_checks, g_failed);
    run_gamebryo_tests(g_checks, g_failed);
    run_creation_tests(g_checks, g_failed);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}

