// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "fov.hpp"
#include "gamebryo_look.hpp"

#include <cmath>
#include <cstdio>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

// Fallout 3's and New Vegas's look (engines/gamebryo/gamebryo_look.hpp): the gyro's turn with the games' limits, each
// game's layout, the code patterns' operands and the exe names.
void run_gamebryo_tests(int& checks, int& failed) {
    using namespace gyro4all::gamebryo;
    const auto check = [&](bool ok, const char* what) {
        ++checks;
        if (!ok) {
            ++failed;
            std::printf("  FAILED gamebryo: %s\n", what);
        }
    };
    const auto near_to = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    constexpr double kDown = 40 * kRadian;  // fSittingMaxLookingDown

    // Standing: pitch up is negative in the game, yaw right positive.
    Look look{.pitch = 0.1, .yaw = 1, .seat_yaw = 0, .seat = kStanding};
    Look after = turned(look, 5, 10, kDown);
    check(near_to(after.pitch, 0.1 - 5 * kRadian) && near_to(after.yaw, 1 + 10 * kRadian) && after.seat_yaw == 0, "standing turn");
    after = turned(look, 0, 0, kDown);
    check(after.pitch == look.pitch && after.yaw == look.yaw, "no turn changes nothing");

    // The yaw stays in 0 to 2 pi, both ways.
    look.yaw = 0.05;
    check(near_to(turned(look, 0, -10, kDown).yaw, 0.05 - 10 * kRadian + 2 * std::numbers::pi), "yaw wraps below 0");
    look.yaw = 6.25;
    check(near_to(turned(look, 0, 10, kDown).yaw, 6.25 + 10 * kRadian - 2 * std::numbers::pi), "yaw wraps past 2 pi");

    // The pitch stops at 89 degrees; standing, the seated limit doesn't count.
    look = {.pitch = 1.5, .yaw = 1};
    check(turned(look, -30, 0, kDown).pitch == kPitchLimit, "looking down stops");
    look.pitch = -1.5;
    check(turned(look, 30, 0, kDown).pitch == -kPitchLimit, "looking up stops");

    // Seated: the head turns, not the body, 90 degrees each way and 40 down.
    look = {.pitch = 0.6, .yaw = 2, .seat_yaw = 1.5, .seat = kSeated};
    after = turned(look, -30, 20, kDown);
    check(after.yaw == 2 && after.seat_yaw == kSeatYawLimit && after.pitch == kDown, "seated limits");
    look.seat_yaw = -1.5;
    check(turned(look, 0, -20, kDown).seat_yaw == -kSeatYawLimit, "seated limit on the left");

    // Sitting down or getting up: the pitch only.
    look = {.pitch = 0, .yaw = 2, .seat_yaw = 0.3, .seat = 2};
    after = turned(look, 5, 20, kDown);
    check(after.yaw == 2 && after.seat_yaw == 0.3 && near_to(after.pitch, -5 * kRadian), "sitting down takes no yaw");

    // A view past a limit isn't pulled back, and can still leave it.
    look = {.pitch = 1.0, .yaw = 2, .seat_yaw = 0, .seat = kSeated};
    check(turned(look, 0, 5, kDown).pitch == 1.0 && turned(look, -5, 0, kDown).pitch == 1.0, "past the limit: not pulled back");
    check(near_to(turned(look, 5, 0, kDown).pitch, 1.0 - 5 * kRadian), "past the limit: it can leave");

    // trim: what the view can take, exact when nothing stops it.
    look = {.pitch = kPitchLimit - 2 * kRadian, .yaw = 6.25};
    double pitch = -5, yaw = 10;
    trim(look, pitch, yaw, kDown);
    check(near_to(pitch, -2) && yaw == 10, "trim at the pitch limit, yaw across 2 pi");
    pitch = 3, yaw = -0.125;
    trim(look, pitch, yaw, kDown);
    check(pitch == 3 && yaw == -0.125, "trim leaves a free turn alone");
    look = {.pitch = 0, .yaw = 1, .seat_yaw = kSeatYawLimit - 3 * kRadian, .seat = kSeated};
    pitch = 0, yaw = 10;
    trim(look, pitch, yaw, kDown);
    check(near_to(yaw, 3), "trim at the seated yaw limit");
    look.seat = 3;
    yaw = 10;
    trim(look, pitch, yaw, kDown);
    check(yaw == 0, "trim: no yaw while getting up");

    // Every pattern: whole bytes, the first one fixed, and each operand on four free bytes.
    const auto bytes = [](const char* text) {
        std::istringstream in(text);
        std::vector<std::string> list{std::istream_iterator<std::string>(in), {}};
        return list;
    };
    const auto operand_ok = [&](const char* pattern, int at) {
        const auto list = bytes(pattern);
        bool ok = at > 0 && size_t(at) + 4 <= list.size() && list[at - 1] != "??";
        for (int i = 0; ok && i < 4; ++i) ok = list[at + i] == "??";
        return ok;
    };
    const auto check_code = [&](const Code& c) {
        const auto list = bytes(c.pattern);
        bool ok = list.size() >= 11 && list[0] != "??";
        for (const std::string& b : list) ok = ok && b.size() == 2;
        check(ok, c.what);
        check(c.operand < 0 || &c == &kControls || operand_ok(c.pattern, c.operand), c.what);
    };
    for (const Code* c : {&kPlayer, &kInterface, &kMode, &kOrbit, &kUnzoomedFov, &kControls}) check_code(*c);

    // Each game's patterns name the fields its layout says, and only that game's.
    const auto holds = [](const Code& c, uintptr_t field, int size) {
        std::string text;
        for (int i = 0; i < size; ++i) {
            char byte[8];
            std::snprintf(byte, sizeof byte, " %02X", unsigned(field >> (8 * i)) & 0xFF);
            text += byte;
        }
        return std::string(c.pattern).find(text) != std::string::npos;
    };
    for (const Layout* l : {&kFallout3, &kNewVegas}) {
        for (const Code* c : {&l->pitch_code, &l->yaw_code, &l->seat_code, &l->no_look_code, &l->world_fov_code}) check_code(*c);
        check(holds(l->pitch_code, (l->pitch << 24) | 0x46580F, 4), "pitch field");
        check(holds(l->yaw_code, (l->yaw << 24) | 0x46100F, 4), "yaw field");
        check(holds(l->seat_code, l->seat_yaw, 4) && holds(l->world_fov_code, l->world_fov, 4), "seated yaw and FOV fields");
        for (int i = 0; i < 4; ++i) check(holds(l->no_look_code, l->no_look + i, 4), "look disabled fields");
        const SeatCode seat{0x8B, 0x81, uint8_t(l->seat), uint8_t(l->seat >> 8), 0, 0, 0xC3};
        check(layout_of(seat) == l, "layout from the sit state's function");
    }
    check(!layout_of({0x8B, 0x81, 0xA0, 0x01, 0, 0, 0xC3}) && !layout_of({}), "another build's layout");
    check(operand_ok(kOrbit.pattern, kOrbitSecond), "orbit camera's second flag");

    // The game's 75 degrees at 4:3 are 59.8 vertical.
    check(std::abs(gyro4all::fov::vertical_from_horizontal(75, kFovAspect) - 59.84) < 0.01, "vertical FOV");

    // Exe names, in any folder (Steam's root, Epic's one per language).
    check(is_game_exe(L"C:\\Games\\Fallout 3 goty\\Fallout3.exe") && is_game_exe(L"fallout3.EXE"), "game exe");
    check(is_game_exe(L"C:\\Games\\Fallout New Vegas\\FalloutNV.exe"), "New Vegas exe");
    check(!is_game_exe(L"C:\\Fallout3.exe\\Fallout4.exe") && !is_game_exe(L"C:\\Games\\Fallout3.exe.bak"), "other exes");
    for (const wchar_t* name : {L"D:\\a\\FalloutLauncher.exe", L"D:\\a\\FalloutLauncherSteam.exe", L"D:\\a\\falloutlauncherepic.exe",
                                L"Fallout3Launcher.exe"})
        check(launched_exe(name) == kFallout3Exe && !is_game_exe(name), "Fallout 3's launcher");
    check(launched_exe(L"D:\\a\\FalloutNVLauncher.exe") == kNewVegasExe && !is_game_exe(L"FalloutNVLauncher.exe"),
          "New Vegas's launcher");
    for (const wchar_t* name : {L"D:\\a\\Fallout3.exe", L"D:\\a\\FalloutNV.exe", L"D:\\a\\Fallout4Launcher.exe", L"Launcher.exe"})
        check(launched_exe(name).empty(), "not a launcher of these games");
}
