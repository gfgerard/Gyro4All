# Unreal Engine 2 tools

`ue2tool.py` looks inside a running Unreal Engine 2 / 2.5 game (32-bit) for Gyro4All's `Unreal2` module
(`src/engines/unrealEngine2/`). It shows the game's objects, names and properties, the player's camera rotation and FOV,
and which fields change when a menu opens. It was made with BioShock Remastered (MODLOG 2026-11-26). These are research
tools: they are never shipped, and nothing here writes into a game's files.

| Command | What it does | Writes game memory |
|---|---|---|
| `find` | Finds and prints the reflection layout: GObjects, the UObject fields, the name table, the property fields | No |
| `objects` | Lists live objects (address, class, full name), filtered by regex | No |
| `props <Class>` | A class's own properties: offset, size, type, bool mask | No |
| `scene` | Viewport → controller, pawn, LevelInfo, view target; the rotations, the FOVs and the Pauser | No |
| `snap <out.pkl>` / `diff <a> <b>` | Snapshot of every object and the scene objects' bytes; what differs between two | No |
| `write-test` | Holds the controller's pitch up then down, then turns its yaw, so you see whether the camera follows | **Yes** |

Nothing is fixed per game. `find` locates these in the running game:
- GObjects: a 32-bit TArray of objects that hold their own index.
- UObject's Class: the field where the class `Class` points to itself.
- The name table, `FName::Names`, with the Name field and the entry's text offset and width (wide or ANSI). They are found
  together: the class `Class` must read "Class", and most other names must read as identifiers.
- Outer: the field through which `Core.Object.Matrix`'s planes reach `Matrix`.
- UProperty's Offset, ElementSize and ArrayDim, from those planes.
- UBoolProperty's bitmask and UStruct's SuperField.

The result is cached per process in `%TEMP%\ue2tool-<pid>.json`. `--refresh` searches again.

## Before you start

- The game must be running and in a level (not the main menu) for `scene`, `snap` and `write-test`.
- Python 3 on Windows (standard library only). From Git Bash:
  `python -I tools/unrealEngine2/ue2tool.py BioshockHD.exe find`.
- Back up the saves first (`um backup create`), especially before `write-test`.
- Single-player or offline games without anti-cheat only.
- Snapshots and other output stay outside the repository.
- BioShock sets `LevelInfo.Pauser` while its window is in the background, and then the game doesn't tick. Commands that
  need the game running (`write-test`, the snapshots of a state) must wait until the game is in front. `write-test`
  waits `--wait` seconds for that.

## 1. Find the layout: `find`

```bash
python -I tools/unrealEngine2/ue2tool.py BioshockHD.exe find
```

On BioShock Remastered it takes about 2 seconds. It prints:
- GObjects at `exe+0x139042C`.
- UObject `Index +0x4, Outer +0x1C, Name +0x28, Class +0x30`.
- Names at `exe+0x13904EC`, wide text at entry `+0x10`.
- UProperty `Offset +0x74`, the bool mask at `+0x9C`, SuperField `+0x40`.
- The offsets the module needs: `Player.Actor`, `Actor.Rotation`, `Controller.Pawn`, `Actor.Level`, `LevelInfo.Pauser`
  and `PlayerController.ViewTarget`.

Anything "not found" there, the module misses too. `FovAngle` lives in `Controller`, not `PlayerController`:
`props Controller` shows it.

## 2. Look around: `objects`, `props`

```bash
python -I tools/unrealEngine2/ue2tool.py BioshockHD.exe objects --class "Viewport|PlayerController$"
```

```bash
python -I tools/unrealEngine2/ue2tool.py BioshockHD.exe props PlayerController
```

`props` lists only the class's own properties. Inherited ones are under the parent's name (for example `props Actor`).

## 3. The camera: `scene`, then `write-test`

```bash
python -I tools/unrealEngine2/ue2tool.py BioshockHD.exe scene
```

```bash
python -I tools/unrealEngine2/ue2tool.py BioshockHD.exe write-test --wait 20
```

Put the game in front during the wait. The view must look up, then down, back, then turn right. If it does, the
module's `Controller.Rotation` route works for the game. If the values come back unchanged, the game rewrites them:
use `tools/camtrace/`.

## 4. Menus and pauses: `snap`, `diff`

Take one snapshot in play and one with the menu open (each with the game in front), then compare them:

```bash
python -I tools/unrealEngine2/ue2tool.py BioshockHD.exe diff play.pkl menu.pkl
```
