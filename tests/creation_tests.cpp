// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "creation_look.hpp"
#include "fov.hpp"

#include <cmath>
#include <cstdio>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

// Fallout 4's look (engines/creation/creation_look.hpp): the gyro's turn with the game's limits, which angles each camera
// turns, the code patterns' operands and the exe names.
void run_creation_tests(int& checks, int& failed) {
    using namespace gyro4all::creation;
    const auto check = [&](bool ok, const char* what) {
        ++checks;
        if (!ok) {
            ++failed;
            std::printf("  FAILED creation: %s\n", what);
        }
    };
    const auto near_to = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    constexpr double kPi = std::numbers::pi;
    constexpr Limits body{.up = 80 * kRadian, .down = 80 * kRadian};
    constexpr Limits orbit{.up = 80 * kRadian, .down = 80 * kRadian, .from = -kPi};
    constexpr Limits head{.up = 80 * kRadian, .down = 40 * kRadian, .side = 90 * kRadian};

    // Pitch up is negative in the game, yaw right positive.
    Look after = turned({0.1, 1}, 5, 10, body);
    check(near_to(after.pitch, 0.1 - 5 * kRadian) && near_to(after.yaw, 1 + 10 * kRadian), "turn");
    after = turned({0.1, 1}, 0, 0, body);
    check(after.pitch == 0.1 && after.yaw == 1, "no turn changes nothing");

    // The player's heading stays in 0 to 2 pi, the orbit's yaw in -pi to pi.
    check(near_to(turned({0, 0.05}, 0, -10, body).yaw, 0.05 - 10 * kRadian + 2 * kPi), "heading wraps below 0");
    check(near_to(turned({0, 6.25}, 0, 10, body).yaw, 6.25 + 10 * kRadian - 2 * kPi), "heading wraps past 2 pi");
    check(near_to(turned({0, -3.1}, 0, -10, orbit).yaw, -3.1 - 10 * kRadian + 2 * kPi), "orbit wraps below -pi");
    check(near_to(turned({0, 3.1}, 0, 10, orbit).yaw, 3.1 + 10 * kRadian - 2 * kPi), "orbit wraps past pi");
    check(near_to(turned({0, 0}, 0, -5, orbit).yaw, -5 * kRadian), "orbit crosses 0");

    // The limits, seated ones too; a view past one isn't pulled back and can leave it.
    check(turned({1.3, 1}, -30, 0, body).pitch == body.down && turned({-1.3, 1}, 30, 0, body).pitch == -body.up, "pitch limits");
    after = turned({0.6, 1.5}, -30, 20, head);
    check(after.pitch == head.down && after.yaw == head.side, "head limits");
    check(turned({0, -1.5}, 0, -20, head).yaw == -head.side, "head limit on the left");
    check(turned({1.2, 0}, -5, 0, head).pitch == 1.2 && near_to(turned({1.2, 0}, 5, 0, head).pitch, 1.2 - 5 * kRadian),
          "past the limit: not pulled back, can leave");

    // A mounted gun's sums at their ends are the ends of its view.
    constexpr Limits gun = gun_limits(0.5, 0.5);
    check(near_to(gun.side, 75 * kRadian) && near_to(gun.up, 49 * kRadian) && near_to(gun.down, 91 * kRadian), "mounted gun's limits");
    after = turned({kGunRange.middle, 0}, 10, -200, gun);
    check(near_to((after.pitch - kGunRange.middle) / kGunRange.pitch, -10.0 / 140) && near_to(after.yaw / kGunRange.yaw, -0.5),
          "mounted gun: up and left lower the sums");

    // trim: what the view can take, exact when nothing stops it.
    double pitch = -5, yaw = 10;
    trim({body.down - 2 * kRadian, 6.25}, pitch, yaw, body);
    check(near_to(pitch, -2) && yaw == 10, "trim at the pitch limit, yaw across 2 pi");
    pitch = 3, yaw = -0.125;
    trim({0, 1}, pitch, yaw, body);
    check(pitch == 3 && yaw == -0.125, "trim leaves a free turn alone");
    pitch = 0, yaw = 10;
    trim({0, head.side - 3 * kRadian}, pitch, yaw, head);
    check(near_to(yaw, 3), "trim at the head's side limit");

    // Which angles each camera turns.
    const auto mode = [](Scene s) { return choose(s).mode; };
    check(mode({.camera = kFirstPerson}) == Mode::Body && mode({.camera = kThirdPerson}) == Mode::Body, "standing: the body");
    check(mode({.camera = kIronSights}) == Mode::Body && mode({.camera = kTransition}) == Mode::Body, "sights and change of camera");
    check(mode({.camera = kFirstPerson, .seat = kSeated}) == Mode::Head, "first person, seated: the head");
    check(mode({.camera = kFirstPerson, .head_only = true}) == Mode::Head, "first person, still body: the head");
    check(mode({.camera = kFirstPerson, .levelling = true}) == Mode::None, "first person, levelling: nothing");
    check(mode({.camera = kFirstPerson, .seat = kSeated, .levelling = true}) == Mode::None &&
              mode({.camera = kFirstPerson, .seat = kSeated, .levelling = true, .gun = true}) == Mode::Gun &&
              mode({.camera = kFirstPerson, .seat = 3, .levelling = true, .gun = true}) == Mode::None &&
              mode({.camera = kFirstPerson, .seat = kSeated, .gun = true}) == Mode::Head,
          "mounted gun: only seated, while its animation has the view");
    for (const uint32_t seat : {1u, 3u}) check(mode({.camera = kFirstPerson, .seat = seat}) == Mode::None, "sitting down: nothing");
    check(mode({.camera = kThirdPerson, .free_look = true}) == Mode::Orbit, "third person, standing still: the orbit");
    check(mode({.camera = kFurniture, .seat = kSeated, .free_look = true}) == Mode::Orbit, "third person, seated: the orbit");
    check(mode({.camera = kFurniture, .seat = kSeated}) == Mode::None && mode({.camera = kThirdPerson, .seat = kSeated}) == Mode::None,
          "third person, seated without the orbit: nothing");
    check(mode({.camera = kThirdPerson, .free_look = true, .scripted = true}) == Mode::None, "third person, scripted: nothing");
    for (const uint32_t camera : {1u, 2u, 3u, 6u, 7u, 10u, 11u, 12u, 13u}) {
        const Choice c = choose({.camera = camera});
        check(c.mode == Mode::None && *c.name, "the other cameras: nothing, with a reason");
    }

    check(seated_limit(Mode::Head, kStanding) && seated_limit(Mode::Orbit, kSeated) && seated_limit(Mode::Orbit, 3) &&
              !seated_limit(Mode::Orbit, kStanding) && !seated_limit(Mode::Body, kStanding),
          "seated limit looking down");

    // The controls' block doesn't count with the sights up (the scope's menu sets it).
    check(!blocked(0, 0) && blocked(1, 0) && blocked(1, 0x1C000) && !blocked(1, 0x18000) && !blocked(1, 0x20000 | 1u << 18),
          "blocked controls");

    // Every pattern: whole bytes, the first one fixed, and each operand on four free bytes after a fixed one.
    const auto bytes = [](const char* text) {
        std::istringstream in(text);
        return std::vector<std::string>{std::istream_iterator<std::string>(in), {}};
    };
    const auto operand_ok = [&](const char* pattern, int at) {
        const auto list = bytes(pattern);
        bool ok = at > 0 && size_t(at) + 4 <= list.size() && list[at - 1] != "??";
        for (int i = 0; ok && i < 4; ++i) ok = list[at + i] == "??";
        return ok;
    };
    const auto whole = [&](const char* pattern) {
        const auto list = bytes(pattern);
        bool ok = list.size() >= 8 && list[0] != "??";
        for (const std::string& b : list) ok = ok && b.size() == 2;
        return ok;
    };
    for (const Code* c : {&kMenus, &kGates, &kYaw, &kKnock, &kPitch, &kPitchLimits, &kThirdLook, &kOrbit, &kHeadGates, &kHead,
                          &kHeadSide, &kSeatedDown, &kSeat, &kEnabled, &kCell, &kFov, &kBaseFov, &kGunYaw, &kGunPitch, &kAnimation,
                          &kChannels, &kVariables, &kVariable})
        check(whole(c->pattern) && (c->operand < 0 || operand_ok(c->pattern, c->operand)), c->what);
    for (const int at : {kGatesCamera, kGatesFilm, kGatesPipboy}) check(operand_ok(kGates.pattern, at), "gates' operands");
    check(operand_ok(kPitchLimits.pattern, kPitchLimitsUp) && operand_ok(kHeadSide.pattern, kHeadSideOther) &&
              operand_ok(kFov.pattern, kFovScene),
          "second operands");
    const auto call_ok = [&](const char* pattern, int at) { return bytes(pattern)[at] == "E8"; };
    for (const int at : {kCallNoControl, kCallScripted, kCallCameraState, kCallProcess, kCallHeld})
        check(call_ok(kGates.pattern, at) && operand_ok(kGates.pattern, at + 1), "gates' calls");
    check(call_ok(kYaw.pattern, kCallYaw) && call_ok(kHeadGates.pattern, kCallHeadOnly) && call_ok(kFov.pattern, kFovCall) &&
              call_ok(kProcessCode, kCallProcessFlag),
          "the other calls");
    for (const char* code : {kNoControlCode, kScriptedCode, kCameraStateCode, kProcessCode, kProcessFlagCode, kHeldCode, kYawCode,
                             kHeadOnlyCode})
        check(whole(code), "called functions");

    // The game's 80 degrees at 16:9 are 50.5 vertical.
    check(std::abs(gyro4all::fov::vertical_from_horizontal(80, kFovAspect) - 50.53) < 0.01, "vertical FOV");

    check(is_game_exe(L"C:\\Games\\Fallout 4\\Fallout4.exe") && is_game_exe(L"fallout4.EXE"), "game exe");
    check(!is_game_exe(L"C:\\Fallout4.exe\\Fallout4VR.exe") && !is_game_exe(L"Fallout4Launcher.exe") && !is_game_exe(L"CreationKit.exe"),
          "other exes");
    check(is_launcher_exe(L"C:\\Games\\fallout4launcher.exe") && !is_launcher_exe(L"Fallout4.exe"), "launcher");
}
