// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Fallout 4's look (Fallout4.exe 1.10.980): which angles the gyro turns in each camera, with the limits of the game's own
// code, and the code patterns that find them (MODLOG 2026-12-29). No game access, unit-tested (tests/creation_tests.cpp).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string_view>

namespace gyro4all::creation {

inline constexpr double kRadian = std::numbers::pi / 180;

// The two angles the gyro turns, radians: pitch down positive, yaw right positive. Which fields they are: Mode.
struct Look {
    double pitch = 0;
    double yaw = 0;
};

// How far a look goes, radians, all positive.
struct Limits {
    double up = 0;
    double down = 0;
    double side = 0;  // to each side; 0 = all the way round
    double from = 0;  // all the way round: the lowest yaw the game keeps, 0 (the player's heading) or -pi (the orbit's)
};

// An angle in [low, low + 2 pi).
inline double wrapped(double angle, double low) {
    constexpr double kTurn = 2 * std::numbers::pi;
    const double from_low = std::fmod(angle - low, kTurn);
    return low + (from_low < 0 ? from_low + kTurn : from_low);
}

// The look after a turn in degrees, in the gyro's senses (pitch up, yaw right). A view the game left past a limit isn't
// pulled back.
inline Look turned(Look look, double pitch_up, double yaw_right, const Limits& limits) {
    look.pitch = std::clamp(look.pitch - pitch_up * kRadian, std::min(-limits.up, look.pitch), std::max(limits.down, look.pitch));
    if (yaw_right == 0) return look;
    const double yaw = look.yaw + yaw_right * kRadian;
    look.yaw = limits.side > 0 ? std::clamp(yaw, std::min(-limits.side, look.yaw), std::max(limits.side, look.yaw))
                               : wrapped(yaw, limits.from);
    return look;
}

// The part of a turn the view can take (degrees, the gyro's senses).
inline void trim(const Look& look, double& pitch_up, double& yaw_right, const Limits& limits) {
    const Look after = turned(look, pitch_up, yaw_right, limits);
    // Only a turn that hits a limit is replaced: the rest keeps its exact value.
    if (const double got = (look.pitch - after.pitch) / kRadian; std::abs(got - pitch_up) > 1e-6) pitch_up = got;
    if (limits.side <= 0) return;
    if (const double got = (after.yaw - look.yaw) / kRadian; std::abs(got - yaw_right) > 1e-6) yaw_right = got;
}

// The player camera's states (the index in its table and the state's own id).
enum CameraId : uint32_t {
    kFirstPerson = 0,
    kAutoVanity = 1,
    kVats = 2,
    kFree = 3,
    kIronSights = 4,
    kTransition = 5,  // between first and third person
    kThirdPerson = 8,
    kFurniture = 9,
    kDialogue = 12,
    kCameraCount = 13,
};

// The player's sit state (2 bits); 1 and 3: sitting down, getting up.
inline constexpr uint32_t kStanding = 0, kSeated = 2;

struct Scene {
    uint32_t camera = 0;     // CameraId
    uint32_t seat = kStanding;
    bool head_only = false;  // the game keeps the body still: only the head turns
    bool levelling = false;  // first person: an animation has the camera, and its pitch goes into the player's
    bool gun = false;        // that animation is a mounted gun's, which follows the look
    bool free_look = false;  // third person: the camera orbits the player (standing still, weapon away)
    bool scripted = false;   // third person: the camera is moved by the game
};

// What the look turns.
enum class Mode {
    None,
    Body,   // the player's pitch and heading
    Orbit,  // the player's pitch, the third person camera's own yaw
    Head,   // the first person camera's own pitch and yaw, on top of a still body
    Gun,    // the look the game adds up for a mounted gun's animation, which turns the gun and the view
};

struct Choice {
    Mode mode = Mode::None;
    const char* name = "";  // the view, or why there is none
};

inline Choice choose(const Scene& s) {
    switch (s.camera) {
        case kFirstPerson:
            if (s.levelling)
                return s.gun && s.seat == kSeated ? Choice{Mode::Gun, "first person, mounted gun"}
                                                  : Choice{Mode::None, "an animation has the view"};
            if (s.seat == kSeated) return {Mode::Head, "first person, seated"};
            if (s.seat != kStanding) return {Mode::None, "sitting down or getting up"};
            return s.head_only ? Choice{Mode::Head, "first person, head only"} : Choice{Mode::Body, "first person"};
        case kIronSights:
        case kTransition:
            return s.seat == kStanding && !s.head_only ? Choice{Mode::Body, "first person"}
                                                       : Choice{Mode::None, "sitting down or getting up"};
        case kThirdPerson:
        case kFurniture:
            if (s.scripted) return {Mode::None, "scripted camera"};
            if (s.free_look) return {Mode::Orbit, "third person, orbiting the player"};
            return s.camera == kThirdPerson && s.seat == kStanding ? Choice{Mode::Body, "third person"}
                                                                   : Choice{Mode::None, "third person, seated"};
        case kAutoVanity: return {Mode::None, "idle camera"};
        case kVats: return {Mode::None, "V.A.T.S."};
        case kFree: return {Mode::None, "free camera"};
        case kDialogue: return {Mode::None, "dialogue camera"};
        default: return {Mode::None, "another camera"};
    }
}

// Looking down stops at the seated limit: the head's own look, and the player's pitch while seated (the function that adds to
// it puts it back there every frame, exe+0xBFD3C0).
inline bool seated_limit(Mode mode, uint32_t seat) { return mode == Mode::Head || seat >= kSeated; }

// A mounted gun (the vertibird's minigun): the game adds the look up in two sums, -0.5 to 0.5 (settings), and the gun's
// animation makes them the gun's and the view's angles. How far that animation turns, measured in game: 75 degrees to each
// side; 49 up and 91 down, level off the middle (within 1.5%: its lower half is a little shorter).
struct GunRange {
    double yaw = 150 * kRadian, pitch = 140 * kRadian;  // of a whole unit of each sum
    double middle = 21 * kRadian;                       // the pitch with its sum at 0
};
inline constexpr GunRange kGunRange;

inline constexpr Limits gun_limits(double yaw_most, double pitch_most) {
    return {.up = kGunRange.pitch * pitch_most - kGunRange.middle,
            .down = kGunRange.pitch * pitch_most + kGunRange.middle,
            .side = kGunRange.yaw * yaw_most};
}

// The code that shows where the exe keeps each thing (?? = any byte), so nothing is a fixed address: `operand` is where the
// pattern holds a global's distance from the end of the operand. Field offsets are bytes of the pattern: a build with
// another layout doesn't match.
struct Code {
    const char* what;
    const char* pattern;
    int operand;
};

// "Do the controls work now", the function every gate of the look is in: the interface's menu count, then...
inline constexpr Code kMenus{"menus", "48 8B 1D ?? ?? ?? ?? 83 BB E0 01 00 00 00 0F 87 ?? ?? ?? ?? 80 B9 51 02 00 00 00 74 18", 3};
// ...two flags of the player (each in a function), its lock (unless the camera is free), its life state, a flag of its AI
// process (in a function), a film, a flag of the interface (in a function), the Pip-Boy going up or down.
inline constexpr Code kGates{
    "controls",
    "48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 0F 85 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 0F 85 ?? ?? ?? ?? "
    "48 8B 0D ?? ?? ?? ?? 8B 81 34 01 00 00 C1 E8 15 A8 01 74 1C 48 8B 0D ?? ?? ?? ?? BA 03 00 00 00 E8 ?? ?? ?? ?? 84 C0 74 65 "
    "48 8B 0D ?? ?? ?? ?? F7 81 30 01 00 00 00 00 1E 00 75 52 E8 ?? ?? ?? ?? 84 C0 75 49 48 8B 05 ?? ?? ?? ?? 48 8B 48 18 48 85 "
    "C9 74 06 83 79 30 00 75 33 E8 ?? ?? ?? ?? 84 C0 75 2A 48 8B 05 ?? ?? ?? ?? 80 B8 C6 01 00 00 00 75 1A 80 B8 C7 01 00 00 00 "
    "75 11 83 B8 A8 01 00 00 00 75 08 B0 01",
    3};
inline constexpr int kGatesCamera = 0x3F, kGatesFilm = 0x70, kGatesPipboy = 0x8F;  // more operands
// Its calls, and what each function called starts with.
inline constexpr int kCallNoControl = 0x07, kCallScripted = 0x1B, kCallCameraState = 0x48, kCallProcess = 0x64, kCallHeld = 0x83;
inline constexpr const char* kNoControlCode = "0F B6 81 FE 0D 00 00 24 01 C3";
inline constexpr const char* kScriptedCode = "0F B6 81 FD 0D 00 00 C0 E8 07 C3";
inline constexpr const char* kCameraStateCode = "4C 8B 41 28 4D 85 C0 74 0F 8B C2 4C 3B 84 C1 E0 00 00 00";
inline constexpr const char* kProcessCode = "48 83 EC 28 48 8B 89 00 03 00 00 48 85 C9 74 10 E8";
inline constexpr int kCallProcessFlag = 0x10;  // in kProcessCode's function
inline constexpr const char* kProcessFlagCode = "48 8B 41 08 48 85 C0 74 0C 80 B8 B3 04 00 00 00";
inline constexpr const char* kHeldCode = "0F B6 05 ?? ?? ?? ?? C3";

// The player's heading (its virtual function +0x638): a call to the function that reads the yaw, plus an offset.
inline constexpr Code kYaw{"yaw", "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? F3 0F 58 83 C0 0B 00 00", -1};
inline constexpr uintptr_t kHeadingSlot = 0x638;
inline constexpr int kCallYaw = 0x09;
inline constexpr const char* kYawCode = "F3 0F 10 81 C8 00 00 00 C3";
// The heading doesn't change while the player is knocked down (but 7).
inline constexpr Code kKnock{"knocked down",
                             "8B 81 D0 02 00 00 C1 E8 04 A8 01 75 19 8B 81 30 01 00 00 A9 00 00 E0 01 74 ?? 25 00 00 E0 01 3D 00 "
                             "00 E0 00",
                             -1};
// Adds to the pitch: addss xmm8,[rcx+pitch].
inline constexpr Code kPitch{"pitch", "F3 44 0F 58 81 C0 00 00 00 48 85 C0 74 0A", -1};
// The same function's limits for the player: fPlayerMaxLookDown (the operand), then fPlayerMaxLookUp.
inline constexpr Code kPitchLimits{"pitch limits",
                                   "48 3B 1D ?? ?? ?? ?? 75 26 F3 0F 10 05 ?? ?? ?? ?? F3 41 0F 59 C1 0F 2F F0 77 11 F3 0F 10 05 ?? ?? "
                                   "?? ?? F3 41 0F 59 C1 F3 0F 5F C6",
                                   0x0D};
inline constexpr int kPitchLimitsUp = 0x1F;

// The third person camera takes the look unless the zoom is held (a byte of the controls) or the game moves it.
inline constexpr Code kThirdLook{"third person", "48 8B 05 ?? ?? ?? ?? 80 B8 8A 00 00 00 00 75 30 80 BF 2C 01 00 00 00 75 27", 3};
// Its own look, only while it orbits the player: cmp byte [rbx+orbiting],0; ...; mov [rbx+yaw],0
inline constexpr Code kOrbit{"orbit",
                             "80 BB 28 01 00 00 00 0F 29 74 24 20 F3 0F 10 35 ?? ?? ?? ?? 0F 84 ?? ?? ?? ?? 48 8B 4C 24 40 48 89 7C 24 30 "
                             "48 8B 01 FF 90 A8 08 00 00 84 C0 74 0A C7 83 C0 00 00 00 00 00 00 00",
                             -1};

// The first person camera's own look: only while seated or a flag of the player (in a function) says so, and looking is
// enabled (the operand: the enabled controls).
inline constexpr Code kHeadGates{"head gates",
                                 "80 B9 80 00 00 00 00 48 8B D9 0F 85 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 81 C1 28 01 00 00 48 8B 01 FF "
                                 "90 20 01 00 00 83 F8 03 74 14 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 48 8B 0D ?? "
                                 "?? ?? ?? BA 02 00 00 00",
                                 0x43};
inline constexpr int kCallHeadOnly = 0x33;
inline constexpr const char* kHeadOnlyCode = "0F B6 81 FE 0D 00 00 A8 01 75 ?? 80 B9 FD 0D 00 00 00 7C ?? A8 02";
// yaw += look x; pitch -= look y.
inline constexpr Code kHead{"head",
                            "F3 0F 59 40 4C F3 0F 58 43 60 F3 0F 11 43 60 48 8B 05 ?? ?? ?? ?? F3 0F 10 0D ?? ?? ?? ?? F3 0F 10 43 64 F3 "
                            "0F 59 48 50 F3 0F 5C C1 F3 0F 11 43 64",
                            -1};
// Its limits: fFirstPersonSittingAngleLimit unless another object holds a value; how far down.
inline constexpr Code kHeadSide{"head's side limit",
                                "F3 0F 10 3D ?? ?? ?? ?? BA ?? ?? 00 00 48 8B 0C C8 8B 04 0A 39 05 ?? ?? ?? ?? 0F 8F ?? ?? ?? ?? 48 8B 05 "
                                "?? ?? ?? ?? 48 85 C0 74 0D F3 0F 10 40 30",
                                4};
inline constexpr int kHeadSideOther = 0x23;
inline constexpr Code kSeatedDown{"seated look down", "F3 0F 10 0D ?? ?? ?? ?? F3 0F 59 0D ?? ?? ?? ?? F3 0F 10 53 64", 4};
// The sit state: bits 18 and 19 of the player's +0x134.
inline constexpr Code kSeat{"sit state", "8B 57 0C 44 0F B6 C0 C1 EA 12 83 E2 03", -1};
// A mounted gun's sums, each in its own object: while the graph variable pipboyUp (number 15) is set, sum += look x and
// sum -= look y, up to a setting (the operand); else 0.
inline constexpr Code kGunYaw{"mounted gun's yaw",
                              "BA 0F 00 00 00 49 8B F9 FF 90 88 00 00 00 80 7C 24 30 00 74 71 8B 87 34 01 00 00 F3 0F 10 05 ?? ?? ?? ?? 25 "
                              "00 C0 03 00 F3 0F 59 05 ?? ?? ?? ?? 2D 00 80 01 00 A9 FF 7F FF FF 75 08 F3 0F 59 05 ?? ?? ?? ?? 48 8B 05 ?? "
                              "?? ?? ?? F3 0F 59 40 4C F3 0F 58 03 F3 0F 11 03 F3 0F 10 0D ?? ?? ?? ??",
                              0x5C};
inline constexpr Code kGunPitch{"mounted gun's pitch",
                                "48 8B 05 ?? ?? ?? ?? F3 0F 10 13 F3 0F 59 40 50 F3 0F 5C D0 F3 0F 11 13 F3 0F 10 05 ?? ?? ?? ??", 0x1C};
inline constexpr const char* kGunYawClass = ".?AV?$BSTAnimationGraphDataChannel@VActor@@MVPlayerControllerXSumChannel@@@@";
inline constexpr const char* kGunPitchClass = ".?AV?$BSTAnimationGraphDataChannel@VActor@@MVPlayerControllerYSumChannel@@@@";
// The way to those objects and to the variable: from the player's AI process...
inline constexpr Code kAnimation{"animation", "48 8B 80 58 02 00 00 48 3B C1 74 38 48 85 C0 74 04 F0 FF 40 08", -1};
inline constexpr Code kChannels{"animation's inputs", "8B 47 20 85 C0 74 1F 48 8B 5F 10 48 8D 34 C3", -1};
inline constexpr Code kVariables{"animation's variables", "48 8B 41 08 48 85 C0 74 08 48 8B 80 60 02 00 00 C3", -1};
inline constexpr Code kVariable{"animation's variable", "48 8B 41 18 8B D2 48 8B 0C D0 48 85 C9 74 0C 83 39 00 0F 95 C0 41 88 00", -1};
// Whether controls are enabled: (forced & wanted) != 0 || (enabled & wanted) == wanted.
inline constexpr Code kEnabled{"enabled controls",
                               "8B 87 20 01 00 00 48 8B 6C 24 48 23 C6 0F 95 C2 85 C0 75 0D 8B 87 18 01 00 00 23 C6 3B C6", -1};
// Nothing moves the player outside a loaded cell (null in the main menu).
inline constexpr Code kCell{"cell", "48 8B 83 B8 00 00 00 48 85 C0 0F 84 ?? ?? ?? ?? 80 78 44 08", -1};

// The view's FOV: the camera's (the operand), stored in the world's scene every frame.
inline constexpr Code kFov{"FOV", "48 8B 0D ?? ?? ?? ?? 48 8B 1D ?? ?? ?? ?? E8 ?? ?? ?? ?? F3 0F 11 83 5C 01 00 00", 3};
inline constexpr int kFovScene = 0x0A, kFovCall = 0x0E;
// The camera's: the FOV of its state (first person's or the world's setting), plus the zoom.
inline constexpr Code kBaseFov{"unzoomed FOV",
                               "40 57 48 83 EC 30 80 B9 A9 01 00 00 00 48 8B F9 0F 29 74 24 20 F3 0F 10 B1 68 01 00 00", -1};

// The game's FOVs are horizontal for a 16:9 screen; other shapes keep the height (exe+0x206B400).
inline constexpr double kFovAspect = 16.0 / 9.0;

// Fields, as in the patterns above.
namespace field {
inline constexpr uintptr_t kMenuCount = 0x1E0;                                   // the interface: int
inline constexpr uintptr_t kZoomHeld = 0x8A, kBlocked = 0x251;                    // the controls: bytes
inline constexpr uintptr_t kForced = 0x120, kEnabled = 0x118;                    // the enabled controls: bits
inline constexpr uint32_t kLooking = 2;                                          // a bit of both
inline constexpr uintptr_t kPitch = 0xC0, kYaw = 0xC8, kCell = 0xB8;             // the player: float, float, pointer
inline constexpr uintptr_t kState = 0x130;                                       // the player: bits
inline constexpr uint32_t kLife = 0x1E0000, kKnocked = 0x1E00000, kKnockedCanTurn = 0xE00000;
inline constexpr uintptr_t kState2 = 0x134;                                      // the player: bits
inline constexpr uint32_t kLocked = 1u << 21;
inline constexpr int kSeatShift = 18;
inline constexpr uint32_t kGun = 0x3C000, kGunSighted = 0x18000, kGunSightedFiring = 0x20000;
inline constexpr uintptr_t kFlags = 0xDFD;                                       // the player: 2 bytes
inline constexpr uint16_t kNoControl = 0x0180, kHeadOnly = 0x0200;
inline constexpr uintptr_t kProcess = 0x300, kProcessData = 8, kProcessFlag = 0x4B3;  // the player: pointer, pointer, byte
inline constexpr uintptr_t kCellState = 0x44;                                    // the cell: byte
inline constexpr uint8_t kCellAttached = 8;
inline constexpr uintptr_t kFilm = 0x18, kFilmPlaying = 0x30;                    // the film player: pointer, int
inline constexpr uintptr_t kPipboyMoving = 0x1C6, kPipboyAnimation = 0x1A8;      // the Pip-Boy: 2 bytes, int
inline constexpr uintptr_t kCameraState = 0x28, kCameraStates = 0xE0, kBaseFov = 0x168;  // the camera: pointer, table, float
inline constexpr uintptr_t kStateId = 0x20;                                      // a camera state: int
inline constexpr uintptr_t kLevelling = 0x80, kHeadYaw = 0x60, kHeadPitch = 0x64;     // first person: byte, float, float
inline constexpr uintptr_t kAnimation = 0x258, kVariables = 0x260;               // the AI process's data: pointers
inline constexpr uintptr_t kChannels = 0x10, kChannelCount = 0x20;               // the animation: pointer to pointers, int
inline constexpr uintptr_t kGunSum = 0x20, kGunActor = 0x28;                     // a mounted gun's sum: float, the actor
inline constexpr uintptr_t kVariableList = 0x18, kGunVariable = 15 * 8;          // the variables: pointer to pointers to ints
inline constexpr uintptr_t kOrbiting = 0x128, kOrbitScripted = 0x12C, kOrbitYaw = 0xC0;  // third person: byte, byte, float
inline constexpr uintptr_t kSideLimit = 0x30;                                    // the object that replaces the setting: float
inline constexpr uintptr_t kFov = 0x15C;                                         // the world's scene: float
}  // namespace field

// The controls are blocked, though not while the scope's menu is open, which it only is with the sights up.
inline bool blocked(uint8_t flag, uint32_t state2) {
    const uint32_t gun = state2 & field::kGun;
    return flag != 0 && gun != field::kGunSighted && gun != field::kGunSightedFiring;
}

inline bool same_text(std::wstring_view a, std::wstring_view b) {
    return std::ranges::equal(a, b, [](wchar_t x, wchar_t y) {
        const auto lower = [](wchar_t c) { return c >= L'A' && c <= L'Z' ? wchar_t(c + 32) : c; };
        return lower(x) == lower(y);
    });
}

inline std::wstring_view file_name(std::wstring_view path) { return path.substr(path.find_last_of(L"\\/") + 1); }
inline bool is_game_exe(std::wstring_view path) { return same_text(file_name(path), L"Fallout4.exe"); }
// In the game's folder, so it loads this DLL too.
inline bool is_launcher_exe(std::wstring_view path) { return same_text(file_name(path), L"Fallout4Launcher.exe"); }

}  // namespace gyro4all::creation
