// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Fallout 3's player angles: how the gyro's turn goes into them, with the limits of the game's own look code (1.7.0.4,
// exe+0x4CE780, +0x49AB80; MODLOG 2026-12-29). No game access, unit-tested (tests/gamebryo_tests.cpp).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <string_view>

namespace gyro4all::gamebryo {

inline constexpr double kRadian = std::numbers::pi / 180;
inline constexpr double kPitchLimit = 1.55334;  // 89 degrees, the game's constant
inline constexpr double kSeatYawLimit = std::numbers::pi / 2;
inline constexpr uint32_t kStanding = 0, kSeated = 4;  // the player's sit state; the rest: sitting down, getting up, asleep

struct Look {
    double pitch = 0;     // radians, down positive
    double yaw = 0;       // radians, right positive, 0 to 2 pi: the body's heading
    double seat_yaw = 0;  // radians, right positive: the head's, on top of yaw, while seated
    uint32_t seat = kStanding;
};

// The look after a turn in degrees, in the gyro's senses (pitch up, yaw right). seated_down: how far down the view goes
// in any sit state but standing, radians (the game's fSittingMaxLookingDown). A view the game left past a limit isn't
// pulled back.
inline Look turned(Look look, double pitch_up, double yaw_right, double seated_down) {
    const double down = look.seat >= 1 && look.seat <= 5 ? std::min(seated_down, kPitchLimit) : kPitchLimit;
    look.pitch = std::clamp(look.pitch - pitch_up * kRadian, std::min(-kPitchLimit, look.pitch), std::max(down, look.pitch));
    if (look.seat == kSeated) {
        look.seat_yaw = std::clamp(look.seat_yaw + yaw_right * kRadian, std::min(-kSeatYawLimit, look.seat_yaw),
                                   std::max(kSeatYawLimit, look.seat_yaw));
    } else if (look.seat == kStanding && yaw_right != 0) {
        look.yaw = std::fmod(look.yaw + yaw_right * kRadian, 2 * std::numbers::pi);
        if (look.yaw < 0) look.yaw += 2 * std::numbers::pi;
    }
    return look;
}

// The part of a turn the view can take (degrees, the gyro's senses).
inline void trim(const Look& look, double& pitch_up, double& yaw_right, double seated_down) {
    const Look after = turned(look, pitch_up, yaw_right, seated_down);
    // Only a turn that hits a limit is replaced: the rest keeps its exact value.
    if (const double got = (look.pitch - after.pitch) / kRadian; std::abs(got - pitch_up) > 1e-6) pitch_up = got;
    if (look.seat == kSeated) {
        if (const double got = (after.seat_yaw - look.seat_yaw) / kRadian; std::abs(got - yaw_right) > 1e-6) yaw_right = got;
    } else if (look.seat != kStanding) {
        yaw_right = 0;
    }
}

// The code that shows where the exe keeps each thing (?? = any byte), so nothing is a fixed address. `operand` is where
// the pattern holds a global's address. Field offsets are bytes of the pattern: a build with another layout doesn't match.
struct Code {
    const char* what;
    const char* pattern;
    int operand;
};
// The frame's call to the look update: movss xmm0,[frame time]; push 0 (3); push ecx; mov ecx,[player]; ...; call
inline constexpr Code kPlayer{"player", "F3 0F 10 05 ?? ?? ?? ?? 6A 00 6A 00 6A 00 51 8B 0D ?? ?? ?? ?? F3 0F 11 04 24 E8", 17};
// "In any menu" (the script function MenuMode): the interface exists (its byte 0) and its mode (+0xC) isn't 1.
inline constexpr Code kInterface{"interface", "A1 ?? ?? ?? ?? 85 C0 74 0D 80 38 00 74 08 83 78 0C 01 0F 95 C0 C3", 1};
// The look update's start, which switches on the camera mode.
inline constexpr Code kMode{"camera mode", "55 8B EC 83 E4 F8 83 EC 78 A1 ?? ?? ?? ?? C6 44 24 05 00 56 57 8B F9 89 7C 24 30 83 F8 04", 10};
// Adds to the pitch: addss xmm0,[esi+20h]; ...; movss xmm0,[fSittingMaxLookingDown]
inline constexpr Code kPitch{"pitch",
                             "55 8B EC F3 0F 10 45 08 56 8B F1 F3 0F 58 46 20 8B 06 8B 80 00 01 00 00 F3 0F 11 45 08 FF D0 84 C0 "
                             "74 ?? 8B 06 8B CE FF 90 14 02 00 00 48 83 F8 04 77 ?? FF 24 85 ?? ?? ?? ?? F3 0F 10 05 ?? ?? ?? ??",
                             62};
// Reads the yaw: cmp byte [ebp+8],0; push esi; mov esi,ecx; movss xmm0,[esi+28h]
inline constexpr Code kYaw{"yaw", "80 7D 08 00 56 8B F1 F3 0F 10 46 28 F3 0F 11 45 F8 F3 0F 11 45 FC", -1};
// Adds to the seated yaw: the sit state (vtable +0x214) is 4; ...; addss xmm2,[edi+640h]
inline constexpr Code kSeat{"seated yaw", "8B 80 14 02 00 00 FF D0 83 F8 04 75 ?? F3 0F 10 54 24 30 F3 0F 58 97 40 06 00 00", -1};
// Any of the four bytes that stop the look.
inline constexpr Code kNoLook{"look disabled",
                              "80 B9 E5 06 00 00 00 75 1E 80 B9 E4 06 00 00 00 75 15 80 B9 E6 06 00 00 00 75 0C 80 B9 E7 06 00 "
                              "00 00 75 03 32 C0 C3",
                              -1};
// The look goes to the camera that orbits the player instead: either of two flags.
inline constexpr Code kOrbit{"orbit camera", "80 3D ?? ?? ?? ?? 00 D9 1D ?? ?? ?? ?? 75 0D 80 3D ?? ?? ?? ?? 00", 2};
inline constexpr int kOrbitSecond = 17;
// The camera takes the player's world FOV: movss xmm0,[eax+5D0h] (eax = the player).
inline constexpr Code kWorldFov{"world FOV",
                                "A1 ?? ?? ?? ?? 6A 00 6A 00 6A 00 C7 45 ?? 00 00 00 00 F3 0F 10 80 D0 05 00 00 51 8B 0D ?? ?? ?? ?? "
                                "F3 0F 11 04 24 E8",
                                1};
// The FOV update reads fDefaultWorldFOV first.
inline constexpr Code kUnzoomedFov{"unzoomed FOV",
                                   "F3 0F 10 05 ?? ?? ?? ?? A1 ?? ?? ?? ?? F3 0F 11 45 ?? F3 0F 10 05 ?? ?? ?? ?? F3 0F 11 45 ?? F3 "
                                   "0F 10 05 ?? ?? ?? ?? 8B 80 AC 00 00 00",
                                   4};

// The player's fields (float unless said), all in the patterns above but the last three.
inline constexpr uintptr_t kPitchField = 0x20, kYawField = 0x28, kSeatYawField = 0x640, kNoLookField = 0x6E4 /* 4 bytes */,
                           kWorldFovField = 0x5D0, kSeatField = 0x19C /* int */, kLifeField = 0xFC /* int, 0 = alive */,
                           kCellField = 0x3C /* pointer, null in the main menu */;
// The sit state's virtual function: mov eax,[ecx+19Ch]; ret
inline constexpr uintptr_t kSeatSlot = 0x214;
inline constexpr uint8_t kSeatCode[] = {0x8B, 0x81, 0x9C, 0x01, 0x00, 0x00, 0xC3};
inline constexpr uintptr_t kInterfaceMode = 0xC;
inline constexpr uint32_t kGameMode = 1;  // the interface's mode in play
inline constexpr uint32_t kPlayMode = 0;  // the camera mode in play (1 to 3: V.A.T.S.)

// The game's FOVs are horizontal for a 4:3 screen; wider screens keep the height (exe+0x735710).
inline constexpr double kFovAspect = 4.0 / 3.0;

inline bool same_text(std::wstring_view a, std::wstring_view b) {
    return std::ranges::equal(a, b, [](wchar_t x, wchar_t y) {
        const auto lower = [](wchar_t c) { return c >= L'A' && c <= L'Z' ? wchar_t(c + 32) : c; };
        return lower(x) == lower(y);
    });
}

inline std::wstring_view file_name(std::wstring_view path) { return path.substr(path.find_last_of(L"\\/") + 1); }

inline bool is_game_exe(std::wstring_view path) { return same_text(file_name(path), L"Fallout3.exe"); }

// The launcher next to the game: FalloutLauncher.exe, FalloutLauncherSteam.exe, FalloutLauncherEpic.exe. Whether the game
// is next to it is the caller's to check (New Vegas and Fallout 4 have launchers too, with other names).
inline bool is_launcher_exe(std::wstring_view path) {
    constexpr std::wstring_view kPrefix = L"FalloutLauncher", kAlso = L"Fallout3Launcher";
    const std::wstring_view name = file_name(path);
    return same_text(name.substr(0, kPrefix.size()), kPrefix) || same_text(name.substr(0, kAlso.size()), kAlso);
}

}  // namespace gyro4all::gamebryo
