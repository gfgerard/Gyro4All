# AGENTS.md

This file provides guidance to AI code agents when working with code in this repository.

## Project

Gyro4All (formerly GyroUE; renamed in 0.9.0) is a gyro-aiming mod for PC games on many engines (Unreal, Unity, Godot, RE Engine,
REDengine and others, one folder each in `src/engines/`):
DualSense (and other SDL-supported pads) motion sensors turn the in-game camera, with no per-game code in the common
case. Older MODLOG entries and files from users still say GyroUE: Gyro4All migrates an old `GyroUE\` folder on its
first start and still reads `[GyroUE]` INI sections (`src/core/settings.cpp`). How it works today:
- gyro math and controller input come from **GyroLib** (https://github.com/lud-berthe/GyroLib, MIT;
  reviewed at v1.2.2, now pinned to **1.5.0** in `tools/gyrolib-sdk.sh`); we write the engine side;
- Gyro4All is a **standalone system-DLL proxy** (`winmm.dll`, which also exports all of `version.dll` and can
  be renamed to it) with its own reader for each engine. It needs no UE4SS: UE4SS was only the loader of
  the first prototype (MODLOG 2026-10-08) and is not used or shipped;
- Unreal: most games turn the camera through the reflected `PlayerController.ControlRotation`, so the generic
  view needs no profile;
- Unreal: per-game differences (custom cameras, vehicles, auto-recentering) go in small per-game INI profiles
  (`profiles/<exe stem>.ini`), not code. The camera probe (`Probe=1`) finds and writes them.
- The code is split into an engine-neutral **core** (`src/core/`: loader, hooks, GyroLib wiring, XInput
  translation, native pad handling, overlay, notices, settings, the per-frame host) and one **engine module**
  per game engine (`src/engines/<engine>/`), behind the `Engine` interface
  (`src/core/engine.hpp`). Only the modules know an engine. The modules of each build (x64, x86) are linked into its one
  `winmm.dll`; the engine is picked per game at startup (detection, or `Engine=` in `Gyro4All.ini`).

Read these first:
- `MODLOG.md`: the running journal and the source of truth for paths, versions, signatures, findings and
  next steps. Record every new finding there (exact class, function, property and offset names), and
  record dead ends too.
- `docs/ADVANCED.md`: how it works, the profile format, the camera probe ("Finding the camera of a new
  game") and the log reference.

## Finding the camera of a new game

Start with the engine's own route (reflection, the engine module's probe, `tools/<engine>/`). **As soon as that doesn't
find the camera** (no reflection, no known global, value searches that only turn up copies the game rewrites), switch to
`tools/camtrace/` before spending more time on whole-memory searches. First its sound-guided search (`guided.py`: about a
minute of cued moves, read-only, nothing saved to disk, no debugger) lists the view's copies and any stored angle,
direction or quaternion; write-test those. Only if every candidate is a copy the game rewrites, follow the writes back
with one-hit hardware breakpoints until a write sticks and the view follows (steps in its README). It found Metro Exodus's view in three breakpoints after hours of value searches had failed. Ask
the user before attaching the debugger and have them save first; never on games with anti-debugging (Themida, Denuvo):
there, use Gyro4All's own write watcher (`WriteWatch` in `Gyro4All.ini`, no debugger; camtrace README), which can also
follow the game's mouse or pad input forward (`r:ri+24`, `r:xi+c`) when the copies lead nowhere.
Order of the tools (camtrace README, "Which tool when"): static triage of the exe first (protection, imports, RTTI,
community tables; game closed), then `guided.py`, then read the code around a static address with `refs` and a
disassembler, and only then breakpoints, for what reading can't settle (virtual calls, heap objects, several
writers). The debugger can't search: it needs an address from `guided.py`. A write test is always the proof.
After finding the camera, remember to search for FOV data for zoom compensation feature.

## Ground rules

- Never commit or ship game files, extracted assets, decompiled output or GyroLib's build artifacts that
  we didn't build. A release ships only our own code (with MinHook linked in), GyroLib and their license
  notices (`Gyro4All\licenses\`).
- Ask before installing Gyro4All or any loader (e.g. UE4SS) into a game folder, editing game or registry
  settings, changing Steam Input settings, or deleting anything. Back up saves first with `um backup create`.
- Gyro4All is `GPL-3.0-or-later` with the additional permissions in `COPYING.md`. New source files start
  with the same three-line license header as the others. Only add third-party code whose license is compatible with
  GPLv3, with its notice in `docs/CREDITS.md`.
- Single-player / offline games without anti-cheat only (no EAC, BattlEye or kernel anti-cheat).
- Don't present untested behaviour as working. "Builds" is not "works in game"; verify in game and say
  which pad, connection (USB/BT) and Steam Input state it was tested with.
- Do not write local system paths, device hardware addresses, users or any sensitive information 
  into code comments nor *.md files
- Do not increase release version automatically. Ask for version to use if needed.

## Architecture

```
DualSense --HID--> SDL3 (inside gyrolib.dll)
          --> GyroLib: calibration, gravity fusion, gyro space, smoothing, curves, activation,
                       views (contexts), flick stick, settings panel
          --> gl_update(now, host_state, view) -> out.yaw_degrees / out.pitch_degrees
          --> Gyro4All (winmm.dll proxy), on the game thread once per frame (end of the message pump, or the engine's own hook):
              core (src/core/): GyroLib, gate (focus, pause, cursor, view), XInput / native pad, status
              engine module (src/engines/<engine>/, through Engine): the rest; for Unreal (unrealEngine/):
                engine  <- GUObjectArray / FNamePool found by shape, reflection layout detected at runtime
                scene   <- GEngine -> GameViewport -> World -> OwningGameInstance -> LocalPlayers[0]
                           -> PlayerController, Pawn, PlayerCameraManager (view target, POV)
                host    <- focus, WorldSettings pauser, bShowMouseCursor, no gameplay view (DefaultPawn)
                view    <- the profile view whose ViewTargetClass matches the view target, else the default
                apply   -> view rotation += delta, written in memory (default: PlayerController.ControlRotation;
                           profiles: another reflected rotator, raw offsets, or WorldRotation=1)
```

Key rules:
- All GyroLib calls on **one owner thread**, the game thread: the one that pumps window messages (`PeekMessageW` and
  `PeekMessageA` hooks, `dllmain.cpp`), or the one an engine module runs the frame on (`Engine::frame_source`).
  The `gl_context` is created lazily on the first frame (`core/host.cpp`, `start_gyro`), never in `DllMain`;
  `DllMain` only registers hooks and reads (or creates) `Gyro4All.ini` and the profile. Exception: the DX12
  panel's render calls run on Gyro4All's own render worker thread (`overlay.cpp`), because UE moves
  `Present` between threads.
- GyroLib output is already integrated degrees: don't multiply by dt.
- Rotations are written straight into memory as degrees: float rotators in UE4, double in UE5 (the
  property's element size says which). Not through `AddYawInput`/`AddPitchInput`: UE4 multiplies them by
  `InputYawScale` (2.5; pitch -2.5) and UE5 deprecated those scales.
- Every engine memory access is guarded (`core/mem.hpp`, used by `ue.cpp`): a bad pointer returns "not
  found" instead of crashing the game.
- `src/core/` never includes anything from `src/engines/` (its CMake target has no include path there).
  Engine-specific knowledge (class names, window classes, module naming, profile view sections, probes)
  goes through `Engine` or stays in the engine module.
- One Gyro4All per install folder (session mutex): other exes in that folder that load the proxy stay plain
  system-DLL proxies.
- Steam Input may hide the physical pad or add its own gyro-to-mouse: test with it off and on, and watch
  for doubled motion.

## Layout

- `src/`: the mod, MSVC x64 and x86 (32-bit games), CMake. `CMakeLists.txt` (the version, the `winmm` DLL target),
  `engine_registry.cpp` (the list of engine modules linked in), `engine_registry_x86.cpp` (the x86 build's: only modules
  ported to 32-bit games, each layout from the pointer size, never x64 offsets; the rest get `engines/generic/`, the gyro
  as right-stick input). Unreal (UE4) and Unity are in it with their camera probes; keep their code building for both.
- `src/core/`: engine-neutral (CMake object library `gyro_core`).
  - `dllmain.cpp`: entry point, engine selection and the per-frame `PeekMessageW` and `PeekMessageA` hooks. `proxy.cpp`/`proxy.def`:
    forwarding to the System32 DLL with the proxy's own name (`winmm.dll` or `version.dll`).
  - `engine.hpp`/`engine.cpp`: the `Engine` interface every engine module implements, and `select_engine`.
  - `host.cpp`: the per-frame logic: GyroLib, the gyro gate (focus, pause, cursor, view), XInput/native pad,
    zoom-compensation FOV reports, status line; calls the engine to read the scene and turn the view.
  - `fov.hpp`: the engine modules' shared vertical-FOV validation and horizontal-to-vertical conversion.
  - `unzoomed_fov.hpp`: the unzoomed FOV learnt from play, for cameras that don't tell it; header-only, unit-tested.
  - `settings.cpp`: `Gyro4All.ini` (created with the defaults) and the profile's `[Gyro4All]` overrides.
  - `hooks.cpp`: import-table hooks (regular and delay-load) on the game modules (exe plus the game's own
    DLLs of modular builds, prefix from the engine); inline MinHook hooks for protected exes.
  - `mem.cpp`: guarded memory reads/writes and the game modules' writable sections. `util.hpp`.
  - `pitch_stop.hpp`: learns where the game stops the view's pitch (UE2's and UE3's `limit_turn`); header-only.
  - `camera_match.hpp`: which of several rotations of one camera the gyro turns (Unreal's `Match=Camera` views);
    header-only, unit-tested.
  - `xinput.cpp`: the SDL controller shown to the game as XInput. `nativepad.cpp`: the game's own
    PlayStation pad access (Sony's pad library), for `XInput=2` and native flick stick.
  - `overlay.cpp`: the hooks that draw the settings panel: GyroLib's own in DX12, `gyro4all.dll` (`src/panel/`) in the rest. `notify.cpp`: on-screen notices (GDI); their texts in the panel's
    languages are in `notice_text.hpp` (one row per notice, `notice::text<Id>(args)`), never a literal in `notify::show`. `deps.cpp`:
    Visual C++ runtime check before loading GyroLib. `log.cpp`, `perf.cpp`.
- `src/panel/`: `gyro4all.dll`, loaded by `winmm.dll` when the panel is on: GyroLib's panel in DX9, DX10, DX11, Vulkan and
  OpenGL games, and Gyro4All's own settings window (`settings_ui.cpp`, texts in `settings_text.hpp`) in those and DX12.
- `src/engines/mgs4/`: Metal Gear Solid 4 (Master Collection), Konami's own engine (object library `gyro_mgs4`): the two
  aiming cameras' functions hooked through their RTTI vtables (`PL_PLG_CAM_TPS` slot 11, `PL_SUBCAM_NORMAL` slot 4),
  the gyro added to their angles. SteamStub exe: hooked on the first gyro frame.
- `src/engines/mgsv/`: Fox Engine, x64 (object library `gyro_mgsv`): Metal Gear Solid V: The Phantom Pain and Ground Zeroes. The gyro added to the
  camera's or gun's pitch and yaw before the game adds the look; cars and tanks have a view of their own; the gyro frame runs on a thread of its own.
  - The Phantom Pain: the player camera's look function hooked, and the mounted guns' state functions (found by code patterns).
  - Ground Zeroes: the look function its three player cameras share (found by a code pattern too), off in the iDroid and the pause menu. SteamStub exe:
    hooked once the game has a window.
- `src/engines/chrome/`: Chrome Engine, 32-bit (object library `gyro_chrome`, x86 build only): Call of Juarez: Gunslinger.
  `PlayerDI`'s update hooked through its RTTI vtable, the gyro added to its angles. Bound in Blood: `PlayerBeingCoJ2`'s update, its look direction rotated. Call of Juarez (2006): the
  game's Java player through JNI (`java_view.cpp`).
- `src/engines/gamebryo/`: Gamebryo, 32-bit (object library `gyro_gamebryo`, x86 build only): Fallout 3 and New Vegas. The player's angles, written
  directly; everything found by code patterns (`gamebryo_look.hpp`: patterns, fields and limits, no game access, unit-tested).
- `src/engines/creation/`: Creation Engine, x64 (object library `gyro_creation`): Fallout 4. The player's angles, or the camera state's own ones (seated,
  orbiting), written directly; found by code patterns (`creation_look.hpp`: patterns, fields, limits and which angles each camera turns, unit-tested).
- `src/engines/unrealEngine2/`: Unreal Engine 2 / 2.5, 32-bit (object library `gyro_unreal2`, x86 build only): BioShock
  Remastered. Reflection found at run time (`ue2tool.py`'s steps); the view is the controller's `Actor.Rotation`.
- `src/engines/unity/`: Unity Mono/IL2CPP through their exported runtime APIs (object library `gyro_unity`), resolved on
  the game thread, never in `DllMain`.
  - `unity_engine.cpp`: `UnityEngine`. The generic view is `Camera.main`'s world `Transform.rotation`; `[Unity]` profiles
    turn managed floats instead. Follow check, fixed-camera verdict, notices.
  - `unity_probe.cpp`: the camera probe (scan of the scripts' floats, correlation with the camera, live test, profile
    writing; F7 dump, `Probe=1`, `ProbeKey`, `AutoProbe`).
  - `unity_runtime.cpp`: the Mono and IL2CPP exports. `unity_path.cpp`: a profile's path to a value, type-checked.
  - `unity_profile.cpp`, `unity_aim.hpp`, `unity_candidates.hpp`, `unity_quat.hpp`: no game access, unit-tested.
- `src/engines/godot/`: Godot 4.1+ (object library `gyro_godot`, x64 only), through the GDExtension interface found in the exe
  (`godot_api.cpp`). `godot_search.cpp`: finds by itself which node rotations or script variables turn the active `Camera3D`
  and tests them live; `godot_engine.cpp`: the camera, the view, the `[Godot]` profile sections; `godot_match.hpp`: no game
  access, unit-tested.
- `src/engines/unrealEngine/`: the Unreal Engine module (object library `gyro_unreal`).
  - `ue_engine.cpp`: `UnrealEngine` (detection, scene, profile views, applying the turn, follow check).
  - `ue_probe.cpp`: the camera probe (automatic captures, F7/F8, probe key and AutoProbe during play, live test,
    profile writing and views learned during play).
  - `ue_profile.cpp`: the profile's views (read at start and on every file change) and the views the probe adds. No
    game memory access, unit-tested.
  - `ue.cpp`: Unreal memory layout and reflection, and the probe's snapshot/diff.
- Adding an engine: create `src/engines/<engine>/` with a class implementing `Engine` (`core/engine.hpp`) and an
  `Engine& <engine>::engine()` accessor, an object library in its `CMakeLists.txt`, then `add_subdirectory` and
  link it in `src/CMakeLists.txt` and add it to `src/engine_registry.cpp`.
- `profiles/`: per-game INI profiles, `<exe stem>.ini` (format in `docs/ADVANCED.md`, "Game profiles").
- `docs/`: user documentation, shipped in the release zip.
- `games/<Game>/`: per-game modding plan (look for MODDING_PLAN.md) notes and scripts (git-ignored).
- `third_party/`: the GyroLib SDKs, MinHook, ImGui and Vulkan-Headers (git-ignored; versions in `tools/fetch-deps.sh` and
  `tools/gyrolib-sdk.sh`).
- `tools/`: build, package, deploy, benchmark and test tools (see Tooling). Engine-specific debug and camera-finding
  tools go in `tools/<engine>/` (same names as `src/engines/`), each with a `README.md` of step-by-step instructions:
  `tools/reEngine/` (`tdbdump.py`, `camera_finder.lua`), `tools/unrealEngine/` and `tools/unity/` (the built-in camera probes),
  `tools/unrealEngine3/` (`ue3tool.py`: UE3 reflection, scene, snapshot diff and camera write test on a running game),
  `tools/unrealEngine2/` (`ue2tool.py`: the same for 32-bit UE2 / UE2.5 games),
  `tools/naughtyDog/` (`ndscan.py`: a Naughty Dog exe's camera vtables, Prepare slot, CameraManager handle and camera list,
  from its RTTI and function-name strings, game closed).
  `tools/genome/` (`shapes.py`: the Genome module's code shapes checked against a game build; `pe.py`: exports, named
  disassembly, references, a dump of a running game; `heapstates.py`: cued state search in the camera admin and the
  player's property sets; `phases.py` with `test-switches.patch`: synthetic-input tests).
  Engine-neutral: `tools/camtrace/` (`guided.py`: sound-cued read-only search for the view's copies and sources, the
  first step; `camtrace.py`: copies of the view at fixed addresses, write tests, one-hit
  hardware write breakpoints through cdb, code references and signatures).
- `src/manager/`: `Gyro4AllManager.exe`, the installer window shipped as its own zip. C#, Avalonia on .NET 10, one self-contained
  x64 exe for Windows and Wine/Proton (no WinUI 3, WinRT or icon fonts: they don't work there; `Core/Wine.cs` holds the differences); not part of the CMake build or of `winmm.dll`, never loaded by a game. Its version is read from `src/CMakeLists.txt`.
  - `Core/`: no window, unit-tested (`tests/manager/`, xunit). `Stores.cs` (finds the games), `ExeFinder.cs` (which exe, so
    which folder), `Catalog.cs` (GAMES.md's table and `games.json`), `Installer.cs`, `Online.cs` (notices, self-update),
    `Report.cs`, `ManagerSettings.cs`, `Presets.cs` (named copies of a game's settings), `GameSettings.cs` (the Gyro4All.ini form's settings and the menu key),
    `OldRuntime.cs` (a game's old `msvcp140*.dll`: same rule as `src/core/deps.cpp`, change both).
  - **A setting added to the in-game window (`src/panel/settings_ui.cpp`) goes into `GameSettings.All` too**: a test compares
    the keys, limits and defaults.
  - `texts.json`: its texts in the in-game panel's languages, by the English text (`{0}` for each value). In the code a text
    is `Tr("English")`, or `TrF($"... {value}")`; the markup is written in English (`Core/Texts.cs`). **A new or changed text
    needs its row there**: a test fails on a missing, unused or incomplete one, and on a text the panel
    (`src/panel/settings_text.hpp`) translates differently. A language added to the panel goes into `Texts.Languages` too.
  - `games.json`: the games that need something else than `winmm.dll` next to their exe (`version.dll`, `gyro4all.asi`, another
    folder). **Add a game's rule there when its GAMES.md notes ask for one**: a test checks the two against each other.
  - It reads GAMES.md's table from its payload: keep its five columns, and name each game's exe (and folder) in backticks.
  - `notes.json`: GAMES.md's status and notes in the same languages, by English sentence, each name in backticks a value
    (`{0}`; `Catalog.Sentences` splits them). **A new or changed sentence there needs its row**: a test fails on a missing or
    incomplete one. A sentence without a row shows in English.
  - `src/manager/online-notices.json`: notices shown once at start, read from `main` on GitHub, so a push there publishes them to
    every user. A list of `{"id", "title", "text", "url", "date", "until", "min_version", "max_version", "translations"}`; only `id` (never
    reused) and `title` are required, dates are `YYYY-MM-DD`. `text` takes **bold**, *italic*, lists and line breaks (`\n` or
    `<br/>`), nothing else of markdown (`Markdown.cs`). `translations` is `{"ru": {"title", "text"}}` by language code;
    a missing one shows in English. Give passing notices an `until` so the list doesn't grow.
  - `GYRO4ALL_MANAGER_DATA=<folder>`: another data folder instead of `%LOCALAPPDATA%\Gyro4AllManager`, for testing.
- `tests/`: unit tests of the parts that need no game (`profile_tests.cpp`, target `gyro4all_tests`, never shipped).
- `bench/`: benchmark method and results.
- `build/release/`: installable release zips, `Gyro4All-v<version>.zip` (git-ignored, like all of `build/`).
- In a game's `Binaries\Win64`: `winmm.dll` (or `version.dll`) and `Gyro4All\` with `gyrolib.dll`, `gyro4all.dll`,
  `profiles\`, `Gyro4All.ini` (mod settings) and `gyrolib.ini` (GyroLib settings), both created on first run,
  and the logs (`Gyro4All.log`, `Gyro4All-probe.log`).

## Tooling

- `um` (universal-modder CLI) is on PATH: `um scan "<game>"`, `um backup ...`, `um win ...` (launch,
  screenshot, drive the game), `um publish check`.
- Visual Studio 2026 Community (v18, MSVC 14.51, cl 19.51). VS's bundled `cmake` and `ninja` are on the
  user PATH. `cl`/`link` are not, because
  they also need `INCLUDE`/`LIB`: run them through `tools\vsdev.cmd`, which loads `vcvars64.bat` and then
  runs its arguments, e.g. `cmd //c 'tools\vsdev.cmd cl /nologo /EHsc foo.cpp'` from Git Bash.
  CMake with the default Visual Studio generator finds MSVC by itself; `-G Ninja` needs `vsdev.cmd`.
- Python 3.13 and uv are available for helper scripts. git is available; gh is not.
- Build Gyro4All: `bash tools/build-gyro4all.sh`. Build + unit tests: `bash tools/test-gyro4all.sh`. Build + release zip: `bash tools/package-gyro4all.sh` (see
  "Releases" below). Install into any UE game:
  `bash tools/deploy-gyro4all.sh "<game>\<Project>\Binaries\Win64" [remove]` (installs `winmm.dll`; prefix
  `PROXY=version.dll` to install under that name when `winmm.dll` doesn't load or another mod owns it; Gears of War:
  E-Day needs `version.dll`).
  Sensor test tool: `tools/gyroprobe` (`gyroprobe.exe [seconds]`, `--settings`).
  RE Engine type database (TDB 69/70/71/81/82/83) from a game exe, offline: `python -I tools/reEngine/tdbdump.py "<game>\<exe>" --type
  app.PlayerCamera [--methods]`, `--find <regex>` (types), `--field <regex>` (fields), `--all <out.txt>`.
  A method's code in the running game (TDB 71+, read-only): `uv run --with numpy --with capstone python -I
  tools/reEngine/methoddump.py "<game>\<exe>" --type <class> [--method <name>]`.
- Performance: `bench/BENCHMARKS.md` (method, results, optimisation analysis); tools `tools/bench.sh`
  (modes vanilla / mod / mod-nopanel, PresentMon capture with Ctrl+Shift+F9 marks, report).
- `bash tools/fetch-deps.sh` fills the git-ignored `third_party/` (MinHook 1.3.4, ImGui 1.92.9b,
  Vulkan-Headers 1.4.309) and keeps what is already there. MinHook is only used for protected exes (inline hooks). It
  then builds both GyroLib SDKs from source at the commit pinned in `tools/gyrolib-sdk.sh` (our fork until GyroLib ships
  its SDL fix): `tools/build-gyrolib-x64.sh`, and `tools/build-gyrolib-x86.sh` with the same patched SDL
  (`tools/gyrolib-x86/*.patch`: our Win32 fixes; GyroLib has no x86 SDK).
- Manager: `bash tools/build-manager.sh` runs its unit tests and builds it (needs the .NET SDK 10 or later). Its zip:
  `bash tools/package-manager.sh` after `package-only-gyro4all.sh` (x64, and x86 when built): packs
  `Gyro4AllManager.exe` with the release zips' files as `payload/x64` and `payload/x86`, and their list `payload/files.txt` (checked at start), into
  `build/release/Gyro4All-v<version>-manager.zip`.
- x86 (32-bit games): `ARCH=x86` before `build-gyro4all.sh`, `test-gyro4all.sh` or `package-only-gyro4all.sh`
  (`build/Gyro4All-x86`, zip `Gyro4All-v<version>-x86.zip`); `deploy-gyro4all.sh` picks x86 or x64 from the exe.
- To update GyroLib: bump `GYROLIB_VERSION` and `GYROLIB_COMMIT` (and `GYROLIB_REPO` if it moves) in
  `tools/gyrolib-sdk.sh`, run `tools/fetch-deps.sh`, rebuild, and redeploy (users keep their `gyrolib.ini`).
- CI (`.github/workflows/`): `build.yml` (reusable: fetch-deps, build, unit tests, package on `windows-2025`),
  `pr.yml` (every pull request to `main` and each push to one; publishes nothing), `release.yml` (manual) and
  `nightly.yml` (once a day, rolling `nightly` prerelease, skipped when the default branch hasn't changed). The runners
  build with their own Visual Studio, not the one on the dev PC.

## Releases

Every time you build a new version of Gyro4All, also produce its release zip:

1. Bump the version in `project(Gyro4All VERSION x.y.z ...)` in `src/CMakeLists.txt`. That is the
   only place it lives: the DLL's log line (`Gyro4All x.y.z in ...`) and the zip name both come from it.
   Never hard-code the version anywhere else.
2. Run `bash tools/package-gyro4all.sh`. It builds, checks that `winmm.dll` carries that exact version,
   and writes `build/release/Gyro4All-v<version>.zip` and `build/release/SHA256SUMS.txt` (its SHA256). Extract the zip into a game's
   `<Project>\Binaries\Win64` folder: `winmm.dll` plus `Gyro4All\` (`gyrolib.dll`, `gyro4all.dll`, all `profiles/`,
   `licenses/`, and `readme/` with `README.md` and `docs/` (`TROUBLESHOOTING.md`, `ADVANCED.md`, `CREDITS.md`, `GAMES.md`), as in the repository). It ships no `gyrolib.ini` or `Gyro4All.ini` (both created on first run), so users keep
   their settings when they update.
3. Record the new version and what changed in `MODLOG.md`.

The zip and `SHA256SUMS.txt` are the assets of the GitHub release tagged `v<version>`. Published releases come from
GitHub Actions: push the bumped version, run Actions > Release (it refuses a version whose tag exists), then review the
draft's notes and publish it on GitHub (that creates the tag). Commit, push and publish only when the user asks. Never put game files, extracted
assets or `gyrolib.ini`/`Gyro4All.ini`/logs into it; if the script's file list shows anything else, fix the script.
