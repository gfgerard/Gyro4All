# Gyro4All: advanced

This page is for the curious, for adding support for a new game, and for developers. You don't need it to play: the
[README](../README.md) covers installing and the everyday settings.

**On this page**

- [Features in detail](#features-in-detail): what each feature does, and the settings behind it.
- [Requirements and game notes](#requirements-and-game-notes): what Gyro4All needs, and technical notes on some games.
- [Game profiles](#game-profiles): the per-game INI files, and every key they can hold.
- [Finding the camera of a new game](#finding-the-camera-of-a-new-game): the camera probe, step by step.
- [Log reference](#log-reference): what the lines in `Gyro4All.log` mean.
- [How it works](#how-it-works), [Performance](#performance) and [Building from source](#building-from-source): for
  developers.

**Where things are.** Everything Gyro4All uses sits in the `Gyro4All` folder next to the game's exe:

| File | What it is |
|---|---|
| `Gyro4All.ini` | Gyro4All's settings, for every game in that folder. Created with the defaults on the first run (releases don't ship it, so updates keep your values). |
| `gyrolib.ini` | GyroLib's settings (sensitivity, smoothing, activation...): what the settings panel (`F10`) edits. Created on the first run. |
| `profiles\<exe name without .exe>.ini` | A game's profile. Its `[Gyro4All]` section overrides `Gyro4All.ini` for that game only. See [Game profiles](#game-profiles). |
| `Gyro4All.log` | The log: what Gyro4All found and did. See [Log reference](#log-reference). |
| `Gyro4All-probe.log` | The camera probe's results, when it ran. |

## Features in detail

### Installation and engines

- **Drop-in install:** one proxy `winmm.dll` (or `version.dll`) plus a `Gyro4All` folder next to the game's exe. No
  loader (UE4SS etc.) is needed.
- **One module per engine:** an engine-neutral core plus one module per game engine, picked at startup. The log's
  `engine:` line says which; `Engine=Unreal` or `Engine=RE` in `Gyro4All.ini` forces one. Unreal Engine 4/5, Capcom's RE
  Engine (since 1.0) and more engines since, among them Piranha Bytes' Genome (ELEX, ELEX II, Risen 3, Risen). The list
  is in [GAMES](https://gfgerard.github.io/Gyro4All/GAMES.html).
- **No per-game byte patterns:** in Unreal games, the engine's object list (`GUObjectArray`), its name table
  (`FNamePool`) and its reflection layout (`UStruct`/`FProperty`) are found at runtime by their shape and checked against
  known engine classes. This works on monolithic and modular builds (one DLL per engine module). In RE Engine games, the
  type database (TDB) is found by its header in the exe, and every class and field is looked up in it by name.

### Which camera the gyro turns

- **Unreal Engine:** the gyro's turn is added to `PlayerController.ControlRotation`, in real degrees (float rotators in
  UE4, double rotators in UE5). Most games need nothing more.
- **Unity** (Mono and IL2CPP): the gyro turns `Camera.main`'s world `Transform.rotation`, through the scripting
  runtime's exported API. `Time.timeScale`, `Cursor.visible` and the vertical `Camera.fieldOfView` tell Gyro4All about
  pause, the cursor and the zoom.
  - If the game keeps rebuilding that Transform, the [probe](#unity-games-the-automatic-search) looks for the value the
    game builds it from and writes it into a [`[Unity]` profile](#unity-camera-profiles). Until it finds one, the gyro
    goes to the game as right-stick input.
  - A camera that never answers look input (a fixed scene camera), or an orthographic one, is left alone.
- **Godot** (4.1 and later, 64-bit): the gyro turns the node rotations or script variables that turn the active `Camera3D`,
  found by an automatic search. Turn the camera with the stick or mouse and let it rest, twice or so: the search compares
  every node rotation and script variable before and after, tests the ones that followed with a 2 degree turn, and saves the
  result in the [`[Godot]` profile](#godot-camera-profiles). Until then the gyro goes to the game as right-stick input.
- **Custom cameras** (vehicle views, camera components, C++ camera state reached by raw offset) are described in a
  [game profile](#game-profiles).

### When the gyro is off

The gyro stops in menus, in pause, in the main menu, while the mouse cursor is shown, and when the game window loses
focus.

In Naughty Dog games, the pointer only stops the gyro when it is visible over the game window. If it stays on a
second monitor after Alt+Tab, the gyro can turn the camera again once the game has focus and you resume play.

### Automatic calibration

GyroLib calibrates the gyro by itself while you are in menus (its "menus only" mode), also in games whose gamepad menus
show no cursor. Engines that can't see the game's menus switch it to "any time".

With "any time", the panel's **"..."** button beside it (GyroLib 1.4.0) sets how far calibration may follow a bias that
wanders during play. Saved in `gyrolib.ini`:

| Panel name | `gyrolib.ini` key | Default (range) | Meaning |
|---|---|---|---|
| Active drift limit | `calibration.active_residual_limit_dps` | 0.15 deg/s (0-2) | The largest leftover drift it learns while the gyro is in use. Higher values follow a worn controller's wandering bias, but can absorb very slow turns. |
| Active calibration time | `calibration.active_time_constant_s` | 8 s (0.5-30, in 0.25 s steps) | How fast that correction is applied. Lower adapts faster; it still needs at least one second of stillness first (0.5-1 s since GyroLib 1.4.1). |
| Manual reference range | `calibration.manual_reference_limit_dps` | 0.5 deg/s (0-2) | How far it may move away from a finished manual calibration ("Recalibrate gyro"). |

### Slow-motion filters

Per view, under the panel's **Smoothing** expander (shown with Smoothing Off too):

| Panel name | `gyrolib.ini` key | Range | Meaning |
|---|---|---|---|
| Small movement stabilization | `context.<id>.gyro.tightening_dps` | 0-10 deg/s, 0 = off | Scales motion below that speed down. Works with Smoothing Off since GyroLib 1.4.0. |
| Gyro speed deadzone | `context.<id>.gyro.speed_deadzone_dps` | 0-10 deg/s, 0 = off | Stops the camera at or below that speed, like Steam Input's Gyro Speed Deadzone (GyroLib 1.4.0). |

### Trigger damping

Pulling a trigger to shoot jolts the controller, and the gyro turns that jolt into aim. Per view, under the panel's **Smoothing**
expander, shown while the controller reports its triggers:

| Panel name | `gyrolib.ini` key | Values | Meaning |
|---|---|---|---|
| Trigger damping | `context.<id>.gyro.trigger_damping` | 0 off (default), 1 left, 2 right, 3 either | The trigger that slows the gyro. |
| Damping timing | `context.<id>.gyro.trigger_damping_mode` | 0 while the trigger moves (default), 1 light press, 2 full press | 0 slows the gyro only while you press or release the trigger, so full-auto fire and aiming with a held trigger keep full speed. 1 and 2 work like Steam Input's Trigger Press Mouse Dampening: while the trigger is past 10% or 95%. |
| Damping amount | `context.<id>.gyro.trigger_damping_percent` | 0-100%, default 50 | How much the gyro slows. 100% stops it. |

In every mode the damping stays full for 60 ms after the last trigger movement or release, then fades out over 100 ms.
It doesn't change Steam Input's own mouse output (the "Steam Input mouse" row): Steam has its own trigger dampening for that.

### Settings panel (F10)

- **GyroLib's panel** (`F10` by default): sensitivity, activation button or trigger, invert axes, smoothing and more,
  saved to `gyrolib.ini`. Edits to `gyrolib.ini` are also reloaded live while the game runs
  (this drops an automatically learned calibration: rest the controller for a few seconds afterwards).
  - DX12 games get GyroLib's own DX12 overlay. DX11, DX10 and DX9 games get the same panel, drawn by
    `Gyro4All\gyro4all.dll` (see [The settings panel](#the-settings-panel)).
- **Gyro4All's own settings window:** a small "Gyro4All settings" button inside GyroLib's panel. Click it, or press
  L3+R3, to expand it. It then takes the place of GyroLib's panel, which closes while it is expanded and comes back when
  it folds, so only one of them follows the controller.
  - It edits live: the XInput emulation mode, native flick stick, stick camera and the zoom-compensation FOV. They are
    saved to `Gyro4All.ini`; a setting that needs a restart or a save says so.
  - It follows the language picked in GyroLib's panel (English, French, German, Spanish, Italian, Portuguese, Russian
    or Simplified Chinese).
  - The same window appears in the panel of non-DX12 games.

**What Gyro4All adds to GyroLib's features.** Some GyroLib features need the mod to hook the game in a specific way.
Gyro4All provides:

- **Menu state** (`GL_HOST_MENU_STATE`): Gyro4All tells GyroLib when the game is in a menu.
- **Flick stick:** it needs the game's own right stick hidden ("native right-stick suppression"). Gyro4All can do that:
  - while it shows the controller to the game as XInput;
  - while the game reads a PlayStation controller itself, through a known HID or Raw Input report layout
    (`NativeFlickStick`, applied on save). The right stick is checked against SDL whenever it moves; a mismatch
    withdraws the suppression;
  - while the selected controller is a real XInput controller that the game polls through `XInputGetState` (Steam
    Input's virtual pad, an Xbox pad): its right stick reads centred while the flick stick owns it. This doesn't work in
    games that use the Steam Input API, Windows.Gaming.Input or Raw Input, and a right stick that Steam maps to the
    mouse still moves the camera.
- **Long-press blocking** (`GL_HOST_LONG_PRESS_BLOCKING`): wherever Gyro4All can change the buttons the game reads (the
  controller shown as XInput, a real XInput controller, or the game's own PlayStation controller reports once their
  buttons were checked).
- **Recenter button** (`gl_set_recenter_step_callback`): registered from the start, so the main menu's panel shows it.
  - It stays while the active view's rotation can be read (any view: the generic `ControlRotation` or a profile's
    `Property=`/`Offsets=`). It is withdrawn in a view with `Recenter=0` or whose rotation can't be read. The log says
    `recenter: available in view N` / `unavailable in view N (...)`.
  - It moves the pitch to the view's `RecenterPitch=` (default 0), through the same writes as the gyro (all offsets,
    `WorldRotation`, `OnGyro=`). Custom cameras are best effort: their level may not be 0.
- No touchpad suppression (see [Current scope](../README.md#current-scope)).

### Xbox controller translation

A controller the game can't read (DualSense, Switch Pro, DirectInput pads, without Steam Input) is shown to the game as an
XInput (Xbox) controller, from the same SDL device GyroLib reads. This is automatic only when the game doesn't read
controllers itself. How Gyro4All decides: [Showing the controller as XInput](#showing-the-controller-as-xinput).

### Stick fallback

Some games undo the gyro's camera writes frame after frame: a scripted scene that rebuilds the camera from its own aim
(RE3's restricted aim), or a camera Gyro4All doesn't know. Then the gyro is given to the game as **right-stick input**
instead, until the game keeps the writes again or another camera takes over.

- It goes through the controller paths Gyro4All already handles: the game's DirectInput controllers, the controller it
  shows as XInput or a real XInput one, and the game's own PlayStation reports. Games that read the controller through
  Steam Input or their own SDL can't get it.
- Like Steam Input's "gyro to joystick camera", each frame it gives the stick deflection that turns the camera at the
  gyro's speed, from the gyro alone. A still gyro is a centred stick, so the camera can't drift.
- **It learns the game's stick by itself** while it runs: the dead zone (axial or radial), the response curve, the top
  speed, the sense (inverted look) on each axis, and how many frames late the game reads it. It compares the deflection
  it gives with what the camera does, leaving out your own stick, limits (looking straight up) and jumps. Before that (a
  few seconds of turning) it uses a default model.
- The learnt model is saved to the game's profile (`StickFallbackLearned=`), so the next session starts with it.
- Turns slower than the game's smallest stick speed go out as short pulses, so slow aiming isn't lost. Turns faster than
  the game's top stick speed are capped there.
- Your own right stick keeps working.

It needs no setting. Two settings exist, in `Gyro4All.ini` or the game's profile:

| Setting | Default | Meaning |
|---|---|---|
| `StickFallback` | 1 | `0` = the gyro never goes to the right stick (restart the game). For games whose writes always last, where the fallback would only start by mistake (the gyro pushed against the pitch limit, a scene that takes the camera over). Mass Effect 3's profile does this. |
| `StickFallbackTest` | 0 | `1` = for testing it in a game whose writes last: the fallback is forced on in the first minute of play and every other minute after, with a notice at each switch. |
| `MarkKey` | (none) | A key (`F1`..`F24`, optionally after `Ctrl+`, `Shift+`, `Alt+`), e.g. `F7`: press it where the gyro was lost or the stick fallback came in, and the log gets the last 4 seconds of the gyro's turns (`mark N:` lines). A beep confirms each press. |

### Stick camera

For games whose right-stick turn is too slow even at full deflection. With `StickCamera=1` (off by default), Gyro4All
turns the camera with the right stick itself, written in degrees like the gyro, so there is no speed cap. The game reads
a centred right stick. No mouse is emulated, so the game keeps its controller prompts and UI; the stick click (R3) still
works.

Set it in `Gyro4All.ini` or in a game's profile (`[Gyro4All]` section, which overrides `Gyro4All.ini`):

| Setting | Default | Meaning |
|---|---|---|
| `StickCamera` | 0 | 1 = the right stick turns the camera through Gyro4All (restart the game after changing it) |
| `StickSpeed` | 360 | Yaw at full deflection, degrees/s |
| `StickSpeedPitch` | 200 | Pitch at full deflection, degrees/s |
| `StickDeadzone` | 10 | Radial deadzone, % |
| `StickCurve` | 2.0 | Response exponent: 1 = linear, higher = finer near the centre |
| `StickEdge` | 90 | Deflection (%) past which the speed ramps up |
| `StickEdgeSpeed` | 720 | Yaw after the ramp, degrees/s (pitch scaled alike) |
| `StickEdgeRamp` | 400 | Time to reach `StickEdgeSpeed` while held past `StickEdge`, ms |
| `StickInvertY` | 0 | 1 = stick up turns the camera down |
| `StickCameraPassButtons` | (none) | Comma-separated buttons (same names as the sensitivity profiles: `RB`, `LT`, `R1`...). Held over 200 ms, they give the right stick back to the game until released, e.g. `RB` for a weapon wheel picked with the right stick |
| `GyroOffButtons` | (none) | Comma-separated buttons (same names as the sensitivity profiles: `Y`, `Triangle`, `RB`...). Held for `GyroOffHoldMs`, the gyro stops turning the camera until they are released (log: `gyro off: a GyroOffButtons button held`). For a weapon wheel the game opens on a held button but doesn't freeze the camera for, e.g. `Triangle` in Zombie Army 4. A short press (switching weapons) doesn't stop it. Works with or without the stick camera |
| `GyroOffHoldMs` | `200` | How long a `GyroOffButtons` button must be held before the gyro stops, in milliseconds (0 to 2000; 0 = at once). Applies on save |

Changes to the `Stick*` values apply when the file is saved, without a restart. Diagonals turn no faster than the axes.

When it turns:
- Only in gameplay. Menus, the mouse cursor, pause, the F10 panel and an unfocused window leave the stick to the game.
- Not while GyroLib's flick stick uses the right stick: flick stick keeps priority.
- Not while the stick fallback runs.
- Only where Gyro4All can hide the stick from the game:
  - the controller shown as XInput;
  - the game's own PlayStation support, once Gyro4All has checked the report layout (move the right stick once in
    game).

  It can't hide the stick with Steam Input or a real Xbox controller, so the stick camera stays off there.

Limits:
- The game no longer sees the right stick, so its aim assist, aim slowdown and invert-Y setting don't apply to it.
- A weapon wheel on the right stick that shows no cursor would turn the camera: name its button in
  `StickCameraPassButtons`, or set `StickCamera=0` in that game's profile.

### Sensor-time pacing

**The problem:** the controller's reports reach the PC at uneven intervals, and the game reads them once per frame. So a
10 ms frame can get 8 or 12 ms of motion, and with a steady hand the camera turns unevenly, where a stick is smooth.

**The fix** (`SensorPacing=1`, on by default): Gyro4All plays the motion back in the controller's own time, so each frame
turns by the motion of its own length, also with VRR and a changing frame rate.

- By default it plays the motion as far behind the frame as the last report usually is (about 2 ms with a DualSense
  over USB), so the average latency is the same as without it. When a report is late, it carries the last rate forward.
- It never turns against your motion: when it carried a turn too far, the difference is taken back while you keep
  turning.

| Setting | Default | Meaning |
|---|---|---|
| `SensorPacing` | 1 | `0` = off. |
| `SensorPacingDelayUs` | -1 | How far behind the frame the motion is played, in microseconds. `-1` = automatic (above). `0` = up to the frame time itself (the last rate carried forward every frame). |

Both apply when `Gyro4All.ini` or the game's profile is saved.

### Steam Input mouse (Block / Convert movement)

Steam Input can turn the gyro into mouse movement. If it does while Gyro4All turns the camera, the motion is doubled.
The cleanest fix is turning off the gyro-to-mouse in the game's Steam Input layout. Otherwise, GyroLib's panel has a
per-view **"Steam Input mouse"** row, shown while the selected controller is under Steam Input (saved in `gyrolib.ini`):

| Choice | What happens to Steam's mouse motion |
|---|---|
| Pass through | It reaches the game unchanged. |
| Block | It is dropped. |
| Convert movement | It is dropped, and Gyro4All turns it into camera turn at GyroLib's 0.05 degrees per count (Steam's own mouse sensitivity sets how many counts it sends), only while the camera may turn. GyroLib's gyro sensitivity, smoothing and FOV compensation don't apply to it. It needs a game that reads Raw Input (directly or through DirectInput): in a game that only reads the cursor, it blocks but turns nothing. |

- **Who applies it:** Gyro4All, in every game (DX12 ones included), because GyroLib's own bridge needs Raw Input window
  messages that games reading DirectInput or Raw Input themselves never get.
- **Per view:** entering ADS, ALT_ADS, OTHER or an engine view applies that view's choice; returning to Exploration
  restores its own. Only selecting another tab in F10 edits that view but doesn't make it the active one.
- Block and Convert act everywhere in the game while it is in front, menus and the open panel included. Physical mice,
  buttons and the wheel always pass. They pause while Steam's in-game overlay is open (Steam button or Shift+Tab), so the
  trackpad moves its cursor; the gyro pauses too.
- **How the block works.** Steam doesn't hand its mouse to the game: it injects mouse motion into Windows, like a second
  mouse, and Windows delivers it to the game in two ways. Gyro4All blocks both:
  1. as cursor movement and mouse messages: a low-level mouse hook drops Steam's motion before it moves the cursor;
  2. as Raw Input packets, which games (and DirectInput) read for mouse look: hooks on the game's Raw Input reads empty
     Steam's packets (the ones that come from no device), and a WM_INPUT message carrying only Steam's motion is taken
     from the game's message queue before the game sees it (an empty packet still told RDR2 a mouse was used).

  If the log says `steam mouse: Raw Input reads hooked (... failed)`, only the first part works: the cursor stops, but
  a game that reads Raw Input or DirectInput still turns with Steam's motion.
- Unlike GyroLib, any injected mouse motion counts as Steam's while Steam Input has the controller, so another tool's
  mouse emulation (DS4Windows, AutoHotkey) is blocked too.
- A game that reads Steam's gyro through its own Steam Input actions (Days Gone) gets no mouse to block: turn the gyro
  off in its Steam layout instead.
- **Under Wine / Proton (SteamOS, Steam Deck, Linux):** Steam Input's mouse is a Linux device there, and Wine hands it to
  the game as ordinary hardware motion from its single mouse device, the same one a physical mouse comes through. So
  while Block or Convert acts, **every** relative mouse motion counts as Steam's: a physical mouse doesn't move the
  game (Block) or turns the camera like Steam's (Convert). Buttons and the wheel still pass. It acts only while the game
  is in front (Alt+Tab or minimizing lets the mouse go) and never while a panel is open, so a physical mouse and the
  trackpad move the panel's cursor. To play with a physical mouse and a controller under Steam Input, choose Pass
  through. The log says `blocked (Block; Wine: every relative mouse motion)`.

### Zoom compensation

When you aim down sights or look through a scope, the game narrows its field of view (FOV), so the same gyro turn moves
the image further on screen. GyroLib's **Adapt to Zoom** (`gyro.zoom_compensation`, On by default in new
installs; an existing `gyrolib.ini` keeps its value) slows the gyro by the
zoom, so aiming feels the same at every zoom. The ADS, ALT_ADS and OTHER sensitivity profiles inherit it from the main
tab. It scales only the gyro's turns, not flick stick or the saved sensitivity; Gyro4All adds no second FOV scale of its
own.

For it to work, Gyro4All reports the current and the unzoomed FOV to GyroLib every frame. (Technically: an engine view
declares support and reports both as **vertical FOV**, in degrees and with matching projections, before each update.
Missing or invalid values bypass compensation for that update.) Where the FOV comes from:

| Engine | FOV read |
|---|---|
| Unreal Engine 4/5 | The displayed `PlayerCameraManager CameraCachePrivate.POV.FOV` (`CameraCache` in older UE4), or the camera manager's `LockedFOV` while the game sets one (High On Life, Witchfire), converted from horizontal to vertical with `POV.AspectRatio`. Orthographic cameras and missing or invalid properties: no compensation. |
| Unreal Engine 3 | The displayed `Camera CameraCache.FOV` (the `TPOV` struct's `FOV`, the final POV), converted with the game window's client aspect. Games without the reflected `Camera.CameraCache` / `TPOV.FOV` properties get no compensation (the setting stays in the panel but never engages). |
| Unity | `Camera.fieldOfView` (vertical), or a `[Unity]` profile's `ZoomReference` for the unzoomed one. |
| RE Engine | The main camera's vertical FOV; in Resident Evil 4's telescopic scopes, the scope's own camera and its lens's enlargement (measured in one scope). Without `ZoomReferenceFOV=`, the unzoomed reference is the last FOV that stood still on foot without aiming (Resident Evil 4), the same outside gun aiming (Resident Evil 7, Village), the widest one the player's camera has settled at (Requiem), the game's own base FOV (Monster Hunter Wilds), or the one the view stays at the longest (Resident Evil 2 and 3, Pragmata, Onimusha). In game only Resident Evil 4, 7 and Requiem have been tested. |
| Glacier (HITMAN 3) | The third-person camera controller's FOV (a float it keeps at +0x200), converted from horizontal with the game window's client aspect. Without `ZoomReferenceFOV=`, the unzoomed reference is the widest FOV seen since the controller was found (aiming only narrows the FOV in HITMAN 3). |
| Naughty Dog (The Last of Us Part I and II, UNCHARTED: Legacy of Thieves Collection) | The active CameraManager displayed FOV and perspective projection scales (UNCHARTED has none: the game window's aspect ratio). The unzoomed reference is the strafe camera's own FOV (with the live global FOV scale in The Last of Us), confirmed in free view and retained across aim. Automatic compensation verified for ordinary aim; scope optics still need testing. |
| Glacier (007 First Light) | None: its orbit and transition cameras have no known FOV source, so its view declares no zoom support. |
| Illusion (Mafia II: Definitive Edition) | The player camera state's current FOV (and the cover camera state's in cover), converted from horizontal with the game window's client aspect. Without `ZoomReferenceFOV=`, the unzoomed reference is the last settled FOV of a camera mode that neither aims nor sprints. |
| Fusion (Mafia: Definitive Edition) | The camera's on-screen FOV, converted from horizontal with the game window's client aspect. Without `ZoomReferenceFOV=`, the unzoomed reference is the last FOV that stood still on foot without aiming. |
| Insomniac (Ratchet & Clank: Rift Apart, Sunset Overdrive) | The view's FOV, converted from horizontal with the game window's client aspect. Without `ZoomReferenceFOV=`, the unzoomed reference is the widest FOV held for 2 seconds; in Sunset Overdrive, the game's own on-foot FOV (a wider view counts as unzoomed). |

Other engine modules report the FOV where they found the game's own. Where nothing is reported, [manual
zoom](#manual-zoom-games-whose-fov-gyro4all-cant-read) describes the game's zoom instead.

**The unzoomed reference** is found automatically. To set it yourself, use "Unzoomed FOV" in the settings panel
(`[Gyro4All] ZoomReferenceFOV=`, horizontal degrees, like most games' FOV setting): it wins over everything else. `0` (or no
value) is automatic, in this order:

1. what the game's profile says: `ZoomReferenceFOV=` or `ZoomReference=` in a view section (`[View.*]`, Unreal),
   `ZoomReferenceFOV=` in `[Unreal3]` or `[Unreal2]`, `ZoomReference=` in `[Unity]`;
2. in Unreal 4/5 games that set the camera's FOV themselves (`LockedFOV`), the FOV learnt from play: the one the view stays at
   the longest. It takes a second or two at the start, and about 12 seconds of play without aiming or sprinting after the
   game's FOV option is changed in a menu;
3. the engine's own default (`PlayerCameraManager.DefaultFOV`, `PlayerController.DefaultFOV`), or what the table above says.

Changes apply when the file is saved (the settings panel saves as you edit). Example: Mass Effect 3 LE's shipped profile sets `[Unreal3] ZoomReferenceFOV=100`, because its
`PlayerController.DefaultFOV` (85) is not the rendered 100.

**Strength:** `ZoomStrength=<percent>` (default 100, 0..200; `Gyro4All.ini` or the profile, applies on save) sets how
much the FOV changes the speed, for every FOV source. GyroLib's scale is raised to strength/100:

- at 100, a zoom moves the image on screen as fast as unzoomed play;
- at 75, each zoom feels faster than that by its magnification^(1 - 0.75): a 4x scope 1.4x, a 13.6x one 1.9x;
- at 0, the FOV has no effect.

GyroLib's formula is fixed, so Gyro4All reports the FOV that makes GyroLib give the scaled value. (Idea and Mass Effect 3
numbers from PR #13 by MERLev.)

#### Manual zoom (games whose FOV Gyro4All can't read)

Where the engine reports no FOV, you describe the game's zoom instead: in the settings panel (*Zoom compensation*), or
in `Gyro4All.ini` / the profile. All apply on save.

- `ZoomAimButton=` and `ZoomAimMode=Hold|Toggle`: the aim. Held (or toggled on), it selects the first zoom level.
- `ZoomLevelsFOV=`: each level's FOV, in horizontal degrees, comma-separated, the aim first (`55,30,15`). Each is
  compared with `ZoomReferenceFOV=` (90 when unset), so use the game's own FOVs if you know them, else values tuned by
  feel.
- `ZoomCycleButton=` (optional, e.g. `R3`): while aiming, each press goes to the next level, back to the first after
  the last. A weapon that only aims never presses it and stays at the first level.
- `ZoomRememberLevel=1`: the next aim starts at the level used last (games that keep each weapon's zoom) instead of the
  first.
- `ZoomResetButtons=` (comma-separated, usually the weapon switch, e.g. `Y` or `Y,Left,Right`): a press brings the zoom
  back to the first level, at once if aiming, else for the next aim.
- `ZoomRampMs=` (default 150): the gyro eases to each level's speed over that time, like the game's zoom animation.
- `ZoomSource=Auto|Manual`: `Auto` (default) uses the game's FOV in views where the engine reports one, and the manual
  levels elsewhere. `Manual` always uses the levels (for a game whose reported FOV doesn't follow its scopes).

Buttons are named as for the sensitivity profiles (`LT`, `R3`, `Y`... or `L2`, `R3`, `Triangle`...).

- Manual zoom applies in the default view (and its sensitivity profiles), during gameplay only. A pause, the cursor, the
  panel or lost focus end the aim like a released button; a toggle then has to be pressed again.
- Gyro4All can't see the game's weapon or its zoom state. A weapon with fewer levels than the list, or a game that
  changes the level by itself, gets out of step until the aim button is released or a reset button is pressed.
- With manual zoom, the ADS sensitivity profiles are no longer needed to slow the gyro while aiming. They remain useful
  for other settings while aiming (curves, smoothing, acceleration). A profile on the same button as `ZoomAimButton`
  works together with it (the profile's settings, the zoom's FOV).

### Other features

- **Coexists with ReShade, RenoDX (HDR) and the Steam overlay.** The panel is drawn on Gyro4All's own thread, so it keeps
  working when the engine moves `Present`/`ResizeBuffers` between threads. In DX12, an RGB10A2 swapchain on an HDR
  display is drawn as HDR10, as GyroLib does.
- **Diagnostics for new games:** a status line every 30 s in `Gyro4All.log`, and the
  [camera probe](#finding-the-camera-of-a-new-game) to find which rotation a game's camera actually uses.

## Requirements and game notes

Tested with a DualSense over USB and Bluetooth, and a Nintendo Switch Pro Controller.

- **Windows 10/11, 64-bit.** 32-bit games use the x86 release (`Gyro4All-v<version>-x86.zip`);
  [GAMES](https://gfgerard.github.io/Gyro4All/GAMES.html) says which games are 32-bit.
- **Settings panel:** DirectX 12 and 11; DirectX 10 and 9 are new and not verified yet. Without a panel the gyro still
  works: edit `gyrolib.ini` instead.
- **Single-player / offline games without anti-cheat only.** Do not use Gyro4All with EasyAntiCheat, BattlEye or any
  online-protected game.
- **Unreal Engine 4 and 5:** both property systems are detected at runtime: `FField` (UE 4.25+, UE 5) and the older
  `UProperty` objects (tested with Life is Strange Remastered).
- **RE Engine:** type database versions 69, 70, 71, 81, 82 and 83. The camera code is per game: only the RE Engine
  games in [GAMES](https://gfgerard.github.io/Gyro4All/GAMES.html) have it.
- **`winmm.dll` or `version.dll`:** Gyro4All ships as `winmm.dll`, which more games import than `version.dll`. If the
  game already has a `winmm.dll` proxy from another mod, or Gyro4All doesn't load (no log), rename it to `version.dll`:
  the same DLL works under both names. The installer refuses to overwrite a foreign proxy.
- **Other controller tools:** close pad remappers (DS4Windows, DSX, reWASD) while playing. If Steam Input is enabled for
  the game, check that Steam isn't also converting the gyro to mouse, or the motion is doubled (see
  [Steam Input mouse](#steam-input-mouse-block--convert-movement)).

### Technical notes on some games

The full list of tested games, with install notes, is in [GAMES](https://gfgerard.github.io/Gyro4All/GAMES.html).

| Game | Engine | Profile needed | Notes |
|---|---|---|---|
| Pacific Drive | UE 4.27 | yes | On foot uses the generic path. In the car the gyro drives the car camera and overrides the auto-recentering while driving. |
| Returnal | UE 4.25 (modular build) | no | Generic path, works out of the box. A good setup is gyro on while L2/R2 is held. |
| Cronos: The New Dawn | UE 5.4 | yes | The camera ignores `ControlRotation`; the profile writes the look rotation inside the pawn's `View` component. Panel verified with HDR + RenoDX. |
| Gears of War: E-Day | UE 5.6 (Xbox / Game Pass build) | no | Generic path, campaign tested *WITH EAC DISABLED*. Install in `Binaries\WinGDK` renamed to `version.dll` (with RivaTuner running, the game loads the system `winmm.dll` first). Protected exe: Gyro4All switches to inline hooks and finds the engine objects with a heap scan, so the gyro becomes available a few seconds after the main menu appears. The game ships EasyAntiCheat: don't use Gyro4All in online modes. |
| Life is Strange Remastered | UE 4 (pre-4.25 property system), DX11 | yes (shipped) | Found with the camera probe. The camera splits pitch and yaw across two raw rotators, and the walking camera blends back to an automatic follow camera unless it gets look input; the profile writes `OnGyro=` to keep it manual. |
| Luto | UE 5.5.4 | no | Generic path, works out of the box. Only reads XInput: Gyro4All shows the DualSense / Switch Pro as an Xbox controller (Epic, no Steam Input). |
| The Outer Worlds: Spacer's Choice Edition | UE 4 | no | Generic path. Native DualSense (delay-loaded `libScePad.dll`): XInput translation stays off. |
| Mortal Shell | UE 4.25+, DX11 | yes (shipped) | Generic camera path. The game links an old Sony pad library (`WinDualShock`) that knows only the DualShock 4: the profile sets `DualSenseAsDualShock4=1` (PlayStation icons, rumble, light bar). Other controllers (Switch Pro, DirectInput) are shown as Xbox ones; the Epic Online Services overlay rewrites the game's XInput import after Gyro4All, which takes it back. Tested with a DualSense over USB and Bluetooth (buttons, sticks, rumble, light bar, native flick stick). |
| Warhammer 40,000: Space Marine 2 | Swarm Engine, DX12 | no | Swarm module: the third-person camera controller's pitch/yaw, found by a heap scan. Tested solo with EAC disabled (DualSense over USB, the game's own DualSense support). Rename the game's old `msvcp140.dll`. |
| Hogwarts Legacy | UE 4 | yes | Third-person detached camera, new objects detected. Native DualSense (delay-loaded `libScePad.dll`): XInput translation stays off. |
| Visage | UE 4 | no | First-person camera. Needs XInput translation or Steam Input. |
| Valor Mortis | UE 5.7 | no | |
| PAYDAY 3 | UE 5 | yes (shipped) | Generic path in normal play. During some actions a camera modifier turns the camera (`SBZClampCameraRotationModifier`, raw +0x68), which the profile adds as a `Match=Camera` view: Gyro4All switches to it and back by itself. Case-preserving names build (`WITH_CASE_PRESERVING_NAME`): Gyro4All detects the different name pool layout by itself. Native DualSense (HID): XInput translation stays off. Always-online co-op game: use at your own risk, private or solo lobbies only. Tested with GyroUE 0.9.1 (DualSense), same engine code; not yet with Gyro4All. |
| Resident Evil 7 biohazard | RE Engine (TDB 70, the 2022+ DX12 build) | yes (shipped) | The gyro turns the free-look camera controller (`app.PlayerCamera`, `MaximumOperatable`); scripted cameras, animations and pause turn it off. The game only reads XInput (it takes a real DualShock 4 found through DirectInput, but not a DualSense, nor a DualSense shown as a DualShock 4): the profile sets `XInput=2`. Tested with a DualSense, Steam Input off. |
| Onimusha: Way of the Sword (demo) | RE Engine (TDB 82) | no | The gyro turns the game camera (`app.CameraManager._InGameCameraOperator._GameCamera`) through its base param worker's current param (`_BaseParamWorker._CurrentParam` -> `_AttachDeg`), and the camera's blend while aiming in and out; pitch within the game's `_StaticPitchLimit`. Off during lock-on, Issen and the death camera. Tested with a DualSense, REFramework installed. |

## Game profiles

The generic path needs no profile. A game whose camera ignores `ControlRotation` gets a profile:
`Gyro4All\profiles\<exe name without .exe>.ini`. **You rarely write one by hand:** the
[camera probe](#finding-the-camera-of-a-new-game) finds the camera and writes it. Profiles shipped in this repository
live in [`profiles/`](../profiles).

A profile can hold:

- a `[Gyro4All]` section: any `Gyro4All.ini` setting, for this game only, plus the [keys below](#gyro4all-section-keys);
- in Unreal games, one `[View.<name>]` section per camera ("view"). Each view gets its own tab in the settings panel;
- a [`[Unity]`](#unity-camera-profiles) or [`[Unreal3]`](#unreal-engine-3-games-unreal3) section for those engines.

**When changes apply.** In Unreal games, the profile's views and `PauseConditions=` are read again whenever the file
changes, so edits (and views the probe adds) apply without a restart. The other `[Gyro4All]` settings apply from the
next start, unless the setting says it applies on save.

**Old files.** Profiles and settings files written for GyroUE (the former name) still work: keys in their `[GyroUE]`
section are still read, and the same key in a `[Gyro4All]` section wins.

### Example

Pacific Drive: on foot the generic path works; in the car, the camera's view target becomes the car, which keeps its
own rotation. The profile adds a view that is active only while the view target is the car:

```ini
[Gyro4All]
; Extra views, in priority order (the default view always exists).
Views=InCar

[View.Default]
Label=On foot

[View.InCar]
Id=2
Label=In car
; Active while the camera's view target is (or derives from) this class.
ViewTargetClass=BP_PlayerCarNew_C
; The rotator property on the view target that the right stick turns.
Property=CameraControllerRotation_Target
; Settings inherit from view 1 until changed for this view in the panel.
Parent=1
; Written whenever the gyro turns the view: the car re-centres its camera unless these are cleared.
OnGyro=IsAutoControlling:0,Camera_AutoControlAmount_target:0,Camera_AutoControlAmount_current:0
```

More examples, with how they were found, in [Write the view in the profile](#step-5-write-the-view-in-the-profile).

### `[Gyro4All]` section keys

Besides any `Gyro4All.ini` setting:

| Key | Meaning |
|---|---|
| `Views=` | The extra views, comma-separated, in priority order. The default view (`[View.Default]`) always exists. |
| `Probe=` | `1` = the camera probe runs (see [Finding the camera](#finding-the-camera-of-a-new-game)). |
| `PauseConditions=` | Game states that count as a pause, for scripted scenes: the gyro stops, as the stick does. A comma-separated list; the gyro pauses while any of them holds. Each is a path `Root.Sub...Property` (same syntax as `Object=` below), alone (true / non-zero) or with `==` `!=` `<` `<=` `>` `>=` and a number, `true` or `false`. The property can be a bool, a number, a byte or enum (its value as a number) or an object (1 when set). Read again when the file changes. Example, Dead Island 2, whose scripted scenes fly the character (`MOVE_Flying` = 5): `PauseConditions=Pawn.CharacterMovement.MovementMode==5, PC.bCinematicMode` |

### View keys (`[View.<name>]`, Unreal)

**Which view is active**

| Key | Meaning |
|---|---|
| `Id=` | The view's number. The default view is 1. |
| `Label=` | The name shown in the panel's tab and in the log. |
| `Parent=1` | The view's settings inherit from view 1 until they are changed for this view in the panel. |
| `ViewTargetClass=` | The view is active while the camera's view target is (or derives from) this class: vehicles, turrets. Such a view turns the view target unless `Object=` says otherwise. |
| `Match=Camera` | The view is active while the camera follows its rotation, instead of the other views of the same view target (see [Several cameras for the same view target](#several-cameras-for-the-same-view-target-matchcamera)). With `ViewTargetClass=` it is limited to that view target; without it, it applies to every one. |
| `ActiveWhen=` | Views other than the default: the view is used while this condition holds, from that frame on, ahead of `ViewTargetClass` and `Match=Camera` views. Same syntax as `PauseConditions=`. Example: `ActiveWhen=Pawn.@SBCameraComponent.bCurrentCameraTPSMode` |
| `ActiveList=` | With `Object=...@ClassA\|ClassB`: the object before `@` keeps a list (TArray) of objects at this offset (`ActiveList=0x35D0`), newest first. The view is active while its first entry is of those classes, and turns it (one camera object per mode). `ActiveListSkip=ClassC\|ClassD`: entries to look past. |

**Where the rotation is**

| Key | Meaning |
|---|---|
| `Object=` | The object that holds the rotation: `Root.Sub...`. `Root` is `PC`, `Pawn`, `Camera` (the PlayerCameraManager) or `ViewTarget`. Each `Sub` is an object property name, the name of a subobject (e.g. a component) of the previous object, or `@Class`: its first subobject of that class (for names that change every session). Without it: the PlayerController (default view) or the view target (`ViewTargetClass=` views). |
| `Property=` | A reflected `FRotator` property on that object. A dotted path goes through struct properties (`Property=ModeOutputs.Rotation`). `Property=RotationInput` (on `PC`) is the stick's look input: see [The stick's look input](#the-sticks-look-input-propertyrotationinput). |
| `Offsets=` | Raw `FRotator` offsets instead, for C++ state that isn't reflected, e.g. `Offsets=0x2A0,0x420`. All of them get the turn. |
| `RotatorSize=` | `24` = double rotator (UE5), `12` = float rotator (UE4). |
| `PitchObject=`, `PitchProperty=` | This view turns yaw only; its pitch goes into this other rotation. For a camera that keeps yaw and pitch in two objects (AMID EVIL: `ControlRotation` turns the character, the camera component the pitch): `PitchObject=Pawn.Camera`, `PitchProperty=RelativeRotation`. Same syntax as `Object=` / `Property=`. For raw state: `PitchOffsets=0x2A0` and `PitchRotatorSize=12` instead of `PitchProperty`. Without `PitchObject`, the pitch rotation is on the view's own object. The probe writes these when the camera's yaw followed one rotation and its pitch another. |
| `PitchFunction=` | With `PitchProperty=`: the pitch is turned by calling this reflected function of the pitch object, as `Function=` does for the view; `PitchProperty=` is then only read. For a component whose `RelativeRotation` keeps a write but doesn't turn the camera (Roboquest's spring arm): `PitchFunction=K2_AddLocalRotation`. The pitch stops at 89 degrees up or down. |
| `PitchView=1` | Older form: this view turns yaw only; its pitch goes into view 1's rotation. The probe writes it for a yaw-only camera when it found no rotation for the pitch. |

**How the rotation is written**

| Key | Meaning |
|---|---|
| `WorldRotation=1` | With `Property=RelativeRotation` of a scene component that uses absolute rotation: also writes the component's world rotation (see Example 3 in [Write the view in the profile](#step-5-write-the-view-in-the-profile)). |
| `SurfaceUp=` | With `Offsets=`: turn the rotators around the up axis of that component's rotation (yaw) and their own right axis (pitch), instead of the world's. For characters that walk on walls and ceilings (Cronos' gravity boots): `SurfaceUp=Pawn.RootComponent` |
| `Matrix=1` | With `Offsets=`: each offset is a float rotation matrix (`FMatrix` rows forward, right, up) instead of an `FRotator`, for cameras that keep the view that way (Days Gone). |
| `OutputMatrix=` | With `Matrix=1`: the matrix the game shows, built from the one written (`OutputMatrix=0x80`). A written pitch past it (the game's pitch limit) is brought back first, so there is no dead zone past the limit. |
| `Direction=1` | With `Offsets=`: each offset is a float forward vector (x, y, z) instead of an `FRotator`, for cameras that aim along a stored direction (Stellar Blade's aim). No roll. |
| `ScreenPoint=` | With `Offsets=`: each offset is a float screen point (x, y, 0..1 from the top left), moved as if the screen spanned that many degrees (`ScreenPoint=80,46`; one value: both), and kept on screen. For a crosshair on a fixed camera (Stellar Blade's cover minigame). No camera follow check. |
| `Function=` | Turn by calling this reflected function of the object instead of writing memory: its `Rotator` parameter gets the turn, `bTeleport` is set. `Property=` is then only read. For physics bodies, e.g. `Function=K2_AddLocalRotation` (see [Turning through the engine](#turning-through-the-engine-function)). |
| `ControlYaw=1` | After each gyro turn, `PC.ControlRotation`'s yaw is set to this view's. For cameras turned through another rotation while the character moves along `ControlRotation`. |
| `OnGyro=` | Values written on each gyro turn, e.g. to cancel auto-recentering: `Name:value` on the view's object, `Root.Sub.Name:value` on another object (same path syntax as `Object=`). Life is Strange: `OnGyro=PC.@TP_Walk_Manual_C.SmoothedAutoManualRatio:1` |

**Zoom compensation** (see "The unzoomed reference" above)

| Key | Meaning |
|---|---|
| `ZoomReference=` | The game's own unzoomed horizontal FOV, as an object path (same syntax as `Object=`) and a property: `PC.HipfireFOV`. For profiles of games whose FOV option isn't `PlayerCameraManager.DefaultFOV`: exact from the first frame, where the automatic one has to be learnt. |
| `ZoomReferenceFOV=` | The same as a fixed number, used while `ZoomReference=` is unset or can't be read. `0` = automatic. |

**Recenter button**

| Key | Meaning |
|---|---|
| `RecenterPitch=` | The level pitch for the recenter button, in this view's rotator (degrees, default 0). Set it when "level" isn't 0 in a custom camera. |
| `Recenter=0` | Hide the recenter button in this view (it doesn't level this camera properly). |

**Diagnostics**

| Key | Meaning |
|---|---|
| `Watch=` | Log these properties when they change (`watch: <view>.<property> = <value>`). On a `Match=Camera` view this also runs while it isn't the active view. |
| `Dump=1` | Log all the view object's properties once. |

A complete view with a raw rotator inside a camera modifier (PAYDAY 3):

```ini
[View.Auto3]
Id=3
Label=SBZClampCameraRotationModifier
Match=Camera
Parent=1
Object=Camera.@SBZClampCameraRotationModifier
Offsets=0x68
RotatorSize=24
```

### Godot camera profiles

Written by the automatic search, one section per camera: `[Godot]`, `[Godot.2]`... up to `[Godot.16]`. Delete a section to
search that camera again.

```ini
[Godot]
Camera=res://content/player/Player.tscn::Head/Camera3D
Yaw=../..|target_rotation|y|-0.0174532925
Pitch=../..|target_rotation|x|0.0174532925
```

| Key | Meaning |
|---|---|
| `Camera` | The scene the camera belongs to and its path in it (or its whole path, for a camera made by a script). |
| `Yaw`, `Pitch` | `node\|property\|component\|units per degree`. The node's path is from the camera, or absolute for one elsewhere (an autoload). The property is `rotation` or a script variable (`state:yaw` = `yaw` of the object in `state`). Component: `x`, `y`, or `-` for a plain number. Units per degree to the right, or up: `0.0174532925` for radians, `1` for degrees, negative when it counts the other way. More values after `;` are turned with the first (copies the script keeps). |
| `Look` | Conditions that must all hold for the gyro to turn, separated by `;`: `node\|member\|value`, or `!node\|member\|value` for any other value. The member is a script variable or a method without arguments (`is_visible_in_tree()`). A condition whose node isn't in the scene is skipped. Applies as soon as the file is saved. |

`GodotStates=1` in `Gyro4All.ini` finds conditions for `Look`: press F6 where the game doesn't let you look (a wheel, a
cutscene, a conversation) and F8 in normal play. Each writes the scene's script variables to
`Gyro4All\godot-states-<n>-state.txt` or `-play.txt`; look for the lines that differ between the two.

`GodotTestTurn=1` in `Gyro4All.ini` turns each camera once by 10 degrees right and 5 towards level and logs what it did.

### Unity camera profiles

A `[Unity]` section is for games that rebuild `Camera.main`'s Transform from their own aiming state, or whose
`Camera.main` isn't the camera you see. **You usually don't write one by hand:** the Unity probe finds the values, tests
them live and writes the section (see [Unity games: the automatic search](#unity-games-the-automatic-search)).

```ini
[Unity]
; Two floats. Risk of Rain 2's kind, one value type holding both, is PitchYawPath= instead (below).
ObjectType=Game.PlayerLook
PitchPath=_pitch
YawPath=_state.yaw
```

**Where the angles are**

| Key | Meaning |
|---|---|
| `ObjectType` | The class (`Namespace.Class`) of the active object the paths start from. |
| `YawObjectType` | `YawPath`'s class, when yaw lives in another object than pitch. |
| `ObjectName`, `YawObjectName` | Optional: the name of the GameObject the `ObjectType` (`YawObjectType`) instance sits on, when the game has several instances of the class (Neon White: one `MouseLook` per axis, so `YawObjectType` repeats the class). Default: the first instance whose paths resolve. |
| `PitchPath`, `YawPath` | Paths to two float fields. |
| `YawQuaternionPath` | A writable `UnityEngine.Quaternion` field that stores the player's heading. Each gyro turn rotates it around world up, in degrees. Valheim uses `m_lookYaw` with `PitchPath=m_lookPitch`. |
| `PitchYawPath` | Instead of those: a path to a value type with float `pitch` and `yaw` fields (`_cameraMode.DebugGetInstanceData(@).pitchYaw`). |
| `PitchPerDegree`, `YawPerDegree` | The value's units for one degree up and right. Default `-1` and `1`: degrees, with pitch counting down. Radians are `0.0174533`; a negative number runs the other way. |
| `YawParent` | Instead of `YawPath`: yaw turns the Transform this many levels above the camera (the player's body, or a head or pivot between the camera and the body). Alone, without `ObjectType`, pitch stays on the camera's own Transform. |
| `PitchObject`, `YawObject` | Instead of `PitchPath` / `YawPath`: a path to a component or GameObject whose **Transform** holds that angle. For games that keep their look state in a Transform they read back every frame, not in a float, and whose camera doesn't hang from it (it follows through Cinemachine). The gyro turns the Transform's world yaw, or its pitch about its own right axis. `YawObject` starts from `YawObjectType`'s object when that is set. MOUSE: P.I. For Hire: `PitchObject=cameraRigController`, `YawObject=characterController`. |

**Camera, limits and zoom**

| Key | Meaning |
|---|---|
| `CameraField` | Optional path to the `Camera` (its FOV, and whether it follows the gyro). Default `Camera.main`. |
| `ZoomCameraField` | Optional path to the `Camera` whose FOV the zoom compensation reads, when it isn't `CameraField`'s (a weapon camera with its own FOV beside the world camera). Default: the `CameraField` camera. |
| `PitchLimit` | Optional limit up and down, in degrees. Without it the generic view learns the game's clamp from how the game pulls the camera back, and a profile's value stops at 89. |
| `ObjectCondition` | Optional conditions, written as in `Look`, that tell the right `ObjectType` instance from the others: one for which they don't hold is skipped (Valheim: `IsOwner()`, the local player among several `Player` objects). For lasting differences; states that come and go, like menus, go in `Look`. |
| `Look` | Optional comma-separated conditions on `ObjectType`'s object that must all be true for the gyro to turn (`!` in front negates one). Usually the game's own "can look" state: `Look=gameObject.activeInHierarchy, inputs._controls.m_Player_Look.enabled` (off in menus, dialogue and cutscenes). A part `Name()` calls a method with no arguments, e.g. `player.GetPDA().isInUse`. The log says `unity: gameplay view off: <condition> is false`. |
| `ZoomReference` | Optional unzoomed FOV for zoom compensation: a path to the game's own float (`cameraFovController._baseVerticalFOV`) or a number. Default: `ZoomReferenceFOV=` (horizontal) from `[Gyro4All]`. |
| `ZoomReferenceAxis` | `Vertical` or `Horizontal`: which axis `ZoomReference` is in. `Camera.fieldOfView` is always vertical, but a game may keep its own FOV horizontal whatever the field's name, as MOUSE's `_baseVerticalFOV` does (105 horizontal, 72.5 vertical at 16:9). Empty: told from the camera while you play unzoomed (about 30 frames where the camera's FOV equals it in one axis; no zoom compensation until then). The log says `unity: ZoomReference 105.0 is horizontal ...`, or `... check the profile` when this key contradicts what the camera shows. |

**Game quirks, and what the probe found**

| Key | Meaning |
|---|---|
| `PitchTransform` | `1`: the gyro also turns the camera's own Transform along with `PitchPath`. For games that copy their pitch float to the camera only when you look around yourself (The Planet Crafter): without it, the gyro's pitch shows only after the next stick or mouse turn, and with `PitchPath` missing the next stick turn puts the camera back where the stick left it. |
| `YawFromCamera` | `1`: `YawPath` is the view's yaw relative to a body the game turns toward it by itself, so the value shrinks back while the body catches up (Firewatch's camera mode offset). The camera's own world yaw then tells whether the game keeps the gyro's turns, so the shrinking value doesn't count as an undone write. |
| `Source` | `auto`: found with no player input. The first real stick or mouse turn confirms it, or takes it out of the profile and looks again. |
| `Rejected` | What the player's turns showed isn't the look state (`Class path;parent N`), so it isn't found again. |

**Path syntax.** A path walks instance fields, through objects and value types; base classes' fields count.

- A `method(@)` part calls a one-argument method on the object reached so far, passing the starting object.
- A `name[Class]` part goes through an array, `List<>`, `LinkedList<>` or `Dictionary<,>` field to the first object of
  that class in it (`modes[LookState].pitch`).
- A name with no field of that name is read through its property's getter (`gameObject`, `activeInHierarchy`, an
  `InputAction`'s `enabled`); fields always come first.
- The value's type is checked: a path ending at anything else is refused and logged.

The section is read again whenever the file changes.

### The stick's look input (`Property=RotationInput`)

Some games rebuild `ControlRotation` from other state every frame, so a turn written into it is lost. Dead Island 2
takes the view's yaw from the character's capsule, and the right stick turns the whole character instead. For those,
`Property=RotationInput` (on the PlayerController, the default view's object) sends the gyro down the right stick's own
path:

```ini
[View.Default]
Label=Exploration
Property=RotationInput
```

How it works: the engine zeroes `RotationInput` at the start of each player tick, adds the stick to it, and turns the
camera from it in the controller's `UpdateRotation`. So Gyro4All doesn't write it from its frame hook: it hooks
`UpdateRotation` and adds the gyro there, just before the game reads it. The game's limits, its turn of the character and
whatever follows from it then apply to the gyro as they do to the stick.

`UpdateRotation` is found by its shape, not by address: Gyro4All goes through the controller class's virtual functions
and picks the one that reads `RotationInput` before any call, jump or return (the engine's first statement there).
`RotationInput` isn't reflected in UE4: its offset is the one just before the reflected `InputYawScale`, which follows it
in `APlayerController` (`InputYawScale_DEPRECATED` in UE5). The log says which function it hooked
(`update rotation: ... UpdateRotation is vtable[N] at <module>+0x...: hooked`). If none matches, or more than one does,
the view isn't turned and the log says so.

### Turning through the engine (`Function=`)

Some views can't be turned by writing memory at all. In EVERSPACE 2 the view is the ship's orientation, and the ship is a
physics body: the physics engine puts back its own rotation every frame, so a write to the ship's root (even with
`WorldRotation=1`) is lost, and the ship's movement component only takes a steering input with the ship's own inertia
(like the stick).

For those, `Function=` names a reflected function of the view object that Gyro4All calls instead of writing. Its first
`Rotator` parameter gets the turn, a bool parameter named `bTeleport` is set, and every other parameter is zero.
SceneComponent's `K2_AddLocalRotation` with teleport moves the physics body too, in the object's own axes (a ship's yaw
and pitch). `Property=` is still needed: it is only read, for the status line and the follow check.

```ini
[View.Default]
Label=Ship
Object=Pawn.CollisionRoot0
Property=RelativeRotation
Function=K2_AddLocalRotation
Recenter=0
```

- The call goes through the engine's `UObject::ProcessEvent`, on the game thread. It is found by its shape in the object's
  virtual functions (the one that tests the function's `FUNC_Native` and `FUNC_HasOutParms` flags).
- The log says which entry (`ue: ProcessEvent is vtable[N] at <module>+0x...`) and what the function takes
  (`ue: <Class>.<Function>: found (parameters ..., rotator +0x..., bTeleport +0x...)`). If either isn't found, the view
  isn't turned and the log says why (`profile: view N <Function> not called on <object>: ...`).
- A call that faults turns calls off for the session instead of crashing the game.
- Local turns don't add up like world yaw and pitch, so these views have no stick fallback. A ship's roll makes the level
  pitch meaningless: use `Recenter=0`.

### Several cameras for the same view target (`Match=Camera`)

Unreal games only. Some games turn the camera through different rotations while the view target stays the same. PAYDAY 3
uses `ControlRotation` in normal play, but during some actions a camera modifier (`SBZClampCameraRotationModifier`)
clamps the view and rewrites `ControlRotation` from its own rotation. `ViewTargetClass` can't tell these apart, so such a
view uses `Match=Camera` instead.

**How Gyro4All picks the view:**

- The base view (the `ViewTargetClass` view for the view target, or the default view) and the `Match=Camera` views for
  that view target form a group. The gyro turns the group's current view.
- The current view is dropped for the next one as soon as the game shows it isn't the camera's input:
  - **fast:** the game puts its rotation back after each gyro write (it rewrites it from the real input), 3 frames in a
    row: `camera: '<view>' is rewritten by the game, trying '<next>'`;
  - **slow:** the camera ignores the gyro written into it (at least 2 degrees over at least 0.2 s, no right stick or
    mouse), for a rotation the game neither rewrites nor reads: `... is ignored by the camera, trying ...`.

  The one the camera follows stays: `camera: the camera follows view '<view>' now (Match=Camera)`.
- Both checks judge yaw only: at the pitch limit (looking straight up or down) every camera ignores pitch, which isn't a
  camera change.
- The gyro turn the dropped view lost is written into the next one at once (`(N degrees carried over)`, at most 45 of
  yaw and 10 of pitch), so a camera change delays the turn a moment instead of eating it.
- If no view of the group moves the camera (a cutscene, or a camera held at a yaw limit), the view the camera followed
  last is used, and the group waits 2 s before trying again: `camera: no view of this camera follows the gyro`.
- A view whose object doesn't exist right now (the modifier only exists during the action) is skipped at once.
- Each `Match=Camera` view has its own tab in the settings panel, starting with the settings of view 1. ADS, ALT_ADS and
  OTHER also apply to the `Match=Camera` views of the default view.

**Instant switching:** when the game has a readable flag for the camera change, give the `Match=Camera` view the usual
`ActiveWhen=` instead of relying on the checks above. The view is then used exactly while its condition holds, from that
frame on, gyro or not, so no turn is lost on either side of the switch. While the condition is false the view is left out
of the group (the checks above never pick it). PAYDAY 3:
`ActiveWhen=Camera.@SBZClampCameraRotationModifier.CurrentIndex>=0` (-1 outside an action).

To find such a flag, `Watch=` and `Dump=1` on a `Match=Camera` view also run while it isn't the active view, so a property
can be seen changing as the camera changes (`watch: <view>.<property> = <value>`).

### Unreal Engine 3 games (`[Unreal3]`)

UE3 games need no view sections: the gyro turns the player controller's `Rotation`.

| Key | Meaning |
|---|---|
| `MenuLevel` | By default the gyro stays off while the world is a menu level (`WorldInfo.bIsMenuLevel`). Some games keep that flag on during play (Dishonored): `MenuLevel=0` in their profile turns the check off. |
| `ZoomReferenceFOV` | The unzoomed horizontal FOV for zoom compensation, when it isn't `PlayerController.DefaultFOV` (`0` = read `DefaultFOV`). The one in `[Gyro4All]` (the settings panel's) wins over it. |

```ini
[Unreal3]
MenuLevel=0
ZoomReferenceFOV=85
```

## Finding the camera of a new game

> [!IMPORTANT]
> Gyro4All guides you with on-screen messages. Play **windowed or borderless**: in exclusive fullscreen you won't see
> them.

Most Unreal games turn the camera from `PlayerController.ControlRotation`, and Gyro4All works with no profile. Some games
keep their own look rotation somewhere else: in a vehicle actor, in a camera component, or in C++ memory that Unreal's
reflection doesn't describe. Unity has no common look state at all. The **camera probe** finds that rotation for you:
you turn the camera with the right stick, it watches what changed, tests the candidates live, and writes the result into
the game's profile.

**The short version (Unreal and Unity):**

1. Play. When the camera doesn't follow the gyro, the probe starts by itself and says so on screen (`AutoProbe=1`, the
   default). You can also start it with **Ctrl+F7** (`ProbeKey`).
2. Turn the camera with the **right stick or the mouse**, more than 30 degrees, and also up or down. Stop. Do it 3
   times.
3. When told, **don't touch the controller or the mouse** for a few seconds: the probe writes small test turns and
   watches the camera.
4. A verified result goes into the game's profile. Restart the game if the message asks you to.

The rest of this section explains each step in detail: first for Unreal games, then for
[Unity games](#unity-games-the-automatic-search).

### Unreal Engine games, step by step

The steps below use a real Cronos: The New Dawn session as the example. They use `Probe=1`, which starts the probe at the
next start of the game; [Learning a camera during play](#learning-a-camera-during-play-no-restart) explains the
automatic start, which does the same without a restart.

#### Step 1: check whether the game needs a profile

Install Gyro4All, play for a few seconds moving the controller to check whether it moves the camera, quit, and open
`Gyro4All\Gyro4All.log`. Gyro4All compares how much it turned the view with how much the camera actually moved, and says
it in one line:

```text
camera: confirmed, the camera follows the gyro (ControlRotation, view 'Camera')
camera: the gyro turned ControlRotation (view 'Camera') by 412 degrees but the camera moved only 0: the game ignores it.
        To find the camera's real rotation, set Probe=1 in ...Gyro4All\Gyro4All.ini, restart and turn the camera
        with the right stick.
```

- The check only runs on the player's own camera (view target = pawn), so scripted or fixed cameras don't trigger it.
- The first verdict needs three 2 s windows with at least 10 degrees of gyro each and no stick or mouse.
- After it, the check keeps watching. It logs `camera: stopped following the gyro` after three such windows in a row
  (about 6 s of gyro motion), and `follows the gyro again` when it does. AutoProbe starts from the first one.
- The warning also appears **on screen**, in a small box at the top of the game window, with what to do next. So do the
  probe's progress messages (capture ready, capture done, turn discarded, suggested profile written). The box is drawn
  by Windows, not by the game, so it works with DX11 and DX12, but not in exclusive fullscreen. `Notices=0` in
  `Gyro4All\Gyro4All.ini` keeps the messages in the log only.

The `status:` lines written every 30 seconds give more detail:

```text
status: view=Camera pc=SHPlayerControllerPlay_BP_C pawn=CronosCharacterPlay_BP_C target=CronosCharacterPlay_BP_C
        paused=0 cursor=0 | gyro enabled=1 motion=1 ... | applied yaw=-220.1 pitch=14.5
```

| What you see | Meaning |
|---|---|
| `view=Camera`, `applied yaw/pitch` changing, **camera moves** | The generic path works. No profile needed. |
| `view=Camera`, `applied yaw/pitch` changing, **camera doesn't move** | Gyro4All writes `ControlRotation` but the game ignores it. Use the probe. |
| `view=none` during gameplay | No pawn is possessed, or it is a placeholder `DefaultPawn` (normal in main menus). |
| `motion=0` | A controller problem, not a camera problem. See [Problems?](TROUBLESHOOTING.md). |

#### Step 2: enable the probe

Open `Gyro4All\Gyro4All.ini` and set:

```ini
[Gyro4All]
Probe=1
```

`Gyro4All.ini` holds the settings for every game in that folder. A game's profile (`Gyro4All\profiles\<game exe>.ini`)
can override any of them in its own `[Gyro4All]` section.

`Gyro4All.log` now says `probe: results in ...Gyro4All-probe.log` and `profile: probe enabled (automatic capture on
stick or mouse turns, F7/F8 manual)`. The probe writes its results to that separate file, `Gyro4All\Gyro4All-probe.log`,
which starts with a short reminder of these steps; `Gyro4All.log` only gets one line per snapshot and diff.

`F7` and `F8` (manual mode, below) are read only while the game window has focus. If the game uses those keys for
something, press them where that doesn't matter (e.g. standing still).

#### Step 3: capture camera turns

**Automatic (recommended).** With `Probe=1`, Gyro4All finds the camera by itself and tells you on screen what to do. The
gyro is **paused** while it runs, so the controller can stay in your hands.

1. **Captures.** Load into gameplay and stand still for a second (`Gyro4All.log`: `probe: automatic capture ready ...`).
   Turn the camera **with the right stick**, more than 30 degrees sideways (and a bit up or down), then stop. Repeat
   until the notice says 3 captures are done.
   - Camera turns made without the right stick (cutscenes, scripted cameras) are ignored.
   - Every rotation that followed the camera in the captures becomes a candidate: one that now holds the camera's pitch
     and yaw, or one that changed by exactly the camera's turn (a copy kept with an offset or a small lag; Hogwarts
     Legacy keeps its look rotation 3 degrees above the final pitch).
2. **Live test. Don't touch the controller.** Gyro4All writes a 3-degree turn into each candidate, exactly as a profile
   would, and watches the camera: it must turn by that amount and come back when the turn is undone, first in yaw and
   then in pitch. The camera twitches a little.
   - A candidate fails if the game rewrites it every frame (an output), or if it keeps the turn without moving the
     camera.
   - For a third-person camera the probe also checks the camera's location: the stick orbits it around the character
     (the captures measure the radius), so a candidate that only turns the view on the spot (a free camera) fails too.
   - The ones that pass are tested again in a second round.
   - Touching the stick, pausing or leaving gameplay pauses the test (it retries).
3. **Result.** A rotation that passed both rounds is **verified live**. When several pass, the probe takes one that turns
   pitch too, and among those one that **also turns the character** (`it also turns the character` in the log): that one
   is the look input that both the camera and the character read. A rotation that turns only the camera can be a camera
   stage the game rebuilds from it in other states (Silent Hill 2: the spring arm turns the camera standing still, but the
   game rewrites it while walking, and while aiming it moves only the crosshair).
   - **The game has no profile:** Gyro4All writes it, `Gyro4All\profiles\<game exe>.ini`. Restart the game to use it.
   - **The game already has a profile:** it is left untouched; the result goes to `<game exe>.suggested.ini` next to
     it. To use it, rename it to `<game exe>.ini` (replacing the old one) and restart.

   If nothing passes, Gyro4All asks for more captures (up to 8) and tests the new candidates. After that it writes only
   an unverified guess to `<game exe>.suggested.ini`. **An unverified guess never becomes the game's profile.**

Every test and its result is in `Gyro4All-probe.log` (`probe test (round N): <rotation>: MOVES THE CAMERA` /
`overwritten (output)` / `kept, camera didn't move` / ...), and the profile file lists every other rotation with what the
live test said about it. For Hogwarts Legacy, for example, the probe should verify:

```ini
; VERIFIED LIVE: the probe wrote small turns into this rotation and the camera followed them, twice.
[View.Default]
Label=Exploration
Object=ViewTarget.BehaviorStack
Offsets=0x68,0x80
RotatorSize=12
```

With a verified result, Gyro4All sets `Probe=0` in `Gyro4All\Gyro4All.ini` by itself (and in the game's profile, if that
one set `Probe=1`), and the notice asks you to restart the game: the probe keeps the gyro paused while it runs, so the
profile only takes effect on the next start. Even a verified profile was only tested on the camera of the captures: a
game with other cameras (vehicles, aiming) may need more views (see
[Learning a camera during play](#learning-a-camera-during-play-no-restart)).

**Manual.** Press `F7` to take a snapshot. Turn the camera with the right stick only (well over 30 degrees to one side
**and** some degrees up or down, without walking). Press `F8` to log the diff to `Gyro4All-probe.log`. Diffs with a
large enough turn feed an unverified guess in `<game exe>.suggested.ini` (there is no live test in manual mode).
Pressing `F7`/`F8` turns the automatic probe off for the session.

#### Step 4: read the probe output

Open `Gyro4All\Gyro4All-probe.log` (it is recreated every game session). The diff has three parts. Every line starts with
the object's **profile path**: the root (`PC`, `Pawn`, `Camera` = PlayerCameraManager, or `ViewTarget`), then subobject
names, then the object's class in parentheses. Abridged output from Cronos:

```text
probe: roots pc=SHPlayerControllerPlay_BP_C_2147478565 pawn=CronosCharacterPlay_BP_C_2147478555 camera=SHPlayerCameraManagerPlay_2147478563 ...
probe: snapshot of 159 objects, 3179 values

  rot Camera(SHPlayerCameraManagerPlay).CameraCachePrivate.POV.Rotation (P 0.00 Y 150.00 R -0.00) -> (P 55.15 Y -62.26 R -0.00)
  rot Camera.TransformComponent0(SceneComponent).RelativeRotation (P 0.00 Y 150.00 R 0.00) -> (P 55.15 Y -62.26 R -0.00)
  rot Pawn.Animation(SHCharacterPlayAnimComponent).LastAimRotation (P 0.00 Y 150.00 R -0.00) -> (P 55.15 Y -62.26 R -0.00)
probe: diff done (6 rotators, 18 numbers changed)

probe: raw diff, POV pitch 0.00 -> 55.15 (d 55.15), yaw 150.00 -> -62.26 (d 147.74)
  raw Camera(SHPlayerCameraManagerPlay)+0x388 double 0.0000 -> 55.1492  = POV pitch
  raw Camera(SHPlayerCameraManagerPlay)+0x390 double 150.0000 -> -62.2608  = POV yaw
  raw Pawn.View(SHCharacterPlayViewComponent)+0x2A0 double 0.0000 -> 55.1492  = POV pitch
  raw Pawn.View(SHCharacterPlayViewComponent)+0x2A8 double 150.0000 -> -62.2608  = POV yaw
  raw Pawn.View(SHCharacterPlayViewComponent)+0x420 double 0.0000 -> 55.1492  = POV pitch
  raw Pawn.View(SHCharacterPlayViewComponent)+0x428 double 150.0000 -> -62.2608  = POV yaw
  raw Pawn.SpringArm(SHCharacterPlaySpringArmComponent)+0x2D8 double 0.0000 -> 55.1492  = POV pitch
probe: raw diff done (39 matches)
```

| Line | What it is |
|---|---|
| `rot <path>.<Property> (before) -> (after)` | A **reflected** `FRotator` that changed (nested structs are followed up to 3 levels, e.g. `CameraCachePrivate.POV.Rotation`). |
| `num <path>.<Property> before -> after` | A reflected float/double that changed. Useful for side effects (arm length, aim offsets, auto-recentering flags) and for `OnGyro=` / `Watch=`. |
| `raw <path>+0xOFFSET double/float before -> after = ...` | **Non-reflected** memory inside the object that now holds the camera's yaw or pitch (in degrees or radians), or changed by the same amount as the camera. |

The camera's final view (`PlayerCameraManager...POV.Rotation`) always changes, but it is an **output**: the engine
recomputes it every frame, so writing to it does nothing. You are looking for the **input**: the value the stick writes
and the camera reads. How to choose:

- **Ignore the camera manager and transforms:** `Camera(...)`, `Camera.TransformComponent0`, and component world
  transforms (`+0x100`/`+0x200` in scene components, the spring arm's world rotation). These are copies of the result.
- **Ignore animation consumers:** anim instances, aim offsets, `LastAimRotation`, head rotation. They read the camera;
  they don't drive it.
- **Prefer a reflected property** (`rot` line) on the PlayerController, the pawn, a vehicle, or a camera/"control"/"view"
  component, with a name like `...Rotation_Target`, `ControlRotation`, `LookRotation`.
- **Otherwise look for a raw rotator:** three consecutive values at `+N` (pitch), `+N+8` (yaw), `+N+16` (roll) for
  doubles, or `+N`, `+N+4`, `+N+8` for floats, in a component whose name suggests control or view. Here that is
  `Pawn.View(SHCharacterPlayViewComponent)`, a rotator at **+0x2A0** and another at **+0x420**, matching in both diffs.
- If two candidates always hold the same value (current/target), list both.

#### Step 5: write the view in the profile

Turn the chosen line into profile keys (all keys: [View keys](#view-keys-viewname-unreal)):

| Probe line | Profile key |
|---|---|
| Path before `(` | `Object=` (e.g. `Pawn.View`). Omit it for `PC` + `ControlRotation`. |
| `rot ... .PropertyName` | `Property=PropertyName` |
| `raw ...+0x2A0` | `Offsets=0x2A0` (the offset of the **pitch** value, i.e. the start of the rotator) |
| `rot ... .Struct.Rotation` (nested in a struct) | `Property=Struct.Rotation` (a dotted path through struct properties, e.g. Jedi: Fallen Order's `Property=ModeOutputs.Rotation` on `Object=Camera`) |
| `double` / `float` | `RotatorSize=24` (UE5) / `RotatorSize=12` (UE4) |
| `WorldRotation=1` in the suggestion | Keep it (a component with absolute rotation, Example 3) |

Use the **default view** with `Object=` when the game always uses that camera. Use an **extra view** with
`ViewTargetClass=` when a different camera takes over in some situations (vehicles, turrets). Extra views use the view
target as their object unless `Object=` is given. Each view gets its own tab in the settings panel.

**Example 1: a non-reflected rotator in a pawn component (Cronos, UE5).** The camera is always the character's, so the
default view is redirected:

```ini
; profiles/Cronos-Win64-Shipping.ini
[View.Default]
Label=Exploration
Object=Pawn.View
Offsets=0x2A0,0x420
SurfaceUp=Pawn.RootComponent
RotatorSize=24
```

**Example 2: a reflected property on a vehicle (Pacific Drive, UE4).** On foot the generic path works. In the car, the
camera's view target becomes the car actor, and the right stick writes its reflected rotator
`CameraControllerRotation_Target` (found with an earlier, script-based version of the same snapshot/diff method). An extra
view is added that is active only while the view target is the car:

```ini
; profiles/PenDriverPro-Win64-Shipping.ini
[Gyro4All]
Views=InCar

[View.Default]
Label=On foot

[View.InCar]
Id=2
Label=In car
ViewTargetClass=BP_PlayerCarNew_C
Property=CameraControllerRotation_Target
Parent=1
; From the num lines: the car re-centres its camera unless these are cleared while the player looks.
OnGyro=IsAutoControlling:0,Camera_AutoControlAmount_target:0,Camera_AutoControlAmount_current:0
```

**Example 3: a camera component with absolute rotation (Severed Steel, UE4).** The character turns its
`FirstPersonCamera` component directly from the component's current world rotation (look input, then
`SetWorldRotation`), and copies the result to `ControlRotation` every frame, so `ControlRotation` is only an output. A
component with absolute rotation keeps its rotation twice: in `RelativeRotation` (reflected) and in its world transform
`ComponentToWorld` (not reflected), which is what the game reads back. Writing `RelativeRotation` alone is undone the same
frame. `WorldRotation=1` writes both:

```ini
[View.Default]
Label=Exploration
Object=Pawn.FPCamera
Property=RelativeRotation
WorldRotation=1
```

Gyro4All finds `ComponentToWorld` by value the first time (its quaternion equals the `RelativeRotation` one; log:
`ue: CameraComponent ComponentToWorld rotation at +0x1C0`), and only writes while the two still agree. If they don't (the
component isn't absolute, or the game is between its writes), it skips that frame and logs
`profile: view N WorldRotation not applied to ...` with the reason. The probe suggests this form by itself for attached
components whose world rotation matches their `RelativeRotation`, a camera component first.

#### Step 6: verify and clean up

1. Start the game and move the controller. With raw offsets, the log adds a line to each status line:
   `status: view object View +0x2A0=(P -13.34 Y 167.93) +0x420=(P -13.34 Y 167.93)`. If it says `(not found)`, the
   `Object=` path is wrong.
2. Check that the camera turns smoothly, that up is up, that aiming follows the camera, and that the right stick still
   works. If the camera jumps back or fights the gyro, you picked an output: try another candidate.
3. Set `Probe=0` (or remove the line) once the profile works. The automatic probe does this by itself after a verified
   result; with a hand-written profile it is up to you (while `Probe=1`, the gyro stays paused).

Raw offsets depend on the exact game build and may break when the game is updated. Prefer a reflected property when one
exists, and note the game version in the profile.

#### Learning a camera during play (no restart)

The probe (Unreal games) can also start in the middle of a game, for the camera of that moment, without `Probe=1` or a
restart:

- **Probe key** (`ProbeKey=Ctrl+F7` in `Gyro4All.ini`; `F1`..`F24` with optional `Ctrl+`, `Shift+`, `Alt+`; empty =
  none): starts the probe where you are. The same key cancels any probe, also one started with `Probe=1`.
- **Automatically** (`AutoProbe=1`, the default): when a camera that followed the gyro stops following it
  (`camera: stopped following the gyro`), or the game's camera ignores the gyro from the start, the probe starts by
  itself and says so on screen. The gyro stays on meanwhile (the camera ignores it anyway). If the camera follows the
  gyro again, or no turn with the stick or mouse is captured in 45 s (a cutscene), it gives up. At most 3 automatic
  starts per session, 30 s apart.

Then turn the camera with the **right stick or the mouse** (more than 30 degrees), stop, 3 times, and leave the
controller alone during the short live test. The verified rotation is **added to the game's profile** as a new
`[View.Auto<id>]` with `Match=Camera`, and Gyro4All uses it at once. The file is created if needed; its other views and
settings are kept, and a rotation the profile already has isn't added twice. Log:
`probe: camera learned: <rotation> added to ... as view <id> '<label>' (Match=Camera)`.

A probe started with `Probe=1` in a game that already has a profile adds its camera the same way. Only in a game with no
profile does it still write the profile's default view (a restart applies it).

**Yaw and pitch in two objects.** Some first-person games turn the character with `ControlRotation` (the yaw) and keep
the pitch in another object, e.g. the camera component's `RelativeRotation` (AMID EVIL). The live test then says
`yaw followed, pitch didn't move`.

- In every capture that turned the camera 10 degrees or more up or down, the probe also records the rotations whose
  pitch followed the camera's while their yaw stayed put (`pitch only ...` in `Gyro4All-probe.log`).
- When the best rotation turns yaw only, it tests those with pitch turns alone
  (`probe test (pitch, round N): ...: MOVES THE CAMERA'S PITCH`).
- A component's `RelativeRotation` that keeps the turn without moving the camera is tested again turned by the engine
  (`K2_AddLocalRotation`), and learned with `PitchFunction=` if that works.
- The one that passes twice becomes the view's `PitchObject=` / `PitchProperty=` (or `PitchOffsets=`). It is written
  into the view that already turns the yaw (usually `[View.Default]`; log: `probe: camera learned: yaw in ..., pitch
  in ...`), else into the new `Match=Camera` view.

So turn the camera **up or down too** in at least one capture. A component's rotation caches (a quaternion followed by
the rotator made from it, which reads back the transform) are ignored as outputs: writing them turns the view only until
the component moves.

#### What the probe covers

- **Objects:** the PlayerController, the pawn, the PlayerCameraManager, the camera's view target, and every object whose
  Outer chain leads to one of them (components and other subobjects, up to 8 levels).
- **Reflected values:** every `float`, `double` and `FRotator` property of those objects, following nested structs up to
  3 levels (vectors, quaternions, transforms and colours are skipped). Rotators are logged when any component changes by
  more than 0.5 degrees, numbers when they change by more than 0.001 (at most 150 rotator and 250 number lines per diff).
- **Raw memory:** each object's bytes up to its class size, compared as aligned floats and doubles. A value is reported
  if it now equals the camera's yaw or pitch (±0.6 degrees, degrees or radians) or changed by the camera's turn. Turns
  smaller than 2 degrees are ignored (at most 300 lines).
- **Not covered:** objects that aren't subobjects of those roots (e.g. a separate camera actor that isn't the view
  target, world subsystems) and plain C++ heap data that isn't stored inside a UObject. For those, a debugger or memory
  scanner is needed. The snapshot and diff only read memory; only the live test writes, the same small turns a profile
  would.

### Unity games: the automatic search

Normally you do nothing. Unity has no common look state like Unreal's `ControlRotation`, so with `AutoProbe=1` a game
with no `[Unity]` section gets one found by itself.

**When it searches**

- The first time the game has a perspective camera in gameplay with the mouse captured. Splash, loading and title
  screens often capture the mouse too, so a camera counts as gameplay's only once you have turned it with the stick or
  mouse, or after 45 s on it (`probe: ...: gameplay, the camera may be searched by itself`). Until then the gyro runs as
  usual, and the 2 minutes of play the searches run in count from there.
- A UI element with the pad's or keyboard's focus counts as a menu: no search and no gyro there, for up to a minute per
  camera.
- The search waits for a camera nobody is turning, since a cutscene pans (20 s at most). A menu stops a search, which
  starts over 3 s after the menu closes.
- A search that finds nothing costs little and comes back: on each new camera, once more 30 s later or after a menu, and
  when you turn the camera yourself.
- The gyro waits until the camera has had its search: usually a few seconds, and 15 s at most for the search itself.

While any search runs, a notice on screen says what it is doing and whether to keep your hands off the controller (it
refreshes every second; `Notices=0` turns it off).

**What it tries, in order**

1. **Floats named like a view angle** in the game's scripts get a tiny change for a moment, a batch at a time. What turns
   a camera goes through the live test below, and a verified pitch and yaw go into the profile with `Source=auto`.
2. **A yaw with no float:** the nearest ancestor of the camera with a `CharacterController` or `Rigidbody` is tested
   instead (`YawParent=`). With no pitch float either, pitch stays on the camera. Then, while you play, the floats of the
   scripts on the camera and its body are compared with the camera's pitch after your own stick or mouse turns. One that
   always matches (in degrees or radians, either way) is the game's pitch: it goes into the profile with
   `PitchTransform=1`, so a game that copies it to the camera only when you look around (The Planet Crafter) no longer
   undoes the gyro's pitch on your next stick turn. It needs a few turns up and down over at least 10 degrees, and stops
   for that camera once found or once no float can match.
3. **A pitch found but no yaw float,** and the pitch is one component of a vector (`offset.y`): its other components get
   the live test as the yaw first, judged by the camera alone. A value the game takes back while the camera keeps the turn
   (a yaw relative to a body that catches up with it, as in Firewatch) passes, and goes into the profile with
   `YawFromCamera=1`.
4. **Still no axis:** the camera's own ancestors up to its body (highest first, for the yaw: `YawParent=`), then the
   Transforms the game's scripts hold in their fields (a camera rig, a head, a character controller; UI elements left
   out), likeliest names first, get the same live test, turned the way a profile would (`PitchObject=`, `YawObject=`). A
   body the engine took back (`Rejected=parent N`) is skipped, so the next search tries what hangs below it. With
   Cinemachine, what its virtual cameras follow counts as the camera's rig, so the scripts there are searched deeper too.
5. **The unzoomed FOV:** with a verified camera, the scripts' floats named for a field of view (not a zoom, limit or speed)
   are compared with the camera's FOV, in both axes. One that equals it, reachable from `ObjectType`'s object, goes into
   the profile as `ZoomReference=`, with the axis it matched as `ZoomReferenceAxis=` (`unzoomed FOV?` lines in
   `Gyro4All-probe.log`). Don't aim down sights while the probe runs: a zoomed camera matches nothing.
6. **Nothing found:** Gyro4All keeps writing `Camera.main`'s rotation and watches your stick or mouse turns in the
   background for up to 5 minutes per camera; the notice says how many turns it has.

Writing `Camera.main` directly is only the last resort: it leaves the game's own state behind, so the game's stick or
mouse and the direction you walk in can stop matching the view.

**Running it by hand.** Press **Ctrl+F7** (`ProbeKey`) or set `Probe=1` in `Gyro4All.ini`. It also starts when the game
rewrites the camera, and says so on screen.

1. In gameplay, turn the camera with the **right stick or the mouse**, more than 30 degrees and also up and down, then
   stop. Do it 3 times. The gyro is paused meanwhile, unless the probe started by itself.
2. When told, **don't touch the controller or the mouse** for a few seconds: the best candidates get a 3-degree turn
   written. A value passes if the camera turns that much, the game keeps it, and the camera comes back when it is undone.
   - With no float for the pitch after 5 turns, the Transforms the scripts hold that turned with the camera are tested
     the same way (yaw on the body first, then the pitch on its rig or head).
   - Your turns also show which of the camera's ancestors turns with it: a body that stays put is not tested (it only
     carries the camera), and the highest ancestor that does turn is tested for the yaw.
   - `hier` and `rot` lines in `Gyro4All-probe.log` show how each ancestor and each script Quaternion followed your turns
     (logged only, never written).
3. A verified pitch and yaw go into `[Unity]` in the game's profile and apply at once, and `Probe=` goes back to 0. A game
   that already has a `[Unity]` section gets `profiles\<exe>.suggested.ini` instead.

If no camera turns with the stick or mouse, the probe says so: that is a fixed scene camera. If cameras turn but no value
or Transform passes, the game turns the camera from native state, which profiles don't cover yet.

`F7` alone writes the scene's cameras and look-named values to `Gyro4All-probe.log`, without changing anything. That log
also lists every candidate with its correlation and each live test's result.

## Log reference

All diagnostics go to `Gyro4All\Gyro4All.log`; the probe's results, when it runs, to `Gyro4All\Gyro4All-probe.log`.
Find the line you see (or the symptom) in the group it belongs to:

- [Start-up and installation](#log-start-up-and-installation)
- [The controller and the gyro](#log-the-controller-and-the-gyro)
- [The camera](#log-the-camera)
- [Stick fallback and stick camera](#log-stick-fallback-and-stick-camera)
- [Zoom compensation](#log-zoom-compensation)
- [Settings panel and Steam Input mouse](#log-settings-panel-and-steam-input-mouse)
- [Xbox controller translation](#log-xbox-controller-translation)
- [PlayStation controllers read by the game](#log-playstation-controllers-read-by-the-game)
- [Diagnostics settings](#log-diagnostics-settings)
- Engines: [Unity](#log-unity), [Godot](#log-godot), [RE Engine](#log-re-engine), [Genome](#log-genome),
  [Glacier (007 First Light)](#log-glacier-007-first-light), [id Tech](#log-id-tech)

### Log: start-up and installation

| Line or symptom | Meaning / what to check |
|---|---|
| No log file | Gyro4All didn't load. `winmm.dll` is not next to the game's exe (in Unreal games it must be in `Binaries\Win64` or `Binaries\WinGDK`), another mod's `winmm.dll` replaced it, or the system `winmm.dll` was loaded first (e.g. by RivaTuner's hooks, seen in Gears of War: E-Day): rename it to `version.dll`. |
| "Entry point `timeGetDevCaps` not found" | A GyroUE older than 0.4.7 named `winmm.dll`. Update: 0.4.7+ exports winmm too. |
| `settings: GyroUE folder found (former name): ...` | First start after updating from GyroUE: its `GyroUE.ini` (as `Gyro4All.ini`), `gyrolib.ini` and profiles were copied into `Gyro4All\` (never over existing files), and the old folder was renamed to `GyroUE.migrated`. |
| `engine: none detected, using Unreal` | The game's exe and folder don't look like an Unreal game (a renamed exe outside `Binaries\Win64`). Unreal is used anyway; `Engine=Unreal` in the `[Gyro4All]` section of `Gyro4All\Gyro4All.ini` (or the game's profile) sets it explicitly. |
| `engine: RE (detected)` | `re_chunk_000.pak` next to the exe: the RE Engine module is used. |
| `engine: Illusion (detected)` | The exe's name starts with `Mafia II` and an `sds` folder is next to it: the Illusion Engine module is used. `illusion: camera state ...exe+0x... (not the player's: the gyro waits)`: another camera drives the view (a menu, a cutscene, a car). `illusion: in hand: ... (weapon view)`: what the player holds and the view it picks: **Weapon in hand** with a weapon, **Default** with bare hands. The weapon view starts with the default view's settings; set the gyro's activation per view in the F10 panel, e.g. off in Default and on with a weapon. `illusion: the player's weapon not found`: another build, only the default view is used. |
| `engine: Fusion (detected)` | The exe is `mafiadefinitiveedition.exe` with an `sds_retail` folder next to it: the Fusion Engine module is used. `fusion: camera input hooked ...`: the gyro turns the camera. `fusion: camera mode ...`: the camera mode that now takes the player's input. `fusion: no camera takes the player's input ...`: a pause, a cutscene or a camera the player doesn't turn; the gyro waits. `... (another build): gyro as right stick`: the game's code isn't the known one. |
| `engine: Genome (detected)` | The exe is in a `system` folder next to `data\ini\ConfigDefault.xml` and `data\packed` (ELEX, ELEX II, Risen 3), or in a `bin` folder with `Game.dll`, `Engine.dll` and `SharedBase.dll` next to `data\compiled` (Risen): the Genome module is used. |
| `ue: core classes not found` (and a notice after 60 s) | Gyro4All can't read this game's engine data, so nothing can turn the camera and the probe can't help. Report the game with the log: the `ue: core classes missing:` line says what was found instead. |
| `deps:` lines | Before loading GyroLib, Gyro4All checks which copy of each DLL GyroLib shares with the game (Visual C++ runtime, SDL3): one already loaded by the game, or one next to its exe, is the one GyroLib gets. |
| `deps: ... older than 14.40, GyroLib ... would crash the game` | The gyro is off for the session (the game still starts). The line shows the fix: rename the game's copies so Windows' newer ones are used. `older than GyroLib's build tools` and `the game's own SDL3` are warnings only. |
| `hooks: kernel32.dll!GetProcAddress in module ... is held by another hook (<module>): ours goes in front of it` (after `overlay: a mod loader next to the game takes GetProcAddress at start: ...`) | Unity games with BepInEx: its loader (Unity Doorstop) needs that import for itself at start, so Gyro4All hooks it after start-up, in front of the loader's hook, and both work. |
| `hooks: the import of ... was written back by something else (now <module>)` | Another module (an overlay such as Epic Online Services' `EOSOVH-Win64-Shipping.dll`) rewrote a game import Gyro4All had patched. XInput imports are `patched again`, so the translated controller keeps reaching the game; others are `left to it`. |

### Log: the controller and the gyro

| Line or symptom | Meaning / what to check |
|---|---|
| `motion=0` in the status line | SDL doesn't see the controller: close remappers, try USB, check Steam Input. |
| The gyro stops mid-game, `gyro on` still logged | Look at the lines just before it: `focus: lost to <program> (window class ...)` (another window is in front) or `focus: lost to the Steam overlay`, `gyro: GyroLib suspends the gyro` (activation mode, focus, pause, menus or calibration), `gyro: motion data lost`, `gyro: GyroLib's sample count restarted` (the controller was reopened) or `gyro: the controller reads as lying still` while you hold it (no real gyro data). If `applied yaw` keeps changing, `camera: stopped following the gyro (...) - target ..., camera manager ..., CameraStyle ...` names the camera that took over. |
| The camera drifts slowly | Rest the controller in a menu for a few seconds (`bias=` in the status line should become non-zero), or use "Recalibrate gyro". |
| `gyro: automatic calibration N, during play residual limit R deg/s, time constant T s, manual reference limit M deg/s` | At start: GyroLib's automatic calibration mode (0 off, 1 menus only, 2 any time) and its limits (see [Automatic calibration](#automatic-calibration)). A drift that comes back while playing with a worn controller: raise Active drift limit (see TROUBLESHOOTING). |
| `gyro: the reopened controller has no calibration (bias 0 0 0): gyrolib.ini loaded again for its saved one (result N)` | The controller was reopened (another USB port, a Bluetooth drop) and GyroLib gave it no bias, so the camera would drift at the sensor's own offset. Gyro4All loads `gyrolib.ini` again for the saved manual calibration. |
| `gyro: calibration restored after the reopen: bias=(...)` / `calibration still missing after the reopen` (with a notice) | Whether that brought the calibration back. If it didn't, recalibrate with the controller lying still. `kept its calibration`: nothing to do. |
| `gyro: Steam's launch environment: SteamVirtualGamepadInfo ..., SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD ..., SDL_GAMECONTROLLER_IGNORE_DEVICES ...` | What Steam told the game about controllers when it started it (`set` or `not set`). Without the first two, SDL doesn't show Steam's virtual controller. |
| `gyro: Wine: PROTON_ENABLE_HIDRAW=... \| SDL_GAMECONTROLLER_IGNORE_DEVICES=... \| SteamVirtualGamepadInfo=... \| SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD=...` | Under Wine/Proton, the launch environment that decides which controllers reach the game (`unset`, `empty` or the value). |
| `gyro: Steam's virtual pad joined with the Steam Deck's own controller (one controller in the panel)` or `... with the Steam Controller itself ...` / `... with the classic Steam Controller itself ...` | The real controller and Steam's virtual pad for it (or, under the game's official Steam Input layout, the game's own Steam Input: `the game's Steam Input controller joined with ...`) both reached the game: Gyro4All joins them into one controller, with its gyro and the "Steam Input mouse" row. On Windows it is the Steam Controller (Gyro4All shows the real one to GyroLib for its touch sensors); under Wine/Proton, a controller read through `PROTON_ENABLE_HIDRAW` (the Deck's `0x28DE/0x1205`; a Steam Controller's own ID, e.g. `0x28DE/0x1303` over Bluetooth). |
| `xinput: Wine: slots 0x... (bit per slot) hidden from the game ...` | Under Wine/Proton with `PROTON_ENABLE_HIDRAW`, the real Valve controller is also a second XInput controller next to Steam's virtual pad; the game is told that slot isn't connected, so it gets each press once, through Steam's layout. |
| `gyro: Steam Input reader started (the game's steam_api64.dll)` | The game uses Steam: GyroLib also reads the controller's gyro through the game's own Steam Input (it borrows the game's Steam service and changes nothing in it). This is how the gyro works when Steam Input hides the controller and the game reads Steam Input itself (Monster Hunter Wilds). `Steam Input reader: unavailable` is normal while Steam Input has no controller. |
| `settings: SensorPacing=1 (...): motion played back in sensor time, delay automatic` (or `delay N ms`, `SensorPacing=0`) | [Sensor-time pacing](#sensor-time-pacing)'s settings, at start and when `Gyro4All.ini` or the profile is saved with a change. |
| `status: sensor pacing: delay D ms (automatic), N frames paced, P% past the last report (extrapolated), B left to GyroLib's burst delivery, S stalls` | Every 30 s while the gyro turns. D: how far behind each frame the motion is played. P: the frames whose time came after the last report read (its rate carried forward). B: frames turned as GyroLib gave them, while it spreads a Bluetooth controller's bursts itself. S: game stalls (a frame over 100 ms), whose turn goes out at once. |

### Log: the camera

| Line or symptom | Meaning / what to check |
|---|---|
| `view=none` in gameplay | The pawn is missing or a placeholder. The game may need a profile. |
| `applied yaw` changes but the camera doesn't move | A custom camera: see [Finding the camera](#finding-the-camera-of-a-new-game). |
| `camera: confirmed, the camera follows the gyro ...` / `the camera moved only 0: the game ignores it` | The follow check's verdict (see [Step 1](#step-1-check-whether-the-game-needs-a-profile)). |
| `camera: '<view>' is rewritten by the game` (or `is ignored by the camera`), `trying '<next>' (N degrees carried over)` / `the camera follows view '<view>' now (Match=Camera)` | The game switched between rotations of the same view target, and Gyro4All followed it (see [Several cameras for the same view target](#several-cameras-for-the-same-view-target-matchcamera)). |
| `probe: started during play (...)` / `probe: camera learned: ...` / `probe: stopped (...)` | A probe started from the probe key or by AutoProbe, and what became of it (see [Learning a camera during play](#learning-a-camera-during-play-no-restart)). |
| `probe: ... turns yaw only: live test of N rotation(s) that followed the camera's pitch alone`, then `probe: camera learned: yaw in <rotation> (view N '<label>'), pitch in <rotation>: PitchObject= written to [View.<key>]` | The camera keeps yaw and pitch in two objects (see "Yaw and pitch in two objects" in [Learning a camera during play](#learning-a-camera-during-play-no-restart)). |
| `profile: the profile file changed, views read again` | The profile was edited, or the probe added a view: its views apply at once. |
| `ue: ProcessEvent is vtable[N] at <module>+0x... (FunctionFlags +0x...)`, `ue: <Class>.<Function>: found (...)`, `profile: view N <Function> not called on <object>: <why>` | A `Function=` view: the engine function that turns it and where Gyro4All calls it (see [Turning through the engine](#turning-through-the-engine-function)). `ProcessEvent not found` or `has no function`: that view doesn't turn (report it with the log). `ProcessEvent(...) faulted`: calls are off until the game restarts. |
| `update rotation: <class> UpdateRotation is vtable[N] at <module>+0x... (reads RotationInput +0x... first): hooked, the gyro goes into RotationInput` | A `Property=RotationInput` view: the gyro is added to the stick's look input inside the controller's `UpdateRotation` (see [The stick's look input](#the-sticks-look-input-propertyrotationinput)). `N functions of its vtable read RotationInput first ... not found` / `not unique`: the controller's `UpdateRotation` couldn't be told apart, so that view doesn't turn (report it with the log). |
| `scene: the pawn is in a cutscene (IsInActiveCutscene): gyro paused` / `scene: pause condition '<condition>' holds: gyro paused` / `scripted scene over` | Unreal: scripted moments count as a pause, so the gyro stops as the stick does: a pawn with a reflected `IsInActiveCutscene` set, or one of the profile's `PauseConditions=` (Dead Island 2: `Pawn.CharacterMovement.MovementMode==5`, its scripted scenes fly the character). A character in flying mode doesn't pause the gyro by itself (games where the player flies). |
| `profile: pause condition '<condition>'` / `... ignored: <why>` | At start, each `PauseConditions=` entry read, or why a malformed one was ignored. |
| `scene: pause condition '<condition>' can't be read from <class> (path not found / no such number, bool or object property)` | That pawn (or controller, camera) doesn't have it, so it doesn't pause there (logged once per class). A view's `ActiveWhen=` logs the same as `scene: view condition '<condition>' can't be read from <class> (...): that view stays off`. |
| `recenter: available in view N` / `unavailable in view N (...)` | Whether the panel's recenter button works in that view (see [Settings panel](#settings-panel-f10)). |

### Log: stick fallback and stick camera

| Line | Meaning |
|---|---|
| `stick fallback: the game undid the gyro's camera writes 8 frames in a row: gyro as right-stick input; game's stick: ...` (or `forced on (StickFallbackTest)`) | The game kept putting the camera back after each gyro write (a scripted aim, or a camera rebuilt from other state), so the gyro went to the game as right-stick input (see [Stick fallback](#stick-fallback)). |
| `stick fallback:   yaw 12.30 pitch 2.10, gyro +0.45 +0.02, 16.7 ms later yaw 12.30 pitch 2.10 (the game's own turn +0.00)` | After that line, for the first 8 starts of a session: each write the game undid (the angles before it, the gyro's turn, and what was there in the next frame). Then how far the camera's yaw moved by itself over them, and the view, target and scene at that moment. |
| `stick fallback off: <why>` | The fallback ended: the game keeps the writes again, another camera, or no readable view. |
| `stick fallback:   that camera followed / hardly followed / didn't follow the right stick (correlation N in M frames)` | After a fallback that started on undone writes. Followed: the player can turn that camera, so the gyro could too, through whatever the game rebuilds it from. Didn't follow: a fixed or scripted view, where the gyro may as well be off, or a stick the game doesn't read there. |
| `stick fallback off: the stick turns nothing: ...` | The game doesn't read the controller through a path Gyro4All can change (Steam Input, its own SDL): no fallback for that camera. |
| `game's stick: radial dead zone 0.20, curve 1.50, yaw 160 and pitch 110 deg/s at full stick, 2 frames late (default, to learn)` | The model of the game's stick the fallback starts with. `(saved)`: from `StickFallbackLearned=`; `(learnt)`: learnt this session. |
| `stick fallback: the game's stick, learnt: ... (the model explains N% of the camera's motion)` | The model learnt from the camera (logged again when it changes). `(inverted)` after an axis the game turns the other way. |
| `stick fallback: StickFallbackLearned=... saved to <profile>` | The learnt model is kept for the next session. |
| `status: stick fallback: stick (x, y), game's stick: ... (learnt, explains N% / saved for this game, learning / default, learning)` | Follows the status line while the fallback runs. |
| `stick fallback test: forced on / detection only for a minute` | `StickFallbackTest=1` at work. |
| `mark 1 (F7): view 1, target ..., <scene>` then `mark 1:   -0.4 s: gyro +1.20 -0.30, written +1.20 -0.30, stick +0.00 +0.00, camera turned +0.35 -0.30, frames D6` | `MarkKey=` pressed: the last 4 s in steps of 100 ms, degrees right and up. What the gyro asked, what was written to the camera, what went to the stick, and how far the camera turned (the player's own stick and the game's turns included; `-`: not readable). `frames` counts how each frame's turn went: `D` written, `S` stick fallback, `B` stick without a camera hook, `Y` yaw to the stick (pitch written), `P` pitch to the stick (yaw written), `-` gyro off. A gyro turn the camera didn't take shows as a camera turn smaller than the written one. |
| `settings: StickFallback=0` | The fallback is off (never starts). With an engine that has no camera hook, `stick fallback: off (StickFallback=0), and the engine has no hook for this game's camera` follows, and the gyro turns nothing. |
| `panel: while it had the controller, the game's Steam Input action reads held back: N, M of them with input` | The game reads the controller as Steam Input actions (its official layout): N reads got released buttons and centred sticks while the panel was open, M of them would have had input. |
| `wgipad: the game's Windows.Gaming.Input Gamepad reads: panel shortcut kept from them` (or `RawGameController`) | The game loaded Windows.Gaming.Input and a controller is connected: from now on GyroLib's Start + Back panel shortcut is held back from the game's reads of that class. |
| `dinputpad: stick fallback on the game's right stick (N-byte state, Z ..., Rz ...)` | The first time the fallback moves the right stick of a DirectInput controller the game reads, with the axis ranges the game set. |
| `settings: StickCamera=1 (...): yaw ... deg/s, pitch ...` | The [stick camera](#stick-camera)'s settings, at start and each time `Gyro4All.ini` or the profile is saved. |
| `stick camera: on (the controller shown as XInput)` / `on (the game's own controller reports)` | The right stick turns the camera through Gyro4All; the game reads it centred. |
| `stick camera: off while GyroLib's flick stick uses the right stick` / `off while the stick fallback turns the camera` | Flick stick (which has priority) or the stick fallback has the right stick. |
| `stick camera: unavailable: Gyro4All can't hide the right stick from the game here (...)` | Steam Input or a real Xbox controller, or the game's own controller reports aren't checked yet (move the right stick). The game keeps its own stick. A `status: stick camera <state>` line follows the status line every 30 s. |

### Log: zoom compensation

| Line | Meaning |
|---|---|
| `settings: ZoomStrength=100 ZoomSource=Auto \| manual zoom on: aim LT (Hold), cycle R3, levels 55,30 against 90 horizontal, remember off, 1 reset button(s), ramp 150 ms (...)` | [Zoom compensation](#zoom-compensation)'s settings, at start and when a save changes them. `manual zoom off (needs ZoomAimButton= and ZoomLevelsFOV=)`: no manual zoom. |
| `zoom: level 2 of 2 (30 degrees)` / `zoom: not aiming` | Manual zoom's level changed (aim button, cycle button, reset button, end of gameplay). |
| `status: zoom: manual field of view 30.0, unzoomed 90.0 (horizontal degrees), level 2, gyro x0.268 at ZoomStrength 100%, Adapt to Zoom on in view 1, 0 frames without a reading` | With the status block: the FOV reported this frame (`the game's` ... `vertical degrees` when the engine reports it), the gyro's scale, and whether *Adapt to Zoom* is on in the active view. `N frames without a reading`: frames since the last block in which the engine's FOV couldn't be read and the last one was used (for up to 0.1 s). No line: nothing reported (no FOV source, or not in a gameplay view). |

### Log: settings panel and Steam Input mouse

| Line or symptom | Meaning / what to check |
|---|---|
| The panel doesn't open | Look for `overlay:` lines (DX11/DX10/DX9 games: also `panel:` lines, e.g. `panel: captured D3D11 swapchain ...`, `panel: D3D11 renderer ready ...`, `panel: no frame presented for N ms: panel closed`). Try from the game's pause menu. As a fallback, edit `gyrolib.ini` directly. |
| `overlay: Present chain (call N): called from <module>; slot 8 ...; our original <module> (starts with a jump to ...)` | D3D10/D3D11 games: who presents through the panel's hook, logged three times per session. A jump at the start of the original is another overlay's inline hook (RivaTuner's on `dxgi.dll`'s Present), which runs after the panel; a slot that no longer holds our hook was rewritten by another module. Useful when another overlay misbehaves with Gyro4All. |
| Double motion | Steam Input or another tool also turns the gyro into mouse. In the F10 panel, set "Steam Input mouse" to Block (or Convert movement): see [Steam Input mouse](#steam-input-mouse-block--convert-movement). |
| `steam mouse: blocked (Block) (view N)` / `converted (Convert movement)` / `passes through (<why>)` | What happens to Steam Input's mouse, per the panel's "Steam Input mouse" row for view N (DX12 games included). Under Wine/Proton it adds `Wine: every relative mouse motion` (a physical mouse's too), and `passes through (Wine: a panel has the mouse)` while a panel is open. |
| `steam mouse: in the last 10 s, N injected mouse motions blocked, M injected Raw Input packets emptied` | Every 10 s while Block or Convert acts: N motions stopped before they moved the cursor, M Raw Input packets emptied before the game read them. |
| `steam mouse: in the last 10 s, N injected WM_INPUT messages kept from the game` | Every 10 s while Block or Convert acts: N Raw Input messages with only Steam's motion taken from the game's message queue (the game pumps with PeekMessage). |
| `steam mouse: Raw Input reads hooked (... GetRawInputData ok/failed, ... GetRawInputBuffer ok/failed)` | `failed` on either: Block still stops the cursor, but a game that reads Raw Input or DirectInput still gets Steam's motion. |
| `mouse log: last 10 s in front: low-level ... \| WM_INPUT at the game window ... \| Raw Input read; device ...` | `MouseLog=1` in `Gyro4All.ini` (diagnostics, read at start; remove it for playing): every 10 s while the game is in front and any mouse input came, where it came from. Low-level: mouse moves and button presses before Windows applies them, injected (Steam Input's mouse) or hardware, and the last injected move's `dwExtraInfo`. WM_INPUT: Raw Input messages that reached the game window, and how many a panel (GyroLib's Steam Input mouse bridge) kept from the game. Raw Input read: how many mouse packets came through `GetRawInputBuffer`, then the packets read in the game process, per device (`0 (no device: injected)` or its `VID_...&PID_...` hardware ID), with motion, absolute packets, the summed motion and button presses. Counts only: it changes nothing. |

### Log: Xbox controller translation

| Line | Meaning |
|---|---|
| `xinput: ... shown as XInput controller N` | The controller is translated to an Xbox controller in slot N. |
| `xinput: ... not shown: <reason>` | Why it isn't: an Xbox/Steam Input/remapper controller is connected, or the game reads controllers itself (Sony's pad library, its own SDL, Raw Input for gamepads, the controller's HID device, a DirectInput game controller it reads). `XInput=2` overrides the last group. |
| `xinput: right stick hidden from` / `given back to the real XInput controller (flick stick)` | Steam Input or an Xbox controller: the game's copy of the right stick is centred while GyroLib's flick stick owns it. |
| `xinput: XInputGetState hook registered, no game module imports it yet` | The game hasn't loaded its XInput code yet, or uses another input API (then there is nothing to translate). |
| `xinput: the game reads buttons with XInputGetKeystroke` | The game takes its button presses as key events; Gyro4All makes them from the translated controller's state. |
| `xinput: WMI: the game reads controller VID:PID's DeviceID: shown as an XInput one` | The game checks which DirectInput controllers are XInput ones through WMI (`IsXInputDevice`); that controller now passes, and the game should poll it (`the game polls XInputGetState`). |
| `xinput: the game imports the HID library but hasn't opened a PlayStation controller in 30 s` | The game imports `hid.dll` (usually a sign of Sony's pad library) but never opened the controller: it is translated. If the game opens a PlayStation controller later, the translation stops (`its own PlayStation support is back`). |
| `xinput: XInput=2: the game's access to HID device 054C:0CE6 refused` | With `XInput=2` the game tried to open the controller itself (its own DualSense support) and was refused, so it only gets the Xbox controller. `Raw Input registration ... dropped` is the same for Raw Input. |
| `xinput: XInput=2: the game's Windows.Gaming.Input class Windows.Gaming.Input.Gamepad refused` | Unity only: with `XInput=2` the game's Windows.Gaming.Input gamepad support (Unity 6) is refused, so it falls back to XInput and reads the Xbox controller Gyro4All shows. |
| `dinputpad: the game opens a DirectInput game controller (VID:PID, type ...)` | The game created a DirectInput device for a controller. It only counts as the game reading controllers itself once it reads it (`xinput: the game reads controllers itself: it reads a DirectInput game controller ...`). |
| `long-press blocking available (...)` | GyroLib's *Block long press* works for your controller: with Hold or Hold to disable on a single button, a short press of that button still does its game action (when you release it); a hold only controls the gyro. For a controller the game reads itself, it becomes available after `nativepad: ... the buttons in the game's reports match SDL`, i.e. after you've pressed a few buttons in game. `unavailable` when the game reads the controller in a way Gyro4All can't change (Raw Input, DirectInput). |
| `longpress: button N tapped` / `held` | Long-press blocking at work (the first few are logged). `tapped`: a short press passed to the game. `held`: a hold whose game action was blocked. N is SDL's button number (0 south/Cross, 1 east/Circle, 2 west/Square, 3 north/Triangle...). |

### Log: PlayStation controllers read by the game

| Line | Meaning |
|---|---|
| `nativepad: the game reads 054C:0CE6 (...): N bytes, first byte 0x31, report 0x31 (DualSense, Bluetooth)` | The game reads the controller itself (Sony's pad library). `unknown layout, left alone`: a report Gyro4All doesn't know, so no native flick stick for it. |
| `nativepad: native right-stick suppression available` | The game reads the selected controller through a known report layout: GyroLib's flick options are offered at once (`the stick is checked against SDL when it moves` until the check below passes). |
| `nativepad: ... matches SDL` / `doesn't match SDL` | Whether the right stick in the game's reports agreed with SDL while you moved it. `doesn't match SDL` or `CRC isn't the expected one`: Gyro4All leaves the reports alone and the flick options disappear (report it with the log). |
| `nativepad: right stick centred in the game's reports` | Flick stick is active: the game sees a centred right stick (`passed through` when it stops, e.g. in menus). |
| `nativepad: the game's controller reports made idle (GyroLib's panel has the controller)` | While the settings panel is open (and until you release the button that closed it), the game reads an idle controller, so navigating the panel doesn't also move you in the game. `passed through again` when that ends. The controller shown as XInput, and real XInput controllers, read idle too. |
| `settings: NativeFlickStick=N (applied without a restart)` | The setting changed in a saved `Gyro4All.ini` or profile; turning it off hides the flick options again. |
| `dualsense: the game's own PlayStation support closed the DualSense unread ...` | The game's Sony library only knows the DualShock 4. `DualSenseAsDualShock4=1` (and `DualSenseAsDualShock4Learned=1`, which says Gyro4All wrote it) was written to its profile (`Gyro4All\profiles\<exe>.ini`, created if needed). The DualSense is an Xbox controller until the game restarts. Not done when the profile already has a `DualSenseAsDualShock4` value, or under Steam Input (the game can't read the real controller then, even when it supports it). |
| `nativepad: DualSense 054C:0CE6 (version ...) shown to the game as a DualShock 4` | `DualSenseAsDualShock4=1` in the game's profile: the game asked who the controller is and got a DualShock 4. Then `feature report 0x.. asked by the game: answered with ...` lists what it checked, and `output report 0x05 -> DualSense report 0x02/0x31` its rumble and light bar. `opened ... Bluetooth, shown to it as a USB DualShock 4` and `Bluetooth, ... reads, converted` for a Bluetooth DualSense. |
| `dualsense: the game rejected the DualSense shown as a DualShock 4 too ...` | The game opened the controller and closed it unread again: it doesn't use PlayStation controllers this way (Resident Evil 7 only takes a real DualShock 4 it finds through DirectInput). The DualSense is an Xbox controller from then on, and `DualSenseAsDualShock4=0` is written to the profile so it isn't learned again. This happens only when Gyro4All had learned the setting; when you or a shipped profile set it and the game closes the controller for good right after the identity line, report it with the log. |

### Log: diagnostics settings

| Line | Meaning |
|---|---|
| `xinput trace: ...` | `XInputTrace=1`: every module that calls XInput, and whether the game loads Windows.Gaming.Input, GameInput or DirectInput. |
| `trigger trace: R2 held 1.84 s; after the first 200 ms 0.951-0.972 (range 2.1%), 0 moves of 3% or more` | `TriggerTrace=1`: one line per trigger hold (past 10%, until under 7.5%). After the pull (first 200 ms), how far the held trigger moved on its own (adaptive trigger effects, vibration, the finger). Moves of 3% or more restart GyroLib's trigger damping in its "while the trigger moves" mode, so with 0 moves a held trigger stops dampening after 160 ms. |
| `motion-trace.csv` (`MotionTrace=1`) | A per-frame trace next to the log. `F` lines: GyroLib's raw yaw/pitch, the last two the paced turn. `B` lines: GyroLib's bias, 10 times a second. `M` lines mark each press of F9 (a notice confirms it). `K,x,y,yaw,pitch,used` lines: the stick fallback's deflection, the camera's turn, and which axes the learner took (with `StickFallbackTest=1` the trace starts with the fallback). For a drift report, set `MotionTrace=` to a long session in seconds (about 170 MB per hour), press F9 when the view slides, then run `tools/motion_trace_drift.py` on the file. |
| `dinputpad: the game reads controller VID:PID with GetDeviceState (N bytes, ...) into 0x... (...), called from <module>+0x... (thread ...)` | Each place the game reads a DirectInput controller from, once: the call site in the game's code, the buffer (static, heap or `on the caller's stack`) and its data format. The last `GetDeviceState` buffer is WriteWatch's `di` address (below). |
| `writewatch: armed on 0x... in N threads`, `writewatch: writer <module>+0x... (thread ...)` | WriteWatch, for finding the source of a camera value (off by default; details below). |

**WriteWatch** (for finding a camera; remove it for playing). With `WriteWatch=on` in `Gyro4All.ini` when the game
starts, Gyro4All reads `WriteWatch` again every 500 ms. Set it to what to watch:

- **A hex address** (e.g. a camera value found with an external memory tool): a hardware write breakpoint watches those 4
  bytes for `WriteWatchSeconds` (10). Each instruction that writes there is logged once, with its registers, its callers
  (stack unwind, `caller #N`, with their non-volatile registers) and code bytes; then a summary with how often each
  wrote.
- **`x:<address>`:** watches a function's entry instead (an execute breakpoint), and logs the objects it ran on (`rcx`)
  and, every 200 ms, the floats at `WriteWatchFields=<hex offset>,...` from that object.
- **`r:<address>`:** logs the instructions that read or write it (x86 has no read-only breakpoint), to follow an input
  value forward into the game's code.
- **Instead of a hex address:** `exe+<hex offset>` (an offset in the game's exe), or one of the game's input buffers
  plus a hex offset, to follow the input forward into the game: `di` is the buffer of its last DirectInput
  `GetDeviceState` (`r:di+8`: the right stick's X of a PlayStation controller), `xi` its last `XInputGetState` state
  (`r:xi+c`: the right stick's X), `ri` its last Raw Input buffer (`r:ri+24`: the mouse's X movement).
- Engine modules add names of their own that follow the object when the game replaces it (Frostbite: `cam`, the active
  camera's rotation interface; `writewatch: cam+2C4 moved to 0x...`; Red Dead Redemption 2: `cam`, the active camera).
- **`WriteWatch=on` alone** lets an engine module start a watch when something happens: Red Dead Redemption 2 watches the
  camera's direction for 3 seconds when the game undoes the gyro's writes (up to 4 times a session).

No debugger is attached, so it also works on games with anti-debugging (Denuvo). The game slows down while it is armed,
and the watch disarms itself after 100,000 hits (`too many hits`).

### Log: Red Dead Redemption 2

What the game does when it undoes the gyro's camera writes, for the first 8 times in a session (`rage: undone writes: ...`).
Offsets are for the one game build the module knows.

| Line | Meaning |
|---|---|
| `rage: camera class third person (RDR2.exe+0x339a6c0), first time this session` | The game's cameras by class (vtable). `unknown`: one the module has no name for. |
| `rage: undone writes: camera <class> ..., turned through its stored front / frame; blended from <class>` | The camera whose writes were undone. The line after it lists the last camera switches. |
| `yaw before > written > N ms later: front ..., frame ..., rendered ...` | One line per undone write: the yaw in the direction the camera stores, in its frame, and in the rendered picture. |
| `now: director request ...` / `while kept: ...` | What else the camera's update reads (a script's requests, added angles, pitch limits), now and while writes lasted. |
| `requests to the director now: heading in N ... of M polls` | How often a script's request to turn the camera was pending, checked every millisecond. |
| `camera fields, kept->undone: +0x8a8 0x0->0x101` (or `director fields`) | Fields with one value in every copy taken while writes lasted and another in every copy taken now: candidates for a condition that turns the gyro off. Numbers and flags first, then pointers, then floats. |
| `camera fields that hold the view: +0x7b0 (direction)` (or `director fields`) | Fields that keep the view's direction or heading: candidates for what to write. `+0x30` and `+0x7b0` are the known ones. |
| `over after N s: ...`, `camera fields back to their kept value: ...` | The end, and which of those fields went back once writes lasted again: the best candidates. |
| `rage: the camera keeps the gyro's writes but the picture doesn't follow: ...` | The stick fallback can't see this case: the stored direction turns with the gyro, the rendered view doesn't. |

### Log: Godot

| Line | Meaning |
|---|---|
| `godot: Godot Engine v..., interface found in N ms` / `godot: no GDExtension interface in this exe` | The engine's interface was found, or not (Godot 3 or 4.0): then the gyro only goes to the game as right-stick input. |
| `godot: camera <scene>::<path>` (`: turned through the profile's values`) | The active camera changed, and whether the profile has its values. |
| `godot: search: yaw followed by ...` / `godot: search: test <value>: ...` | What moved with the camera, and the live test of each: `turns the camera`, `undone by the game` or `kept, but the camera doesn't follow`. |
| `godot: camera ...: yaw ..., pitch ...` | What the gyro turns from now on, as saved in the profile. |
| `godot: mouse mode ..., tree ..., player ..., ...` | The menu signals changed. The gyro stops while the mouse is free, the game or the player's node is paused, or a control has the pad's focus. |
| `godot: Look=: the game doesn't let the player look (...)` / `all conditions hold` | A `Look` condition turned the gyro off, or back on. |
| `godot: the player turned the camera but not the values the gyro turns: searching again` | The values aren't the look state any more (a game update?). |

### Log: Unity

| Line | Meaning |
|---|---|
| `unity: IL2CPP runtime attached (reflection exports found)` / `unity: API ready (...)` | The game's scripting runtime was found, and which optional signals it has (FOV, pause, cursor: a stripped build can lack them, which only loses that signal). `reflection exports missing`: no probe in this game. |
| `unity: the managed call <method> threw an exception` | A Unity call failed, usually on an object the game just destroyed. The first 20 are logged. |
| `unity: Cursor.visible=... lockState=...` | Every change of the cursor's state (`lockState`: 0 None, 1 Locked, 2 Confined). |
| `unity: the cursor is hidden but not locked ...: the gyro stays off this camera` | Without a profile, a hidden cursor that isn't locked means the game has no mouse look here, so the gyro leaves that camera alone. `the cursor isn't locked, yet the camera turned with look input` means the rule may be wrong for this game; a profile (the probe) isn't subject to it. |
| `unity: the camera doesn't answer look input (a fixed scene camera): the gyro stays off it` / `the camera answers look input again` | Three 2 s windows with stick or mouse input and no camera motion; two windows with motion bring the gyro back. Then `gyro off: no gameplay view (target fixed scene camera)`. Menus, pause and the panel don't count. |
| `unity: the gyro turned Camera.main by N degrees but it stayed M: the game rewrites its Transform; gyro as right stick` / `the camera keeps Transform writes again` | The game rebuilds the camera: the gyro goes to the stick and the probe starts by itself. A small test write every few seconds notices when writes stay again; a new camera starts over. |
| `unity: learnt the game's pitch clamp: A..B deg` | The game pulled a pitch written past its clamp back to the same value 3 frames in a row: the gyro's turn stops there from now on. |
| `unity: the gyro turned the profile's values by N degrees but its camera moved only M` | With `CameraField=`: the profile's values don't turn the camera. The profile may be outdated. |
| `unity: profile path: field <name> not found on <class>` / `unity: profile: ...` | A `[Unity]` path doesn't fit the game: a wrong name, a static field, or a value of the wrong type. Logged once each. |
| `probe: the camera that turns with the stick or mouse: <hierarchy>` / `probe: camera VERIFIED: pitch <class>.<path>, yaw <class>.<path> -> <file>` / `probe: no camera: ...` | The Unity probe's steps. Details in `Gyro4All-probe.log`. |

### Log: RE Engine

| Line | Meaning |
|---|---|
| `re: TDB 70 ready`, `re: via.Application ...`, `re: gyro frame hooked before LateUpdateBehavior` | Start-up: the type database, the engine's application object and its per-frame steps (all listed once, `name(priority)`) were found, and the gyro runs once per frame before that step. `re: ... the gyro can't run in this game` says which part failed. |
| `re: camera <controller> (type N[, animation][, paused])` | The player camera's current controller. `MaximumOperatable (type 0)` is free look, where the gyro turns the camera; anything else (`FullAnimation`, `ElasticRotation`...) is a scripted camera and the gyro stays off. `re: camera no player` in menus and loading. |

### Log: Genome

| Line | Meaning |
|---|---|
| `decima: aiming test DeathStranding.exe+0x... (...): view Aiming`, `decima: aiming on: view Aiming (weapon type 5, other id 0x1fffff = none, flags 0x10)` | Death Stranding Director's Cut: the player's aiming bit, the one the game's own `DsIsPlayerAimingWeapon` tests, switches the view to *Aiming*. With its Activation Mode Always on and the default view's Off, the gyro works only while aiming. `aiming test not found` instead: a build whose code doesn't match; there is no *Aiming* view and the default one works as usual. |
| `genome: layout from code (ELEX code shape): camera struct +0x1C0 (pitch +0x3A0, ...), ..., camera update slot 37` | Start-up: the offsets the module uses, read from the game's own code rather than fixed, so another build of the same code works too. The code shape names the game whose compiled code matched (ELEX, ELEX 2 or Risen 3). `; not found: <what>` names what this build's code didn't give, and what is off because of it (no pause detection, ...). Risen 3: `genome: the exe's code is encrypted until it starts (Steam DRM): read on the first frame` comes first, and the layout line once the game runs. |
| `genome: no camera hook for this build (its code doesn't match the known shapes, ...): the gyro goes to the game as right stick` | A build whose code the module doesn't know (a game patch, another store's build): the layout line says what is missing. The gyro still works, sent to the game as right-stick input (less exact; still off in menus where the UI state stack or the game mode is known), as in the other modules without a camera hook. `tools/genome/shapes.py` shows which code shapes stopped matching. |
| `genome: turn function ELEX.exe+0x... hooked`, `genome: angle function ...: spurious turns (heading to itself) dropped` | Start-up: the gyro's yaw turns the player's heading right after the game's own turn of it, and a rounding artifact of the game that made the camera creep right while the gyro was on is removed. `not found` instead: the yaw is written to the heading directly (the camera may lag and creep right). |
| `genome: camera "cam_normal"` (or `cam_ranged`, `cam_game_alt`, `cam_ui_world`, ...) | The active camera. The gyro turns `cam_normal*` and `cam_game*` (view *Default*; ELEX II aims with `cam_game_alt` too) and `cam_ranged*` (view *Ranged aim*, ELEX); other cameras (menus, dialogs) keep it off. |
| `genome: aim mode from ELEX2.exe+0x... (gCCombatSystem2_PS::IsInAimMode: ...)`, `genome: aim mode on: view Ranged aim` | ELEX II aims with its gameplay camera, so the game's aim mode (the same check as its `IsInAimMode`) switches the view to *Ranged aim* while aiming. With the aim view's Activation Mode Always on and the default view's Off, the gyro works only while aiming. |
| `genome: game mode 0x20 (menu: gyro off)` | Risen 3: the game's mode (0 in gameplay; 0x20 its menu, 1 the pause menu, others loading screens). Anything but 0 keeps the gyro off. |
| `genome: UI states Game > PauseMenu` | The game's UI states, bottom to top. Anything on top of `Game` (`PauseMenu`, `GameMenu`, `QuickSlotWheel`, `GameWorld`, ...) is a menu: the gyro is off. ELEX II keeps its gameplay camera behind its menus, so this is what tells them apart there. |
| `genome: Risen: ProcessBegin and ProcessMovements hooked; gyro as the game's turn actions ...` | Risen (first frame): the gyro goes into the game as its own turn input, like the right stick's, so the game's menus, dialogs and cameras treat it the same. The line lists what was read from the game's code: the yaw's and pitch's scales, the input modes the gyro runs in, and `small turns' precise angle on` (the game rounds turns under about 0.014 degrees a frame to nothing; Gyro4All gives the player's small turns their exact angle). `genome: Risen: no camera hook for this build (...)` instead names what this build's code didn't give; the gyro then goes to the game as right stick. |
| `genome: Risen: input mode 3 (inventory): gyro off` | Risen: the game's input mode. The gyro runs in normal, melee, bow, crossbow, magic, cast, levitate, beast and nautilus; any other mode (inventory, map, log, character, dialog, trade, loot, the pause menu, ...) keeps it off. |
| `status: genome: Risen: heading turned X, gyro yaw Y, rest Z deg; elevation ..., gyro pitch ...; stick turns merged N, gyro yaws not taken M; small turns made precise K (changed D deg)` | Risen, every 30 s: the player's turn and the camera's elevation in gameplay against the gyro's. `rest` is the right stick, about 0 with it idle. `merged`: frames where the stick and the gyro turned together. `not taken`: gyro turns the game didn't give the character (a menu or a camera that locks it). |
| `status: genome: heading turned X, gyro Y (...), rest Z deg; spurious turns dropped N` | Every 30 s: the heading's turn in gameplay against the gyro's. `rest` is the right stick or mouse, about 0 with them idle (anything else is drift). |

### Log: Glacier (007 First Light)

| Line | Meaning |
|---|---|
| `glacier: aim <camera> for N ms ...` | One line per L2 aim (the first 40 of a session), and for any camera whose view didn't follow the gyro (`NOT FOLLOWED`, up to 200): what became of the aim point (`point turned`, or skipped: `none`, `unreadable`, `near`, `far`), how often the game rewrote it (`rewritten by the game`), the turn asked against how far the view moved, and the game's own mouse/keyboard input meanwhile (`game mouse input`, `keyboard`, `cursor moved`). Mouse input during an aim that didn't follow: the game took the aim from the mouse (it switched to its keyboard-and-mouse controls); keep the mouse still while playing with the controller. |
| `glacier: gyro press for N ms ...` | One gyro activation: degrees asked against degrees the view moved, how long after the first 0.5 degrees the view responded, and each camera it went through (`orbit`, `no state`, `old state`). The first 20, then only those with 250 ms or more before the view responded (up to 300). |
| `glacier: transition camera <camera> ...` | One stretch of gyro frames on a camera that blends others (L2's zoom): `on an old orbit state` when it took over an entity with an earlier camera's state, how many frames turned the cameras, whether the view followed, and the orbit update's list. The first 12, then those with something to report (up to 300). |
| `glacier: camera <camera> has an orbit state the orbit update doesn't use` | Once per entity: the active camera looks like an orbit camera but the game doesn't update it, so the gyro turns the list's cameras too. |
| `glacier: the game set camera <camera>'s angles itself for N ms ...` | The game was setting the camera's angles every frame (007 First Light: a change of framing on a ledge); the gyro's turn was written again after each. Only from 250 ms on, up to 100 lines. |
| `glacier: orbit update's list, new set: ...` | Each set of orbit cameras the game updates, the first time it appears. |

### Log: id Tech

| Line | Meaning |
|---|---|
| `idtech: the view stops at N degrees up` (or `down`) | id Tech 6+ (DOOM 2016, DOOM Eternal): the view's pitch limit, learnt the first time the gyro pushes against it. The gyro's turn stops there from then on (otherwise the stick fallback took the stopped view for undone writes). |

## How it works

```text
DualSense --HID--> SDL3 (inside gyrolib.dll)
          --> GyroLib: calibration, fusion, gyro space, smoothing, curves, activation, views
          --> gl_update() -> yaw/pitch delta in degrees
          --> Gyro4All, on the game thread once per frame:
                scene   <- GEngine -> GameViewport -> World -> LocalPlayer -> PlayerController,
                           Pawn, PlayerCameraManager view target, WorldSettings pauser
                gating  <- focus, pause, cursor, "no gameplay view" (main menu DefaultPawn)
                apply   -> profile view rotation += delta  (default: ControlRotation)
```

The diagram shows the Unreal module; the other engine modules read their own scene the same way, through the core's
`Engine` interface.

### The proxy DLL

`winmm.dll` is a proxy for the system DLL of the same name. It also exports all of `version.dll`, so it can be renamed to
`version.dll`. Either way, every export is forwarded to the System32 DLL with its own file name, so the game behaves
normally.

### The per-frame hook

- The per-frame hook is an import-table patch of `PeekMessageW`. Unreal pumps window messages on the game thread once
  per frame, which is a safe place to read and write game objects. The game's own code is never patched.
- **Protected exes** whose import table is only a stub filled in later by the protector (e.g. Gears of War: E-Day):
  Gyro4All hooks `user32!PeekMessageW` inline with [MinHook](https://github.com/TsudaKageyu/minhook), and finds the
  swapchain through the vtable of the real System32 DXGI factory (so it doesn't fight Streamline, ReShade or RivaTuner
  over the `dxgi.dll` exports). The log says which mode is used (`hooks: ... import-table hooks` /
  `inline hooks on exports`); `GYRO4ALL_INLINE=1` in the environment forces inline mode.
- **Guarded memory:** every memory read through reflection is guarded, so a missing object or property disables the
  feature instead of crashing the game.

### Showing the controller as XInput

**What is patched.** The game's imports of `XInputGetState`, `XInputSetState`, `XInputGetCapabilities`, `XInputEnable`,
`XInputGetKeystroke` (by name or ordinal, including delay-loaded ones: UE 5 delay-loads `XINPUT1_4.dll`) and
`XInputGetStateEx` are patched in the game modules only, so SDL inside GyroLib never sees the virtual controller.

- Once per frame, Gyro4All copies the SDL state of GyroLib's selected controller into the slot it answers for (the
  first one with no real controller), and turns `XInputSetState` into SDL rumble.
- `XInputGetKeystroke` gets key events made from the translated state's changes (buttons, triggers, stick directions,
  with key repeat): some games read every button that way and only the sticks with `XInputGetState` (ELEX).
- When the controller appears or goes, Gyro4All posts `WM_DEVICECHANGE` to the game's `UnrealWindow`s, because Unreal
  only checks empty XInput slots after that message.

**When the controller is shown (auto mode).** Gyro4All waits 2 s after the controller appears. It stays off if a real
XInput controller is connected, or if the game shows signs of reading controllers itself:

- **Sony's pad library** (`libScePad*.dll` or `hid.dll` imported, also delay-loaded, or `libScePad` loaded) only counts
  for a PlayStation controller: other controllers are still translated there. `hid.dll` imported alone counts for 30 s
  after the controller appears, and after that only once the game has opened a PlayStation HID device (Monster Hunter
  Wilds imports it and never does).
- **For any controller:** an SDL of the game's own; `RegisterRawInputDevices` for joysticks/gamepads; the game reading a
  DirectInput game controller (`GetDeviceState`/`GetDeviceData` on a joystick/gamepad device; creating DirectInput or
  its devices doesn't count: RE Engine games do that only to identify controllers); or `CreateFileW` on the controller's
  HID device (only without a Sony library, whose enumeration opens every HID device).

**`XInput=2`** (forced). The game's `CreateFileW` on PlayStation/Nintendo HID devices (and on the selected controller's)
fails with access denied, also inside a separate `libScePad.dll` (whose import table is patched for that hook only), and
its Raw Input registrations for joysticks/gamepads are dropped. Sony's pad library and direct HID code then see no
controller, as when another program holds it exclusively. Not available on protected exes (inline-hook mode).

### WMI's XInput check

Some games make XInput devices only of the DirectInput controllers that WMI calls XInput (Microsoft's `IsXInputDevice`
sample: Battlefield 4, 007 First Light), so they would never poll the translated controller. Once the game creates a WMI
locator, Gyro4All hooks WMI's in-process property reader (`IWbemClassObject::Get`) and shows the `DeviceID` of every HID
game controller (joystick, gamepad, multi-axis) as an XInput one (`HID\VID_xxxx&PID_xxxx&IG_00\...`). The game's own
check then takes it as an Xbox controller, whatever the engine.

- PlayStation controllers are left out when the game reads them itself (auto mode).
- A controller listed so reads as connected to `XInputGetCapabilities` in the slot it will get, until it is shown (some
  games pick the slot once).

### Flick stick with the game's PlayStation support

`NativeFlickStick=1` (`nativepad.cpp`). Sony's pad library (as `libScePad.dll` or linked into the exe) opens the
controller's HID device with `CreateFileW` and reads input reports with `ReadFile` / `GetOverlappedResult(Ex)`.

1. Gyro4All follows the Sony handles the game opens for reading (`CloseHandle` ends that). When a read completes, it
   notes the right stick in every report it returned (one read can hold several, of the device's
   `InputReportByteLength`): report `0x01` (USB, bytes 3-4), `0x31` (DualSense Bluetooth, bytes 4-5) or `0x11`
   (DualShock 4 Bluetooth, bytes 5-6). Bluetooth reports must carry the expected CRC32 (0xA1 + report).
2. As soon as the game reads the selected controller through one of these layouts, Gyro4All declares native stick
   suppression to GyroLib, so its flick stick settings show without touching the stick.
3. While GyroLib then asks for it, the stick bytes in the game's copy are set to 128 (and the CRC recomputed).
4. Whenever the stick is held away from the centre, the game's raw stick bytes are still compared with SDL's: a clear
   mismatch withdraws the suppression for that controller.

`NativeFlickStick` applies when the INI is saved. The controller and GyroLib's own SDL reading are untouched.

### DualSense as a DualShock 4

For games whose Sony library predates the DualSense (`nativepad.cpp`).

**Detection.** The game's Sony library opens every controller it finds: one it supports stays open and is read at once,
one it doesn't is closed unread.

- A DualSense opened, closed unread and not open 5 s later (with a Sony library among the game's imports) makes Gyro4All
  write `[Gyro4All] DualSenseAsDualShock4=1` into the game's profile, and translate the DualSense to XInput for that
  session. The library only looks for controllers when the game starts (not on `WM_DEVICECHANGE`, tested in Mortal
  Shell), so the new identity can only work from the next start.
- It also writes `DualSenseAsDualShock4Learned=1`, and writes nothing when the profile already has a
  `DualSenseAsDualShock4` value.
- Nothing is learned or taken back in a session where Steam Input had the controller: the game can't read the physical
  DualSense then, so closing it unread says nothing about its support.
- If on that next start the game opens the DualSense shown as a DualShock 4 and closes it unread too (5 s, none open),
  the learned identity is taken back: the DualSense is translated to XInput at once, whatever else the game reads
  controllers with (Resident Evil 7 also creates DirectInput), and the profile gets `DualSenseAsDualShock4=0` (the
  `Learned` key removed).
- A value the user or a shipped profile set is never changed. A profile can also ship the key.

**The emulation.** With the key set, on the game's own handles to a DualSense:

- `HidD_GetAttributes` reports a USB DualShock 4 (054C:09CC, version 0x0100), and `HidP_GetCaps` / `HidP_GetValueCaps`
  its report sizes and feature reports.
- `HidD_GetFeature` answers the DualShock 4's calibration (from the DualSense's), address and firmware reports; the
  game's feature writes are not passed on.
- Input reports are rewritten as DualShock 4 USB reports. Over Bluetooth, Gyro4All reads the longer reports itself and
  hands the game converted ones.
- The game's DualShock 4 output report (rumble, light bar) is sent as the DualSense's (with its CRC over Bluetooth).

### RE Engine module

`src/engines/reEngine/`. The main thread there only waits for window messages, so there is no `PeekMessageW` frame.

- The module finds the type database (TDB) in the exe, `via.Application` through its runtime type, and that object's
  table of per-frame steps (module entries). It swaps one entry's function pointer (a data write, no code patched), so
  the gyro runs just before that step, on the game's update thread. `FrameEntry=` in `Gyro4All.ini` picks the step
  (default `LateUpdateBehavior`, after the game has applied the stick).
- Field offsets come from the TDB by name. Layouts follow [REFramework](https://github.com/praydog/REFramework)'s SDK
  (MIT).
- The camera code is per game. In Resident Evil 7, the scene is `app.ObjectManager` (found among the exe's static
  singleton slots) -> `PlayerObj` -> its `app.PlayerCamera` component. The gyro rotates the free-look controller's
  `<rotation>` quaternion (yaw about the world's up axis, pitch about the camera's own horizontal axis, within the
  controller's `XRotateLowerLimit`/`XRotateUpperLimit`), which the game turns into the camera every frame.
- Games with Capcom's anti-tamper (Resident Evil Requiem, Pragmata) also need REFramework installed, to switch the
  anti-tamper off; RE7 doesn't.
- `tools/reEngine/tdbdump.py` lists a game's types and field offsets from its exe, offline; `tools/reEngine/README.md`
  explains how to find a new game's camera.

### Swarm Engine module

`src/engines/swarm/` (Saber Interactive: Warhammer 40,000: Space Marine 2).

- The game window is pumped by a thread of its own (the startup thread only pumps the splash screen), which becomes the
  game thread.
- The view's angles are the third-person camera controller's `float pitch, yaw`, in degrees. The module finds the
  controller's vtable through the code of its constructor, and the controller itself with a heap scan on a thread of its
  own (again after loading screens).
- The pitch stops at the on-foot camera's limits (70 up, 75 down), or wherever the game's own stick took it further
  (aiming).
- The camera rig, render camera and view matrices are copies rebuilt from those angles every frame.
- The game opens the DualSense through both `CreateFileW` and `CreateFileA`.

### The settings panel

- **DX12:** the panel hooks the DXGI factory and swapchain vtables (`Present`, `ResizeBuffers`) and subclasses the game
  window to forward input. These hooks are only installed if the panel is enabled in `gyrolib.ini`. Set `ui.menu_key=`
  (empty) and `ui.gamepad_menu_shortcut=0` to run with no graphics hooks at all.
- **DX11, DX10 and DX9** (GyroLib's DX12 panel can't draw there): GyroLib's static ImGui panel, with the same widgets and
  settings, from `Gyro4All\gyro4all.dll`. `winmm.dll` loads it once such a game has made its swapchain (D3D10/D3D11) or
  device (D3D9). In DX12 games it loads it for the Gyro4All settings window, drawn by its own DX12 renderer after
  GyroLib's overlay, on the same queue.
  - The panel's frame is built on the game thread after `gl_update` (GyroLib's context has one owner thread) and drawn
    just before the game's `Present`: D3D11 inside a device context state of its own (the game's whole pipeline state is
    swapped out and back), D3D10 with a state block, D3D9 with a state block plus its render targets.
  - On an HDR swapchain (scRGB or HDR10, D3D11), the panel is composed in linear light with the UI white at 203 nits, as
    GyroLib's DX12 panel does; the DX12 renderer composes the same way.
  - Under wrappers that hand the game proxy objects (ReShade as `dxgi.dll`, `d3d11.dll` or `d3d9.dll`), the panel draws
    on the real swapchain or device inside them, after their effects and overlay (`overlay: swapchain ... not used: the
    panel draws on the real swapchain inside it`).
  - Its own ImGui exports nothing, writes no `imgui.ini` and never changes the mouse cursor. It navigates with GyroLib's
    selected controller, like the DX12 panel; Escape closes it.
- **Finding the swapchain.** The panel finds the game's swapchain through the game's own `dxgi.dll` factory imports
  (protected exes: the real System32 factory). Some protectors resolve the graphics imports themselves, so those imports
  are never called.
  - For games that ship NVIDIA Streamline (DLSS), Gyro4All also hooks Streamline's proxy factory
    (`sl.interposer.dll`: its `CreateDXGIFactory*` exports and `slUpgradeInterface`) as soon as it loads, and uses it
    when the game makes its factory there without calling its own import
    (`overlay: the game makes its DXGI factory through Streamline ...`). The panel then sits above frame generation, as
    with the game's own factory; games whose import is called first stay on it.
  - When Streamline's queue and swapchain report different devices (e.g. ReShade under Streamline), the panel renders
    with the queue under Streamline's proxy (`overlay: queue and swapchain devices differ: ...`).
  - It never keeps the game's swapchain alive: when the game releases it (e.g. toggling frame generation), the panel lets
    go at the same moment (`overlay: the game released its swapchain: released swapchain ...`) and attaches to the new
    one.
  - Verified in RE Requiem with DLSS frame generation on and off and toggled both ways, with ReShade and REFramework.

### Steam Input mouse: the hooks

What the [Steam Input mouse](#steam-input-mouse-block--convert-movement) row does in non-DX12 games (`steammouse.cpp`):

- **Cursor and mouse messages:** a low-level mouse hook (`WH_MOUSE_LL`) drops injected mouse motion while the game is in
  front. DirectInput's exclusive mouse installs a low-level hook of its own on every `Acquire` (DOOM 2016 acquires it
  when gameplay starts), and Windows calls the newest hook first, so Gyro4All installs its hook again after each
  acquisition (and each time blocking starts).
- **Raw Input:** the low-level hook doesn't stop Raw Input, and DirectInput 8 reads its mouse through Raw Input too.
  Inline hooks on win32u's `NtUserGetRawInputData` / `NtUserGetRawInputBuffer` (user32's exports when win32u lacks them)
  see every caller's reads, DirectInput's own included. They set the motion of device-less relative mouse packets (the
  injected ones) to zero, and keep their buttons and wheel. Convert counts that motion before emptying it.
- GyroLib's own bridge confirms Steam's mouse from Raw Input messages it never gets in these games, so it never
  intercepts anything itself here: Gyro4All applies the row's choice.

## Performance

Gyro4All's per-frame work is roughly 50–100 µs on the game thread, plus 15–40 µs in the `Present` hook while the panel is
closed. Benchmarks in Returnal showed no measurable FPS or frametime change. See
[`bench/BENCHMARKS.md`](../bench/BENCHMARKS.md).

## Building from source

Requirements:

- Visual Studio 2022 or newer with the C++ desktop workload (MSVC, CMake 3.24+). C++20.
- Git Bash (for the helper scripts).
- The dependencies in `third_party/` (not in the repository): `bash tools/fetch-deps.sh` gets them. It downloads
  MinHook, ImGui and Vulkan-Headers, and builds the x64 and x86 GyroLib SDKs from GyroLib's source at the commit pinned
  in `tools/gyrolib-sdk.sh`. What is already there is kept.

```bash
bash tools/fetch-deps.sh          # third_party/ (once)
bash tools/build-gyro4all.sh      # -> build/Gyro4All/Release/winmm.dll
bash tools/test-gyro4all.sh       # build + unit tests (tests/profile_tests.cpp, no game needed)
bash tools/package-gyro4all.sh    # build + build/release/Gyro4All-v<version>.zip (installable release)
```

For 32-bit games, put `ARCH=x86` before the build, test or package script (`build/Gyro4All-x86`, zip
`Gyro4All-v<version>-x86.zip`).

Gyro4All links the static MSVC runtime. `gyrolib.dll` is delay-loaded by full path from the `Gyro4All` subfolder.

From a source checkout, `tools/deploy-gyro4all.sh` installs into a game (`remove` as a second argument uninstalls; an
existing `gyrolib.ini` is never overwritten; it picks x86 or x64 from the game's exe):

```bash
bash tools/deploy-gyro4all.sh "D:/Games/MyGame/MyGame/Binaries/Win64"
```

Repository layout:

| Path | Contents |
|---|---|
| `src/core/` | The engine-neutral mod: proxy, hooks, GyroLib wiring and per-frame host logic (`host.cpp`), settings, XInput, panel (`overlay.cpp`), the `Engine` interface (`engine.hpp`) |
| `src/engines/<engine>/` | One module per game engine (`unrealEngine/`, `unity/`, `reEngine/`, `genome/`, ...). The Unreal one: UE reflection access (`ue.cpp`), scene and views (`ue_engine.cpp`), the profile's views (`ue_profile.cpp`), camera probe (`ue_probe.cpp`) |
| `src/engine_registry.cpp` | The engine modules linked in (`engine_registry_x86.cpp`: the x86 build's) |
| `tests/` | Unit tests of the parts that need no game (`profile_tests.cpp`) |
| `profiles/` | Per-game profiles |
| `tools/` | Build, deploy and benchmark scripts; the `gyroprobe` sensor test tool; per-engine debug and camera-finding tools in `tools/<engine>/` (each with a README); `tools/camtrace/` for engines without reflection |
| `bench/` | Performance measurements |
| `docs/` | User documentation: this file, `GAMES.md`, `TROUBLESHOOTING.md`, `CREDITS.md` |
| `MODLOG.md` | Development journal: findings, offsets, dead ends |
