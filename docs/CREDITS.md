# Gyro4All: credits and third-party licenses

Gyro4All is released under the [GNU General Public License, version 3 or later](https://github.com/gfgerard/Gyro4All/blob/main/LICENSE.txt), with
[additional permissions](https://github.com/gfgerard/Gyro4All/blob/main/COPYING.md) for the games it is loaded into and for Microsoft's libraries.
The components below keep their own licenses.

## GyroLib

Gyro4All depends on and redistributes **[GyroLib](https://github.com/lud-berthe/GyroLib)**, which provides all controller input, gyro processing and the settings panel.

```text
MIT License

Copyright (c) 2026 GyroLib contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Components inside `gyrolib.dll`

`gyrolib.dll` embeds or compiles in the following components. Their full notices are taken unchanged from the
GyroLib SDK (`share/doc/GyroLib/licenses/`) and ship in every Gyro4All release under `Gyro4All/licenses/`:

| Component | License | Notice file |
|---|---|---|
| [SDL 3.4.16](https://github.com/libsdl-org/SDL) (altered build by GyroLib; the alteration notice ships as `SDL-CHANGES.md`, patches are in the GyroLib SDK under `share/doc/GyroLib/sdl-changes`) | zlib | `SDL.txt`, `SDL-CHANGES.md` |
| HIDAPI (vendored in SDL) | BSD-style | `HIDAPI-LICENSE.txt` |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.9b | MIT | `ImGui.txt` |
| [GamepadMotionHelpers](https://github.com/JibbSmart/GamepadMotionHelpers) by Julian "Jibb" Smart | MIT | `GamepadMotion.LICENSE` |
| ProggyClean / ProggyForever fonts | MIT | `FONTS-LICENSE.txt` |
| stb by Sean Barrett | MIT / public domain | `STB-LICENSE.txt` |
| GyroLib | MIT | `LICENSE` |

`gyro4all.dll` (the settings panel of DirectX 11, 10 and 9 games) links GyroLib's static panel with the same Dear ImGui
1.92.9b, plus ImGui's Win32, DX9, DX10 and DX11 backends from that release (MIT, the same `ImGui.txt` notice), and uses
the ProggyForever font (`FONTS-LICENSE.txt`).

Gyro4All's own license is included in the same folder as `Gyro4All-LICENSE.txt` (the GPL) and `Gyro4All-COPYING.md` (the
additional permissions). Gyro4All's proxy DLL (`winmm.dll`) statically links
[MinHook](https://github.com/TsudaKageyu/minhook) 1.3.4 (BSD-2-Clause, includes Hacker Disassembler Engine by
Vyacheslav Patkov); its notice ships as `MinHook-LICENSE.txt`.

GyroLib's own provenance record is `THIRD_PARTY.md` in its documentation (included in the SDK under
`share/doc/GyroLib/`). At runtime GyroLib
extracts its embedded `SDL3.dll` to `%LOCALAPPDATA%\GyroLib\runtime\<hash>\`, verifies it, and loads it from
there. It does not replace or touch a game's own SDL.

## RE Engine reference: REFramework

The RE Engine module reads the engine's type database, `via.Application`'s per-frame steps and the static singleton
slots with the data layouts documented by **[REFramework](https://github.com/praydog/REFramework)** by praydog
(MIT License). No REFramework code or binary is included. Games with Capcom's anti-tamper (see [Games](https://gfgerard.github.io/Gyro4All/GAMES.html)) need REFramework
installed next to Gyro4All.

## Max Payne 3: code from issue #63

The Max Payne 3 camera (`src/engines/rage/mp3_engine.cpp`) is ported from the notes and MIT-licensed source of the gyro mod
shared by @JJJJoey1996-bot in [issue #63](https://github.com/gfgerard/Gyro4All/issues/63).

## Glacier 2 reference: ZHMModSDK

The Glacier 2 module uses the data layouts documented by **[ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK)** by Orfeas
Zafeiris (GPL). No ZHMModSDK binary is included.

## Frostbite reference: Frosty Tool Suite

The Frostbite module (work in progress) reads the engine's TypeInfo data with the layouts used by the SDK generator of
**[Frosty Tool Suite](https://github.com/FrostyToolsuite/FrostyToolsuite)** and its Dead Space fork by
[RichardHafer](https://github.com/RichardHafer/FrostyToolsuite). No Frosty code or binary is included.

## Fox Engine references: PhantomRing, tpp-mod and MGS5VR

The Metal Gear Solid V module was found starting from addresses and data layouts documented by these projects. No code or
binary of theirs is included.

- **[PhantomRing](https://github.com/whp199/PhantomRing)** (MIT License): its research notes on the same version of The Phantom Pain,
  which also gather the findings of the two below.
- **[tpp-mod](https://github.com/alicealys/tpp-mod)** by alicealys (GPL version 3): the player's mouse update, from which the
  camera's look function was traced.
- **[MGS5VR](https://github.com/nikamigaming-create/MGS5VR)** (MIT License): the player camera object and its render camera;
  in Ground Zeroes, the state of the iDroid and of the pause menu.

## Components inside `Gyro4AllManager.exe`

The manager bundles [Avalonia](https://github.com/AvaloniaUI/Avalonia) (MIT, Copyright (c) AvaloniaUI OÜ),
[SkiaSharp and HarfBuzzSharp](https://github.com/mono/SkiaSharp) (MIT) with [Skia](https://skia.org) (BSD-3-Clause, Google) and
[HarfBuzz](https://github.com/harfbuzz/harfbuzz) (MIT), the [Inter](https://github.com/rsms/inter) font (SIL Open Font License 1.1)
and the [.NET runtime](https://github.com/dotnet/runtime) (MIT, Copyright (c) .NET Foundation and Contributors). They stay under
their own licenses, which the GPL doesn't change.

## Disclaimer

Gyro4All is an unofficial fan project. It is not affiliated with or endorsed by Epic Games, Capcom, Electronic Arts, Sony Interactive
Entertainment, Valve, or the developers and publishers of any game mentioned here. Unreal Engine, RE Engine, Resident Evil, Frostbite, Dead Space, DualSense,
PlayStation and Steam are trademarks of their respective owners; they are named only to describe compatibility.
No game files, assets or decompiled code are included in this repository or its releases. Use at your own
risk, in offline single-player games only.

Development is AI assisted (Claude Code + Open Code with Qwen3.8).
