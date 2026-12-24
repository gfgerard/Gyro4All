# Naughty Dog engine tools

Static triage of a Naughty Dog engine exe for Gyro4All's `NaughtyDog` module (`src/engines/naughtyDog/`), with the game
closed: what a new build's `Layout` (`naughty_dog_camera.hpp`) needs first. Made with UNCHARTED: Legacy of Thieves
Collection (`u4.exe`, `tll.exe`; MODLOG 2026-12-21). Research tool: never shipped, reads the exe only.

## `ndscan.py`

```bash
uv run --with pefile --with capstone python -I tools/naughtyDog/ndscan.py "<game folder>/u4.exe"
```

It prints:

- the PE timestamp and image size (the build check), the build date strings, whether `.text` looks encrypted and whether
  the exe has a SteamStub `.bind` section;
- the camera classes' vtables, from the RTTI (`.?AVCameraControlStrafe@@` and the others);
- `CameraControlStrafe::Prepare` and `CameraControlZoom::Prepare`: the functions that reference those profiler strings,
  their vtable slot and first 24 bytes (`free_code`, `aim_code`), and which other camera classes share the strafe camera's
  Prepare (the swimming cameras do; in UNCHARTED 4 the balance, free-rope, off-balance and knocked-down cameras too, which
  Gyro4All turns as the strafe camera: `strafe_like_vtables`);
- `CameraManager::Get`'s table of generation-checked manager handles (`manager_slot`, player 0 first, 16 bytes each);
- `CameraManager::GetCurrentCameraIncludingOverride`'s list walk: the list head in the manager, the camera object's
  generation and state offsets, and the states it skips (1 and 4: starting and ending).

Builds without RTTI or those strings (The Last of Us Part II) print "not found" for most of it: there, compare the code
with a build that has them (same class layout, same function shapes), as MODLOG 2026-12-20 did.

## What it doesn't find

The fields the gyro turns (the strafe camera's yaw lanes, pitch curves and accumulator; the zoom camera's directions and
pitch limits), the game timer, the FOV fields and the animated-stick camera's angles. Those come from reading the code
around them and are proved by a memory recording in play and a write test (`tools/camtrace/`, and MODLOG's Part I and
Part II entries for what each field looked like there).

## ndlive.py: the running game

`ndlive.py` reads (and for the tests writes) a running game's cameras through `ReadProcessMemory`, with the
manager, list head, generation and state from `ndscan.py` (defaults: `u4.exe`). Pass the exe's name, not its path.

```
uv run --with numpy python -I tools/naughtyDog/ndlive.py u4.exe cameras
uv run --with numpy python -I tools/naughtyDog/ndlive.py u4.exe watch --seconds 240
uv run --with numpy python -I tools/naughtyDog/ndlive.py u4.exe record out.npz [--zoom | --stick]
uv run python -I tools/naughtyDog/ndlive.py u4.exe write-test [--cls CameraControlEdge] [--pitch 0x4CC]
uv run python -I tools/naughtyDog/ndlive.py u4.exe zoom-test --vectors 0x750 [--axis pitch]
uv run python -I tools/naughtyDog/ndlive.py u4.exe float-test --floats 0x378,0x37c [--step 0.25]
```

- `cameras`: the camera list with each object's class (RTTI) and state, the current one marked.
- `watch`: that list each time it changes; F8 in the game prints a mark. Finds which camera holds the view when the gyro
  stops (read-only).
- `record`: the current camera's first 0x4000 bytes and the manager's first 0x400 at ~60 Hz, in phases the player starts
  with F8 (stick right, left, up, down...; `--stick`: the stick with the gyro on, then off). Compare the phases to find
  the fields the stick turns.
- `write-test`, `zoom-test`, `float-test`: write a candidate field a little each frame for 1.5 s each way, and print what
  the game kept. The view following on screen is the proof. They write game memory: save first.
