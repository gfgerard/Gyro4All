# MODLOG: universal gyro aiming for any game (Gyro4All, formerly GyroUE)

Goal: Controller gyro turns the real game camera in any single-player game (or multiplayer without anti cheat), without mouse emulation 
or gyro to stick.

## 2026-12-22: Mafia II: Definitive Edition: F10 opened a panel that didn't show (since v1.16.0)

- Symptom (Steam, with ReShade as `dxgi.dll`): the gyro works, F10 is received and the log says `panel open`, nothing on
  screen. The log had `swapchain ... is D3D10` and `D3D10 renderer ready`; v1.15 on the same PC had `is D3D11`.
- Cause: Call of Juarez's fix asks the device for `ID3D10Device` first, taking a D3D11 device never to answer for it. It does,
  once anything in the process called `ID3D11Device1::CreateDeviceContextState` for `ID3D10Device` (who does it here was not
  looked for). Checked with a small program: a D3D11 device answers only for `ID3D11Device` before that call, for both after.
- Fix (`src/panel/dxgi_api.hpp`, used by `overlay.cpp` and `panel_main.cpp`): when the device answers for both, its feature
  level decides. The same program: D3D10 devices report 10_0 / 10_1, the D3D11 one 11_0 before and after the call.
- Verified in Mafia II (Steam, ReShade, Steam Controller 28DE:1302 through Steam Input): the user sees the panel again and the
  gyro works; the log says `is D3D11`, `D3D11 renderer ready ... (feature level B000)`. Call of Juarez (DX10) not run again.

## 2026-12-22: Cyberpunk 2077: the weapon wheel and pop-ups through the game's blackboards

- The game's blackboards can be read by name. `gameBlackboardSystem` (a game system) `+0x48` = DynArray<Handle<blackboard>> (90 of
  them). A blackboard: `+0x48` DynArray of its fields' names (FNV-1a 64), `+0x58` DynArray of their values in the same order
  (24-byte variants: the type's address with bit 0 set when the value is inline, the value at `+0x8`), `+0xD0` its own name.
- Bools set while each is open, all with gyro and stick fallback off (`red_engine.cpp`, `kOverlayFlags`; log `red: <name> open: gyro
  off` / `closed`): weapon wheel `UI_QuickSlotsData` `UIRadialContextRequest`; radio and vehicle call `UIGameData`
  `Popup_Radio_IsShown` and `Popup_VehiclesManager_IsShown`; phone `UI_ComDevice` `ContactsActive` and `SmsMessengerActive`. A Bool
  never set in the session has no type yet (0): read as closed.
- Not used: `quickhackPanelOpen` (the view still turns while scanning), `Popup_IsShown` (tutorials and other pop-ups).
- In game: the weapon wheel (5 times) and the phone contacts turned the gyro off and back on (log). The radio, the vehicle call and
  the phone messages haven't shown in a log yet, so their fields are **not confirmed**.
- `PlayerStateMachine` (with `gamePSMVehicle` and the like) isn't among those 90: it is a blackboard per entity, elsewhere.
- `games/Cyberpunk2077/blackboards.py [seconds]`: read-only, prints the blackboards' inline values by name as they change.

## 2026-12-22: Cyberpunk 2077: the passenger's view in a scripted chase

- 1.17.0 turned the gyro off for the whole scene (`neither on foot nor seated`): the camera is the player's
  `gameFPPCameraComponent`, but its flags match none of the known states. Recorded in the nomad prologue's chase
  (`games/Cyberpunk2077/passenger_sampler.py`, read-only, 20 Hz): moveComponent `+0x158` 0, FPP `+0x400` 0, FPP `+0x418` 0,
  `+0x454`/`+0x460` 0/30, limits pitch -21/80 and yaw +-180. The look node turns the head as on the chair (yaw `+0x1AC`, pitch
  `+0x1B0`, read back at FPP `+0x42C`/`+0x430`). The same three flags at 0 also show while a save loads, with all limits 0.
- `red_engine.cpp`: any combination of the flags other than on foot and the vehicle seat is written like the chair; gyro off
  while the yaw limits are 0. Each change of the flags is logged with the limits (`red: first-person state: ...`).
- First build, in game: the gyro turned the view but stalled, 67 times in about 90 s (`the camera doesn't follow the look node
  now`). From the recording, and the fixes:
  - The outputs trail the node's totals: 0.27 degrees median, 7.6 at the 99th percentile, 15.4 at most, never over 10 for two
    samples in a row. The check allowed 10 on every frame. Now the gyro goes off only after 300 ms of difference.
  - The yaw goes from 180 to -180 and back (the stick turns all the way round; 38 times in the scene): the check took that for a
    360 degree difference, and `limit_turn` stopped the gyro at 180. Now differences are taken around the circle, and with
    limits of +-180 the yaw isn't clamped and the value written wraps.
  - Paused, the node keeps our writes without taking them, and the view jumped 9, 37 and 30 degrees on resuming. Now, when its totals
    haven't moved for 150 ms after a write, the writes are undone and the turn dropped until the camera moves (retry every
    500 ms). The chair has it too; the on-foot pitch and the vehicle seat don't.
  - The 300 ms wait after a change of the limits is for the chair only: in the chase they also ramp (drawing a weapon), with
    the camera following the node.
- Second build, in game (GOG): the chase ran 79 s with the gyro on throughout, no stall (67 before); chairs before and after
  it written as before, gyro off only while sitting down or getting up. The game wasn't paused in the chase, so dropping the turn
  when paused is **not tested in game**. A first-person cinematic with a free look may now take the gyro too.
- The game's own states (names in the exe and `final.redscripts`): `GameplayTier` (`Tier1_FullGameplay`, `Tier2_StagedGameplay`,
  `Tier3_LimitedGameplay`, `Tier4_FPPCinematic`, `Tier5_Cinematic`), `gamePSMVehicle`, `gamePSMHighLevel` and other `gamePSM*` enums,
  probably in the `PlayerStateMachine` blackboard. Where their current values are in memory: not found. A vehicle passenger
  without a weapon still counts as driving (gyro off): the flags above don't tell them apart.

## 2026-12-22: Core: a key held as the panel opens stayed pressed for the game

- The Last of Us Part II, after opening the panel with the keyboard: the prompts kept switching between keyboard and
  controller. The game picks the device in `exe+0x139BFC0`: controller while the pad has input, else keyboard and mouse while
  any key bit (three qwords at `+0x10A78` of `[exe+0x4250BB8]`), mouse button (`+0x10A90`) or mouse motion (`+0xE5F0`) is set;
  the result is `+0xE5D8` (1 = keyboard and mouse). Read live with no key down, bit 38 of the third qword stayed set, and
  `+0xE5D8` went to 1 every time the pad was still. The bits were clear while the game wasn't in front.
- The game registers the mouse and the keyboard for Raw Input (`exe+0x19EA730`). While a panel has the mouse the window
  procedure consumes every WM_INPUT, the keyboard's too: a key pressed before the panel opened (the menu key) lost its release.
- Now the keys held as a panel takes the input are remembered, and their release reaches the game, through WM_INPUT and
  through WM_KEYUP (`releases_held_key`, `overlay.cpp`). Not tested in game yet.

## 2026-12-20: Core: GyroLib's Start + Back panel shortcut kept from the game

- Symptom (MOLDRISE, Godot): Start + Back opened GyroLib's panel and both buttons also reached the game (pause and map).
- Frame-level masks (`longpress::Mask` hide/tap from the per-frame host) don't work for this: games read the controller on
  their own threads, ahead of Gyro4All's frame. A lone press held back there and replayed as a tap reached MOLDRISE twice
  (the first report already had it): its pause opened and closed. So the decision is made on every read the game makes.
- `core/menu_chord_filter.hpp` (`MenuChordFilter`, unit-tested): a lone Start or Back is held back up to 40 ms for its
  partner; both down: both hidden until both are up; a lone press released inside the window is given as a 50 ms press;
  held longer it goes through 40 ms late. Window from a measured DualSense (USB, two-finger combos): gap median 6.2 ms,
  p90 11.7 ms, max 20.6 ms (16 combos). Enabled while the game has focus, the panel isn't neutral, the overlay is
  available and GyroLib's gamepad menu shortcut is on (`host.cpp`).
- Applied on each read path:
  - `nativepad.cpp`: the game's own PlayStation HID reports (`chord_filter`, per device, Create 1/0x10, Options 1/0x20).
  - `xinput.cpp`: the controller shown as XInput and real XInput slots (`filter_chord`, per slot; `XInputGetState`,
    `XInputGetStateEx`, `XInputGetKeystroke` for the translated pad). New: the inline export hooks now also cover
    `XInputGetStateEx` (ordinal 100, xinput1_3/1_4). MOLDRISE under Steam Input read Steam's virtual pad only through it,
    called from `MOLDRISE.exe+0x12697fe` (its SDL) after `GetProcAddress`, so nothing filtered it (`XInputTrace=1`:
    `xinput1_4.dll!XInputGetStateEx called from MOLDRISE.exe+...`, no `the game polls` line). The game never polled
    `XInputGetState`, registered Raw Input only for mouse and keyboard, and opened no DirectInput controller.
  - `dinputpad.cpp`: `GetDeviceState` (DIJOYSTATE/DIJOYSTATE2) and `GetDeviceData` (Start/Back events taken out, the
    filtered state's changes appended while the game's buffer has room). Button numbers: vendor 054C Back 8 / Start 9,
    045E and Steam's virtual pad 28DE:11FF Back 6 / Start 7; other controllers left alone.
  - `host.cpp` Steam Input actions: `hk_vdigital` filters the game's reads of its Start and Back actions (reads the other
    action itself). Actions: an engine's `steam_menu_actions` (No Man's Sky; the game's action reads are now hooked on the
    accessor route too, so they also read released while a panel captures the controller), or the old-Steamworks reader's
    `button_start` / `button_touchpad` (Horizon Zero Dawn).
  - New `wgipad.cpp`: Windows.Gaming.Input `IGamepad::GetCurrentReading` (slot 8, Menu/View) and
    `IRawGameController::GetCurrentReading` (slot 13; vendor 054C buttons 8/9, 045E and 28DE 6/7). Once the game has
    loaded `Windows.Gaming.Input.dll`, a worker thread of ours (MTA) activates the statics and patches each class's
    shared vtable once a controller exists. Calls from Gyro4All's folder (GyroLib and its SDL) pass.
- Not covered: GameInput, Raw Input/HID reads of non-PlayStation controllers, a real controller's `XInputGetKeystroke`,
  other DirectInput/WGI controllers (unknown button numbers). The first button still reaches the game when the second
  comes more than 40 ms later.
- Builds x64 and x86, unit tests pass. In game: only MOLDRISE's HID route before the 40 ms window and Steam Input fix;
  the XInputGetStateEx, DirectInput, Steam Input action and WGI paths are untested.

## 2026-12-20: The Last of Us Part II (Naughty Dog engine): the cameras

- `tlou-ii.exe`, Steam build 19297819 (PE timestamp `0x687DF976`, image size `0x9A68000`), not encrypted. Found by comparing
  its code with Part I's (same class names, same function shapes), with the game closed, then checked in a 90 s read-only
  memory recording in play (no Gyro4All writes).
- Prepare is vtable slot `+0x220` (Part I `+0x260`). `CameraControlStrafe` vtable `exe+0x2C17EB8`, Prepare `exe+0x81ECC0`, shared
  with the swimming cameras (`exe+0x2C18A70`, `+0x2C18EC0`, `+0x2C19320`), balance `+0x2C0BCA8`, free rope `+0x2C10538`, stick
  `+0x2C11158`, knocked down `+0x2C11848` and off balance `+0x2C16800`. `CameraControlZoom` `exe+0x2C1B900`, Prepare `exe+0x83FAE0`.
  `CameraControlAnimatedStick` `exe+0x2C0B708`, Prepare `exe+0x7E1C00`. `CameraControlVehicle` `exe+0x2C1A6F0`, Prepare `exe+0x831530`.
- Strafe: yaw block `+0x1C40`; curves `+0x1CF0` (eye at its `+0x10`, target at `+0x50`), applied pitch, low and high `+0x1DA8`, `+0x1DAC`,
  `+0x1DB0`, accumulator `+0x2710`, view direction `+0x1BD0`. The target is a cubic only with the byte `+0x68` of the curve's
  first pointer set; else it is two straight lines through points 0, 3 and 6. Part I has the same switch. In play the byte
  was 1, and the cubic curve gave the displayed pitch exactly (median error 0, 99% within 0.05 degrees; the linear form was
  up to 1.6 degrees off). The displayed yaw is 180 minus the first yaw lane, as in Part I (median error 0). Curve range seen:
  67.9 up to 72.8 down; one other strafe camera, 21.1 up to 13.5 down. Nominal FOV `+0x2128` = `+0x1E38` = 73.74, global scale 1.05,
  displayed 77.43.
- Zoom: directions `+0xAA0` and `+0xAB0`, blend `+0xAC0`, output direction `+0xAE0`, kind `+0x9A0` (12 = hint), stick ignored `+0xB52`.
  Pitch limits (getter `exe+0xAEC200`, the same offsets in its stick block at `+0x5C0`): override `+0x68C`, up `+0x910`
  (valid `+0x914`), down `+0x918` (valid `+0x91C`). In play: blend 0 throughout, the output direction equal to the displayed view,
  the first direction within 0.4 degrees of it (weapon sway, as in Part I); no override (-1), up 65 and down 85, both valid,
  and the aimed view stopped at exactly 65 up and 85 down. Kind 0 and flag 0 in ordinary aims. Displayed FOV 55 aiming, 50
  and 65 in others. While aiming starts or ends, a strafe and a zoom camera are both in state 2.
- Animated stick: angles `+0xEC0`, limits `+0xEC8`. Seen in play in an animated scene (not only the rope): state 2, FOV 75, limits
  yaw 24 / -24, pitch 4 / -9; the gyro turned it (about 250 native turns, none dropped) up to the pitch limit.
  The gyro went the wrong way there (the character lying on the ground): which way each angle moves the view depends on the
  scene. The angles turn a frame (orientation `+0xF50`) about its up and side axes, by `exe+0x7DF030`; with the view (`+0xDB0`)
  upright in it, positive yaw looks left and positive pitch up; rolled 180 degrees in it (the rope), right and down. With a
  stick block (`+0xD40` set) and byte `+0xDC1` = 0 they turn the view in its own frame: left and down. The game's stick step
  (`exe+0x7E38B0`) subtracts the stick from the yaw and picks the pitch's sign from the same byte and poses. Gyro4All now
  takes both directions from the two orientations (`AnimatedAxes`): compared with `exe+0x7DF030` run offline on 4000 random
  poses (8000 turns), every direction agreed. In game (the character lying on the ground) the view follows the pad. Part I keeps the rope's fixed directions (its frame's offset is not known).
- CameraManager (vtable `exe+0x2F1A018`): generation-checked handle at `exe+0x92B6C10`. Not a stack of indices as in Part I
  but a circular list: head node `[manager+0x108]`, next node `+0x8`, the camera's handle `+0x10`, its generation `+0x18`. Object
  generation `+0x94`, state `+0x2E8`; the current camera is the first one whose state is neither 1 nor 4
  (`GetCurrentCameraIncludingOverride`, `exe+0x1B20190`).
- FOV: displayed horizontal, in degrees, manager `+0x160` (its render camera starts at `+0x130`); projection scale X `+0x1F0` and
  Y `+0x204` (both exact against that FOV in every sample, 16:9), forward `+0x190`; strafe's own `+0x1E38` times the global scale
  `exe+0x382D7B0`; its settings' `+0x2128`. Frame time: `[exe+0x4250BB8]+0x2E0` (0 in pause, read so).
- Support: the Naughty Dog module now keeps each game's addresses in a `Layout` (`kPart1`, `kPart2` in `naughty_dog_camera.hpp`),
  picked by the exe's name and checked against its code (the three updates' first bytes, the vtable slots, the FOV getters)
  before any hook. `active_camera` walks Part II's list (at most 64 nodes) and Part I's stack as before; the free, aim, swim and
  rope cameras are turned with Part I's code. `tlou-ii-l.exe` is detected but has no layout (stick fallback). Unit tests cover
  the list. Vehicles get no gyro, as in Part I.
- In game (DualSense, Steam Input off for the pad): hooks free=1 aim=1 animated=1, FOV layout verified; the free camera turned
  by the gyro (60k native turns, none dropped or partial, 99% of updates turned), the zoom camera aimed (FOV 77.43 to 55.06
  and back, zoom compensation from the displayed FOV). `rejected` counts the shared strafe update called for cameras not on
  screen (balance, rope, knocked down). Not yet seen with the gyro: hints, swimming, diving, the rope camera, the scope.
- No gyro near doors (the stick still turned): the game puts `CameraControlStrafeAutoGenerated` (vtable `exe+0x2FBF3E8`,
  Prepare `exe+0x1FC8E70`, object `0x2040` bytes, constructor `exe+0x1FD8D40`, factory `exe+0x1FD9910` registered with its name
  at `exe+0x256D40`) at the top of the list in state 2, above the strafe camera; `active_camera` returned none ("not the
  active control"). Its constructor calls `CameraControlStrafeBase`'s (`exe+0x814200`, vtable `exe+0x2C17A78`), as the strafe
  camera's does, so the yaw lanes `+0x1C40`, curves `+0x1CF0`, applied pitch `+0x1DA8` and direction `+0x1BD0` are shared; the
  accumulator `+0x2710` and the configured FOV `+0x2128` are the strafe camera's own (past its end). Its Prepare turns the
  yaw lanes with the strafe camera's function (`exe+0x1FCFDC0`) and passes `+0x1DA8` through the world pitch limit
  (`exe+0x1ED6560`). Gyro4All hooks it (`Mode::strafe_auto`): yaw as the strafe camera, pitch written to `+0x1DA8`, no
  configured FOV read (the zoom reference learnt from the strafe camera stays).
- Gyro pitch undone while riding (worst at a gallop): the strafe camera pulls its accumulator `+0x2710` back to rest (seen
  0.54) while the smoothed stick pitch `+0x1DBC` is idle (`|x| <= 0.01`, `exe+0x8215DF`); rate from `exe+0x1FC7D70`, new value
  from `exe+0x1ED7110`. `+0x1DD8` (a last-input time read by that rate) stayed at its "never" value while the stick moved.
  Gyro4All now writes back after the update the accumulator it wrote before it, when the stick was idle and the value is
  within `+0x1DAC`..`+0x1DB0` (Part II only: `free_stick`; Part I's equivalent not checked). Counted in the status line
  ("pitch kept from recentring").
- That alone didn't free the pitch on horseback: there `[+0x2960]` is 3 and `+0x297A` 0 (the stick sets it to 1), and the
  strafe update eases the applied pitch `+0x1DA8` towards the accumulator through `exe+0x37EE30` (`exe+0x81F41C`), so slowly
  that the view stayed around 0.3-0.45 while the accumulator followed the gyro from 0 to 0.7. On foot `+0x2960` is -1 and
  the applied pitch equals the accumulator. Gyro4All now writes its pitch to both after the update (same conditions).
- All camera classes of the exe, read statically (each `CameraControl*` name string -> its registration -> factory -> vtable),
  and which read the right stick: the stick is at `info+0x54` of the update's argument, read through `exe+0x1FC4F90` (x) and
  `exe+0x1FC4FE0` / `exe+0x1FC4DC0` (y). Their callers give the cameras the stick turns; none of these seen in play:
  - Turned since as the strafe camera (`strafe_like_vtables`; its fields and its update `exe+0x81ECC0`, already hooked; their
    vtables differ from its in two to six slots), not tested in game: Balance `exe+0x2C0BCA8`, FreeRope `+0x2C10538`, Stick `+0x2C11158`, KnockedDown `+0x2C11848`, OffBalance
    `+0x2C16800`, Evade `+0x2C0DFB8` (its Prepare `+0x7EA270` only jumps to `+0x81ECC0`).
  - Not programmed (nor the ones below): Vehicle `exe+0x2C1A6F0` (Prepare `+0x831530`), Follow `exe+0x2C0F790` (Prepare `+0x7F6790`, slots `+0x248`, `+0x430`, `+0x448`):
    own code, angles not identified.
  - A shared "look around" helper, `exe+0x1F005F0` (stick step `+0x1F01060`, two floats at its `+0x18` / `+0x1C`): Animated
    `exe+0x2C0A1F0`, AnimatedOverride `+0x2F39680` and AnimatedAdjusted `+0x2C0A570` (helper at camera `+0x410`), Fixed `+0x2C0ED98`
    and FixedLookAround `+0x2C0F110` (`+0x3A0`), Spline `+0x2FAFE60` (`+0x420`).
  - AnimatedStickPan `exe+0x2C0B0A8` (slot `+0x378`, `exe+0x7DE870`), CameraLookAround `exe+0x2C11EF0` (slot `+0x248`, angles likely
    `+0x3F0` / `+0x3F4`), Snorricam `exe+0x2C17010` (slot `+0x248`, `exe+0x813480`).
  - No stick read found in their own functions: BruteThrow, Cinema, CinemaFixed, CinemaFollow, the death cameras, Pivot,
    SemiFixed, Manual, Rewind, ScreenShot, ModelViewer, AnimatedPhotographMode (UNCHARTED 4's phone camera has its angles
    outside the camera, so this one may too).

## 2026-12-19: The Last of Us Part I (Naughty Dog engine, Steam build 18995818)

- Tested the x64 `tlou-i.exe` version 1.1.4.0 with `version.dll` beside the executable (PE timestamp
  `0x685BEBE1`, image size `0x8451000`). Its T1X message pump is too infrequent for reliable
  GyroLib updates; a single owner worker wakes on Present or a 16 ms timeout. Camera writes run
  within the relevant native camera updates. The upstream module validates the camera signatures
  and vtables on its first frame and requests stick fallback if the layout is unsupported.
- The active CameraManager is resolved from the generation-checked handle at `exe+0x4729AA8`
  (vtable `exe+0x29F3660`). Stack head `+0x188`, entries `+0x190`, stride `0x38`; previous/parent
  chain `+0x32/+0x34`, object generation `+0x98`, type bits via `+0x50` and index
  `exe+0x48062A8`, active state `+0x2B8` = 2. Unrecognized active overrides are rejected.
- Free view: `CameraControlStrafe` (vtable `exe+0x2D2F290`, Prepare `exe+0x16B2B4C`).
  Four yaw lanes at `+0x3D0..+0x3DC`; the pitch accumulator `+0xB78` is mapped through the
  eye/target Bezier curves at `+0x498/+0x4D8` and native bounds `+0x52C/+0x530`.
  Aim: `CameraControlZoom` (vtable `exe+0x2D316D0`, Prepare `exe+0x16CED88`).
  Rotate the two directions at `+0x9A0/+0x9B0` together, preserving their fourth components
  and blend at `+0x9C0`. Its pitch limits, read from the code (the stick's turn `exe+0x18244C4`, check `exe+0x10CDAB0`,
  getter `exe+0x1825544`): override for both at `+0x60C` when not negative, else up `+0x890` (valid byte `+0x894`) and
  down `+0x898` (`+0x89C`), copied through the globals `exe+0x5E8B52C` / `exe+0x5E8B528` from the
  camera's `+0xAE8` / `+0xAEC`. Read in play while aiming: 65 up, 85 down, no override (-1); the globals differ in menus.
  The game checks them only while the stick moves, and then brings a view beyond them back, so the gyro stops there, and
  at 85 degrees at most. The gyro's stop itself is not tested in game yet.
- Rifle with a telescopic sight (memory read in play, without Gyro4All): the same `CameraControlZoom`, blend `+0x9C0` = 1,
  displayed FOV 28.07 degrees horizontal (16.01 vertical, the projection agrees) against 77.25 free, same limits (65 up, 85
  down). Turned with the stick, the stored pitch stopped at 64.6 up and 85.4 down. The gyro in the scope is not tested yet.
- The gyro stopped answering while the FOV widened after aiming. Recorded in play: for the ~0.75 s blend both controls are
  active (state 2) and updated, `active_camera` still gives the `CameraControlZoom` on its way out, and only it was turned:
  the `CameraControlStrafe` kept the yaw from before the aim, so the view (forward vector at manager `+0x210`) went back to
  it. The stick turns both. Now every updated strafe and zoom control gets the same turn (`TurnLedger`). Works in game (DualSense, Steam Input off).
- Zoom compensation lost in some zooms without aiming: a `CameraControlStrafe` with its own narrow FOV (56.06 degrees
  horizontal displayed, for 1 to 4 s, no `CameraControlZoom` updates) became the unzoomed reference, so the gyro went back to
  x1.0 while zoomed. A strafe FOV under 80% of the learned one no longer replaces it. Strafe cameras also widen, to 90.64
  for a few seconds, and 77.25 is 85% of that: it must become the reference again. The narrow one is not retested in game.
- No gyro while swimming or diving: other camera classes, which `active_camera` refused. `CameraControlStrafeSwimBase`,
  `...SurfaceSwim` and `...SwimUnderwater` (vtables `exe+0x2D30040` read while diving, `+0x2D30458` at the surface, `+0x2D30870` never seen)
  use Strafe's Prepare and differ from its vtable only in the destructor and a few slots from `+0x370` on (follow point).
  Read in play while swimming (`+0x2D30458`): same yaw and pitch fields, the curve gives the displayed pitch (-11.80), range
  23.5 up to 41.9 down, nominal FOV 75. They are turned as the free view now. The diving camera's pitch curve (37.21 up to
  33.95 down) first rises to 37.76 at 0.047, so the strictly falling check refused it: the gyro now uses the curve from its top
  on (`curve_top`). Swimming and diving work in game (DualSense over USB, Steam Input off). Balance, free rope and
  off-balance cameras also use Strafe's Prepare (`exe+0x2D278C0` to `+0x2D2E750`) and still get no gyro.
- The game has its own gyro aiming for the DualSense (`MENU_GYRO_AIMING`, `gyro-aiming-sensitivity-x/y`), only while aiming. Left
  on, it adds to Gyro4All's: measured 3.5 degrees of camera per degree of controller while aiming against 2.7 free (2.1
  expected with the zoom compensation, sensitivities 2.6 and 2.4), so the compensation seems not to work. With it off
  in the game's options: 2.0 while aiming, as expected.
- Hints (L3 when the game offers one): a `CameraControlZoom` of kind 12 (`+0x8A0`, FOV 65) turns to the place by itself. Its
  Prepare (`exe+0x16CEFAB`) zeroes the right stick and keeps `+0xA52` = 1 meanwhile; recorded: set from the second frame to
  3 s later, cleared as the next `CameraControlStrafe` comes in, 2 s before this camera goes. The gyro is off while it is
  set (gate "the game shows a hint"). Normal aims: kind 0, flag 0. In game the gate came on for a hint and no turn was queued meanwhile.
- Hanging upside down from a rope (Bill's Town): `CameraControlAnimatedStick` (vtable `exe+0x2D27520`, Prepare `exe+0x167D980`),
  an animation's camera turned by the stick within limits. Two angles in degrees at `+0xE60` (yaw, pitch), then yaw max and
  min, pitch max and min at `+0xE68` (75, -75, 35, -70 there); pose without them `+0xAE0`, view `+0xD10`. They are in the
  camera's own frame, and that camera is rolled 180 degrees (up is -1): read at 14.86 / 2.17, the view was that much to the
  world's left and up, so positive yaw is right and positive pitch down on screen. The gyro is added to them before
  Prepare, in the Default view, without zoom compensation. In game it turns the view; stick and gyro directions agree.
- Jitter: the gyro frame was woken by Present and its turn taken by the camera update on another thread, out of step: in
  that scene 16% of the game frames (median of the 2 s windows with a single camera updating; at most 18%) took no turn and
  the next one two, the same fault as Tomb Raider (2013)'s (2026-11-29). On foot the same count is 0-1%, with single
  windows up to 22%. The worker's 16 ms timeout also ran
  updates between frames; 1% of the updates turned without a new sample, and each holds the sensor pacing off for a
  second (1207 of 1542 frames unpaced, 0 in earlier sessions); whether the timeout caused those isn't measured. Now the
  first camera update of each game frame asks the worker for the gyro frame and waits for it (4 ms at most), as the
  Foundation module does; Present and the timeout only run it while no camera updates. Log: `synced`, `late` (waits that
  ran out). Not tested in game.
  Both original methods occupy vtable slot `+0x260`. Direct camera reads from the owner
  worker were intermittently inconsistent; moving the source snapshot to the native callback
  after its update resolved the missing gyro in both views. The owner queues integrated turns
  for the active identity; the native callback validates that identity again before writing.
  The timer at `[exe+0x6433108]+0x2E0` is zero in pause; cursor, focus and panel gates also apply.
- Zoom: the manager's displayed horizontal FOV at `+0x1E0` agrees with perspective scale X
  at `+0x270`; Y at `+0x284` gives the vertical FOV. The reference is the strafe nominal
  FOV at `+0x888` multiplied by the game's global FOV scale at `exe+0x35635C4`, learnt only
  once the displayed projection matches it. The debug/default global (70 degrees) was unsuitable.
  The reference remains through aim, resets on manager generation changes, and respects
  `ZoomReferenceFOV=`. The strafe settings getter (`exe+0x16800D8`, vtable slot `+0x338`)
  and the scaled FOV getter (`exe+0x1680078`) establish the layout.
- Local gameplay on Gyro4All 1.14.0 / GyroLib 1.4.0, Steam Controller (2026) via wireless receiver,
  Steam Input on, the game's built-in motion aiming off: both axes worked in free view and
  ordinary aim, F10 opened and closed, pause stopped turns. With Adapt to Zoom on at 100%,
  the measured displayed FOV was 78.75 degrees horizontal free (49.6 vertical) and 60 aimed
  (36.0 vertical), with gyro multiplier 1.000 / 0.704; the free-view multiplier returned to 1.000.
  The scoped sniper rifle was not yet available in the playthrough. Scope optics, other controllers,
  Steam Input off, other executable builds, the alternative `tlou-i-l.exe`, and all game transitions
  need further gameplay testing. The upstream port uses the main branch's existing first-open
  panel fix and is a separate build from the above playtest.
- Upstream port built locally on the 1.17.0 tree with the pinned GyroLib 1.5.0 SDK. The x64 Gyro4All
  suite passed 2,133 unit checks and 32 proxy checks. The SDK settings and distribution tests
  that failed under long Windows paths passed when retried with short test directories.

## 2026-12-19: DOOM Eternal: the translated controller shown too late for the game's XInput check

- Symptom (Game Pass 1.0.56.0 and Steam builds): gyro works, `shown as XInput controller 0`, then `game polls per slot
  0/0/0/0`: the game never reads the buttons and sticks.
- The game polls all four XInput slots (`XINPUT1_3.dll`) right as it registers Raw Input for its window (mouse flags
  0x230), ~0.3 s after Gyro4All's first frame, and afterwards only polls a slot that was connected. Auto mode showed the
  DualSense ~5 s later: `dinput8.dll`'s enumeration opens its HID device, which counts as the game reading it until it
  has been closed unread for 5 s. The posted `WM_DEVICECHANGE` (`DBT_DEVNODES_CHANGED`) starts no new check.
- Steam log of 2026-12-03: 0 polls for 10 s after the controller was shown; the window lost and regained focus (Raw Input
  registered again), and slot 0 had 3209 polls by the next report. So it worked or not depending on a focus change after
  the controller was shown. Inferred from logs; the game's code wasn't read.
- Change: `Engine::reads_xinput_only()` (idTech: `DOOMEternalx64vk` only). The controller is shown with no wait for the HID
  sign or the grace period, and until then the first free slot reads as connected, at rest, while a HID game controller
  is plugged in (`xinput_wmi.cpp`'s list, read at most every 500 ms), unless the frame refused the controller (Xbox pad,
  Steam Input).
- Works in game (controller, connection and Steam Input state not recorded). Open: a controller that connects or reconnects during play may
  still need a window switch (Alt+Tab and back).

## 2026-12-19: Roboquest (demo): pitch through the engine (`PitchFunction=`)

- `RoboQuest-Win64-Shipping` (UE4, float rotators), first person. PC `BP_IngamePlayerController_C`, pawn `BP_Guardian_C`,
  PCM `PlayerCameraManager`. `PC.ControlRotation` (+0x288) turns yaw only (it turns the character).
- The pitch is `Pawn.cameraPivot.RelativeRotation` (`SpringArmComponent`, yaw 0, about 3.2 degrees above the camera's pitch).
  The probe's memory write there was kept but the camera didn't move, so it learned the yaw alone. Likely cause: the engine
  only takes a new `RelativeRotation` when it recomputes the component's transform.
- New profile key `PitchFunction=` (with `PitchProperty=`): the pitch turned through a reflected function
  (`K2_AddLocalRotation`), stopped at 89 degrees up or down. The probe tests a pitch-only `RelativeRotation` again that way
  when the write is kept and the camera stays, and learns the key.
- Profile `profiles/RoboQuest-Win64-Shipping.ini`. In game, with no profile: the probe's second try passed both rounds and
  wrote the same keys by itself, read back at once. The 89 degree stop: not checked in game.

## 2026-12-18: Gyro4All Manager: old Visual C++ runtimes

- `Core/OldRuntime.cs`: the rule of `src/core/deps.cpp` before the game starts. `msvcp140.dll` or `msvcp140_2.dll` (the
  two that `gyrolib.dll` imports) beside the game's exe older than 14.40: the install (and **Fix it...** on the page of a game that has Gyro4All) offers to rename it and its old companions
  (`msvcp140_1.dll`, `msvcp140_2.dll`...) to `<name>.gyro4all.bak`, only those that System32 (SysWOW64 for 32-bit games) has in
  14.40 or later. Removing Gyro4All gives them back. Windows' own copy old or missing: a link to Microsoft's Redistributable.
- Not checked under Wine/Proton: the game's prefix isn't the manager's.

## 2026-12-18: Gyro4All Manager: GOG Galaxy and Heroic covers

- `Core/Pictures.cs`: a game's cover and banner from the launchers' own caches, nothing downloaded. Steam as before
  (`appcache\librarycache\<appid>`). GOG Galaxy: `%ProgramData%\GOG.com\Galaxy\storage\galaxy-2.0.db`, tables
  `WebCache` (`releaseKey` `gog_<product id>`), `WebCacheResources` (`filename`) and `WebCacheResourceTypes`
  (`verticalCover`, `background`, `squareIcon`); the files are `.webp` under `webcache\<user id>\` (`gog\<id>\` and
  `generic\<n>\`, where `<n>` is not the row's id), found by file name. Read through Windows' `winsqlite3.dll`, read-only
  URI; missing under Wine, where it is logged and skipped. Heroic: `%APPDATA%\heroic\images-cache\<sha256 of the URL>`
  (no extension), URLs from `store_cache\{legendary,gog,nile}_library.json` (`art_square` tall, `art_background` /
  `art_cover` wide), matched by `install.install_path` or by the Epic AppName / GOG id. Only pictures Heroic has shown
  are cached.
- Dead ends: the Xbox app's `LocalCache\imageCache\<hash>` (150x150 JPEGs, no map to a game; `GameArtCache` folders
  empty) and the Epic launcher's `Saved\webcache_*` (Chromium cache).
- `Game.StoreId` (Steam app id, GOG product id, Epic AppName); `SteamAppId` is it for Steam games only.

## 2026-12-18: Gyro4All Manager: presets instead of the default settings

- `Core/Presets.cs`: any number of named copies of a game's `Gyro4All.ini` and `gyrolib.ini` (without the per-game keys), in
  `presets\<id>\` of the manager's data folder; `settings.json` has each name with its folder (`Presets`) and the last one
  used (`LastPreset`), which a new install offers. Names: up to 40 characters, unique without case or extra spaces.
- Saving asks for a new preset (the default) or an existing one to replace; a new one can't take a name already used.
- Called presets, not profiles: a profile is the game's camera file.
- The old default settings become a preset once (`ImportDefaults`, `DefaultsImported`), named after their game; the
  `defaults` folder stays. `DefaultsFromDir` is gone.
- `PresetOf` (install folder to preset) tells the game's page which preset it has; `Installer.SameSettings` whether both still
  have the same values, without per-game keys, controller calibration and what the mod adds. Using one asks first.
- Checked in the window with demo games: import, empty and repeated names, save, install with one, use, rename, delete.

## 2026-12-18: Gyro4All Manager: games usable while the scan goes on

- `Scanner.Scan` hands over each game once it is complete (`read`), and never changes it or takes it back. With an empty
  list (the start), `MainWindow.AddTile` puts each one in its place by name, and its page works at once: install, settings,
  play. Nothing is selected until the user picks a game or the scan ends (then the first by name).
- "Update all", "Look for games again" and the language wait for the end. A scan with games already listed still replaces
  the list at the end, with the page locked; it waits for a running install first (`_job`, `_replacing`).
- Checked in the window with a copy slowed to 1.5 s per game and demo games: installed in one mid-scan, state and selection
  kept to the end and after another scan.

## 2026-12-18: Gyro4All Manager: memory after a scan

- 394 MB in Task Manager after a scan of 24 games, now 155 MB (commit 621 to 380 MB), same start time (window 0.8 s, scan
  and pictures 2.2 s). Cause: `Installer.VersionOf` read each `winmm.dll` / `version.dll` whole and made a string of it
  (three times its size, on the large object heap). It now reads 64 KB pieces that overlap by 64 bytes.
- `System.GC.ConserveMemory=9` (csproj): 100 to 170 MB less with the old reading, no measurable change with the new one;
  kept as a guard.
- The rest is mostly fixed: 82 MB with the window open and nothing scanned, about 27 MB of it from the compressed exe.

## 2026-12-17: Gyro4All Manager under Proton: Avalonia instead of WinUI 3

- WinUI 3 can't start under Proton: `CoreMessagingXP.dll` calls `ntdll.NtCreateWaitCompletionPacket`, which Wine doesn't
  implement (ValveSoftware/Proton#10283, WineHQ bug 57367); no self-contained build avoids it.
- An Avalonia 12.2.2 prototype opens on a Steam Deck (Wine 11.0): software rendering, `RedirectionSurface`, overlay popups.
- Proton's prefix has a stand-in Steam (`C:\Program Files (x86)\Steam`, the registry's `SteamPath`): its
  `libraryfolders.vdf` lists the real library, but it has no `appcache\librarycache` (no covers). The real one is
  `STEAM_COMPAT_CLIENT_INSTALL_PATH` (a Linux path, under `Z:`).
- The window was moved to Avalonia (one exe for both systems). Not yet run under Proton: the whole manager, installing
  from it, starting a game through `steam://`, its self-update, a library on a card.
- The manager's window is in the in-game panel's eight languages: `src/manager/texts.json`, keyed by the English text, with
  the panel's own translation where both have the same text. `InvariantGlobalization` leaves .NET without cultures, so
  Windows' language comes from `GetUserDefaultUILanguage`. Chinese names its font (Microsoft YaHei UI): not yet seen under
  Wine, which may not have it.
- GAMES.md's status and notes show in the window's language: `src/manager/notes.json`, keyed by sentence, with the names
  in backticks as values (187 sentences for 130 rows; a new game's notes mostly reuse them). The English table stays the
  source: the exes and folders are still read from it.
- The manager checks its payload at start against `payload/files.txt` (written by `tools/package-manager.sh`) and shows what
  is missing; installing is refused while a file of the game's architecture is missing.

## 2026-12-17: The Evil Within 2, support in the idTech module

Read from the Epic build's `TEW2.exe` (x64, D3D11, timestamp `0x649894da`, ASLR, not packed, no Denuvo strings, no anti-cheat
files), except where measured. In game (DualSense, 64-byte reports, no Steam Input): the gyro turns the view (98-99% of camera
updates), the F10 panel opens, view = command + delta holds.

- Same engine family as the first game: `.pkr` data in `base\`, RTTI names, `idUsercmdGenLocal`, `idPresentablePlayer`.
  Imports: `WINMM`, `XINPUT9_1_0`, `DINPUT8`, only `D3D11CreateDeviceAndSwapChain` from d3d11, `PeekMessageA`.
- It ships `msvcp140.dll` 14.31.31103.0, too old for GyroLib: it must be renamed.
- **Type info has the player's fields** (the first game's has none), in a third layout: variables with stride `0x40`
  (`type, ops, name, u32 offset, u32 size, ...`). `idtech_types.cpp` and `typeinfo.py` only read strides `0x48` and `0x58`.
- `idUsercmdGenLocal` (vtable `exe+0x16F1B48`) is static at `exe+0x3727880`, input angles at `+0x10` as in the other id Tech 5
  games: its pointer at `+0x5E8` points to its own `+0xC` (plus `0x164` per local player) and the angles are at `+4` there
  (`exe+0x327B88`, `exe+0x327E71`).
- The player is an `idPlayer_Sebastian` (vtable `exe+0x17DCE98`, size `0xE390`), derived from `idPlayer` (`exe+0x17E16F0`).
- `idPresentablePlayer` (vtable `exe+0x17EBD48`, size `0x56D0`): `physicsObj` (embedded) `+0x47F0`, `view` (`idView`) `+0x228`,
  `lastFov` `+0x4DFC`, `zoomFov` (`idInterpolate<float>`) `+0x4E00`, `isTurretControl` `+0x4EC1`, `wasPaused` `+0x517C`.
- `idPhysics_Player`: `current` `+0xF8` (`deltaViewAngles` `+0x24` in it), `command` `+0x188` (`short[3]` angles `+0x14`),
  `viewAngles` `+0x208`.
- `idEntity.presentable` `+0x208` points to the player's `idPresentablePlayer`.
- `idPresentablePlayer.ucmdTracker1` `+0x4BEC` (`idUCmdTracker`: `prevcmd` `+0`, `usercmd` `+0x40`, `viewAngles` `+0x80`): the two
  trackers are the first game's two player states (`+0x4FDC`, `+0x5078`). So: command angles `+0x4C40`, view angles `+0x4C6C`,
  `deltaViewAngles` `+0x490C`.
- FOV, measured: `fov_x` `+0x250`, `fov_y` `+0x254` on the presentable (not `idView+0x34`, the first game's place). The unzoomed
  FOV changes with the player's state (65 to 90, 90 running) and `lastFov` follows it. While aiming, `lastFov` stays in
  some places (75 or 80 -> 50) and follows the zoom in others (90 -> 70, `lastFov` 70 too: no compensation). So the
  reference is `lastFov`, held from the aim's start (`idPlayer_Sebastian` `+0xD324` `playerInputParameters_t`, `isAim`
  `+0x80`) until the FOV stops rising back. Measured: `isAim` follows the aim button. In game: 43.0 of 58.7 vertical (70 of 90), gyro x0.700.
  Other weapons (65 -> 55 or 45) and the sniper rifle (25, 8 through the scope) set `isAim` too and keep 65 as the
  reference, also after loading a save.
  After loading a save `lastFov` can stay at an old value (55, then 47) while the view is at 65: gyro x1.51 with no zoom.
  So for `idPlayer_Sebastian` the reference is now the render FOV itself (`fov_x`), taken while `isAim` is off and held from
  the aim's start until it stops rising back; `lastFov` only for the other player classes (no `isAim`).
- Grabs (escaped by moving the stick; the gyro turned the view meanwhile): `idPlayer_Sebastian` `normalState` `+0xD3B8`
  (`playerNormalState_t`) is 19 for each grab's whole length (three grabs, 3.5 to 3.8 s) and nowhere else in 5 minutes
  of play; `struggleNum` `+0xD880` counts the stick's pulls (1, 2). Gyro off while it is 19. Not run in game yet.
- The first game has no `normalState`: in its one grab recorded (10 s, ending in the player's death), `idPlayer`'s
  `idAnimatedEntity.synchroTargets` (`+0x478`, `idList`, count `+0x480`) held 1 entity (the enemy) from the grab's start
  until the respawn, 0 in the minute of play before; `playerActionState` `+0xFA8` stayed 5 (8 at the death). Gyro off
  while the count is above 0. Not run in game yet; other synchronized animations (stealth kills) may set it too.
  Aiming out of a sprint (100) holds the sprint's FOV as the reference.
- Pause: the first game's signal (the interpolators) has gaps of up to 480 ms in play here, so the gyro dropped out for
  5-60 ms at a time. `ucmdTracker1.usercmd.serverGameTime` (`+0x4C30`) changes every frame in play (5.8 ms, 8.7 ms at
  most over 40 s) and freezes in menus, together with the clock at `idGameLocal+0x80378` (`idGameLocal*` at `exe+0x3F4AC00`).
  `clientGameFrame` (`+0x4C2C`) never changes; `wasPaused` stays 0. The gate now uses it: in game, no
  false pause (every freeze over 0.9 s), and the gyro stays on while aiming, which the old signal took for a pause.
- Not tested: turrets, cutscenes, first-person mode, other stores.
- Change (idTech): detection by `base\common.pkr` and `virtualtextures\`, a set of offsets and the player classes
  (`idPlayer_Sebastian`, then `idPlayer` and `idDlcBoxmanPlayer`); the rest is the first game's path.

## 2026-12-17: The Evil Within (2014), id Tech 5: view found in the exe

**Gyro works on foot and the pause is detected** (Epic build, DualSense without Steam Input; log: 99% of camera updates turned).
Offsets read from the code of `EvilWithin.exe` (x64, D3D11, timestamp `0x64669184`, not packed). Not tested: target
cameras, cutscenes, DLC, other stores.

- Tango's id Tech 5, in third person. Detection marker: `base\common.tangoresource`. Type info: 4301 classes (id Tech 6/7
  table layout), no player fields, like the other id Tech 5 games. RTTI: `idUsercmdGenLocal` `exe+0x156A468`, `idPlayer`
  `exe+0x16B1C98`, `idPresentablePlayer` `exe+0x16B2ED8`, `idPhysics_Player` `exe+0x17B0698`, `idGameLocal` `exe+0x16AD418`.
- `idUsercmdGenLocal` is one static object (`exe+0x28CEF20`) with the input angles at `+0x10`, as in The New Order and RAGE
  (float pitch, yaw, roll per local player, stride `0x168`). `exe+0x95720` turns them into the command's shorts.
  Command (`usercmd_t`, `0x40` bytes): short angles at `+0xC`.
- `idPlayer+0x2A8` points to its `idPresentablePlayer`, which embeds `idPhysics_Player` at `+0x4BF0`. Two player states there,
  `+0x4FDC` and `+0x5078`: previous command at `+0`, new command at `+0x40`, view angles at `+0x80`. So for the first one:
  command angles `+0x5028`, view angles `+0x505C`. `deltaViewAngles` is at `+0x4CFC`.
- View = SHORT2ANGLE(command) + delta (`exe+0x8463C0`). `exe+0x8EB1F0` clamps it every tick (limits `+0x1680`..`+0x1690`) and
  rewrites the delta (`exe+0x847CD0`), so input past the limit isn't kept. The third-person view (`exe+0x8E6350`) is built from
  these angles plus recoil offsets (`+0x51BC` pitch, `+0x51F0` yaw).
- `idTargetCamera` (vtable slot 143, `exe+0x9AFDE0`) turns by the change of the command's angles: the input angles drive it too.
- Game time: `idGameLocal+0x803B0` (microseconds). On the player: the interpolators at `+0x5198` (FOV) and `+0x51C0` (yaw) keep
  the time they were last evaluated at; the pause gate uses those, because a command repeats while nobody touches the pad.
- FOV (horizontal degrees at 16:9): `+0x5194` current, interpolator `+0x5198` (from `+0x51A0`, to `+0x51A4`, value `+0x51AC`).
  Render view at `+0x240`: base `+0x8`, `fov_x` `+0x34`, `fov_y` `+0x38`. Measured: 65/39.4 on foot, 48/28.1
  aiming a normal weapon, 20/11.3 and 7/3.9 through the rifle's two scope levels. The interpolator is only used between the
  scope levels, so its ends don't give the unzoomed FOV. Zoom compensation: `fov_y` against the widest seen with this
  player (the code RAGE uses). Works in game.
- DLC players: `idDlcKidPlayer` (its view object is an `idPresentableDlcKidPlayer`) and `idDlcBoxman2Player`, both derived from
  `idPlayer`. The heap scan looks for the three classes in turn.
- The game ships `msvcp140.dll` 14.31.31103.0, too old for GyroLib: it must be renamed.
- **F10 panel didn't open:** the exe imports only `D3D11CreateDeviceAndSwapChain`, and Epic's `EOSOVH-Win64-Shipping.dll` took
  that import back, so the swapchain was never seen. Change (core): when another module holds that import and no swapchain
  was seen, a throwaway D3D11 swapchain hooks dxgi's shared `Present`, as after a late load. The panel opens with it.
- **Gyro off for ~7 s after a load:** the command and the input angles both start at yaw 0, which the id Tech 5 check took for a
  wrong address; it also left a `.data` search running after the check passed. Change (idTech): an address that comes from
  `idUsercmdGenLocal`'s vtable is accepted at 0 and never searched. The check now passes at yaw 0 after a load.
- **Gyro still a few seconds late after a load:** the heap scan took one of the three player classes per second, the result was
  read up to 1 s later, and a new player waited 2 s (Doom Eternal's rule). Change (idTech): the main class is scanned every
  time, the result is taken on the next frame, and the wait is 300 ms here. GyroLib's own 1 s to enable stays. Not run in game
  yet.
- Change (idTech): detection, a set of offsets for this game and the DLC classes. The New Order's and RAGE's paths are unchanged.

## 2026-12-16: Russian and Simplified Chinese (GyroLib fork and Gyro4All)

- GyroLib, branch `translations-zh-ru`: `localization/ru.json` and `zh-CN.json`, language codes `ru` and `zh-CN`.
- ImGui's embedded vector font (ProggyForever, minimal) has Latin only. New `gl_panel_add_fonts()` (`panel.h`,
  `src/detail/panel_fonts.hpp`) merges `consola.ttf` (Cyrillic, scale 1.06) and `msyh.ttc` (Chinese, scale 1.18) from the
  Windows font folder, mapped read-only instead of loaded (msyh.ttc is 19 MB); fallbacks `cour.ttf`/`arial.ttf` and
  `msyh.ttf`/`simhei.ttf`/`simsun.ttc`. Segoe UI looked too small next to the embedded font. The language list hides a
  language whose glyphs the font lacks. GyroLib's DX12 overlay and `gyro4all.dll` both use it.
- Gyro4All: both languages in `settings_text.hpp` and `notice_text.hpp` (eight columns). Windows' display language picks
  them on a first start; Traditional Chinese keeps English. Chinese notices use `Microsoft YaHei UI`, because Windows'
  font substitution for Segoe UI may give Japanese glyphs.
- `gyro4all.dll` calls `gl_panel_add_fonts()`, so Gyro4All needs at least GyroLib `ece2eab`. Pinned:
  `4ab5587` (GyroLib 1.5.0, `main`), which draws the panel in English when its font lacks the selected language (`gl_set_text_language()`), tries
  the next system font when one is unusable, and loads the rest of `gyrolib.ini` when `ui.language` is unknown.
  The static panel gives the host's own `gl_set_text_language()` override back after drawing (Gyro4All sets none).
- The Gyro4All settings window does the same: English when the font can't draw its title in the selected language
  (`drawable`, `settings_ui.cpp`). Checked offscreen with only the embedded font. The sensitivity profiles' tabs, written
  by `host.cpp` into GyroLib's panel, don't: `winmm.dll` can't see the panel's font.
- `tools/generate_localization.ps1` needs PowerShell 7; the catalog was generated with a script that reproduces its
  output byte for byte for the six older languages.
- Checked: GyroLib tests x64 57 of 57 and x86 49 of 49 (they include the glyphs of every text), Gyro4All built and its
  tests passed on x64 and x86 against that GyroLib, both windows rendered offscreen. Not tested in game, nor under
  Wine/Proton (which fonts it has there decides whether the languages are offered). The translations have had no native
  review.

## 2026-12-16: Sunset Overdrive (Steam), a fourth layout of the Insomniac module

- **Works in game** on foot and on rails (DualSense, 64-byte input reports as over USB, Steam Input off, `winmm.dll`): 99% of
  90-94 camera updates/s turned, no stick fallback in a 25-minute session. Aiming zoom and the turret camera are untested.
- `Sunset.exe`, build 3373500: x64, D3D11, timestamp `0x5C096926`, image size `0x4D3D400`, entry point `0x23147E8`. Its code
  is encrypted on disk (.text entropy 7.96) and still is in `DllMain`, so the module checks the code bytes on the first
  frame. RTTI is readable. The protector wasn't identified: only data is read and written, no debugger and no code hooks.
- Views: an older flat `CameraSystem` (`exe+0x37ABED0`), no node tree: records at `+0x8` (stride `0x120`), count `+0x18`.
  Record: camera actor handle `+0`, 4x4 transform `+0xA8`, horizontal FOV `+0x108` (radians). Actor pool `exe+0x4278FD0`,
  count `exe+0x4278FEC`, stride `0xA0`, generation `+0x10`.
- Mover: `Camera2::StrafeCameraMover` (vtable `exe+0x24E3380`): yaw `+0x260`, pitch `+0x264` (radians, down positive), turn
  speed `+0x268`/`+0x26C`, pitch limits `+0x270`/`+0x274`. `TurretCameraMover` is `exe+0x24E3298`.
- A camera actor's components are in a hash table (`+0x80`, size `+0x88`) in some runs and only in the flat list (`+0x68`,
  count `+0x70`) in others. The list has each component once, under its own class: looking for `LookCameraMover` there found
  nothing (`view=none` for a whole session), so the mover is recognized by its vtable.
- Game time `exe+0x427CE88` (double, stops in pause), frame time `exe+0x427CEA8` (double), frame counter `exe+0x427CEB0`.
- Zoom: `FieldOfViewStand` `exe+0x3B42718` (69 degrees, 0 until a level loads) is the reference. Grinding and bouncing
  widen the view to `FieldOfViewTraversal` `exe+0x3B42780` (77): a view wider than on foot counts as unzoomed.
- Weapon wheel: HUD `*(exe+0x420F1C8)`, its quickSelectManager at `+0x1528` (starts with a pointer back to the HUD), open
  byte at `+0xC` of it. Set by the function that calls `OpenQuickselect`, cleared by the `CloseQuickselect` one.
- False stick fallbacks: the game keeps the writes, but adds its own turn (`+0x268` x frame time, measured within a few
  thousandths of a degree), which against a slow gyro turn looked like undone writes. New `Engine::game_yaw_turn()`, which
  the detector subtracts; only this layout reports it. Angles are read from the mover, because the view adds shakes.
- Automatic turns, stopped by the stick (mover input `+0x224`/`+0x228`) but not by direct writes:
  - `FollowModifierFollower` (vtable `exe+0x24E23B8`): back behind the player 0.5 s (`+0xCC`) after the last input. It waits
    until the game time at `+0x10C`.
  - `FollowModifierTargetFacing` (vtable `exe+0x24E20F8`): added while grinding, it follows the rail at full weight and the
    follower doesn't run. The follower derives from it, so its entry hides this one in the hash table: only the flat list has it.
    Start delay `+0x98`, start time `+0x9C`, turn speed `+0x7C`/`+0x80`, `+0xC1` = input cancels it, `+0xC2` = it goes on
    during input.
  - The module holds both for 0.5 s after each gyro turn through those times, and leaves alone a TargetFacing the stick
    couldn't stop. Holding the follower alone changed nothing on rails.
  - `FollowModifierTargetSettle` and `FollowModifierPitchSettle` exist too; not seen on the player's camera, not handled.

## 2026-12-15: RDR wagon Gatling gun

- Its camera isn't an orbit camera: object named `Gatling_Camera` (name at `+0x150`, vtable `exe+0x1c58d18`), yaw
  `+0x40` (source, radians; adding turns left), pitch copy `+0x90` (the sign of the render camera's third row, which
  points backwards), position `+0x100` (equals the render camera's, `exe+0x22f8330`, while the gun is used).
- Pitch source: a value cell elsewhere in the static arena (`exe+0xefb7700` in one session), `+8` pointing to a
  descriptor whose vtable is `exe+0x1d08d10` (unique; a second cell points to it too: take the one equal to the
  camera's copy). Adding looks up. Arena parameter names next to it: `GatlingMinTilt`, `GatlingMaxTilt`,
  `GatlingTurnsWithCar`; there is a `CannonCamera` too (not handled).
- Dead ends: `+0x44`, `+0x90`, `+0xb4` of the camera and the other pitch copies are rewritten or ignored; the guided
  search picked a bone as reference here.
- Module: the gyro writes both values while the gun's camera is the rendered one. Works in game. In a later session
  both addresses had moved (camera `exe+0xefca750`, pitch `exe+0xefba550`) and the two rules found them.

## 2026-12-14: RDR wagon passenger camera

- A second orbit camera, vtable `exe+0x1cac4f8`, shares the update `exe+0x41de90` (only these two vtables use it). It
  eases its position back to stored angles: `+0x150` yaw and `+0x164` pitch (radians; `+0x150` tracks the offset's
  heading, `+0x164` the forward row's elevation).
- Write tests: position and frame alone were undone within 1 s; `+0x150` with them stayed. The mouse's turn stays there.
- Module: the second slot is hooked too, and there the turn is also added to `+0x150` / `+0x164`. Works in game.

## 2026-12-14: RDR zoom reference fixed; Steam build

- The zoom reference taken from the FOV held longest was wrong for minutes (60.00, then 42.50 for 12 minutes before
  55.52: about x1.35 on foot). Now fixed at 55.517078, the on-foot FOV (the same in three installs, Epic and Steam).
  The game has no FOV setting.
- Steam build: the camera hook (`exe+0x1cac5b0` slot `+0x70`) holds and the gyro turns the view. `exe+0x7b273df` is
  0x30 the whole session there: not the weapon wheel flag, so the wheel doesn't gate the gyro. The Steam flag's
  address is still to find.

## Findings

- 2026-12-16 **Mafia II: Definitive Edition: a "Weapon in hand" view.** View 2 inherits the default view, so nothing
  changes until it is set up in the F10 panel (e.g. the gyro off in Default, on with a weapon). On foot and in cover.
  The weapon, found by reading the exe from its Lua bindings (a table of name, function pairs):
  - `GetActivePlayer` (`exe+0xc6ff70`): `[[exe+0x1caf770]+0x180]` is the player entity.
  - `InventoryGetSelected` (`exe+0x10c96f0`): `[[wrapper+0x10]+0x108]+0x2b0` is the selected inventory item;
    `wrapper+0x10` is the same entity (the names match the weapon in hand).
  - The item keeps its name at `+4` (32 bytes): `Colt 1911`, `Thompson 1928`, `Remington 870`, `.38 MP2`; bare hands are
    an item too, `Prazdne ruce` (Czech). The item pointer is 4-aligned: `mem::rdp`'s default of 8 rejects it. Its first
    dword is not the weapon type.
  The global and the three offsets are read from that code, not hard-coded. Not found: the default view only.

- 2026-12-15 **SCRAPSCRAP (Steam build `27323992`): Unity IL2CPP camera diagnosis.**
  Gyro4All 1.16.0 loaded in `scrapscrap.exe`, detected Unity IL2CPP and received about 245–248 motion
  samples/s during play. The game overwrote eight consecutive writes to `Camera.main`, and Gyro4All
  switched to its right-stick fallback. The game polled `XInputGetState`, but the log only confirms that
  the fallback produced stick values. Camera movement from those values was not confirmed.
  The probe identified `GameplayCamera` under `Simulation`. `BAP.SCRAP.PlayerViewModelView._prevYaw`
  and `_prevPitch` followed three captured turns, but the game overwrote both test writes and the camera
  moved by 0.0 degrees. No sampled script quaternion followed the camera. Testing the camera referenced
  by `BAP.PostProcessing.LensFocus._camera` also produced 0.0 degrees of yaw. The probe found no writable
  yaw source in this session.

- 2026-12-15 **SCRAPSCRAP (Steam build `27323992`): Unity ECS look state and camera profile.**
  The IL2CPP metadata and `GameAssembly.dll` identify `BAP.SCRAP.PlayerInputSystem.ApplyLookSmooth`
  (`+0xC01720`). It uses `_lookTargetYaw` and `_lookTargetPitch` (floats at `+0x20` and `+0x24`) to
  update the local entity's `BAP.SCRAP.PlayerLook.Yaw` and `.Pitch` (`+0x0` and `+0x4` in the component).
  `BAP.SCRAP.PlayerView.TryGetEye` (`+0xBD9CB0`) reads that component and converts the angles from degrees
  to the eye quaternion. `BAP.SCRAP.PlayerCameraSystem.OnUpdate` (`+0xBE2E40`) obtains the first-person
  pose and writes it through `Transform.SetPositionAndRotation`. This explains why writing the rendered
  Transform or the view model's copy did not move the camera.
  `profiles/scrapscrap.ini` reaches the input system through `SimulationController._world.m_Systems` and
  uses `SimulationController.ResolveCamera()` to observe the camera. It requires the simulation to have
  started, no simulation pause, captured input and an initialized look target. Positive pitch in the game
  looks down. In the solo test, Gyro4All 1.16.0 reloaded the installed profile while running. The live
  world listed `PlayerInputSystem` at index 13 of `World.m_Systems`. `SimulationController._targetCamera`
  and `PlayerCameraSystem._camera` referred to the same camera. The input angles and
  `CameraAnimator._prevYaw` / `_prevPitch` followed on both axes, and the player confirmed the gyro worked.
  The player used a Steam Controller (2026) connected wirelessly with Steam Input enabled.
  `SimulationSettingsUI.EnsureFieldOfViewLoaded` uses a default vertical FOV of 70 degrees.
  `PlayerCameraSystem.ApplyHoldZoom` updates the same camera's `fieldOfView`. The profile uses 70 as its
  zoom compensation reference. The installed profile reported 60 degrees and gyro scale 0.825 while
  holding LB (the game's `Secondary` action), then 70 degrees and scale 1.000 after release.
  GyroLib's Adapt to Zoom was enabled at 100% strength. Custom FOV settings were not tested.

- 2026-12-15 **1.16.0** (MSVC 14.51; `Gyro4All-v1.16.0.zip`). Since 1.15.0: new engine modules and games: Red Dead
  Redemption (RAGE), God of War (2018), Metal Gear Solid 4 (Master Collection), Ratchet & Clank: Rift Apart, Far Cry 5,
  Call of Juarez, Call of Juarez: Bound in Blood and Gunslinger (Chrome Engine, x86), Postal 2, Gunfire Reborn; Dead
  Space (2023) fixed; DualSense shown as DualShock 4 in protected games (settings panel option); notices translated to
  the panel's languages; Steam Input's Convert movement no longer starts AutoProbe; Linux/Proton: Steam Deck gyro,
  Steam Input mouse under Wine, GyroLib's SDL Wine fix, the Steam overlay crash (#149); improved Unity camera probe;
  GOG Control crash from GyroLib calling the game's `steam_api64.dll`; hotfixes for GTA V, Horizon Forbidden West,
  Red Dead Redemption, Vanquish and Far Cry 3.

- 2026-12-13 **Ratchet & Clank: Rift Apart (Steam, exe 3.630.1.0): camera found through RTTI, with zoom
  compensation. Works on foot in game** (DualSense, 64-byte input reports as over USB; installed as `version.dll`): 99% of
  46 camera updates/s turned. The turret camera is untested.
  `RiftApart.exe`: timestamp `0x6A43E27A`, image size `0x7155000`, entry point
  `0x2D21018`, .text entropy 6.399, full MSVC RTTI, no Denuvo, Themida, EasyAntiCheat or BattlEye strings. Same
  `Camera2` framework as Spider-Man, so it is a third layout of the Insomniac module.
  - View table `exe+0x52DEDE0` (getter `exe+0xFC39A0`, the same code as Spider-Man's). Actor pool `exe+0x6748978`, count
    `exe+0x6748994`, stride `0xC0`. Differences: the node's actor handle is at `+0xF8` (Spider-Man `+0xB8`) and the
    actor's generation at `+0x8` (`+0x10`). Blend nodes (kind 2) go from the node at `+0xF8` to the one at `+0x100`;
    the game's camera getter (`exe+0xFC4020`) follows `+0x100`.
  - On foot: `Camera2::StrafeCameraMover` (vtable `exe+0x2EE5A00`), float radians yaw `+0x2B4`, pitch `+0x2B8` (down
    positive), equal to the view within 0.001 degrees. Its update (`exe+0x4A2976`) reads both, clamps them and stores
    them back. Pitch limits `+0x2C4`/`+0x2C8` (-40/70 degrees on foot), yaw limits `+0x2CC`/`+0x2D0`.
  - Strafe, `TurretCameraMover` (`exe+0x2EE5D30`), `SpaceshipCameraMover` (`exe+0x2EE53D8`) and
    `PhotomodeLookCameraMover` derive from `LookCameraMover`, whose component descriptor `exe+0x68AFA00` finds any of
    them. The module turns the first two and logs the class of any other.
  - Pause: the game tick counter `exe+0x6794FD4` stops; the frame counter `exe+0x6794FE8` goes on.
  - FOV: node `+0xA4`, horizontal radians by the code (`tan(fov/2)` divided by the aspect gives the vertical one), 76
    degrees on foot (72 in some areas), 55, 58 or 68 while aiming, 40 and 9 at a two-step scope. Zoom compensation
    compares it with the widest FOV held for 2 s, or `ZoomReferenceFOV=`.
    In game: vertical 47.45 unzoomed, 32.64 at 55, 23.14 at 40 and 5.07 at 9.
  - Open: in an 8-minute session the stick fallback started three times (the game undid 8 writes in a row) and ended after
    1 to 4 s, with the same mover. Cause unknown; not seen in the next, 1-minute session.

- 2026-12-13 **No Man's Sky (Steam build `27085133`, exe `187408`): x64 gyro camera support.**
  `src/engines/noMansSky/` checks the PE layout, both camera stores and the runtime vtables before turning a view.
  The first gyro frame checks the two instructions and the mapped image bounds after startup. A changed
  timestamp or entry point alone is allowed. An unknown layout reports view 1 with `no_camera` for stick
  fallback. The game thread publishes the active cockpit under a lock. Its target survives frame stalls
  and resets when the active cockpit changes. The simulation callback reads this state without querying focus.
  The root at `exe+0x6F76958` owns `cGcPlayer` at `+0x72CE90` and `cGcCameraManager` at `+0x92CE40`.
  The first-person mask is `0x10` at manager `+0x128`. The real look inputs are `cGcPlayer+0x3480`
  (direction about local up at `+0x6000`) and `+0x3494` (pitch). The manager matrices at `+0x130`,
  `+0x180`, `+0x1D0` and the player orientation at `+0x310` are rewritten render copies.
  The third-person mask is `0x40`. Its `cGcCameraBehaviourPlayerThirdPerson` at manager `+0x1F70`
  keeps yaw and pitch at `+0x260/+0x264`. The on-foot and ship UI gate uses root `+0x95D560`.
  The controlled entity at `cGcPlayer+0x168` resolves through `exe+0x5480F40` to the local
  `cGcSpaceshipComponent` (type 136) or `cGcVehicleComponent` (type 140). The ship direction at
  component `+0x6AE0`, steering result at `+0x7690`, and cockpit angles at manager `+0x9B4/+0x9BC`
  are overwritten by the game. The final implementation leaves the steering result alone.
  The checked cockpit call hooks `exe+0x1450750` for return address `exe+0x14534E8` inside
  `exe+0x1453310`, using the starship cockpit subobject at manager `+0x880` with mask `0x10`.
  Gyro supplies the local free-look target without a button. The left stick steers the ship.
  The exterior ship camera shares mask `0x20` with exocrafts and remains outside this route.
  Exocraft exterior orbit uses `cGcCameraBehaviourThirdPerson` at manager `+0x1740` and
  yaw/pitch `+0x260/+0x264`. The config at component `+0x30` has the type at `+0x54`
  (0 Roamer, 6 Minotaur, 1–5 shared). The UI byte used on foot can drop during normal exocraft driving.
  Exocraft cockpit shares its exterior mask and vtable. Native range at behaviour `+0x544`,
  root camera state `+0x72B77C` and player vehicle flag `+0x3160` distinguish it.
  The native cockpit update uses the subobject at behaviour `+0x350` through the call at
  `exe+0x6946D4` (angles at behaviour `+0x484/+0x48C`). The accumulated target goes through
  the game's existing spring and limits, including the 20-degree range seen on the type 1 exocraft.
  For the optional Start + Back panel shortcut, the game maps `pause_menu` and `inventory` on
  Steam Input. The core checks both on the same controller and rearms once both are released.
  Solo tests used a Steam Controller (2026) through its wireless receiver with Steam Input enabled.
  On the development build, both on-foot views, starship head movement,
  Minotaur and Roamer exterior look, and smooth exocraft cockpit look with angle retention worked.
  F10 and Start + Back both opened the panel. Other exocraft exterior types share the checked route.
  In the 2026-12-15 review build (1.16.0, GyroLib 1.4.2), the first frame recognized the layout and
  installed the cockpit hook. The live log recorded turns on both axes in the exocraft cockpit, exterior
  exocraft view and on-foot third person. The first Start + Back opening closed immediately during panel
  initialization. Two subsequent open/close cycles returned capture to zero and gyro turns resumed.
  Game FOV/zoom compensation and a live confirmation of the corrected starship pitch are still open.

- 2026-12-13 **Proton hidraw launch options: both are needed.** `PROTON_ENABLE_HIDRAW` alone isn't enough:
  `SDL_GAMECONTROLLER_IGNORE_DEVICES=` must be emptied too. Valve's Wine (`winebus.sys/main.c`, bleeding-edge, not the
  installed build): the variable takes `0xVVVV/0xPPPP` entries (substring match, no vendor-only) or `1` (every
  device). The prefix registry can enable hidraw too (`HKLM\System\CurrentControlSet\Services\WineBus\Devices\<VID[/PID]>`,
  `Hidraw` REG_DWORD), but not empty the ignore list, so it wouldn't remove the launch options. Dead end.
  In game (Dishonored, Steam Controller over Bluetooth), `PROTON_ENABLE_HIDRAW=1` keeps Steam's virtual pad: same
  join and hidden XInput slot as with one PID listed. It covers every connection without listing PIDs.
  On a Steam Deck the same line (with the ignore list emptied) works and the game's process ends on closing.

- 2026-12-13 **The game's process stayed after closing it (Dishonored under Proton; Steam showed it running).** Only
  with the mod loaded, with or without hidraw. `PROTON_LOG=1 WINEDEBUG=+module`: at `LdrShutdownProcess`, gyro4all.dll,
  SDL3.dll and gyrolib.dll detach and return, then winmm.dll's `PROCESS_DETACH` never returns: the CRT ran the
  destructors of host.cpp's `g_input`/`g_gyro` there (`gl_sdl_destroy`, `gl_destroy` into unloaded DLLs). They are now
  never destroyed. A small program that only started GyroLib and returned didn't reproduce it. In game the process now ends on closing (Proton); on Windows (Cronos: The New Dawn) no process stays after closing.

- 2026-12-13 **Double input with `PROTON_ENABLE_HIDRAW` (Dishonored, UE3).** Wine gives two XInput slots: 0 = Steam's
  virtual pad (`28DE:11FF`, caps flags 0x2) and 1 = the real controller (`28DE:1303`, flags 0xC), IDs from
  `XInputGetCapabilitiesEx` (`xinput1_4` ordinal 108). UE3 lists every slot that answers, so each press came twice.
  `hidden_slot` (xinput.cpp, Wine only, checked once a second) answers "not connected" for a Valve slot that isn't
  `11FF` while an `11FF` one exists: GetState(Ex), SetState, GetCapabilities, GetKeystroke. Checked with a test
  program under Proton's Wine (slot 1 hidden, slot 0 kept); not yet tested in game. The same duplicate applies to the
  Steam Deck with hidraw, and its raw slot bypassed Steam's layout.

- 2026-12-13 **Test builds with `clang-cl` on Linux need `/EHa`.** With `/EHsc`, clang inlines the `memcpy` in
  `mem::guarded_copy`'s `__try` and the access violation isn't caught (a game closed during the UE3 memory scan);
  MSVC catches it. Checked with a small program under Proton's Wine: `/EHsc` faults, `/EHa` catches.

- 2026-12-13 **Steam Controller (2026) under Proton with `PROTON_ENABLE_HIDRAW=0x28DE/0x1303` (Dishonored, the Deck
  emulating it over Bluetooth): two "Steam Controller" entries, as with the Deck.** The real one (28DE:1303, grips and
  stick touches) gives the gyro without it being assigned in Steam's layout; Steam's virtual pad (11 raw buttons,
  reports **28DE:1302**, the wired ID, not the real one's) has the Steam Input mouse row and no sensors. The Deck-only
  join missed it: `join_with_virtual_pad` (host.cpp) now pairs by family of controllers (Deck {1205}; Steam Controller
  {1302..1305}; classic 2015 one {1102, 1105, 1106, 1142}), one pad without and one with a Steam handle in each.
  Built, not tested in game; the classic controller's virtual pad ID is unknown (no hardware).

- 2026-12-11 **Steam Deck under Proton (Resident Evil 2, `version.dll`, Steam Input on, no `PROTON_ENABLE_HIDRAW`): no
  gyro, and Steam Input's mouse can't be told from a real one.** SDL inside the game sees only Steam's virtual pad (GUID
  `...ff11...`, 28DE:11FF, 11 buttons, no sensors), reported as `28DE:1205` and named
  `#SettingsController_SteamController` from `SteamVirtualGamepadInfo`. GyroLib then shows "Steam Controller" and
  disables the activation row (no endpoint with a gyro); the game's `SteamAPI_SteamInput_v002` reports no controllers,
  so the Steam Input reader has nothing either. The Deck's own controller (28DE:1205) stays hidden by winebus (Steam
  lists it in `SDL_GAMECONTROLLER_IGNORE_DEVICES`); GyroLib's isolated sensor reader clears that hint only for its own
  SDL, not for winebus, so it needs `PROTON_ENABLE_HIDRAW=0x28DE/0x1205 SDL_GAMECONTROLLER_IGNORE_DEVICES=` at launch
  (not yet tested). `MouseLog=1`: Steam's gyro/trackpad mouse arrives as hardware motion (0 `LLMHF_INJECTED` moves,
  thousands of hardware ones) and Raw Input packets from device `VID_845E&PID_0001`, Wine's single mouse device, where
  every X11 pointer merges. `steammouse.cpp`'s Block/Convert (injected motion, device-less Raw Input packets) drop
  nothing there, and the game switches to keyboard and mouse glyphs. Wine mode added (`host::under_wine()`, shared
  with the #149 overlay check): under Wine, Block/Convert take every relative motion (low-level hook: any
  `WM_MOUSEMOVE`, not only injected; Raw Input and WM_INPUT: packets with a device too; absolute packets, buttons and
  wheel still pass), so a physical mouse is blocked or converted too. Still only while the game window is in front
  (foreground check in the hook, the Raw Input reads and the 150 ms lease), and never while a panel has the mouse
  (`panel_mouse`): there the physical mouse and the trackpad drive the panel's cursor, the panel's own filter keeping
  them from the game. The Steam overlay check stays off under Wine; in the same session the game's window lost the
  focus to `explorer.exe` (`#32769`) and the Steam mouse passed through, so a Steam overlay that takes the focus
  releases it. Not yet tested in game.
  With `PROTON_ENABLE_HIDRAW=0x28DE/0x1205 SDL_GAMECONTROLLER_IGNORE_DEVICES=` the Deck's controller reaches the game,
  and GyroLib's own SDL opens it too ("Steam Deck", SDL's `SDL_hidapi_steamdeck.c`, with gyro) as a controller apart from
  Steam's virtual pad ("Steam Controller", no sensors): with the Deck selected GyroLib hides the Steam Input mouse row
  (not under Steam Input) and `steammouse.cpp` passes through. Its gyro data stops when the Steam layout's gyro is
  "None": SDL's Deck driver never sets `SETTING_IMU_MODE` (`SetSensorsEnabled`: "sensors are enabled by default",
  unchanged upstream), so the IMU is likely off while Steam's layout doesn't use it; a gyro binding behind an
  activator keeps it on. Hiding the Deck from GyroLib's SDL (a rebuilt `SDL_GAMECONTROLLER_IGNORE_DEVICES` from
  `SteamVirtualGamepadInfo`) changes nothing, tried and removed: SDL's `SDL_ShouldIgnoreGamepad` (SDL_gamepad.c)
  returns before the ignore list when `SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD` is set (Steam sets it, logged
  by `log_wine_environment()`) and SDL runs under Wine. GyroLib's own SDL opens the Deck (log: `Valve controller
  28DE:1205, 20 raw buttons`, plus the virtual pad's 11), so the isolated reader never pairs it and the Deck's gyro
  reaches GyroLib (250 samples/s) as a plain SDL controller without a Steam handle, listed next to "Steam Controller"
  (the virtual pad, no sensors). Two side effects of `PROTON_ENABLE_HIDRAW`: the Deck then shows as a second real
  XInput controller (`real XInput controllers in slots 0x3`, was 0x1), and the game reads it with Wine's default
  layout, not the layout of Steam Input (a Nintendo layout is not applied).
  Steam Input mouse row and one entry for the Deck: `join_steam_deck_with_virtual_pad()` (host.cpp, Wine only, every
  500 ms, only when there is exactly one 28DE:1205 pad without a Steam handle and one with it) calls
  `gl_associate_endpoint` on the virtual pad's endpoint with the Deck's physical identity, so both are one controller:
  the Deck's gyro and buttons, the virtual pad's Steam Input flag (the row). GyroLib's SDL keeps a host association when
  it refreshes its pads (sdl.cpp copies the endpoint's `physical_id` back). A first try only set
  `gl_set_endpoint_steam_input` on the Deck's endpoint: GyroLib's SDL clears it at every 500 ms metadata refresh
  (`gl_sdl_poll`), so the row flickered. With the join the panel showed one entry and the row, but `steammouse.cpp`
  still passed through ("the controller isn't under Steam Input"): it asked the selected SDL pad (`find_pad`, now the
  Deck's physical one, first of the group) for a Steam handle. `Frame::group_steam` (host.cpp
  `selected_group_under_steam_input`) says a pad of the selected group has one. Tested on the Deck: one entry, a stable
  Steam Input mouse row, Block and Convert work. With the hidraw route the game polls two real XInput slots:
  0 = Steam's virtual pad (carries the game layout's remaps, rear buttons included) and 1 = the raw Deck. A temporary
  slot diagnostic (removed) showed both. A button swap set globally in Steam (A/B) is undone by a game layout that maps
  A to A, so it has to be set in the game's own layout; then the remaps reach the game and no XInput slot filter is
  needed.

- 2026-12-11 **GyroLib pinned to `14824a7` (fork branch `sdl-hidapi-wine-interface-number`, for a pull request to
  GyroLib): SDL's HID interface-number fix for Wine, backported to SDL 3.4.22.** SDL issue libsdl-org/SDL#16933, fixed
  upstream by `2784dd35` ("Provide the HID device interface number under Wine", SDL 3.6.0, not in `release-3.4.x`).
  `src/hidapi/windows/hid.c` reads the interface number (`&MI_xx`) only on a detected USB bus, found from the parent's
  compatible IDs; under Wine older than 11.16 (Proton 11) the parent is `WINEBUS\...`, the bus `HID_API_BUS_UNKNOWN`,
  the interface number stays -1, and `HIDAPI_DriverSteamTriton_IsSupportedDevice()` (puck: interfaces 2-5 only) rejects
  the Steam Controller (2026) wireless puck: no gyro under Proton. The fix reads `&MI_` from the device path for
  `HID_API_BUS_UNKNOWN`. In the fork: `third_party/patches/SDL3-hidapi-wine-interface-number-upstream.patch` (the
  upstream commit verbatim), fifth in `tools/build_sdl.ps1`'s `$gyroPatches` (so also in our x86 SDL build), installed
  with the other SDL changes, `SDL3-3.4.22-gyrolib` rebuilt (MSVC 14.52). It adds no ASCII literal, so
  `bundled_sdl_patches` can't check it. Open point: upstream matches `&MI_` case-sensitively; the patch a user tested
  under Proton (with `PROTON_ENABLE_HIDRAW` and an empty `SDL_GAMECONTROLLER_IGNORE_DEVICES`) upper-cased the path
  first. Builds (x64, x86; GyroLib 51/49 tests, Gyro4All unit tests pass); not yet run under Proton.
  - `tools/build-gyrolib-x86.sh`: `fresh_build_dir` also drops a build folder whose compiler is gone (a Visual Studio
    update replaced MSVC 14.51 by 14.52 and the cached SDL build failed with "is not a full path to an existing compiler
    tool"); the Visual Studio generator keeps that path in `CMakeFiles/<version>/CMakeCCompiler.cmake`.

- 2026-12-11 **Metal Gear Solid 4 (Master Collection, Steam app 2492670, build 26451734): new engine module
  `src/engines/mgs4/` ("MGS4"); works in game (Steam Controller under Steam Input): free camera, L2 aim, first person, zoom.**
  `MGS4\mgs4.exe` (KONAMI 1.0.0.1, `version.id`: "Pela [MPA] x64 BGFX"), x64. **SteamStub DRM**: `.text` entropy 8.00
  and a `.bind` section, so the code is readable only from the running process (decrypted at start); not Denuvo or
  Themida. `.data` is ~550 MB virtual. Imports XInput 1.4 (ordinals 2/3), Raw Input, `winmm.dll` (2 functions), no
  `version.dll`; windowing and mouse go through GLFW, pads also through **Steam Input** (`SteamInput006`).
  - **MSVC RTTI with the original class names**: `PL_PLG_CAMERA`, `PL_PLG_CAM_TPS`, `PL_PLG_CAM_SUBJECT` (first
    person), `PL_OPR_{BASE,MODE3,CLASSIC}_CAM_SUBJECT`, `PL_SUBCAM_{NORMAL,BEHIND,LEAN,HIDE,SUPINE,...}`,
    `PL_PLG_PAD`. Input actions `CameraX`, `CameraY`, `CameraReset`, `UseCamera3P`.
  - **Installed mod: MGSPatriotFix** (open source, ShizCalev) through Ultimate ASI Loader as `MGS4\winmm.dll`, so
    Gyro4All can't take that name. Its `mgs4_mouse.cpp` mid-hooks the two sites where the game applies the mouse to the
    camera (pattern `89 85 B0 00 00 00 89 8D B8 00 00 00`: integer deltas at `[rbp+0xB0]`/`[rbp+0xB8]`, camera object
    in `rbx`): the first lead to the camera. `pad_motion.cpp`: the pad type is re-decided on every input
    (`8B 0D ?? ?? ?? ?? 8B 15 ?? ?? ?? ?? 3B C1`, 0 = mouse and keyboard, 2 = PlayStation).
  - Also in the folder: a Russian translation (SporcY) and `MGS4DB` (UE5 database app, separate exe).
  - **Running game, read-only** (Steam Controller under Steam Input, stick and buttons work): `VERSION.dll` is loaded
    from System32 (by something other than the exe), so a `version.dll` beside the exe may load; not tried yet. The
    decrypted `.text` reads normally from the process. MGSPatriotFix 0.2.2.0's splash-skip scan fails on this build.
  - **Mouse readers**: `exe+0x5367c0` gives the mouse deltas (ints), `exe+0x5379b0` says whether mouse mode is on;
    otherwise cameras read the pad's right stick as signed bytes at `pad+0x282`/`+0x283` (left `+0x27a`/`+0x27b`).
    20 functions call the delta reader. Matched to RTTI vtables: `PL_PLG_CAM_TPS` slot 11 (`exe+0x6aa2d0`),
    `PL_OPR_{MODE3,CLASSIC}_CAM_SUBJECT` slot 2 (`exe+0x78c8f0`, first person: packs sticks or mouse into a command at
    `+0x15c`), `CM_PLG_CAM_SUBJECT` slot 6, `RX_PLG_CAM_LOCKON` slot 12, the Ocelot MGS1/2/3 cameras; MGSPatriotFix's two
    sites are in `exe+0x4a69e0` (a zoom camera with integer angles at `+0xb8`/`+0xbc`, limits `+0xc0..+0xcc`).
  - **`PL_PLG_CAM_TPS`** (vtable `exe+0x12e3418`, one object on the heap): rates `+0x68`/`+0x6c`, angles `+0x70` and
    `+0x74` (radians, wrapped; each frame angle += dt * rate, then clamped), limits `+0xf4`/`+0xf8` for `+0x70`
    (seen -1.222/1.222, so likely pitch) and `+0xfc`/`+0x100` for `+0x74` (±pi, so likely yaw); results `+0x60`/`+0x64`.
    Unproven: no write test yet.
  - **Read-only field log while the user turned the camera** (no aim, L2 over the shoulder, L2+Y first person; camera
    objects lie next to each other on the heap, so 0x400-byte windows overlap): `PL_PLG_CAM_TPS` `+0x70` moved
    -70..+60 degrees (pitch, stops at -1.222) and `+0x74` through full turns (yaw), rate `+0x68` non-zero while the
    stick moved. Then a second pair at `PL_SUBCAM_NORMAL`'s address `+0x30`/`+0x34` (pitch -18..+30, yaw), rates
    `+0x38`/`+0x3c`, during the first-person part. The no-aim part changed none of the logged objects: that camera
    may be another object. `PL_SUBCAM_ATTACK_PUT` `+0x108` changed when aiming started.
  - **Write test (WriteProcessMemory, no debugger), aiming with L2, Steam Controller:** +10 degrees to
    `PL_PLG_CAM_TPS+0x74` five times; each write stayed (the next read started from it) and the view jumped **left**
    each time (the user's report). So `+0x74` is the over-the-shoulder yaw source, growing = turning left.
    Same test in first person (L2+Y) on the second pair's yaw (`PL_SUBCAM_NORMAL`'s address `+0x34`): writes stayed,
    the view jumped left each time. Which class owns that pair isn't settled: `PL_PLG_CAM_SUBJECT` sits 0xe0 bytes
    before `PL_SUBCAM_NORMAL` on the heap; `PL_PLG_CAM_SUBJECT` slot 11 (`exe+0x74c520`) turns the player's facing
    (`+0xf6a` int16) with the right stick, not these floats.
  - **The free third-person camera (no aim) isn't found yet.** Turning it changed none of the ten camera objects
    above. A cue-free diff of the camera arena (allocation holding the plugin objects, ~360 MB; still, turn 20 s, still)
    found only copies: an 8-float rotation repeated at five addresses and a scaled 3x4 matrix, no stored angle. The
    player object (`TPS+0x38` -> `+0x30`; mode `+0xf60`, int16 angles `+0xf68..+0xf6e`, all four -6518) is a
    ruled out: watched again while the user turned the free camera for 20 s, those int16 stayed -6518 (floats at
    `player+0x680`/`+0x684` moved by thousands, not angles). Not yet looked at: the mouse readers that no vtable holds (`exe+0x3a2e50`,
    `0x3a3950`, `0x3b2680`, `0x3c9570`, `0x3da160`, `0x97b5c0`), the exe's static data, other heaps.
    Read afterwards (game closed): those six use another input layer (`exe+0x383bc0`, pads at `[exe+0x34ca818]`, stride
    0xd4) and look like menus or special views; every other right-stick reader (`pad+0x282`) turns the player's facing
    (`player+0xf6a/+0xf6e`), the Mk. II/microwave view (`exe+0xdc7390`) or the aiming cameras. Next try in game:
    `WriteWatch` on one of the rotation copies the free camera moves, back to its writer.
  - **First-person owner settled**: `PL_SUBCAM_NORMAL` slot 4 (`exe+0x791b10`, shared with LADDER and WATER) reads
    `+0x30`/`+0x34`, clamps both with `exe+0x61a440` (the TPS camera's clamp too) and builds the view from them plus
    offsets `+0x18`/`+0x1c`. Pitch signs read from `PL_PLG_CAM_TPS`'s code: `+0x70` += stick Y (PS3 sign, up negative)
    and `+0x74` += -stick X, so pitch grows looking down if the game's default isn't inverted (not tested).
  - **Module `src/engines/mgs4/` ("MGS4")**, builds; not run in game yet: patches `PL_PLG_CAM_TPS` slot 11 and
    `PL_SUBCAM_NORMAL` slot 4 on the first gyro frame (each checked by a unique signature of its angle reads), adds the
    gyro's turn to the angles before the original runs, honours the TPS flags (`+0x104` bit 2 pitch, bit 4 yaw). A camera
    not run for 150 ms is idle; no free-camera gyro, no zoom compensation yet (FOV not found).
  - **Install**: `version.dll` beside `mgs4.exe` never loads (System32's `VERSION.dll` is loaded by full path;
    `winmm.dll` is MGSPatriotFix's Ultimate ASI Loader). Works as `MGS4\gyro4all.asi` (the proxy renamed, `Gyro4All\`
    beside it), loaded late by the ASI loader; then DllMain runs on the loader's thread, so the module sets
    `adopt_pump_thread` (thread 16748 owning the GLFW window became the game thread).
  - **In game (user, Steam Controller under Steam Input, GyroLib activation "always on")**: both hooks installed, the
    gyro read through the game's own Steam Input; it turns the over-the-shoulder (L2) and first-person (L2+Y) views
    the right way on both axes (pitch sign as read from the code); no gyro without aiming (as designed); log shows "gyro on/off" switching with aiming. The user finds the
    right stick slow next to the gyro while aiming (not yet known whether the game's own aim stick or our hook).
  - **Free camera found: `KSphericalCamera`** (vtable `exe+0x130fbe8`, one object on another heap). How: `WriteWatch`
    `r:` on the pad's right stick (`pad+0x27c..+0x283`) while the user turned the free camera showed no reader but the pad
    filler and a change detector (`exe+0x6a1f97`), so the camera doesn't read that pad; a diff of the camera heap gave the
    view's rotation copies; write watches walked back: copy `exe+0x5ef1fd` <- global view matrix `exe+0x172d460`
    (built by `exe+0xa0620` in the render pass) <- look-at in the camera manager's global `exe+0x16d05f0`
    (`+0x50`; update `exe+0x52c00`, source request pointer `[exe+0x16d0600]`: eye `+0x20`, centre `+0x30`, rotation
    quaternion `+0x60`) <- written by the update of the request's owner, a `KSphericalCamera` (its `+0xd8` points to it).
    Its update (slot 1, `exe+0xb3d650`): returns at once when the pause flags (`[exe+0x23644090]`, read by
    `exe+0x52b740`) have bit 2 or 4; reads its stick from a pad array of its own (`exe+0x236771a0`, stride 0x2c, index
    `+0xca`, unsigned bytes `+4`/`+5`; `exe+0xb3afe0`, the game's invert bits `options+8` 0x20000/0x10000, deadzone 0x30)
    into `+0xe8`/`+0xec`, smoothed rates `+0x194`/`+0x198`; the camera speed option (`options+0x1cc`) into `+0xc0`.
    **Angles int16, 65536 a turn: yaw `+0x184`, pitch `+0x18c`** (-7389 = 40.6 degrees, matching the view). Eye `+0x210`,
    centre `+0x220` (collision rays in `exe+0xb42450`).
  - **Write tests (Steam Controller, free camera, no input)**: +2000 to `+0x184` five times: each stayed, the view jumped
    **left**. +1000 to `+0x18c` three times: stayed, the view jumped **up** (the opposite of the aiming cameras' pitch).
  - Module: `KSphericalCamera` slot 1 hooked (signature: the update's first 38 bytes, one match), int16 angles with the
    fraction carried; skipped while the pause flags stop the update or an aiming camera ran in the last 150 ms.
    In game (user, Steam Controller): the free camera turns with the gyro; its pitch went the wrong way with "+0x18c grows
    up", so it grows looking **down** after all (the write test's "camera went up" was the eye rising). Aiming and free
    camera switch cleanly; pause and cutscenes stop the gyro (log: no camera of ours runs).
  - **Zoom**: the user found the gyro far too fast at high zoom. The camera manager array (getter `exe+0x53390`, stride
    0x260, first at `exe+0x16d05f0`) blends its source request's `+0x7c` into `+0x9c`: the horizontal projection scale,
    cot(hFOV/2) (1.8 unzoomed at 16:9 = 58 degrees horizontal; 12.28 seen zoomed). The view matrix block
    (`exe+0x172d460`) has the same at `+0xc0` and the vertical one at `+0xd4` (3.2). Module: zoom compensation from
    `+0x9c`, reference = the free camera's FOV settled for 0.6 s, or `ZoomReferenceFOV=`. In game: first person zoomed
    to 6.6 degrees horizontal against 58.1 unzoomed; the user finds the zoomed speed right now.
  - **8BitDo Ultimate 2 Wireless** (user): works in D-input and Switch modes with Steam Input on for the game. In D-input
    mode the user thinks Steam Input is needed (not tested without it). The log shows the pad reopened a few times when
    the mode changed (motion source 0/1/2), each time with its saved calibration loaded again.

- 2026-12-10 **Wine/Proton: 1.14.0 aborts the game about 1 s after GyroLib starts (issue #149); the Steam overlay check is
  now off under Wine.** `host::steam_overlay_open()` (`core/host.cpp`, new in 1.14.0) finds `GameOverlayRenderer64.dll`
  through `GetModuleHandleExW` and calls its `SteamOverlayIsUsingMouse`/`SteamOverlayIsUsingGamepad`. Under Proton that
  name resolves to Proton's builtin `lsteamclient.dll`, where both exports are Wine stubs: the first call raises
  `EXCEPTION_WINE_STUB` (`80000100`, non-continuable) and Wine aborts the process
  (`Call from ... to unimplemented function lsteamclient.dll.SteamOverlayIsUsingMouse, aborting`). Seen in Proton's log
  with Proton-CachyOS 11.0 and a Unity game; 1.13.1 has no such call. Under Proton, Steam's overlay is the native Linux
  one, so the check could never see it there anyway. Fix: when `ntdll.dll` exports `wine_get_version`, the check returns
  false and logs `steam overlay: running under Wine/Proton; the overlay check is off` once. Builds (x64, x86); unit tests
  pass; not yet run under Proton.

- 2026-12-10 **Red Dead Redemption (2024 PC port, Epic, `RDR.exe`, DX12): new RAGE engine `rage::rdr_engine()`
  (`engines/rage/rdr_engine.cpp`, `RAGE-RDR`): the on-foot orbit camera found and hooked. Builds; not yet run in game.**
  - Static triage of `RDR.exe` (39.7 MB): sections `.text .rdata .data .pdata _RDATA CPADinfo .rsrc .reloc .rkstr`, no
    Denuvo/Themida/Arxan markers; `.data` is 0x5853a9f0 bytes virtual (large static arena). Imports `WINMM.dll` (the proxy
    loads as `winmm.dll`), `XINPUT1_4.dll`, `DINPUT8.dll`, `d3d12.dll`, `PeekMessageW`, `RegisterClassW`; also the port's
    `d11epicutilities.dll`/`d11steamutilities.dll`. 57 `.?AV` RTTI names, none of a camera class; the only camera string
    is `camGlueCMXGame`. FOV strings: `fTanHalfFOV`, `FOVDegrees`, `BCameraTanHalfFOV`, `AnimCamFov`. `PlayRDR.exe` (the
    launcher) imports `VERSION.dll`, not winmm. No `sgaWindow` window class string.
  - Detection: exe name `RDR.exe` with `game\camera.rpf` beside it; listed after GTA V, before RDR2.
  - **The world is Y up** (height in y). `guided.py --up z` (as for RDR2/GTA V) gave nothing usable; the default (y)
    worked. `exe+0xdde2380` (32 matrices, stride 0x40, each with a position) are the character's bones, not the camera.
  - guided.py (default up axis) found pitch/yaw in radians at `exe+0xef7bbb0`/`+0xef7bbb4` (in a block named
    `HorseRoamArc`, with a yaw-only matrix and the player's position) and copies at `exe+0xefb9520`, `exe+0xefbc240`,
    `exe+0xefccb90`, `exe+0xf2dfec4`, `exe+0xf326444`, `exe+0xf8f2ef0`, `exe+0x2bee9a8`, `exe+0x2beea08`,
    `exe+0x1072c520`: every write test (+0.5) was undone within 0.03 s. No code references them directly.
  - Breakpoints (cdb, no reaction from the game) back from the copies: `exe+0xef7bbb4` written at `exe+0x378758` from
    camera-graph nodes (`yaw = *(p+0x68) + *(p+0x18) + *(p+0x48)`, `pitch = *(p+0x20)`); node `exe+0xefbc240` written at
    `exe+0x405e4d` (slot +0x90, `exe+0x405d80`) from the camera object's `+0x150`; `+0x150`/`+0x164` written at
    `exe+0x41e0d8` from its frame `+0x4d0` (`exe+0x3a2f80`); `+0x4d0` and `+0x490` built by `exe+0x420a60`
    (`exe+0x17ea70`, euler to matrix) in `exe+0x41f610`. Camera object: `exe+0xefcca40` this session (in the exe's
    static arena, vtable `exe+0x1cac5b0`, update slot +0x70 = `exe+0x41de90`, args rcx/rdx only).
  - `exe+0x41f610` (free-look branch `exe+0x41f952`, the one taken on foot; the graph branch `exe+0x41f8ae` and
    `exe+0x41f82d` never ran) is an **orbit camera**: it builds a look-at frame from the camera's position (`+0x4c0`, the
    translation row of `+0x490`) to a point beside the player (`+0x3c0` plus offsets `+0x410..+0x418`), takes its angles
    (`exe+0x127320`), adds the stick/mouse, clamps, and rebuilds `+0x490` (before the clamp) and `+0x4d0` (after). Writes
    to the rows of `+0x490` alone were undone (re-derived from the position); `exe+0x17ea70` is its only writer.
  - **Write tests that held** (the view followed, seen on screen): position `+0x4c0` turned around `+0x3c0` together with
    the three rows of `+0x490`, about +Y by 30 and 60 degrees (a positive angle turns the forward row, `+0x4b0`, from +Z
    toward +X), and about the horizontal axis across the offset by 15 degrees (camera down 0.9, forward row's pitch
    -4.1 -> 10.6). `+0x4d0`'s third row is the backward vector.
  - **FOV:** the render viewport `[exe+0x2525e228]+0x68` (also `exe+0x2525e3e0`/`598`/`750`, the same object; the
    viewport is on the heap, three copies 0x470 apart), vertical degrees, with tan of the half angles at `+0x78`
    (vertical) and `+0x7c` (horizontal, x16:9): 55.52 on foot, eased to 40.65 in about 0.3 s while aiming and back.
    `obj+0x424` (50.0) didn't change while aiming.
  - Module: slot +0x70 of vtable `exe+0x1cac5b0` replaced (only if it holds `exe+0x41de90`); before the original, the
    gyro's turn since the last update turns `+0x4c0` around `+0x3c0` and the rows of `+0x490` (yaw about +Y, negated for
    "yaw right"; pitch about the horizontal axis, forward pitch kept within +-70 degrees, the game's limits not yet
    known). Zoom compensation from the viewport FOV against the widest seen while the orbit camera updates. Not yet run
    in game: the yaw's sign is deduced (Y up, right-handed), not tested.
  - First run in game: hooked at load (`rdr: orbit camera update hooked`), 98-99% of the camera's updates turned, on the
    gyro frames' own thread; about 120 updates a second (more than the frames: two updates a frame, or two cameras with
    this vtable). The FOV read 0 all session: `[exe+0x2525e228]` doesn't hold the viewport in a new session (to find
    again with the game running, and a route that holds).
  - **Weapon wheel:** `states.py --max-section 2048` (3 cycles, 288 bytes kept, none referenced directly by code), then
    two cued checks: `exe+0x7b273df` 0x00 -> 0xff while the wheel is open, back to 0 on closing; `exe+0x7b27e24`,
    `exe+0x7b28244`, `exe+0x7b28304` go 0 -> 13 -> 5 with it; `exe+0x7b273cc` takes bits 0x20/0x40 while the button is held
    before the wheel opens. `exe+0x2db9e09` toggles 3/4 every ~2.7 s on its own (not the wheel). The module turns the gyro
    off (view 0) while `exe+0x7b273df != 0`; whether the address holds in a new session is not yet checked.
  - Second session: the orbit camera object is at `exe+0xefc8ac0` (was `exe+0xefcca40`): the arena moves it, the vtable
    hook doesn't mind. Through a rifle's scope only the yaw worked: the camera sits at the head, its offset from the
    pivot (`+0x3c0`) points sideways (`+0x410` = 0.5, 1.6, 0: shoulder), and the pitch axis taken across the offset lay
    along the view (a roll). Fixed: the pitch axis is the view's horizontal right, from the forward row (`+0x4b0`).
  - **FOV, a static viewport:** a scan for (fov, tan(fov/2) 0x10 later) found `exe+0x2b66db8` (and `exe+0x2c0d298`):
    55.52 on foot, 7.38 through the scope (cued, twice). Viewport at `exe+0x2b66d50`: 1920x1080 at `+0x30`, near/far
    0.1/7500 at `+0x70`, tan of the half angles at `+0x78`/`+0x7c`. No code references it directly; static pointers to
    the area from `exe+0x22a3c10` and `exe+0x2b661a0..`. The module reads `+0x68` only while `+0x78` matches it.
  - Install beside RED Loader (K3rhos' `winmm.dll`, which loads `*.red` files with LoadLibrary after the game starts, with
    RedHook): Gyro4All works renamed `gyro4all.red` next to `RDR.exe` (log: `session: loaded after the game started`,
    inline hooks). `deploy-gyro4all.sh` refuses the foreign `winmm.dll`; the new build is copied over `gyro4all.red`.
  - Third run (as `gyro4all.red`): the weapon wheel gate held (`rdr: weapon wheel open/closed` with each opening); the FOV
    read 55.52 at rest and 30.2 at one status line, but the reference became 60.0 (the widest seen: the FOV reaches 60
    for moments, e.g. running), so at rest the gyro was x0.912. Now the reference is the widest FOV held for 2 s (logged
    `rdr: unzoomed FOV`).
  - **A log from another install** (`E:\Games\Red Dead Redemption`, import-table hooks since the loader is `winmm.dll`,
    a Steam Controller under Steam Input; same exe: FOV 55.517 and 30.248, the vtable slot check passed): the whole
    session `0 turned`, `gyro enabled=0`: `rdr: weapon wheel open` right at load and never closed, so `exe+0x7b273df`
    is not 0 without the wheel there (it lies in the static arena, whose layout isn't the same in every install).
    Also `rdr: unzoomed FOV 60.00`: the menus hold 60 for over 2 s, so the widest-held reference was 60 (x0.91 on foot).
    Fixed: the gate counts only 0xff and a flag "open" for over 30 s is ignored (logged); the byte's value is logged on
    every change; the reference is the FOV the camera spent most time at. A sturdier wheel signal is still to find (one
    that doesn't live in the arena). It also counts only after the byte has been seen at 0 (a flag at 0xff since the load is
    ignored at once, logged), so the gyro isn't off for the first 30 s in such an install.

- 2026-12-10 **New engine module `src/engines/kinetica/` (God of War 2018). Builds; not yet run in game.**
  - Detected by the exe name `GoW.exe` (listed right after Insomniac). Finds `gCameraBlender` by the code that loads it
    (`48 8B ?? ?? ?? ?? ?? 80 B8 4F 08 00 00 00 74 0B 0F 57 C0`, one match in v1.0.475.7534) and turns the blender's
    yaw `+0xF2C` and pitch `+0xFC8`. Signs from the look-at code at `0x650C9C` (`atan2(-x', -z')` of a target in
    camera space: the view looks along -row 2), so blender pitch grows looking up and yaw grows turning left; not yet
    checked in game.
  - Pause and cutscene gate: the update copies `+0xF2C` to `+0xB24` and `+0xFC8` to `+0xB20` every frame (equal in every
    reading so far). When a write hasn't reached them by the next frame, the gyro is held until they agree again.
  - Pitch is limited to 70 degrees either way (a guess until the game's own limits are measured). Blender mode
    (`+0x848`) changes are logged, to see aiming, combat and cutscene modes in play. No zoom compensation yet.
  - `GoW.exe` imports `version.dll`, not `winmm.dll`: install as `version.dll` (`PROXY=version.dll`).
  - First run (DualSense `054C:0CE6`, USB report 0x01, not under Steam Input: the game's Steam Input service reports
    no controller): detected as Kinetica, blender global `GoW.exe+0x22A93D0` found by its code, blender at a
    `0x7FF4...` address. Blender modes seen: 0 at start, 0 -> 1 -> 3 on loading into play, 3 -> 0 -> 2 -> 3 later
    (meaning not mapped yet). The gyro turned the view (applied yaw sum -469 degrees, pitch reached -44).
  - Bug: the pause gate flapped, "gyro on" / "gyro off: game paused" about 5000 times each in 2.5 minutes. The core's
    frame (the `PeekMessageW` pump) runs more often than the camera update, so right after a write the copies are
    behind for a frame or two. Fix: hold only when the copies have been behind for more than 150 ms.
  - Second run with the fix (same DualSense, USB, no Steam Input; 5 minutes): no flapping. 8 holds in the whole session,
    each 1-4 s long (pause menu or cutscene); camera updates 180-276 a second, 98-100% of them turned by the gyro.
    Blender mode 3 is gameplay; 0 during loading and transitions (3 -> 0 -> 2 -> 3 around one). The same blender angles
    turn the view in combat and on the boat. The 70-degree pitch limit stays. No zoom compensation for now: aiming
    narrows the FOV only a little (the `"output"` camera's FOV through `CameraObjectGetFov` `0x4cba20` is the source if
    it is ever added).

- 2026-12-10 **God of War (2018), Steam 1593500, `GoW.exe` product version `GoW-4757534` (v1.0.475.7534): static
  triage, game closed. No engine module yet.**
  - Engine: Santa Monica's "Kinetica" (name used by nukem9's godofwar-gameplay-tweaks). Native x64, D3D11 only.
    SteamStub only (`.bind` section, entry point RVA `0x519f310`); `.text` not encrypted on disk (entropy 6.26). No
    Denuvo, Arxan, Themida or anti-cheat. Ships Sony's `libScePad.dll` (imports `scePadOpen`) and loads `XINPUT1_4.dll`.
  - MSVC RTTI, 1645 type names. Camera classes (namespace `camera`, vtable RVAs): `Server` `0xdf9460` (26 slots),
    `Client` `0xdf7ca8`, `Context` `0xdf9538`, `Rig` `0xe08e90`, `Blender`, `BehaviourBlender` `0xe04d70`,
    `BehaviourInput` (blended through `fxBlenderTemplate`), states derived from `State` `0xe04e90`: `PlayerState`
    `0xe0b128`, `CombatState` `0xe08f00`, `DynamicState` `0xe0af58`, `AnimatedState` `0xe0b1a0`, `TrackToFrameState`
    `0xe0b078`, `VehicleState` `0xe0b000`. Pads: `HwPad` `0xdf15e8`, `DxPad` `0xe00428`, `RawInputPad` `0xe01800`,
    `sm::JediPad` `0xe01930`, `MoveMePad` `0xe019f0` (22 slots each). Script nodes `SCR_AimWithCamera`,
    `SCR_AimWithStickDirect`, `anmCameraDeltaControllerNode`.
  - Camera data (`Camera` template, 0x1F8 bytes, from nukem9): `Yaw` 0x70, `Pitch` 0x78, `AngleOfView` 0x90,
    `OrbitControl` 0x188, `TiltControl` 0x198, `OrbitConstraint` 0x1A8, `TiltConstraint` 0x1B8, `Recenter` 0x1C8,
    `AutoRecenter` 0x1D8; types `kPlayerCamera`=6, `kCombatCamera`=5. These are per-camera settings, not the live view.
  - nukem9's signatures all match this exe once: `camera::Blender::UpdateMatrix` `0x4c1540` (called from `0x4c0c56`),
    `gCameraBlender` global `0x22a93d0` (final camera matrix at `Blender+0xAA0`, a 4x4 float matrix, row 3 position),
    `CameraObjectGetFov` `0x4cba20` (returns the FOV of the camera object whose name at `+0x38` is `"output"`; must
    preserve R9), `gLocalPlayerGO` `0x22e7d50`, `UpdatePlayerPositionJob` `0x7930b0`, `Renderer::WindowHandle`
    `0x504c390`, the engine's own reflection tables `RTTI::TypeDeclTable` `0x11daa70` and `TypeAttributeTable`
    `0x1082030` (may name `camera::PlayerState` fields).
  - FOV is data-driven (`Camera.AngleOfView`); no single exe constant for the community's 73.72 degrees. Zoom
    compensation should read the `"output"` camera's FOV (`CameraObjectGetFov`).
  - Next: read `camera::PlayerState`'s update (vtable slots) for stored orbit yaw/pitch and the stick input it
    integrates; then `guided.py` in game.
  - `camera::PlayerState` read statically (vtable `0xe0b128`). Own overrides: slot 1 `0x64dd60` (Update, ends
    `0x64ec6e`), slot 8 `0x650b70` (look-at targets: atan2 of target offsets, summed into a yaw/pitch offset pair),
    slot 11 `0x64dbb0`, slot 12 `0x652330`. Base `camera::State` slot 1 is `0x5d7de0`, called by the Update.
    Members: `+0x60` camera node (its matrix at node `+0x60..+0x9F`, written at `0x64df31`), `+0x80` player/soldier
    object (`+0xb24` and `+0xdb0` angles), `+0x390` the `Camera` template (`Yaw` 0x70, `Pitch` 0x78, `Roll` 0x80,
    `OrbitControl` 0x188, `Recenter` 0x1C8), `+0x120` focus position, `+0x300` look-at target list.
  - The Update **rebuilds its angles from a matrix every frame**: `0x5dcf50` (matrix to Euler, three atan2) writes
    `+0x13c`, `+0x140`, `+0x144` (degrees) at `0x64e1fa`. Then it pulls them towards targets with `0x649780`
    (`lerp_angle(a, b, t)`, degrees, wraps at 180) for auto-aim (`0x652030`, `0x64ec80`, `0x64fbb0`, chosen by template
    `+0x2c0`, `+0x2b0`, `+0x25d`), recentering (`+0x13c` set from the player's `+0xb24`) and a yaw drift
    (`+0x140 += [+0x3a0] * template[+0x244]`). `0x5d2b10` on `+0x220` builds orbit/tilt limits from the template's
    constraints. No pad read here: the stick input is applied elsewhere (base `State` update or the `Server` /
    `BehaviourInput` blend), through virtual calls. So `+0x13c`/`+0x140` are per-frame copies; writing them is not
    expected to stick. Static reading stops here: next is `guided.py` in game, then a write test on the camera node
    matrix and on whatever stored angle it finds.
  - `guided.py` without `--ref` picks a wrong reference here: the biggest group of identical unit vectors is a
    constant `(1, 0, 0)` at `exe+0x1248354` (37 copies), so poses 3-6 read no change and every list is junk. Give it
    the blender's matrix instead: `*(exe+0x22a93d0) + 0xAA0` is the final view matrix (rows right, up, view axis,
    position; Y up), so `--ref <blender+0xAC0> --eye <blender+0xAD0>`. The blender object sits at a fixed-looking
    high address (`0x7ff4...`), not in the usual heap range.
  - `guided.py` with that reference (6 moves; pitch tests dropped: the first two moves changed pitch by under 5
    degrees). Yaw kept through every move, degrees: the blender itself at `+0x8DC`, `+0xB24`, `+0xF2C` (+1 per degree;
    `+0xB24` is the yaw the PlayerState's recentering reads through its `+0x80` member, so `PlayerState+0x80` is
    likely the blender); two objects at `0x7ff3757fe...` and `0x7ff37d324...` with the same layout: `+0x80C` / `+0x0CC`
    (-1 per degree, exact), `+0x7DC` / `+0x09C` (-0.997 per degree, lagging: smoothed), and `0x7ff37d3240fc` (+1 per
    degree). Also a lagging yaw in radians at eight addresses `0x7ff4b9eb...`-`0x7ff4b9ed...` (0.0171 rad per degree)
    and `0x7ff4b9edecd8` in degrees (0.979 per degree): probably Kratos's body heading.
  - **Camera source found (write tests, game in front): the camera blender (`*(exe+0x22a93d0)`, class
    `camera::Blender`) keeps the view's yaw at `+0xF2C` and pitch at `+0xFC8`, float degrees.** `+0xF2C += 20` turned
    the final view axis (`Blender+0xAC0`) by 20 degrees and stayed; `+0xFC8 += 10` raised pitch from 14.2 to 24.2
    degrees (view axis y -0.245 to -0.410) and stayed. Positive pitch looks down; yaw follows the turn at +1 per degree.
    Copies, rewritten within a frame: `+0x8DC`, `+0xB24`, `+0xDB0` (yaw), `+0xB20` (pitch); the two objects at
    `0x7ff3757fe...` / `0x7ff37d324...` (`+0x80C`/`+0x0CC` at -1 per degree, the lagging `+0x7DC`/`+0x09C`,
    `0x7ff37d3240fc`), and the body heading. `+0xF28` keeps a write but nothing reads it (restored to 0).
  - Code: `0x4c0bcd` (in the function calling `camera::Blender::UpdateMatrix` at `0x4c0c56`) and `0x4c3103` reset
    `+0xF2C` (with `+0x8DC`, `+0xB24`, `+0xDB0`) from atan2 of the view when the blender's mode `+0x848` becomes 3;
    `0x4c30f3` sets `+0xFC8` with `+0xB20`. The per-frame stick integration into `+0xF2C`/`+0xFC8` is not located yet
    (other references to `0xF2C`: `0x4c6dfa`, `0x4c71cf`, `0xadd155`, `0xadd246`, `0xadd37e`, `0xaeb9de`, `0xaebac4`,
    `0xaf390a`, `0xaf4358`).
  - Not yet checked: aiming (L2), combat lock-on, cutscenes, boat, menus/map; whether auto-recentering fights an
    added yaw while walking; the pitch limits.

- 2026-12-10 **Convert movement no longer starts AutoProbe by itself.**
  - Under GyroLib's `input.steam_mouse` = Convert movement, Steam's mouse turn joins the gyro's in one write
    (`host.cpp`, `turn_yaw = yaw + stick_yaw + mouse_yaw`), and both follow checks (Unreal `follow_check`, Unity
    `follow_result`) counted the whole written yaw as the gyro's. Steam's gyro-to-mouse is usually always on, so it kept
    "turning" through moments the camera ignores writes (pawn, no pause, no cursor), which gave three ignored windows
    in a row: "the camera stopped following the gyro" and AutoProbe started (the probe key ended it).
  - Fix: `Engine::after_frame(gyro_deg, follow_share)`. The host passes the share of the yaw that isn't Convert's
    (`|yaw + stick_yaw| / (|yaw + stick_yaw| + |mouse_yaw|)`, 1 without Convert); Unreal and Unity scale the judged yaw
    by it. A turn from Convert alone is never judged; the stick camera stays judged as before.
  - Not yet verified in game: builds x64 and x86, 1725 / 1705 checks pass.

- 2026-12-09 **1.15.0** (MSVC 14.51, 1725 checks pass; `Gyro4All-v1.15.0.zip`). Since 1.14.0: GyroLib 1.4.2; new
  engine modules and games: GTA IV: The Complete Edition, GTA V Enhanced, Mafia II: Definitive Edition (Illusion Engine),
  Mafia: Definitive Edition (Fusion Engine), Far Cry 3 and 4 (Dunia Engine), Marvel's Spider-Man Remastered and Miles
  Morales, Horizon Zero Dawn Remastered and Horizon Forbidden West (Decima), Valheim and Tainted Grail: The Fall of
  Avalon (Unity); Steam Controller STICK TOUCH activation (also under Steam Input), flick stick under Steam Input,
  configurable sensitivity profile trigger thresholds, gyro off button hold time, zoom compensation on by default where
  the game supports it, the Steam Input mouse fix for DX12 games that capture the mouse through DirectInput or Raw
  Input, and GTA V hotfixes.

- 2026-12-09 **Horizon Forbidden West under Steam Input: the bow (L2) held its camera for seconds again.**
  - Steam Controller (`28DE:1304`) under Steam Input: SDL loses the pad (`xinput: not shown: no controller`,
    `motion source 2`).
  - First fix, which was the wrong route and is reverted: the camera-wait touch of `camera_waits_for_stick` was added to
    real XInput slots without the `g_real_filter` (`xinput.cpp`, `real_state`), for Steam's virtual XInput pad. It did
    nothing: the 1.15.0 log shows `real XInput controllers in slots 0x0` while the game has focus, and `0x1` only while
    it doesn't. HFW reads the controller through its own Steam Input API (`SteamAPI_SteamInput_v006`): Steam gives it
    no virtual pad.
  - Fix (`host.cpp`), not tested in game: on the accessor route (`legacy_steam::bind_accessor`), the game's
    `ISteamInput` gets the old route's private vtable too (`hook_game_reads`: digital and analog action data). Its
    action reads are now held back under the panel, and the camera-wait touch reaches them. The game's action names
    aren't known: `right_stick_action` takes an analog action read during a touch whose origins in the current action
    set (`GetCurrentActionSet`, `GetAnalogActionOrigins`) include `GetActionOriginFromXboxOrigin(k_EXboxOrigin_RightStick_Move
    = 18)`. Each action is judged once, and again a second later while it isn't the right stick; it is logged when
    found. The pad route's touch still goes out unless the game reads Steam Input only (Horizon Zero Dawn).
  - This hooks every game on GyroLib's Steam reader, not only HFW.
  - To check in a log: `Steam Input: the game's action reads hooked` and `the game's right-stick action`.
  - First in-game log: the game reads through the hooked object (about 9000 digital and 200 analog reads a second),
    and the panel holds them back. But no right-stick action was found. With a Steam Controller (2026),
    `GetActionOriginFromXboxOrigin(RightStick_Move)` gives `558` (`SteamController2026_RightPad_Swipe`), while the
    game's camera action (handle 2) is bound to `366` (`SteamDeck_RightStick_Move`; its movement action, handle 1, to
    `359`, `SteamDeck_LeftStick_Move`). Origin values come from counting Steamworks.NET's `EInputActionOrigin`
    (`XBoxOne_A` = 114, `SteamDeck_A` = 333, `SteamController2026` from 542).
  - Fix: an origin counts as the right stick when it is Steam's Xbox mapping, or `XBoxOne_RightStick_Move`
    (132), `XBox360_RightStick_Move` (171) or `SteamDeck_RightStick_Move` (366), or when
    `TranslateActionOrigin(k_ESteamInputType_XBoxOneController = 3, origin)` gives 132. The active action set layers
    (`GetActiveActionSetLayers`) are searched too. The first 16 actions judged are logged with their origins, names and
    Xbox One translations (each once, unless it becomes the right stick).
  - In game (Steam Controller 2026, Steam Input on): `the game's analog action 2: origins set 366 'Right Stick Movement'
    (Xbox One 132) ...: the camera-wait touch goes there`, and the bow (L2) aims with the gyro right away.
    `TranslateActionOrigin` exists in the game's `steam_api64.dll` and confirms the counted values (366 -> 132,
    359 -> 126).
  - The fix depends on the layout. With a community template whose gyro is "gyro to mouse" (official layout: the game's
    "Gyroscopic look" action), the game's Steam Input actions read `active 0` and `GetCurrentActionSet` gives 0 (`no
    current action set`). Steam shows a virtual XInput pad instead (`real XInput controllers in slots 0x1`), and the
    injected mouse is blocked by the Steam mouse row's Convert.
  - The camera-wait touch is added to that XInput pad (`xinput: stick output -0.13 -0.50 on a real XInput controller:
    added (RX -5425 RY -15769 ...)`), at 0.3 and then at 0.5 for 150 ms (`kNudge`, `kNudgeNs` raised for this). The
    game still holds the camera. Its exe references `Windows.Gaming.Input` (Gamepad, RawGameController) and
    `GameInput`. The XInput reads that log those lines may be SDL's own (Gyro4All hooks `xinput1_4`'s exports
    process-wide). Probably the game reads Steam's virtual pad through Windows.Gaming.Input, which Gyro4All doesn't
    change. Not confirmed.
  - The hook measured the touch window with `g_now_ns`, which only advances on new Steam frames (new motion data). It
    now uses `SDL_GetTicksNS()`.
  - Decima-side release (`decima_engine.cpp`, `stick_touch`), found with a read-only 60 Hz sampler of the component and
    its heap children around L2 presses:
    - The component's float `+0x15C` counts seconds since the last camera input. The camera update
      (`exe+0x118B932..0x118B982`) adds dt while `+0x130` (right stick, x + right) and `+0x140` (mouse) are below 0.001
      squared length, and sets 0 otherwise; `+0x158`/`+0x150` do the same for the movement vector `+0x120`. It drops to 0
      exactly on the stick touches that ended the hold. Writing 0 there from the frame hook did nothing (recomputed
      every frame). Writing a touch into `+0x130` did nothing either: the update overwrites it before use with the
      game's stick read.
    - Dead end: the `+0x150..+0x164` reads at `exe+0x124EA28` belong to a settings resource (scaled by constants, state
      at `+0x4B0`/`+0x4B4` of another object), not the component.
    - The stick read: `mov r8d,1; lea rdx,[rsp+50h]; mov rcx,rbx; call get_stick; ... vmulps xmm1,xmm0,[rax];
      vmovups [rdi+130h],xmm1` at `exe+0x118B54D` (one match, `kStickRead`); `get_stick` = `exe+0x1364480`
      `(input, float4* out, int stick)`, stick 1 = camera, returns `out`. It is hooked inline (MinHook): after a camera
      mode change, once the gyro turns, it returns a 0.3 touch toward the turn for 150 ms when the real stick is centred.
      This releases the bow's hold under the gyro-to-mouse template, independent of the input route.
  - Panel under the official layout (also in 1.14.0): while the game has focus, Steam hides the pad from SDL (`panel:
    its controller navigation comes from no controller`), and GyroLib's runtime reader gives motion only; there is no
    `SDL_GAMECONTROLLER_IGNORE_DEVICES` list then (`unhide_steam_controller` logs nothing), unlike the templates.
    Tried and reverted: Gyro4All's provider reader in place of `gl_steam_runtime`, with controls from the actions the game
    reads (each one's first origin through `TranslateActionOrigin` to the Xbox One, whose origins are `EXboxOrigin + 114`).
    37 actions came out bound to buttons (`00007f8f`) and the d-pad navigated the panel, but no action has Options or
    Create/touchpad in the current set (20 read with no origin: `1`-`4`, `1d`-`26`, `28`, `29`), so no pad shortcut,
    and GyroLib still saw a "Steam Input controller", not the Steam Controller and its sensors.
  - What GyroLib's in-game SDL sees under the templates is Steam's virtual XInput pad (GUID `0300fa67de280000ff11...`,
    product `0x11FF`, reported with the controller's `28DE:1302`), never the physical HID device: a `CreateFileW` hook in
    `SDL3.dll` logged no `vid_28de` open at all, in focus or not (diagnostic removed). Under the official layout Steam
    makes no virtual pad while the game has focus (XInput `slots 0x0`), so SDL has nothing; the ignore list is there too
    and `unhide_steam_controller` still unhides `1302`/`1304`.
  - A desktop SDL process sees the physical controller meanwhile (`tools/gyroprobe` with HFW in front: "Steam
    Controller", gyro, ~80 samples/s). GyroLib's isolated reader (`gyrolib_sensor_worker`, bundled in `gyrolib.dll`,
    started through the desktop launch API without Steam's variables) is one, but `gl_sdl_poll` started it only for a
    Steam pad without a gyro (`needs_motion`), and registered its controllers as motion companions (left out of the
    panel's list).
  - GyroLib fork, branch `sensor-worker-without-sdl-pad` (from `dfd6193`, `src/sdl.cpp`, `src/sensor_process.cpp`): the
    reader also starts when the host's SDL has no pad and Steam's overlay is loaded (`steam_host`), and then registers
    its controllers as full controllers (`standalone`). In game (Steam Controller 2026, official layout, Steam Input
    on): the panel lists and selects "Steam Controller" (beside the "Steam Input controller"), with its touch sensors;
    gyro, panel navigation and the pad shortcut work. While such a controller is connected, the host's Steam Input
    endpoints (the same controllers) are left out of the panel's list (`panel_devices`) and of the automatic selection
    (`core.cpp`, `standalone_reader_connected`); GyroLib's 51 tests pass. Not yet pinned: `tools/gyrolib-sdk.sh` still
    names `dfd6193`. In game: only "Steam Controller" listed. Its controllers are also marked as under Steam Input
    (`gl_set_endpoint_steam_input`): the panel's "Steam Input mouse" row needs the selected controller to be one
    (`steam_input_available`), and it had gone with the SDL-source controller; it is back in game.
  - Steam's mouse (trackpad as mouse) then passed through Block and Convert: `steammouse.cpp` took it only for
    `legacy_steam` or an in-game SDL pad with a Steam handle, and there is none (`steam mouse: passes through (the
    controller isn't under Steam Input)`). GyroLib branch: `gl_selected_device_steam_input` (additive export, the row's
    own condition); `steammouse.cpp` takes the mouse when it is 1 too. In game: Block and Convert hold (the game's
    prompts stay on the controller). Gyro4All now needs that export: pin the branch commit before building on CI.
  - Review fixes. GyroLib branch: the standalone reader starts only after 3 s without any SDL controller (it could start
    in any Steam game during SDL's first enumeration, or with no controller yet, and never stopped); it stops when no
    longer needed (SDL sees a controller) and restarts when its role changes (standalone, motion companion), since its
    endpoints are registered by role. Gyro4All: the temporary diagnostics are gone (XInput stick output, the game's
    Steam Input read counters, the reads during a touch). `xinput.cpp` no longer adds the stick output to a real XInput
    controller that isn't the selected one (the 8a86eae hotfix): the Decima stick read hook covers Horizon Forbidden
    West on every route. In game with a non-official Steam layout too (Steam's mouse converted).
  - Outcome: all of the Steam Input side is reverted, as too wide for its benefit (the standalone reader starts on a
    heuristic, Steam's overlay plus no SDL controller, in any Steam game). Gone: the GyroLib branch (kept as a stash in
    the fork, not pinned; `tools/gyrolib-sdk.sh` stays on `dfd6193`), and in Gyro4All the accessor route's action hooks,
    `right_stick_action`, the Steam Input touch and its 0.5 / 150 ms (back to 0.3 / 100 ms), and the
    `gl_selected_device_steam_input` use in `steammouse.cpp`. Kept: the Decima stick read hook (the bow fix, every
    layout) and the removal of the 8a86eae XInput hotfix. New: `warn_hidden_controller` (`host.cpp`): while the game
    has focus, GyroLib sees a Steam Input endpoint and no SDL controller for 5 s (not with the old-Steamworks reader,
    Horizon Zero Dawn), a notice once per session: the official layout hides the controller; choose a gamepad
    template or turn Steam Input off. In game: shown with the official layout, not with a template.

- 2026-12-08 **DX12 panel closing by itself (GTA V Enhanced): fix written, not tested in game.** GyroLib's DX12 overlay
  closes the panel when the owner thread publishes nothing for 250 ms. On some PCs the game's message loop stalls longer
  than that unless window messages keep coming (moving the mouse keeps the panel open). While the panel is open, the
  render worker now posts `WM_NULL` to the game window (at most one pending, every 8 ms). Second cause: installing the
  inline mouse hooks on the first opening blocked that thread (286 ms frame); the first menu-key press now installs them
  and the panel opens on the next frame. Opening with the pad shortcut still installs them after opening.
- 2026-12-08 **Mafia: Definitive Edition (2020, Fusion Engine): camera input found by reading the exe, new engine
  module `src/engines/fusion/` ("Fusion"). Runs in game (DualSense, Steam Input off for the game).**
  GOG build, `mafiadefinitiveedition.exe` in the game's root beside `sds_retail\`, time stamp `0x6092B6F8`, x64, D3D11,
  image base `0x140000000` with no ASLR. Not packed (`.text` entropy 6.4); imports XInput 9.1.0, DirectInput 8, `winmm.dll`
  and `version.dll`. The engine grew out of Mafia II's Illusion Engine, but none of that module's signatures match. No RTTI, but the
  reflection, Lua and evaluator names are in the exe. The thread that pumps window messages spins (~1.4 million empty
  `PeekMessageW` a second).
  - **Objects:** camera manager pointer at `exe+0x622e340` (cameras: pointers in `[+8, +0x10)`, aspect `+0x24`); update
    `exe+0x9b5b70`, per camera `exe+0x9b51c0` (dt, paused). `C_Camera`: eye `+0x48`, target `+0x54`, up `+0x60`,
    horizontal FOV on screen `+0x6c` (degrees), mode stack `[+0x1b0, +0x1b8)`, the top one drives the view. A mode: camera
    `+0x60`, evaluator lists `+0x88`, `+0xa0` and `+0xb8`, view data `+0xd0`, this update's input `+0xd8`; its vtable
    `+0x38` returns the `E_GCM_` id (PLAYER 9, COVER 11, AIM 12, MELEE 29, LADDER 52, SWIM 53), `+0x58` the FOV.
  - **View data** (`mode+0xd0`): pivot `+0x158`, distance `+0x1ac`, direction pivot to eye `+0x1b4` (so the reverse of the
    view) and the one before collisions and blends `+0x1c0`, yaw `+0x1cc`, pitch `+0x1d0` (radians: yaw = atan2(x, y),
    growing turning right; pitch growing looking down), pitch limits `+0x224`/`+0x228`, yaw limits `+0x22c`/`+0x230` with
    their flag `+0x234`, the 4:3 FOV `+0x1e0` (`exe+0x9abae0` widens it to the screen's aspect). `SetRotation(yaw, pitch)`
    = `exe+0x9b4640`.
  - **`ApplyInput`** (evaluator type `0x25`, constructor `exe+0x996170`, vtable `exe+0x4b6ac10`, run slot `+0x20` =
    `exe+0x9a2640`): yaw and pitch of `+0x1c0`, plus the input's (`input+0`, `+4`, capped by a speed), clamped and
    stored. Does nothing while `input+0x1f` or `data+0x220` is set. In every on-foot mode (PLAYER, AIM, COVER, MELEE, LADDER,
    SWIM), in LIMITEDCONTROL and in some vehicle modes (which ones isn't known); the driving cameras use `CarFollow` or
    `StickBasedInput` instead.
  - **Module:** the run slot is hooked (constructor and run function found by signature, one match each); the turn is
    added to `+0x1c0` right before the original reads it, so the game's own limits apply. Gate: view 1 while `ApplyInput`
    has taken input in the last 150 ms. Zoom compensation: `C_Camera+0x6c` with the window's aspect, reference = the last
    FOV unchanged for 0.6 s in PLAYER, or `ZoomReferenceFOV=`.
  - Open: PLAYER starts with `ActivateFollowCam`, which turns the view by itself when there is no camera input for a
    while (`input+0x27c`/`+0x280`, read by `exe+0x9aeba0`): the gyro doesn't count as input there.
  - **In game (log):** hooked at the first gyro frame; the camera updates on the game thread. Modes seen: 9 on foot, 12
    aiming. FOV on foot 96.4 horizontal = 64.4 vertical at 16:9.
  - **The gyro stood still for some tenths of a second when a gun was drawn:** two causes. First, the blend between two modes. The camera's
    update (`exe+0x9b51c0`) has two kinds of blend, and byte `C_Camera+0x320`, set in the constructor (`exe+0x9963d0`) and
    cleared nowhere found, picks the second (`exe+0x9b6480`): every mode in the stack with a weight (`mode+0x70`) runs, oldest first, and the
    view is the sum of their views by weight. Weights: `exe+0x99cff0`, over the new mode's `+0x78` seconds (0.15 into AIM, 0.35
    back to PLAYER) with the curve in its `+0x80`. Each mode has its own direction, so the old mode took the whole gyro turn
    and the new one none. Fix: each mode takes the whole turn (`TurnShares`, unit-tested); right but not enough. With kind 1 or 2
    in the new mode's `+0x81` the old mode's view is replaced by a stored one (`mode+0x85`): not handled; on foot and aiming
    it is 0. PLAYER, COVER and AIM can blend into another mode of their own kind (`exe+0x9affb0`).
    Second, and the one that remained: "preserve aim" (`/config/game_camera/preserve_aim.xml`; object at `C_Camera+0x198`, vtable
    `exe+0x4e74308`, process `exe+0x2b01990`, run right after the sum). Measured: AIM's direction stood still for ~0.35 s
    from its start while PLAYER's turned. After a change of mode it counts down (`+0x44`, from the config's `+0x18`) and until
    then sets the top mode's direction (`exe+0x2b01fa0`) to the one from a held world point, `C_Camera+0x23c`, to the pivot; `+0x5c` = it
    did so on this update. Fix: its process is hooked and the held point turns around the pivot with the gyro. Works in game.
    Dead end: turning the view shown last (`C_Camera+0x48`) by the weight `C_Camera+0x1cc`. That is the first blend
    (`exe+0x9b5c30`), which doesn't run.
  - **Scoped rifles, from the exe only:** no `E_GCM_` mode for a scope; the weapon data has a FOV factor and a look speed for it
    (`m_FovModifierScope`, `m_ScopeMoveSensitivity`), so it is likely AIM, which the module covers. FPV (37) has no
    `ApplyInput`: if the scope uses it, the log has "no camera takes the player's input" while scoped.
  - **The view moved with the gyro while L1 was held, with no such activation set:** not Gyro4All (its log has the gyro's
    share of the right stick at 0.00 with L1 pressed). Likely cause: Steam was running and its desktop layout for the
    DualSense, which applies to games Steam didn't start, had the gyro as mouse on L1 (`gyro_to_mouse`,
    `gyro_ratchet_button_mask` 0x100008 in `413080/controller_ps5.vdf`; the mask's 0x8 is the left bumper). Not yet
    checked with Steam closed.

- 2026-12-08 **Adapt to Zoom (`gyro.zoom_compensation`) on by default in new installs.** Set with the other mod defaults
  in `start_gyro` before `gyrolib.ini` loads, for every view without a parent; GyroLib ignores it in views with no zoom
  support. Existing installs keep their value: GyroLib writes the key for every such view, and resets a view found in the
  file to its own defaults (off) before reading it. The panel's reset also returns to GyroLib's default, off. Not yet run
  in a game.

- 2026-12-07 **Valheim 1.0.32 (Steam public build 27032906, Unity Mono, x64).** The game rebuilds
  `Camera.main` from the local player's eye rotation. The probe verified `Player.m_lookPitch` at
  -1 field unit per degree up. `Character.m_lookYaw`, inherited by `Player`, tracks world yaw
  as a quaternion. The candidate `Player.m_eye` Transform did not keep a yaw write. The
  `Player.SetMouseLook` pitch limit is ±89°. The profile takes the `Player` whose
  `IsOwner()` holds (`ObjectCondition=`: other players would also be `Player(Clone)`; not tested in co-op) and turns it
  while `TakeInput()` holds.
- 2026-12-07 **Tainted Grail: The Fall of Avalon (Steam, v1.31; Unity 6000.3.21f1, Mono, HDRP, Cinemachine): works in
  first person with a hand-written `[Unity]` profile** (`profiles/Fall of Avalon.ini`). One code change, for BepInEx (below).
  - Install: next to `Fall of Avalon.exe`. No anti-cheat files; the game's own file check at start doesn't mind
    `winmm.dll`.
  - **Gyro4All stopped BepInEx (Unity Doorstop 4.4.0 as `winhttp.dll`): fixed in `overlay.cpp`.** With Gyro4All
    installed no plugin loaded and `BepInEx\LogOutput.log` was no longer rewritten. Doorstop's `DllMain` finds `UnityPlayer.dll`'s `GetProcAddress`
    import by the address of the real function and puts its own there (it starts the Mono bootstrap from that hook).
    `UnityPlayer.dll` imports `WINMM.dll` before `WINHTTP.dll`, so our `DllMain` runs first and our own import hook on
    `GetProcAddress` (the overlay's run-time graphics lookups) was already in that slot: Doorstop found nothing and did
    nothing, without a message.
    - First fix: `doorstop_config.ini` next to the exe meant no `GetProcAddress`
      hook at all. Checked in game: `LogOutput.log` rewritten with `Plugin jonanoj.WeightControl is loaded!`, the D3D11
      swapchain still captured. But Firewatch and Outer Wilds get their panel through that hook (`UnityPlayer.dll`
      imports neither DXGI nor D3D11 there; review of pull request #128), so with BepInEx they would lose it.
    - Now the hook is delayed instead (`hooks::add_after_startup`): registered in `DllMain`, patched at the game modules'
      next `LoadLibrary` call, when the `DllMain`s of every DLL loaded with the exe have run. An import another hook
      holds by then is taken first, and that hook becomes our original, so both run (`hooks: kernel32.dll!GetProcAddress
      in module ... is held by another hook (winhttp.dll+0x...): ours goes in front of it`); the modules whose import
      still is the system's are then left alone (`resolves elsewhere`, here the exe's own import). Doorstop's hook calls
      the real function for every name but the runtime's, so the graphics lookups still reach it through ours first.
      Which engine delays is the engine module's call (`Engine::loader_takes_get_proc_address`, Unity: `doorstop_config.ini`
      next to the exe; `overlay: a mod loader next to the game takes GetProcAddress at start: our hook on it goes in
      after start-up`). Doorstop as `version.dll` loads before us (`UnityPlayer.dll` imports `VERSION.dll` first) and
      needed no fix, but gets the same delay: the file's name isn't checked.
    - Unit test (`tests/hooks_tests.cpp`): the test exe's own imports, a stand-in loader hook written into one between
      the registration and a `LoadLibrary` call; ours ends in front of it and both run, the other import is hooked as
      with `add`.
    - **In game with the delayed hook (2026-12-08; Steam Controller, Steam Input on, Smooth Motion on): BepInEx starts and
      the F10 panel works.** `hooks: KERNEL32.dll!GetProcAddress in module ... is held by another hook
      (WINHTTP.dll+0x2500): ours goes in front of it`, then the exe's `GetProcAddress ... resolves elsewhere ...; such
      modules are left alone`; `LogOutput.log`: `Chainloader startup complete`; `panel: captured D3D11 swapchain`.
    - Outer Wilds with an empty `doorstop_config.ini` (the delay alone, no Doorstop): the hook goes in early enough.
      `CreateDXGIFactory2`, `D3D11CreateDevice` and `CreateDXGIFactory` `looked up at run time by UnityPlayer.dll...:
      hooked`, and the F10 panel works. Not tested: a game that needs the hook for its panel next to the real Doorstop.
    - Not checked: the plugin's effect in the inventory (the game's `TG.Main.dll` is newer than BepInEx's last run
      before this, so its patches may still miss).
  - Without a profile: `gyro on (target Camera.main (Mono))`, then AutoProbe after 45 s on one camera wrote
    `PitchPath=<HeroCamera>k__BackingField.<CinemachineTargetPitch>k__BackingField` (asked 3.0, moved 3.0, kept),
    `YawObject=_heroBodyInstance` (`FppArms(Clone) < FppParent < Hero:0[VHeroController]`: asked 3.0, moved 3.0) and
    `ZoomReference=tppVirtualCamera.m_Lens.FieldOfView`. Pitch is right. The yaw object and the zoom reference are not:
    see below. The camera's parents (`Cameras < CameraShaker < Root`) and `rvoController` failed the yaw test.
  - The game's look code, read from `TG.Main.dll` with the Mono.Cecil that BepInEx ships (names and IL only, nothing
    written to disk): `Awaken.TG.Main.Heroes.Combat.VHeroController.ProcessUpdate` calls
    `HeroCamera.CameraRotation(dt)`: nothing when the hero is dead; `FinisherCameraRotation` while
    `finisherVirtualCamera.enabled`; `DialogueCameraRotation` while `dialogueVirtualCamera.enabled` (and no `ShopUI`);
    `HeroKnockdownCameraRotation` with a `HeroKnockdown` element; else `WorldCameraRotation`:
    - pitch: `CinemachineTargetPitch += look.y`, clamped with `HeroControllerData.bottomClamp` / `topClamp`
      (`topClampOnHorse` when mounted), written as `fppParent`'s local `Euler(pitch, 0, roll)` in first person or
      `tppPivot`'s local `Euler(pitch, yaw, 0)` in third;
    - yaw: `_rotationVelocity = look.x`, then `HeroTransform.Rotate(up * _rotationVelocity)` when `CanRotateHero`
      (always, except third person on a mount). `HeroTransform` is the `VHeroController`'s own Transform (its
      `_transform` field), so the hero's Transform is the yaw state and it is read back every frame;
    - `_freeLookYaw`: in first person it is added to `_rotationVelocity` and zeroed every frame (the probe's nudge:
      "camera turned 0.25, value rewritten"); in third person on foot, standing still with free hands, the stick adds to
      it instead of turning the hero (orbit), and it is damped back to 0 while the hero turns by the same amount once he
      moves. Third person on a mount: the yaw is `tppPivot`'s own local yaw (`localEulerAngles.y - _freeLookYaw +
      _rotationVelocity`), the hero isn't turned.
    - `tppPivot` (`TppPivot < TppParent < Hero`) has a `RotationConstraint` to the body's `HeroBodyData.tppPivot` bone:
      axes Y and Z while `_freeLookYaw == 0` on foot, Z only otherwise (`UpdateRotationConstraint`).
  - Profile: `YawObject=_transform` (not the arms: turning `FppArms(Clone)` turns the camera but not the hero, so he
    would walk where the camera doesn't look), the probe's `PitchPath`, `Look=Target.IsAlive, !Mounted,
    !dialogueVirtualCamera.enabled, !finisherVirtualCamera.enabled`. All four conditions resolve (`Target` is
    `View<Hero>`'s property, `Mounted` the controller's own): the view stayed on with them.
  - FOV: `HeroFoV.FoV = DefaultFoV * _toolFovMultiplier (spyglass) * _bowZoomFovMultiplier (the weapon's
    RangedZoomModifier)`, times sprint 1.055 / slide 1.1 / dash 1.05, `_weaponFovMultiplier`, `_bowShotFovMultiplier` and
    `_slowTimeFovMultiplier` when the game's "FOV changes" option allows them. `VHeroController.SetFoV` tweens **both**
    `baseVirtualCamera` and `tppVirtualCamera` `m_Lens.FieldOfView` to it, so the probe's `tppVirtualCamera` reference is
    the current FOV, not the unzoomed one (scale always 1). `DefaultFoV` is the FOV option converted to vertical
    (`FOVSetting.FOV`: `2*atan(tan(h/2)/1.777778)`; option 100 -> 67.67). `ZoomReference=Target.FoV.DefaultFoV`,
    `ZoomReferenceAxis=Vertical` reads 67.7 (checked against a temporary `ZoomReference=80`: `status: zoom: ... 35.0,
    unzoomed 80.0 ... gyro x0.376` on the inventory's 35-degree camera, where the gyro is off anyway).
  - Keys (defaults): perspective `Z`, quick save `F5`, quick load `F9`. Bow zoom is `ToggleCameraZoom`, only with a bow
    (`VHeroKeys.HasBowToUse`).
  - **In game** (Steam Controller 2026 through its puck, Steam Input on, 3840x2160 borderless,
    v1.14.0 with pull requests #105, #109 and #116,
    driven by synthetic keyboard and mouse with the controller lying on the desk): first person, the controller's
    residual drift (about 0.11 deg/s applied yaw) turned the view through the profile: `applied yaw` 32.2 -> 39.7
    between two screenshots, a landmark moved about 6.8 degrees; `camera updates 45/s, 100% turned`, no follow-check
    complaint. `gyro off: mouse cursor shown` in the inventory and the pause menu. Clean exit, no crash dump.
  - **Not tested:** third person (the profile's object is found and the view stays on there, `F7`: `tppPivot` and the body
    share the hero's yaw); the dialogue and finisher gates; the bow's and the spyglass's zoom.
  - Frame rate of the turn. Pitch goes into the game's own float, read in `ProcessUpdate` every frame; yaw into the hero's
    Transform before the frame. The hero moves with a `CharacterController` (no Rigidbody interpolation to break). The game
    sets `Time.fixedDeltaTime = max(0.0033, 0.033 * timeScale)` (`GlobalTime.UpdateTimeScale`): a 30 Hz fixed step. The
    first-person virtual camera aims with a `CinemachineComposer` (damping from a setting, `HeroCamera.UpdateDamping`).
    `MotionTrace=120`:
    - Without Smooth Motion: 4,785 `F` rows, game-thread frames 12.5 ms (median; p95 12.6, p99 13.0), a turn in every one.
    - With NVIDIA Smooth Motion: `NvPresent64.dll` in the process, frames 16.7 ms (p95 16.8) and about 120 presents a
      second, a turn in every frame. No crash, on a build with the fix for `NvPresent64`'s second swapchain (Mafia II:
      Definitive Edition, pull request #116); without that fix: not tested.
  - **What undoes the yaw in a fight: the game's gamepad aim assist** (read from
    `TG.Main.dll`). In a fight the stick fallback came on six times, for 1.5 to 29 s (`the game undid the gyro's camera
    writes 8 frames in a row`). Setting
    `Awaken.TG.Main.Settings.Gameplay.AimAssistSetting` (`AimAssistType` Off / Low / High, default Low).
    In `HeroCamera.WorldCameraRotation`, on a gamepad with the setting on, a weapon equipped, **no look input**, no
    target yet and `_freeLookYaw == 0`: a `Physics.Raycast` forward from `TargetFollower` within `GetAssistRange`
    (`assistShortRange`, `assistLongRange` with a bow or magic) that hits a hostile `NpcElement` parents `_assistTarget`
    to it at the hit point and calls `LockToTarget`. From then on, at the end of the function: look input ->
    `DisableLockToTarget()`; none -> `TrackTarget()`, which turns `TargetFollower` toward the target
    (`Vector3.RotateTowards`, speed between `minAssistSpeed` and `maxAssistSpeed`; unlock past
    `angleToStopTrackingRadians`) and `FollowRotation` -> `SetAngles`, the hero's angles. The lock also ends at the
    NPC's death, at the end of combat and when it is discarded. With the gyro the stick is idle, so the game sees "no
    look input", locks and pulls the yaw to the enemy against the gyro; after 8 undone frames the fallback's stick input
    is look input, which unlocks; the next direct write lasts, the fallback ends, the game locks again.
    - **Fix: `StickFallback=0` in the profile's `[Gyro4All]` section.** The fallback's stick input
      only switched the assist off for a moment (look input unlocks) and the lock came back. Without the fallback the
      assist keeps turning the view to the locked enemy while the gyro aims (for the game the stick is idle). Aim
      assist: Off in the game's settings gives the gyro alone (the profile's comment). A `Look=` condition can't do it (it would turn the gyro
      off in every fight). Not built: the profile holding a game value (the setting, or `_lockedTarget` cleared).
    - In game with `StickFallback=0` (2026-12-08): on **Low** the assist brings the view onto the enemy and the gyro can
      then turn it away; on **High** it holds the view on the enemy and the gyro can hardly move it. `camera updates 60/s,
      100% turned`, zoom compensation between x0.907 (FOV 62.6) and x1.072 (71.4).
  - Open: gyro on a mount in third person would need `tppPivot` as the yaw object, which one `[Unity]` section can't
    switch to. Third person and the bow's zoom: still no log of them (FOVs seen: 67.7, and 68.1 to
    70.5 while sprinting).
  - Test notes: Gyro4All's Steam mouse blocker (`input.steam_mouse=1`, Block) drops synthetic mouse input while the
    controller is under Steam Input: set to 0 for the test, restored after. Synthetic wheel and arrow keys don't move the
    game's settings lists; dragging the scrollbar does. The game autosaves on a timer (two autosave slots rewritten
    during the test).
- 2026-12-07 **Marvel's Spider-Man: Miles Morales (Steam build `23986141`, exe 4.0630.0.0).**
  `MilesMorales.exe` imports `WINMM.dll`. The process loaded the game-local proxy, GyroLib and panel DLLs.
  The DX12 panel initialized and the Steam Controller with Steam Input delivered up to 243 motion samples/s
  in an observed sample. Engine detection used the Unreal fallback, which found no `GUObjectArray`.
  The status stayed at `view=none` with zero camera updates. The previous Insomniac module only recognized
  `Spider-Man.exe`. The Remastered getter RVAs do not point to the same functions in this executable.
  The x64 PE fingerprint is timestamp `0x6A43D053`, image size `0x9016000`, entry point `0x3B5EE00`.
  Offline triage found .text entropy 6.396 and no Denuvo, Themida, EasyAntiCheat or BattlEye strings.
  `Hero::HeroCameraManager` (vtable `exe+0x3E101F0`) slot 16 (`exe+0xAB1320`) passes the table
  `exe+0x6A4B920` to the view getter at `exe+0x1B4CBA0`. It copies the transform at node `+0x0C`.
  The camera actor getter at `exe+0x1B4D2A0` uses count `+0xB0`, alternate flag `+0x106`, and
  the handle at `+0xB8` on kind `1` nodes (`Camera2::CameraTreeNodeCamera`, vtable `exe+0x43E9A00`).
  Actor resolver `exe+0x1AA8E20` checks the pool at `exe+0x83FA000`, count at `exe+0x83FA01C`,
  stride `0xC0` and generation at record `+0x10`. The component table at actor `+0x80` with capacity
  `+0x88` mapped descriptors `exe+0x7763C20` and `exe+0x85C3320` to the same
  `Camera2::FollowCameraMover` (vtable `exe+0x3DC8708`) in all 120 gameplay samples.
  The read-only turn crossed the yaw wrap with little pitch movement. It did not establish the pitch response.
  A +6° test on mover `float +0x2B4` moved the live view +6.01°.
  After restoring the original value, the view was within 0.02° of baseline. Pitch candidate `float +0x2B8`
  and additive offsets at `+0x2BC/+0x2C0` are also present. The two `Camera2::FollowCamera`
  descriptors `exe+0x7E12220` and `exe+0x7763110` pointed to objects with vtable `exe+0x3DC7CF8`.
  Their `float +0x74` read 1.134464 rad (65°) during standard gameplay and 1.609734 rad in an earlier sample.
  The projection axis and zoom compensation are unverified.
  Added both executable layouts to the x64 Insomniac module. It matches the executable name and PE metadata and
  checks the view and actor getter bytes before using the camera addresses for that executable.
  The x64 unit and proxy suites passed 1,638 and 32 checks. Replaced only the installed `winmm.dll` after backing up
  the saves and prior DLL and verifying their SHA-256 hashes. Steam then detected Insomniac, verified the Miles
  Morales camera layout and initialized the DX12 renderer. Both axes turn the view and the gyro stops
  in pause, with a Steam Controller (2026) through its wireless receiver and Steam Input active. One log sample
  recorded 26 camera updates/s and cumulative motion of 23.7° yaw and 24.9° pitch. The local update carries
  version 1.14.0.
- 2026-12-07 **Marvel's Spider-Man Remastered (Steam build `23986256`, exe 4.0630.0.0).**
  The primary view table at `exe+0x60444D0` holds a `Camera2::CameraTreeNodeCamera`. Its actor handle
  (`+0xB8`) resolves through `[exe+0x7A44380]` with a `0xC0` stride and a generation check at actor `+0x10`.
  The component descriptor `exe+0x6D04170` resolves to `Camera2::FollowCameraMover`. The active mover's
  `float +0x2B4` (yaw) and `+0x2B8` (opposite-sign pitch) track the view in radians. A temporary +6° yaw
  change moved the active view matrix +6.00–6.02°, and restoring the original value returned it to within 0.02°.
  Verified both gyro axes and pause in the standard gameplay camera on a Steam Controller with its wireless receiver
  and Steam Input enabled. The x64 Insomniac module checks the executable fingerprint and selects only this
  primary camera type. The camera's `float +0x74` read 65° in the test scene. The FOV axis and zoom behavior
  still need verification before reporting FOV to GyroLib.

- 2026-12-07 **GTA V Enhanced (Steam, 1.0.1158.16): with GTA IV's vehicle rules.
  Builds, unit tests pass.** Static check of the Steam exe (game closed): every vtable
  slot the module patches (+0x178, +0x118) holds the function known from the Epic copy in PR #117. Changes to the pull request:
  - Driving: gyro off (no gameplay view). Drive-by (vehicle aim camera `exe+0x249f060` updating, also hidden behind the
    first-person view): a settings view of its own, hold L1 by default. In game: the gyro turns the drive-by in both views. The Aiming and First person views are gone: the
    core's sensitivity profiles apply to the default view.
  - Each camera object takes its own share of the turn (was: each kind), so both cameras of a blend turn.
  - The gyro's pitch stops at the third-person cameras' own limits (`+0x448`/`+0x44c`, inferred from the layout below).
  - `GTA5_Enhanced_BE.exe` counts as a launcher only when its size differs from `GTA5_Enhanced.exe`'s (some installs have
    a copy of the game under that name). No hooks when `BEClient_x64.dll` is loaded at the first gyro frame.
  - The log gives the threads of the camera updates and of the gyro frames, and counts both: with ~70 pumps a second and
    more camera updates, the updates without a gyro frame get no turn (Max Payne 3's shake). In game both run ~82 times
    a second, 98-99% of the updates turned.
  - Crash as a save loads (DLSS frame generation on; twice, same null read at `exe+0x1E7F978` on
    a game thread): the game makes a new swapchain for its window, and `CreateSwapChainForHwnd` fails with `0x80070005`
    just before. Cause: the panel's references (ours and GyroLib's) keep the old swapchain alive, which the default
    path never lets go of (the Streamline path does, MODLOG 2026-10-16). Fix (`overlay.cpp`, `release_after_denied`): on E_ACCESSDENIED for a captured window the panel lets
    go of its swapchains and the creation is tried once more. In game: refused,
    `released swapchain ... (0 references left)`, created on the second try 20 ms later, and the panel draws on the new one.
  - Settings panel: `gl_save_settings` failed with -3 (`GL_IO_ERROR`). In that run (exe started as `GTA5_Enhanced_BE.exe`,
    a copy of the game's) the game held every file under its folder open for reading (`Gyro4All\` too) without write
    sharing, so `gyrolib.ini` couldn't be replaced. In a later run (`GTA5_Enhanced.exe`) it held none of Gyro4All's files:
    when it locks them isn't known. `Gyro4All.log`, which Gyro4All holds for writing, was never among the game's handles.
    Dead ends: widening the sharing of the game's opens (`MoveFileExW` over an open file fails with 5 even with
    `FILE_SHARE_DELETE`); moving the settings to `%LOCALAPPDATA%` (two copies, and a folder per exe name). Fix
    (`Engine::locks_install_folder`): both INIs are held for writing from DllMain to the first gyro frame, so opens
    without write sharing fail (checked outside the game: error 32, Gyro4All's own reads and writes still work; the
    locked files' handle values are lower than the first gyro frame's). In game the first build held neither (a path typo, fixed) and
    the panel saved anyway, the game not locking the files in that run: the guard itself not yet run.
  - The camera updates run on another thread than the gyro frames (the pump thread): `extra_frames` does nothing here.
  - FOV: every camera's frame holds it at **camera `+0x90`** (degrees; copy at `+0x170`), read with the game running: 50 on
    foot, and in the sniper scope 45 easing down to 7.5 and back with the zoom. Zoom compensation: the shown camera's
    against 50; first person's against the widest seen (it has a FOV setting); none in a vehicle's first-person view. In
    game, Adapt to Zoom on: 50 on foot (gyro x1.000), 45 (x0.888) and 40 (x0.781), first person 46 of 49 (x0.931).
  - 2026-12-08: as a passenger (taxi) the gyro turns the vehicle cameras (`exe+0x249fd30`, `exe+0x249a950`), with the default
    view's settings. Passenger: the driver's seat of the ped's vehicle (ped `+0xd10`, vehicle `+0xca8`) holds another ped
    (offsets read from a taxi just left: `+0xca8` held another ped, and the ped itself was at `+0xd40`, not `+0xca8`). Builds,
    not yet run in game. A passenger aiming (L2) updates the vehicle aim camera (`exe+0x249f060`), which
    took the drive-by view (hold L1): the default view now, untested.
    The INI guard holds both files (run as `GTA5_Enhanced_BE.exe`).
  - 2026-12-08: gyro off while the character-switch overlay shows (D-pad down held; found with `tools/camtrace/states.py`):
    the scripts' time scale, float `exe+0x286ba54`, goes from 1 to 0.1. The game's time scale `exe+0x286ba40` is the lowest
    of four: `+0x286ba50`, `+0x286ba54` (scripts, set by the native at `exe+0x536d457`), `+0x286ba58` and `+0x286ba5c`
    (seemingly the special abilities). A script's own slow motion at 0.1 would also turn the gyro off. Builds, not yet
    run in game.
  - 2026-12-09: gyro off while the weapon wheel shows: the time scale `exe+0x286ba58` goes from 1 to 0.1 (the scripts'
    `+0x286ba54` stays 1; the game's `+0x286ba40` follows it to 0.1). Found by sampling the four scales in the wheel and in
    play. Builds, not yet run in game.
  - 2026-12-08: gyro off while the game has taken the camera's control away. The shooting range's menu is drawn over the
    updating on-foot camera, with no cursor. Ped factory pointer `exe+0x434a958`, `+8` local ped (vtable `exe+0x2703400`),
    `+0x10a8` player info (vtable `exe+0x2633290`), `+0x274` disabled-controls bits: 0 in play, 0x21 in that menu. Bit 0 is
    taken as the camera's and 0x20 as the scripts' (inferred: the code at `exe+0x2b8fe` sets 0x80 and 1 separately). Builds,
    not yet run in game.
  - 2026-12-08: in cover the view bounced back from the gyro's turn until the right stick moved. Read from the code: the
    third-person cameras' `exe+0x1cb460` turns the view to a heading and pitch relative to the ped (`+0x490`/`+0x494`, rates
    `+0x498`/`+0x49c`) while bits 2 and 4 of `+0x4c0` are set, which the cover camera does on its first update
    (`exe+0x2036c0`). It clears them when the view gets there (never, with the gyro moving) or when the player looks around
    (bit 0x40 of `[camera+0x450]+0x98`), unless bits 0x10/0x20. The gyro now clears them too, after turning 2 degrees.
    Builds, not yet run in game.
  - 2026-12-08: with `StickFallback=0` the "camera wasn't found" notice showed at every start: `no_camera` is also reported
    while the hooked cameras merely don't update (loading, menus). New `EngineFrame::no_camera_for_now`, set when the hooks
    are in, skips it. Builds, not yet run in game.
  - 2026-12-08: in cover at an edge (door, corner) the view still bounced back: the cover camera's springs (`+0x600`, in
    `exe+0x203cc0`) run whenever bit 1 of `+0x658` is set, whatever the player does. `exe+0x202f70` sets it from the cover
    state (pointer `exe+0x2e97778`): `+0x49c` (taken as going round a corner) or `+0x4a7`, read as 1 at such an edge
    (`+0x498` = 1 in cover, `+0x49c` = 0). Once the gyro has turned the cover camera 2 degrees the hook calls the aim
    camera's `exe+0x1fe7b0` instead and zeroes the springs, unless `+0x49c`. Builds, not yet run in game.
  - Open: the pause menu (the gyro as right stick there?); turrets.

- 2026-12-06 **Horizon Zero Dawn Remastered 1.5.89.0 (Decima): orbit camera in the single-player session.**
  The original Horizon local-player pattern `kHzdLocalPlayer` and the Forbidden West angle pattern `kCompAngles`
  each had zero matches. The full guided scan was stopped after an RTTI search found one
  `ThirdPersonPlayerCameraComponent` (`exe+0x1A08F00` vtable) and ten `CameraOrbitFollow` instances
  (`exe+0x1A061D0` vtable). In gameplay `component+0x70` pointed straight to the active orbit object. Its matrix
  at `mode+0x108` was orthonormal. A guarded 12-degree yaw write changed the stored heading from -55.01 to -43.01
  and held for one second before restoration. The user saw a brief camera movement but could not estimate the turn.
  The component float at `+0xE8` read 70.0. Zoom and sustained camera control still need an in-game check.
  The Decima module now recognizes the exact Remastered executable and reuses the guarded component scan and the
  Horizon orbit rotation code. The original game retains its local-player lookup. The focused detection check
  reproduced two failures on the old code and passed all seven cases after the change. The local MSVC x64 build
  passed 50 GyroLib tests, 1617 Gyro4All checks and 32 proxy checks. The installed proxy matched the build hash.
  The game detected Decima, opened the F10 panel, acquired the orbit camera after loading a save and logged nonzero
  applied pitch and yaw. Two live samples showed 71 and 91 camera updates/s. A separate read-only sample observed
  two orbit modes with `component+0xE8` at 70.0 horizontal degrees. Visual smoothness and zoom compensation remain
  unconfirmed. Controller was Steam Controller with SISR reported by the user; connection type was not recorded.
  Review kept the original port's component-matrix write and right-stick nudge on the original route. Remastered
  uses the checked orbit matrices during transitions. The live observations above precede this restriction.

- 2026-12-06 **GTA V Enhanced (Epic, `GTA5_Enhanced.exe`): supported (third person, aiming, vehicles, first person on foot and in vehicles, cover, sniper scope, phone camera)**. From pull request 117
  (retwish), its own findings.
  Gyro4All 1.13.1 loads as `winmm.dll` next to `GTA5_Enhanced.exe` (BattlEye off) but logs `engine: none detected`:
  the RAGE module's detection wants `common_0.rpf` + `shaders_x64.rpf` (RDR2), GTA V Enhanced has `common.rpf` and
  `x64*.rpf`. Falls back to Unreal, no camera. Static triage (game closed): both `.text` sections entropy 7.99 (encrypted
  at rest, like RDR2), no `.?AVcam` RTTI or camera class strings in the file, imports `XINPUT1_4`. DX12 (the log shows
  a D3D11 swapchain first, then the D3D12 one), window class not checked yet. `BattlEye\` and `GTA5_Enhanced_BE.exe` in
  the folder: Story Mode with BattlEye turned off in the Rockstar Games Launcher only. Pad: Steam Controller
  (28DE:1304; the game opens it through HID, and Steam's virtual pad 28DE:11FF through DirectInput). Next:
  `guided.py --up z` in Story Mode on foot (`games/GTA5Enhanced/run-guided.ps1`), looking for a camera director and a
  stored front vector as in RDR2 (MODLOG 2026-11-03).
  - **guided.py --exe-only --up z** (Steam Controller, right stick, 6 poses, ~35 s): the static camera block's rows
    right `exe+0x2e97630`, forward `exe+0x2e97640` (46 copies in `.data`, the reference); yaw and pitch in radians at
    `exe+0x2e977bc`/`+0x2e977c0` (heading = atan2(-x, y), pitch = asin(z) of the forward, as in RDR2); yaw radian
    copies `exe+0x2fa2828`, `+0x434ec00`, `+0x439d880`, `+0x481c92c`. The game runs elevated (Rockstar launcher): the
    search and write tests need an elevated prompt. The first full (heap) search looked frozen after pose 1 and was
    closed: with a 4.6 GB snapshot the comparison takes minutes without output.
  - **Write tests: all seven undone within 30 ms** (copies): the two angles, the four yaw copies, the forward row.
    `camtrace.py write-test --yaw` turned about Y only; added `--up z` (turn about Z) for RAGE. Next: the full (heap)
    search with `--ref exe+0x2e97640` for the camera object's stored front (RDR2: `cam+0x7b0`), then `ptrs` to a
    director global.
  - The full `guided.py` (4.6 GB per snapshot) was closed twice during its long, silent comparison. Replaced for this
    game by two focused scripts (`games/GTA5Enhanced/`, git-ignored): `findfront.py` (every copy of the forward row by
    `find-vec`-style scans, ~12 s each, intersected over cued turns, then a 20 deg Z write test on each) and
    `findangle.py` (float32 values whose change equals the view's change in degrees, radians or turns, either sign,
    wrapped; one 4.6 GB snapshot, one pass for all units, then only candidates; 5 moves).
  - `findfront.py`: 112 heap copies of the forward followed two turns; 80 write-tested: about half undone, half kept
    but the view never moved (stale copies). **No stored unit front like RDR2's `cam+0x7b0` found.**
  - `findangle.py`: ~400k candidates after move 1, **2 after move 5**: yaw and pitch in radians, adjacent in a heap
    object (`+0x544` yaw = the view's heading; `+0x54c` pitch, offset from the view's pitch). Both undone within
    0.3 s (copies). Next: WriteWatch on the yaw (`findangle.py --watch` sets it in `Gyro4All.ini`, needs
    `WriteWatch=on` before the game starts) to find the writer and follow it back to the source.
  - **`Gyro4All.ini` is locked by the game process while it runs** (Restart Manager: GTA5_Enhanced.exe holds it
    without write sharing), so `WriteWatch=<address>` can't be set there; the profile `profiles\GTA5_Enhanced.ini`
    (read first, live, not locked) works (`games/GTA5Enhanced/watch.ps1`).
  - **WriteWatch on the yaw copy** (10 s of turning, 1359 hits each, once per frame): writers `exe+0x20E099`
    (`movss [rbx+0x4e4]`, after wrapping to +-pi) and `exe+0x16F4A3` (`[rsi+4]`, `rsi = rbx+0x4e0`). `rbx` = the
    gameplay camera object, **vtable `exe+0x249faa0`** (on foot, third person); the game makes a new one on camera
    switches (found again by scanning for that vtable). `+0x4e0`/`+0x4e8`: heading/pitch springs (`exe+0x16f200`),
    `+0x4e4`/`+0x4ec` their outputs. Camera object layout: frame rows right/forward/up `+0x30/+0x40/+0x50`, position
    `+0x60` (copy at `+0x110`); `+0x3c0`, `+0x3e0` positions (pivot, camera), `+0x3d0` orbit direction (same heading,
    pitch clamped; undone within 30 ms), `+0x440` limits heading -pi..pi, pitch -70..45 deg; `+0x600` a unit vector
    that keeps writes but isn't read.
  - **The update:** `exe+0x1C5510` (caller) calls the camera's `vtable+0x178` (`exe+0x20a970`) with `rdx = &heading`,
    `r8 = &pitch` (stack locals, not filled before), then builds the view from sin/cos of them. `exe+0x20a970` reads
    the global **`[exe+0x2e97778]`** (fields `+0x3d8`, `+0x3e0`, `+0x664`, `+0x670`, `+0x818`, `+0x828`, `+0x860`,
    `+0x8e6`: likely the camera manager/director), blends two orientations (quaternions from matrices, slerp
    `exe+0x1c453f0`), takes the forward row through `exe+0x20c3f0`, and stores heading = atan2(-x, y) (`exe+0x20bd2a`),
    pitch = asin(z) (`exe+0x20bd61`); then adds input through the springs (`exe+0x20d7a0`). Camera fields it reads:
    `+0x18`, `+0x390..0x398`, `+0x3c0..0x3c8`, `+0x3d0..0x3d8`, `+0x3e0..0x3e8`, `+0x450`, `+0x458`, `+0x4d0`,
    `+0x51c..0x530`, `+0x528..0x52a`, `+0x5c0`. **No single stored angle found yet:** the view is rebuilt each frame
    from several rewritten fields (unlike RDR2's `cam+0x7b0`). Options next: find where the two matrices come from
    (likely the orbit state, maybe in the director), or hook `exe+0x20a970`'s return and add the gyro to `*heading`/
    `*pitch` before the caller builds the view (an inline hook through the core's MinHook path).
  - **Why 1.13.1 never logged a gyro line here:** the `DllMain` thread never pumps window messages; another thread pumps
    the game window (~70 empty pumps a second in play). New engine `rage::gta5_engine()` (`engines/rage/gta5_engine.cpp`,
    detection `common.rpf` + `x64a.rpf` + `GTA5_Enhanced.exe`, launchers `PlayGTAV.exe`/`GTA5_Enhanced_BE.exe`) returns
    `adopt_pump_thread() = true`; after that GyroLib starts and the F10 panel opens.
  - **Third person: vtable hook of slot +0x178** (the angle update `UpdateAngles(cam, float* heading, float* pitch)`):
    the original runs, then the gyro's turn since the last update is added to both floats (radians, heading grows to the
    left). The slot belongs to a base class all these vtables share (the shortest has 71 slots), read from the exe's
    `.rdata`, which is **not encrypted**: `exe+0x249faa0` on foot, **`exe+0x249e5e0` the on-foot aim camera** (found
    by scanning the heap for camera vtables while walking, then while aiming: `camscan.py`; the scan of the exe had
    missed it), `exe+0x249fd30` vehicles (third person) and `exe+0x249f060` vehicle aim (both seen in the log),
    `exe+0x249f2f0/f580/f810/e350/daf0/ffc0` untested relatives. Functions in the slot: `0x20a970`, `0x1fe7b0` (aim),
    `0x1cb0c0`, `0x219b50`. Each slot is patched only when it holds its known function. Views: Default, Aiming (aim
    vtables). Tested in game (Steam Controller, Steam Input gyro off): on foot, aiming, vehicles work.
  - **The generic camera update is `exe+0x1d5620`**: it calls each camera's vtable `+0x120`, `+0xf8`, `+0x110`,
    `+0x118`, `+0x128` (called from `exe+0x1d6440` < `exe+0x1d96d0`).
  - **First person on foot: vtable `exe+0x249e210`** (one camera for looking and aiming: no camera appears on aiming;
    205 slots, shares only the base slots with the third-person family). `+0x598`/`+0x59c` heading/pitch are outputs
    (write undone). WriteWatch: written once per frame at `exe+0x1E53A4` in its update **slot +0x118 = `exe+0x1e24a0`**,
    which **starts from its own last frame**: heading = atan2(-x, y), pitch = asin(z) of the forward row `+0x40` (or of
    the copy `+0x120` when `(+0x7a4 & 0x20)` and `+0x18 != 0`), minus offsets `+0x5f0` and `+0x618`, then the stick
    (`exe+0x1d5840(cam, &h, &p)`), limits, the result to `+0x598`/`+0x59c` and the frame rebuilt (`exe+0x316e0`).
    Gyro: slot +0x118 replaced, the frame turned by the gyro's turn just before the original (rows rebuilt from heading
    and pitch, no roll). `exe+0x1fc160` (slot +0xf0) also writes the angles but rebuilds the frame from the attached
    entity (not per frame). View "First person". Tested in game: works.
  - **First person in vehicles: vtable `exe+0x249a950`** (231 slots; appears on switching to first person in a vehicle,
    stays while aiming; the third-person vehicle camera keeps updating hidden, and on aiming f060 too). Heading and pitch
    **stored at `+0x43c`/`+0x44c`** (radians, relative to the vehicle, clamped by the game to about +-150 deg and
    -8..+15 deg): +0.3 written, both kept and the view followed 17.2 deg. **It isn't updated through slot +0x118** (a hook
    there never ran). Gyro: every slot but the destructor gets a stub (records `rcx` and counts calls, then jumps to the
    original); while the count grows and the object still has the vtable, `apply` adds the turn to `+0x43c`/`+0x44c`.
    Each kind of camera (third person, first person, vehicle first person) takes its own share of the turn, and a
    first-person one is the shown camera while it updates. Tested in game: works (parked and driving, look and aim).
  - **Cover (look and aim): vtable `exe+0x249e880`** (camscan phases COVER-LOOK/COVER-AIM: a new object each time;
    shares most slots with the aim camera e5e0). Slot +0x178 = `exe+0x203cc0`: calls `exe+0x1fe7b0` (aim's angle
    update) directly, then when `exe+0x203f20` says so eases heading/pitch toward the cover's direction (springs at
    `+0x600`/`+0x608`, `exe+0x16f200`). Hooked like the other third-person cameras (fifth function), view Default.
    Tested in game: works.
  - **Sniper scope and phone camera: one vtable `exe+0x249e0d0`** (camscan phases SNIPER-SCOPE and PHONE-CAMERA; a
    first-person relative, shares slots with e210). Its update slot +0x118 = `exe+0x1d7850` calls `exe+0x1d6a60`, which
    reads heading/pitch from the camera's own frame (`+0x30/+0x40/+0x50`, atan2(-x, y), asin(z)), turns them with the
    stick (`exe+0x1d5840(cam, &h, &p)`), clamps them against the ped (`exe+0x1d5b10`) and rebuilds the frame
    (`exe+0x316e0` on `+0x20`). Hooked like first person on foot (frame turned before the original runs), its own share
    of the turn (first in priority), view Aiming. Tested in game: works. Also seen in those phases, not cameras for the
    gyro: `exe+0x24a0340`, `exe+0x24a0380`, `exe+0x24a0470`, `exe+0x248e8f0`, `exe+0x248f4a0`.
  - Not done: the vehicle turret and the helicopter search camera are untested; a separate first-person aim view (the
    core's ADS profile on a button does it); cinematic cameras get the right-stick fallback. Research scripts in
    `games/GTA5Enhanced/` (git-ignored): `camscan.py`, `fpangle.py`, `fpcode.py`, `fpfind.py`, `dis.py`, `disfn.py`,
    `run-fpwatch.ps1`.

- 2026-12-06 **Steam Input mouse with a Steam Controller 2026 in Red Dead Redemption 2 (DX12, 1.13.1): the trackpad's
  mouse still reaches the game with the row on Convert (keyboard and mouse glyphs); `MouseLog=1` diagnostic added.**
  - Log: `steam mouse: left to GyroLib's own option (DX12 panel) (view 1)`: with GyroLib's DX12 overlay, `steammouse.cpp`
    stands aside and only GyroLib's mouse bridge acts. `overlay: no Steam Input mouse row in the panel (GyroLib's bridge:
    One overlay per context)` is expected there (the DX12 overlay already carries the bridge). The selected pad is
    Steam's virtual one (`#SettingsController_SteamController`, the game reads it through DirectInput as `28DE:11FF`), so
    GyroLib's `steam_input_available()` holds (the row is shown; `context.1.input.steam_mouse=2`). The game opens a
    DirectInput mouse (cooperative level 0x6). One view (view 1).
  - GyroLib 1.4.1's bridge (`mouse_route.hpp`, `mouse_bridge.cpp`) confirms Steam's mouse only from 3 device-less
    relative Raw Input packets that reach the window as WM_INPUT together with injected motion (`LLMHF_INJECTED`)
    within 100 ms, and never routes packets carrying buttons. Open: whether the trackpad's motion arrives as
    hardware (the controller's own HID mouse,
    `hDevice` set, not injected), whether only its clicks switch the glyphs, or whether WM_INPUT misses the window.
  - `MouseLog=1` (`steammouse.cpp`, off by default, read at start): starts the low-level mouse hook and the Raw Input read
    hooks and logs every 10 s, while the game is in front, the injected and hardware moves and button presses seen by
    the low-level hook (with the last injected `dwExtraInfo`), the WM_INPUT messages at the subclassed game window and
    how many a panel kept (`overlay::take_wm_input`), and the Raw Input mouse packets read in the process per device
    (hardware ID from `RIDI_DEVICENAME`). Counts only.
  - `MouseLog=1` in HITMAN 3 (DX12, GyroLib's panel, same controller and setting) settles it: every trackpad motion is
    injected (`421 injected moves, 0 hardware moves`), the Raw Input packets the game reads have no device
    (`device 0 (no device: injected): 421 motion`), and **no WM_INPUT reaches the game window** (`WM_INPUT at the game
    window 0`): the game reads Raw Input itself (DirectInput mouse, cooperative level 0xA, and its own reads). GyroLib's
    bridge confirms Steam's mouse only from WM_INPUT at that window, so it never confirms, never blocks and never
    converts. Nothing in that path depends on the controller model (inferred from the code; a DualSense in a DX12
    game that reads Raw Input itself not checked).
  - Fix (`steammouse.cpp`): Block and Convert are applied by Gyro4All with GyroLib's DX12 panel too (the
    `gyrolib_panel` gate and `overlay::gyrolib_panel()` removed; log `left to GyroLib's own option (DX12 panel)` gone).
    Its Raw Input hooks empty the injected packets for every caller, GyroLib's bridge's own `GetRawInputData` reads
    included, so the bridge never confirms Steam's mouse and never converts it a second time.
  - In game, RDR2 (Vulkan, presented through a D3D12 swapchain that Gyro4All captures, so GyroLib's DX12 panel is
    there; DualSense touchpad as mouse under Steam Input, Convert): `steam mouse: converted (Convert movement)`, 886
    motions blocked and 2658 packets emptied in 10 s (each packet read about three times: Gyro4All's pump, GyroLib's
    bridge, the game), Convert turns the camera, **but the glyphs still switch to keyboard and mouse**: an emptied
    WM_INPUT still tells RAGE a mouse was used; GyroLib's bridge, when it confirms, consumes the whole message.
  - Fix (`steammouse::filter_message`, from `dllmain.cpp`'s PeekMessageW/A hooks): while Block or Convert acts, a
    WM_INPUT whose packet is only Steam's motion (mouse, no device, relative, no button or wheel flags) becomes WM_NULL
    in the message the game took; with PM_REMOVE it is counted for Convert, gets `DefWindowProcW`'s WM_INPUT cleanup and
    is logged (`steam mouse: in the last 10 s, N injected WM_INPUT messages kept from the game`). Engines with their own
    frame source (RAGE) returned before the PeekMessage hooks were registered: they are now registered there too, for
    this filter only (`g_engine_frames`: no frame and no game-thread choice from them; log `hook: PeekMessageW/A hooks
    registered (Steam Input mouse messages only)`). `MouseLog` also counts the mouse packets read through
    `GetRawInputBuffer` (a game reading that way gets no WM_INPUT to filter). Builds (x64, x86) and unit tests pass.
    In game, RDR2 (Vulkan through the D3D12 swapchain, DualSense touchpad as mouse under Steam Input, Convert): the
    touchpad turns the camera and the glyphs stay on the controller's. Cronos: The New Dawn (UE5, DX12, GyroLib's DX12
    panel, frame from the core's PeekMessageW hook, same pad and setting): `steam mouse: converted (Convert movement)`,
    `360 injected mouse motions blocked, 720 injected Raw Input packets emptied` and `360 injected WM_INPUT messages
    kept from the game` in 10 s; Convert turns the camera, no regression.
  - Steam's in-game overlay (Steam button, Shift+Tab) draws inside the game window, which keeps the focus, and its
    cursor moves with the same injected mouse: with Block or Convert acting in every game, a trackpad mapped as mouse
    no longer moved the overlay's cursor (only a physical mouse did). Fix: `host::game_has_focus()` is also false while
    the overlay is open, so Gyro4All's block, GyroLib's own mouse bridge (it observes only while `host.focused`) and the
    gyro pause with it. Detection: `GameOverlayRenderer64.dll` (`GameOverlayRenderer.dll` on x86) exports, no arguments,
    `SteamOverlayIsUsingMouse` (true while open in its desktop mode, or within 400 ms of a change) and
    `SteamOverlayIsUsingGamepad` (true while open in either mode); looked up every 5 s until Steam injects the
    renderer, module pinned. Logs: `steam overlay: GameOverlayRenderer found (...)` once, `focus: lost to the Steam
    overlay`, and the steam mouse state `passes through (no focus, or the Steam overlay is open)`. Builds (x64, x86)
    and unit tests pass. In game (Steam Controller, trackpad as mouse under Steam Input, Convert): the overlay's cursor
    follows the trackpad again, and Convert turns the camera once the overlay closes.

- 2026-12-06 **GTA IV Complete Edition (`GTAIV.exe`, PE32, RAGE, D3D9; Steam): the gyro turns the on-foot camera,
  panel on RTX Remix.** Install with Fusion Fix, gta4-rtx (`a_gta4-rtx.asi`), RTX Remix bridge (`d3d9.dll` in the game folder,
  `.trex\NvRemixBridge.exe`) and Ultimate ASI Loader (`dinput8.dll`); ReShade's files are there but it isn't loaded.
  - `winmm.dll` next to the exe is never loaded: the process maps System32's `WINMM.dll` although the exe
    imports `WINMM.dll` and its load config has no `DependentLoadFlags` (cause not found; started through
    `PlayGTAIV.exe`/the Rockstar launcher). Installed instead as `gyro4all.asi` next to the exe (the ASI loader loads it;
    `Gyro4All\` beside it). Engine: RAGE, `src/engines/rage/gta4_engine.cpp` (x86 build; `GTAIV.exe` with `pc` and
    `common` next to it).
  - The game reads the pad through XInput and DirectInput (`GetDeviceState` DIJOYSTATE2 from `a_gta4-rtx.asi+0x32B05C`).
  - Panel (`panel_host.cpp`), three findings, all only where the game has a `d3d9.dll` loaded from outside System32 when
    Gyro4All starts (inline mode, `hook_native_d3d9_thread`); a game on System32's d3d9.dll and import-hook games keep
    the old path:
    - Remix's bridge client turns every `IDirect3D9` made in the process into an object of its 64-bit server, even
      System32's d3d9.dll loaded by full path (`D3D9 Module destroyed` in `bridge64.log` when ours were released). With
      the throwaway objects the inline mode made to find the vtables, the server crashed (exit `0xc0000005`, ~0.7 s)
      after the game's next Reset with a display mode change (Alt+Tab in exclusive fullscreen, 165 then 120 Hz). Not the
      cause, tested one by one: the panel's per-frame device calls, the Ex and swapchain queries on the device. Fix: no
      throwaway objects there; the `Direct3DCreate9(Ex)` exports of both the loaded d3d9.dll and System32's are hooked
      inline, so the objects the game and its mods make get the CreateDevice hooks.
    - gta4-rtx wraps the device: the game's device is its proxy (vtable in `a_gta4-rtx.asi`), which never presents
      through its own `Present`; it made the real Remix device past our hooks and hands out that device's swapchain.
      `device_created` now asks the swapchain for its device and, when it is another one, draws on it (hooks its Reset
      and Present; log `hands out the swapchain of device ...: the panel draws on that`). A plain device or a wrapper
      with its own swapchain is unchanged.
    - A hooked Present now counts as "inside a present" only for the panel's own device, so the proxy's Present around
      the real one doesn't stop the draw.
    Works in game with Remix and gta4-rtx: the panel opens on F10 and draws, Alt+Tab with it closed resets without a
    crash. Not tested: Alt+Tab with the panel open, the game without Fusion Fix.
  - Without Remix (System32's d3d9.dll, Steam overlay on), two more panel findings:
    - Start-up crash (stack overflow `0xc00000fd` in a loop between `gameoverlayrenderer!OverlayHookD3D3+0x5124` and our
      swapchain Present hook; the game's crash handler then faults in `KERNELBASE`). The device's vtable is already a heap
      copy (the overlay's) when CreateDevice returns. The overlay inline-patches d3d9.dll's `CSwapChain::Present` entry
      and later hooks again whatever the swapchain vtable slot holds (ours by then), keeping only that last trampoline as
      its single "original" (`[gameoverlayrenderer+0x146744]`): its patched d3d9.dll entry leads back into our hook. Not a
      fix, tried in turn: a private vtable copy for heap devices, calling d3d9.dll's own Present/Reset (read from the
      file's vtable) on re-entry. Fix: on re-entry the hooks call d3d9.dll's function past the inline patch, through a
      stub (`push ebp; mov ebp,esp; jmp entry+5`), made only when the file's entry is the hot-patch prologue
      `8B FF 55 8B EC` and the bytes after it are unchanged (`past_entry_hook`, x86 only). The overlay runs once per frame
      (the outer call).
    - A second D3D9 device on another window, created after the game's, never presents and took the panel's target. A
      device that presents while the target has not for 500 ms now becomes the target, with its window (`adopt`, log
      `presents while the captured device ... has not for 500 ms`), as the DXGI path's `adopt_presented` does.
  - Camera search so far: `guided.py --up z` lists the view's direction copies (heap `0x282c0aa0`, many static ones
    around `exe+0xd5de..`) and yaw in radians at `exe+0xd8f4b4`, `exe+0xe8e3a0`, `exe+0x1193bb8`; no pitch. All three
    yaws are copies (a write is undone within 30 ms). `exe+0xe8e3a0` is +0x90 of a global object at VA 0x128e310 used as
    `this` by much code; the code around it builds constants with xor/or, slow to read offline. A cdb breakpoint on it
    never hit and the game died during the attach: no debugger here; next step `WriteWatch` (on in this install's
    `Gyro4All.ini`) on a yaw copy or forward from the pad input.
  - Camera, found with `WriteWatch` and write tests (no debugger): the view's matrix is copied down a chain of 0x500-byte
    camera objects with their matrix at +0x10 (right +0x10, forward +0x20, up +0x30, position +0x40): `CCamFinal`
    (vtable `exe+0xAC8FA0`) <- `CCamGame` (`exe+0xAAA588`) <- the active camera, on foot `CCamFollowPed` (`exe+0xA9B4A8`).
    `CCamFollowPed` fields: pitch +0x304 and heading +0x308 (radians; heading grows to the left, pitch up), turn rates
    +0x30C (heading) and +0x310 (pitch), last frame's pitch +0x314 and heading +0x318, heading copy +0x334, frame counter
    +0x130, flags +0x38C..+0x38E. Its update is vtable +0x10 (`exe+0x61F9D0`, thiscall, no arguments):
    - it derives the heading it follows (`exe+0x6226F0`, added to the heading's rate as `(desired - heading) / dt`) and a
      pitch target (a local at `[esp+0x1C]`, from the look-at point minus the camera's position +0x230) from the
      camera's last position;
    - the pad's turn: heading += rate * dt (`exe+0x6205ED`); the pitch's rate goes into the target, and the pitch (+0x304)
      chases the target (`exe+0x62078B`); the mouse path (pad +0x3289, unsmoothed with +0x328D) adds to the pitch
      directly;
    - pitch clamp `exe+0x61EC50` (thiscall, two float limits; only caller `exe+0x6207D4`), then `exe+0x61F950`: an angle
      that changed by under 1e-4 rad since last frame gets its old value back, a larger change becomes the new old value;
    - then the matrix from +0x304/+0x308 and the new position (+0x230) from the heading and the pitch target.
    Dead ends: writing the angles before the update (or from outside the game) is pulled back, the pitch fully and the
    heading in part, standing still too, because the targets come from the old position; a pitch written without its
    target is chased back to it.
    The module hooks the update (gyro frame, which camera) and the clamp: there, after the pad's step, the gyro's turn
    goes into each angle and its last-frame copy (nothing small to undo), and the pitch's into the target too (the
    clamp's caller's frame: return address + 8 + 0x1C, kept within the clamp's limits). Found by RTTI and a pattern from
    the target's store to the clamp's call. Other cameras (car, other aims, cutscenes) get the gyro as right stick
    (blind fallback; none with `StickFallback=0`).
  - Aiming, read offline from the exe (capstone): `CCamAimWeapon` (vtable `exe+0xA9B98C`, update `exe+0x626BC0`) calls
    its stick step `exe+0x623BE0` (Fusion Fix's `AimFree`; thiscall, six arguments, ret 0x18) from `exe+0x627233`.
    Without a lock-on (fifth argument 0) the step adds the turn to heading +0x21C and pitch +0x218 (radians, same senses
    as on foot); locked on, to offsets +0x264 (heading) and +0x260 (pitch), within limits. After it the update wraps the
    heading (`exe+0x4D5130`), calls `exe+0x625230` and builds the direction (`exe+0x4D4E60`) from both. The step also
    eases the camera's FOV +0x60 (degrees) halfway each frame to 45 (`[exe+0xBE8B64]`) minus the weapon's zoom from a
    table at `exe+0xA9B814` (25, 0, 10, 0, 15, 25, 30, 10), indexed by the ped's +0x2B0, when the camera's +0x200 bit 0
    is set. The module hooks the update and the step (found by the pattern of its call), adds the gyro's turn before the
    step, and reports +0x60 against 45 for zoom compensation.
  - Scopes: `CCamFpsWeapon` (vtable `exe+0xAC9A9C`, update `exe+0x84BF30`): pitch +0x144 and heading +0x148 (radians),
    copied from `CCamFollowPed`'s +0x304/+0x308 while its first-frame flag +0x16C is set; then the update smooths the
    stick into rates +0x14C (pitch) and +0x150 (heading), adds rate * dt to the angles, wraps the heading and clamps both
    to limits from a table; nothing derives them back, so the gyro's turn is added before the update. FOV +0x60, eased to
    +0x164.
  - Vehicles: `CCamFollowVehicle` (vtable `exe+0xA9AF3C`, update `exe+0x6150A0`) runs while driving and while aiming
    from the vehicle (L1) alike; no other camera's update runs then (call counts of its stick readers, temporary
    diagnostic hooks): each frame it calls `exe+0x618FE0` (the right stick into two rates) and `exe+0x614880` (the ped's
    head look, not the camera). `CCamAimWeaponVeh`, `CCam1stPerson` and `CCamWeaponAiming` have a no-op update slot;
    `exe+0x9536C0`, which also reads the stick, is `CCamFree`'s (debug camera). Angles: heading +0x194 (rate +0x198,
    with an auto-follow term from `exe+0x618510`; wrapped by `exe+0x4D5130`) and pitch +0x190 (rate +0x19C chasing a
    target derived each frame, plus the stick's), last frame's +0x1AC and +0x1A8. `exe+0x614B40` (thiscall, no
    arguments; only caller `exe+0x61644E`) is the same small-change filter as on foot; right after it the view's
    direction is built from +0x190/+0x194 (`exe+0x4D4E60`). The module hooks the update and that filter (found by the
    pattern of its call) and adds the gyro's turn into each angle and its last-frame copy there. The car camera's
    auto-follow and pitch target pull a turn back over time, as they do the stick's.
    The vehicle camera turns with the gyro only during the player's drive-by: `CTaskSimpleNewGangDriveBy` (vtable
    `exe+0xACB434`; per-frame process at +0x44, `exe+0x860310`, thiscall with the ped, ret 4) runs for the player's ped
    while the weapon is out in a vehicle (the game's FindPlayerPed, `exe+0x4D69E0`, cdecl, found by pattern). The
    vehicle filter hook still takes the turn every frame and drops it outside a drive-by: the core hands the engine the
    gyro's turn while GyroLib's activation holds (an L2 activation is the brake in a vehicle), even with no camera. The
    drive-by is its own view (2, "Drive-by", parent 1) whose activation defaults to an L1 hold (`gyro.activation` 3,
    `activation.button` 10): `ViewInfo::defaults`
    (new) sets `context.<id>.<key>` before `gyrolib.ini` is read, so a saved value wins. Driving without a drive-by
    (the vehicle camera updating, no drive-by task) is no gameplay view (`view_id` 0), not `no_camera`: reported as
    no camera, the core's blind stick fallback (on unless `StickFallback=0`) turned the gyro into right-stick input
    while driving.
    The vehicle's interior (first-person) view is still `CCamFollowVehicle` (no other camera class starts updating; the
    classes named for it, `CCam1stPerson` and `CCamAimWeaponVeh`, have an empty update, `exe+0x1690`). In that mode the
    update never calls the small-change filter (`exe+0x614B40`), and a cued read-only sample of the object shows the
    stick's turn in +0x194 (heading) and +0x190 (pitch), mirrored at +0x1B4/+0x1B0, with the last-frame copies
    (+0x1AC/+0x1A8) unchanged. When a camera's last update didn't call the filter, the gyro's turn goes into both pairs,
    +0x194/+0x190 and +0x1B4/+0x1B0, at the start of its next update (into +0x194/+0x190 alone it was lost: the update
    rebuilds them from the other pair). The drive-by view has no parent view (none of the default's settings).
  - **Fusion Fix development builds (`master`, after 5.1.2):** `guidedladdercam.ixx` installs a mid-function hook at
    `exe+0x6207B5` (`movss xmm0, [esp+0x6C]`, even with its setting off), inside the pattern that leads to the pitch
    clamp, so no GTA IV camera was hooked ("doesn't clamp its pitch at +0x304 as known") and the gyro went to the right
    stick. Those 6 bytes are now wildcards. No other `master` pattern falls on code this module matches. Not tested in
    game with such a build.
  - Leads not used yet, from Fusion Fix's source (1.2.0.x patterns): `eCamMode` (CAM_FOLLOW_PED 1,
    CAM_FOLLOW_VEHICLE 2, CAM_AIM_WEAPON 9, CAM_1ST_PERSON 17), `CCamAimWeapon::AimFree`
    (`F3 0F 11 54 24 18 F3 0F 11 54 24 1C F3 0F 11 4C 24 10 84 C0`; rate fields cam+0x220 pitch, +0x224 yaw),
    `rage::grcViewport` (0x3F0; `mFov` at +0x2B8 by declared layout, unverified), `CMenuManager::m_MenuActive`
    (`80 3D ? ? ? ? ? 74 4B E8 ? ? ? ? 84 C0`, +2), `CCutsceneManager::ms_State`
    (`83 3D ? ? ? ? ? 75 ? 83 F8 ? 75 ? F3 0F 10 05 ? ? ? ? EB`, +2); the last two from a summary, to check
    against the exe. No stored heading/pitch field found in the mods' sources.

- 2026-12-06 **Mafia II: Definitive Edition (Illusion Engine): camera source found by reading the exe, new engine
  module `src/engines/illusion/`.** Steam and GOG builds (same exe time stamp, `0x5EE8BA60`), x64, D3D11, image base
  `0x140000000`. Not packed (`.text` entropy 6.4), no anti-debugging seen; XInput 1.4 and DirectInput 8 imports. No RTTI
  for the game's classes (only PhysX/APEX middleware), but the Lua bindings name them: `C_GameCamera`, `C_Camera`,
  `C_GameCameraMafia`, `C_RenderCamera`.
  - **Route (static first, no debugger, no value search):** the Lua method table of the camera wrapper (`LockSetActor`,
    `LockLookAt`, `SetCameraRotation`, `EnableFPV`, `LockControl`, `SetSensitivityMultiplier`; names at
    `exe+0x1c72b00..`) gives `SetCameraRotation` = `exe+0xfcd040` -> `exe+0x1000420`, which turns a look-at point into
    yaw and pitch in degrees and calls `C_Camera::SetRotation(yaw, pitch, relative)` = `exe+0x299e70`: the camera's
    top state's virtual at vtable `+0xd0`. `GetPlayerMainCamera` (`exe+0xfcd400`) gives the singleton and the lookup.
  - **Objects:** `C_GameCamera` singleton pointer at `exe+0x1cabdc8` (getter `exe+0x297ee0`); its cameras are the
    pointers in `[+8, +0x10)`, a camera's id at `+0x140` (`C_GameCamera::GetCamera(id)` = `exe+0x297d00`; 1 = the
    player's main camera). `C_Camera`: vtable `exe+0x19088f0`, state stack pointers in `[+0x148, +0x150)`, view matrix
    3x4 at `+0x0c` (position in the 4th column: `+0x18`, `+0x28`, `+0x38`), horizontal FOV at `+0x60`, near-plane half
    extents at `+0x288`/`+0x28c`. The stack's bottom state has vtable `exe+0x1861618` (its SetRotation is a stub,
    `exe+0x299ec0`); alone on the stack in the main menu and while a save loads.
  - **The player camera state** (vtable `exe+0x18f08a0`, SetRotation `exe+0xe807b0`): yaw `+0x22c` and pitch `+0x230`,
    float radians, yaw kept in [-pi, pi] and growing turning right, pitch growing looking down. Also: orbit distance
    `+0x4c`, the blended mode parameters from `+0x4c` (FOV for 4:3 at `+0x5c`, pitch limits in degrees at `+0x60` min
    and `+0x64` max: -63.36/26.64 standing, -65.52/61.2 zoomed), camera position `+0x190`, target position `+0x220`,
    time in the current mode `+0x234` (resets on a mode change), a running clock `+0x238`, current horizontal FOV in
    degrees `+0x240` (80.73 at 16:9 for the config's 65.04: the config's FOV is the 4:3 one, widened by the aspect;
    58.11 zoomed), mode index `+0x264` in the order of `/config/gameCamera/playerCamera.xml` (Stay 0, StayAim, Run,
    RunAim, Crouch, CrouchAim, CrouchRun, CrouchRunAim, Sprint 8, ZoomStay 9, ZoomRun, ZoomCrouch, ZoomCrouchRun,
    Fight, Climb; 0 -> 9 seen with the aim button, unarmed; the other indices are the list's order, not seen).
  - **Write test (from outside, then through the module):** a write to yaw or pitch is kept and the view follows in
    the same frame (+40 degrees yaw: the view turned right; +25 degrees pitch: it looked down). The game clamps the
    pitch to the mode's limits on its next update. The mode blend (FOV, distance) takes about 0.35 s.
  - **Pause and cutscenes:** the state's clock (`+0x238`) stands still in the pause menu and during cutscenes (the
    chapter's opening cutscene plays with the player state still on top of the stack and its angles reset to -pi/0);
    it runs in play. The word at `C_Camera+0x1fc` is 2 in play and 3 while paused, in a cutscene and also while
    zooming: not used.
  - **Module** (`IllusionEngine`, "Illusion"): detected by an exe named `Mafia II*` next to `sds\`. Player camera
    signatures, one match each: the singleton from `C_GameCamera`'s creation (`48 89 08 48 89 48 08 48 89 48 10 48 89 48 18 EB ?? 48
    8B C1 48 8B C8 48 89 05 <disp32> E8`) and the stores in the player state's SetRotation (`F3 0F 11 83 <yaw> F3 44 0F
    11 93 <pitch> F3 0F 10 83 <yaw> 44 0F 2F E8`), which identify the player state by its vtable's `+0xd0` entry and
    must give `+0x22c`/`+0x230`; otherwise (another build) the gyro goes to the game as right stick. View 1 while the
    player state is on top, paused while its clock hasn't moved for 150 ms; no view in other states (their vtable is
    logged). Zoom compensation: current FOV from `+0x240` with the window's aspect, reference = the last FOV settled
    (0.6 s in a mode) in a mode that neither aims nor sprints, or `ZoomReferenceFOV=`.
  - **The cover camera state** (vtable `exe+0x18f0b70`, constructor `exe+0xe622d0`; its SetRotation slot is the base
    stub `exe+0x299ec0`, so the Lua `SetCameraRotation` does nothing in cover): yaw `+0x64`, pitch `+0x68`, float
    radians, the same senses as the player state's (yaw = atan2(-forward.x, -forward.y) of `C_Camera`'s matrix, pitch
    growing looking down). The game clamps the pitch on each update (`exe+0xe89db0`; limits in degrees at `+0xb8` and
    `+0xbc`). Found by comparing its floats with the real camera's direction (read-only, hero in cover), then write-tested from outside: +15 degrees yaw and +8 pitch were kept and the camera's matrix followed exactly.
    Also: clocks at `+0x6c`, `+0x98` and `+0x160` (all three stand still in the pause menu), the reversed view
    direction at `+0x7c`, current horizontal FOV `+0x88` (79.69 in cover against 80.73 on foot; equals
    `C_Camera+0x60`), eye and target positions at `+0x40`/`+0x4c` and again at `+0x180`.
  - **Module:** the cover state is the default view too, found by the vtable its constructor stores (signature `48 89
    71 10 48 8D 05 <disp32> 48 89 01 0F 57 DB 89 71 18 48 8B D9 40 88 71 1C C7 41 08 01 00 00 00`, one match), gate
    clock `+0x6c`; zoom compensation there uses the unzoomed FOV from before taking cover.
  - **Other states on top (no gyro):** the driving camera, vtable `exe+0x18f0f08`; briefly on foot, `exe+0x1851710`,
    `exe+0x1851828` and `exe+0x18ef900` (what they are is not known).
  - **FOV (16:9, status lines):** on foot 80.7 horizontal = 51.1 vertical, aiming 58.1 = 34.7 (gyro x0.654); aiming from
    cover 51.6 = 30.4 and 36.6 = 21.1.
  - **Sprint took over the unzoomed reference:** `mode=8` (Sprint) was at 96.5 horizontal once (80.7 the other
    times: the FOV widens while running), and the reference followed it (`unzoomed 64.4`): an aim right
    after a sprint would have been scaled x0.50 instead of x0.65. Sprint is no longer a reference mode
    (`is_reference_mode`, unit-tested). Other FOVs seen: `mode=0` at 60.0 and `mode=9` at 41.4 (same 0.65 ratio, so
    another camera set, probably indoors); the reference follows those.
  - **In game** (Steam version, Steam Controller under Steam Input, connection not noted; built with GyroLib 1.4.0): the
    gyro turns the view on foot, aiming and in cover; off in the pause menu, cutscenes and cars. Not tested: flick stick.
  - Open: shooting from a car. The 150 ms pause lag lets a turn made right at the pause show when the game resumes
    (`shortcut:` note in the code).

- 2026-12-06 **Mafia II: Definitive Edition crashed at start with Gyro4All (ReShade as `dxgi.dll`, Steam overlay, NVIDIA
  `NvPresent64.dll`); two fixes in `overlay.cpp`.** D3D11, Illusion Engine, x64 (`Mafia II Definitive Edition.exe` in
  `pc\`). The game runs without Gyro4All. WER dumps read without a debugger (Python `minidump`: return addresses of the
  faulting stack by module; dbghelp's `SymFromAddr` for our PDB).
  - **Crash 1: stack overflow `0xC00000FD`** ~1 s in, ~7,960 cycles of `hk_resize` (ResizeBuffers 2, 2560x1440, format
    28, flags 0x802) on the game thread, first called from `NvPresent64.dll+0x450E6`. NVIDIA's driver layer NvPresent64
    (window class `InvisibleWindowClassNvPresent`; Smooth Motion) makes **two real swapchains inside one
    CreateSwapChainForHwnd** of the game: the game's, and one for its own invisible window. The first was captured
    nested (`on_other_swapchain`), which patched dxgi's shared swapchain vtable at once; the second creation was nested
    too, so `unhook_swapchain_slots` did nothing (`g_sc_creating` already > 0) and Steam's overlay detoured our hooks
    (the 2026-10-23 Metro loop, here on slot 13). Fix: `patch_swapchain_slot` sets a hook aside right away when a
    creation is in progress; `rehook_swapchain_slots` puts it in when the outermost creation returns.
  - **Crash 2 (behind the first): access violation in `ntdll` under `nvcuda64.dll` / `NvPresent64.dll`** at the game's
    first ResizeBuffers, ~3 s in. NvPresent64 detours the code of the function it finds in the System32 factory's
    CreateSwapChain / CreateSwapChainForHwnd slots (`describe_function`: our hook "starts with a jump"; our body's
    caller `NvPresent64.dll+0x3844E`, and `+0x384FF` for its second swapchain). ReShade 6.6.1 gives the game a proxy
    factory, so the same `hk_create_swapchain_hwnd` sat in two vtables (ReShade's proxy: the game's factory import; the
    System32 one: `ensure_native_factory`) and NvPresent's detour ran at both levels: four real swapchains instead of
    two, and ReShade wrapped NvPresent's own one (a second runtime, `ReShade2.ini` in `ReShade.log`). Without Gyro4All
    ReShade logs one CreateSwapChainForHwnd. Fix: the System32 factory hooked under a wrapper gets its own functions
    (`hk_native_create_swapchain`, `hk_native_create_swapchain_hwnd`, same body `create_swapchain[_hwnd]`), so a detour
    of one never runs for the other vtable.
  - Not a fault: of NvPresent's three ResizeBuffers per resize, the middle one returns `0x887A0001` also when all works.
  - **In game** (title screen, 75 s; Steam Controller under Steam Input, Steam overlay on, ReShade 6.6.1,
    NVIDIA driver 621.14): no crash, two swapchains captured, the panel moves to the one that presents, D3D11 panel
    ready. Not tested: the panel opened with F10, other pads. Unit test `test_slot_set_aside` (com.hpp's set-aside and
    rehook).
  - Tool note: in a shell where Git Bash's `grep -qiF` aborts (exit 134), `build-gyro4all.sh` takes it for a stale
    CMake cache and deletes the build folder on every run.

- 2026-12-06 **GyroLib 1.4.1 (finer active calibration time, GyroLib issue #3).** Only change since 1.4.0 (commit
  `6d5e54b`): `calibration.active_time_constant_s` now takes 0.5-30 s in 0.25 s steps (was 1-30 in 1 s steps; default 8
  unchanged). Below 1 s it only speeds up the correction: automatic calibration still needs at least one second of
  accepted stillness first. ABI 1 and INI schema 0.2.0 unchanged; a `gyrolib.ini` saved with a value below 1 s is
  refused by 1.4.0 (`GL_INVALID`), so a downgrade needs that value raised first. x64 SDK from the v1.4.1 release, its
  zip and `gyrolib.dll` OK against the release's `SHA256SUMS.txt`; pinned in `tools/gyrolib-sdk.sh`. x86 SDK built by
  `tools/build-gyrolib-x86.sh` from tag `v1.4.1` (commit `83b6714`, matches the x64 SDK's `BUILD_INFO.txt`), same
  SDL 3.4.16 and patches, GyroLib's 49 tests pass on Win32. Fix in that script: its build folders
  (`build/gyrolib-x86/gyrolib-build`, `sdl-build`) are shared across versions, and CMake refused the 1.4.0 cache
  ("does not match the source ... used to generate cache"); `fresh_build_dir` now drops a folder whose
  `CMAKE_HOME_DIRECTORY` is another source. Gyro4All: the start log prints the time constant with two decimals
  (`time constant %.2f s`, was `%.0f`, which showed 0.75 as 1); docs (`ADVANCED.md` range, `CREDITS.md` version and
  commit). Unit checks pass on x64 and x86 (1612 + 32 each). Not tested in game yet.

- 2026-12-03 **Flick stick under Steam Input.** Before: Gyro4All declared `GL_HOST_NATIVE_STICK_SUPPRESSION` only while
  it showed the pad as its own XInput controller or the game read the Sony reports itself (`NativeFlickStick=1`). With
  Steam Input `xinput::frame` stands aside ("Steam Input handles the controller") and the game polls Steam's virtual pad
  through the real `XInputGetState`, so GyroLib hid its flick settings (and a `flick.mode` from `gyrolib.ini` turned the
  camera together with the game's own stick). Change: wherever long-press blocking already filters the real XInput
  controller (`xinput::set_buttons` true: XInput not off, the game polls XInput, the selected pad is an Xbox pad or has
  a Steam handle, our pad not shown), the suppression is declared too, and while GyroLib asks for it
  (`suppress_native_right_stick`) `real_state()` centres `sThumbRX/RY` of every real slot (click kept, stick fallback
  still added). GyroLib keeps reading the stick through its own SDL. Limits: games using the Steam Input API,
  Windows.Gaming.Input or Raw Input for the virtual pad are not filtered; a right stick Steam maps to the mouse still
  moves it; on protected exes the inline `xinput1_4` hooks could also centre the stick GyroLib's SDL reads if it uses the
  XInput backend (check `gl_get_flick_input` there). Works in game: BioShock Remastered (x86, UE2.5, the game polls
  `XINPUT1_3.dll`'s `XInputGetState`), DualSense under Steam Input (virtual pad in slot 0): the flick options show, the
  stick is hidden on `gyro on` and given back on pause and while the panel is open.
- 2026-12-03 **DOOM 2016 and DOOM Eternal: zoom compensation (FOV).** Type info: `idPlayer.zoomFov` (0x7380, an
  `idInterpolate<float, idTypesafeTime<long long, gameTimeUnique_t>>`, 48 bytes; the template has no type info entries).
  Sampled while scoping the Heavy Cannon in and out: from `+0x14`, to `+0x18`, current value `+0x28`; 95 unzoomed, 47.5
  through the scope, ramping in ~70 ms and out in ~150 ms. Also changes with it: `idPlayer.zoomBlend` (`+0x28` 0 -> 1) and
  `wantZoom`. `idPlayer.fovParms.blendToFOV` stays 90. No `renderView_t`-shaped copy on the heap or in the exe followed
  the zoom (`idView` holds the game's `renderView_t gameview` but has no RTTI). Change: the idTech gate reports
  `zoomFov`'s current value as horizontal FOV (converted with the window's aspect); unzoomed reference = the wider end of
  the interpolation, or `ZoomReferenceFOV=`. Adapt to Zoom is offered once the type info is read (`views_changed`).
  Works in game. DOOM 2016 (id Tech 6): the same field (0xce74) as a 28-byte `idInterpolate<float, idTypesafeTime<int,
  gameTimeUnique_t, 960>>`: start time `+0x0`, duration `+0x4` (150), 1/duration `+0x8`, from `+0xc`, to `+0x10`, current
  time `+0x14`, current value `+0x18`; also 95 -> 47.5 through a scope, 150 ms both ways. The module picks the offsets by
  the field's size (28 or 48 bytes; any other: no zoom FOV). Works in game.
  Deploy note: `deploy-gyro4all.sh` without `EXE=` took DOOM Eternal's largest exe, a third-party `DLSSTweaksConfig.exe`
  (x86), and installed the x86 build; deploy there with `EXE=DOOMEternalx64vk.exe`.
- 2026-12-02 **RE5 and RE6 (MT Framework, x86): no stick fallback; RE5's melee camera is no scope.** RE5 runs its
  `uCameraCallback` with the player itself at `+0x1b8` not only through one scoped rifle but also during the player's
  own melee moves (after `cPlAction_pl_act_attack_kick`, about 1 to 3 s each); the module took those for a scope, the
  game undid the written turns for 8 frames and the core's stick fallback then turned the gyro into right-stick input.
  Through the scope the player's action is a weapon one (`cPlAction_pl_act_weapon*`); a callback running the player
  now counts as a scope only then, else no gameplay view (the gyro off). Both modules only aim (free look, events and
  menus have no gameplay view), so `view_angles` was removed from both: the core's stick fallback never starts there.
  RE6's helicopter view looks about 12 degrees below the aircraft's nose; `player+0x4e9c` is the downed view's heading
  (degrees, + = left), read only by the removed `view_angles`.
- 2026-11-27 **Max Payne 3 (`MaxPayne3.exe` 1.0.0.272, PE32, RAGE, DX11): new x86 module `engines/rage/mp3_engine.cpp`
  (`RAGE`, detected by `MaxPayne3.exe` + `pc.rpf`). Not yet confirmed in game.**
  - Generic first: the proxy loads as `winmm.dll`; the D3D11 panel (system DXGI factory hook) and XInput (the game
    resolves XInput itself, checks the pad through WMI) work; the gyro as right stick. Saves of this build:
    `%APPDATA%\.1911\Max Payne 3\profile` (`MP3_PROGRESSION`, `MP3_PROG_BACKUP`...), not Documents. `.text` is plain
    on disk (sections `.1911`, `.tbm`; no SteamStub).
  - The camera, from issue #63's (a sidecar mod for 1.0.0.276): every gameplay camera's
    camControlHelper::Update(float) (272: exe+0x3B5030; 276: 0x3B5650) writes this frame's turn in radians at
    helper+0x20 (yaw, left +) and +0x24 (pitch, up +), then the camera's orientation step adds it. Found by pattern
    through camAim::Update (272: +0x3A8210), whose bytes `6A 00 E8 .. 8B C8 E8 .. 3B C6 75 1A 8B 06 D9 86 24 01 00 00
    8B 50 10 51 8B CE D9 1C 24 FF D2 8B C8 E8 ..` also give GetCamManager (+0x4F6A0) and GetActiveCamera (+0x2D9680).
    IsPauseMenuActive +0x4FA510 (`A1 [state] 83 F8 05 74 0B 83 F8 09 74 06 A0 [flag] C3 32 C0 C3`). Update runs on the
    game thread (the PeekMessageW one), ~165 calls/s in play, all from camAim::Update in the first chapters.
  - Hook on Update (MinHook): the gyro's turn added after it, put back before the next Update (it smooths from the old
    value); each helper takes the turn made since its own last Update (a camera updated twice a frame gets it once).
  - First test (DualSense): turning, but with the gyro alone "the game fights it, the character shakes"; it followed
    only with a stick moved too. The stick also raises the look speed (helper+0x28, 0..1) and bit 0x80 of the flags at
    helper+0x41 (issue #63 sets both): now raised while the gyro turns (speed: gyro rate, full at 45 deg/s), put back
    before the next Update. Not yet tested.
  - Crash after the first cutscene, `MaxPayne3.exe+0xD18075` (CRT `strncpy`, access violation), five times. First
    suspect was the hook calling the active camera's vtable +0x10 on every Update (another camera class's slot): now
    only IsOfType (+0x1C) on an unknown camera, and only when the gyro turns a non-camAim camera. Still crashed, and
    still crashes with `Engine=Generic` (no camera hook): not the module. The user had loaded downloaded saves to jump
    ahead in the story; saves backed up (`um backup` name `maxpayne3-saves`), folder renamed `profile.downloaded`:
    with a new profile, no crash past the first cutscene (same build). The downloaded saves were the cause.
  - New profile, DualSense: ~165 helper updates/s in play, nearly all with gyro. The gyro goes off for 1 to 10 s
    every few seconds ("no gameplay view"); some status lines say paused while helpers update at full rate: the
    reason is now logged (no Update for N ms, or the pause check's state and flag).
  - With the look speed and flag: "shakes, more unplayable than the first try". The game thread pumps ~100 times a
    second, the camera updates ~165: the gyro frame (end of the pump) reached only two updates in three, the third got
    no turn and no look speed. New `Engine::extra_frames`: the module runs a gyro frame right before each helper
    Update (game thread only; the PeekMessageW frames stay). Not yet tested. If it still shakes, next: issue #63's
    subCam and sibling helpers (camAim::Update hook).
  - Compared with issue #63's v1.3.2 (the user's latest, same sidecar): it puts the helpers back in the same frame
    (end of camAim::Update, both exits of camFollowCamera::Update) and hooks ~camControlHelper, because on the
    player's death camThirdPersonAim frees its 4 helpers and the pool reuses them (use-after-free when kept to the next
    frame); turns the subCam and the 4 sibling helpers too; one turn per camera per frame; camFollowCamera negates the
    helper's pitch when its vtable +0x48 != +0x44 (not +0x44 alone). Module rewritten that way (272:
    camAim::Update +0x3A8210 and camFollowCamera::Update +0x804CF0 hooked by pattern, the latter's helper at
    camera+0x144; 276: 0x3A8850, 0x805EB0): every camera's helpers get the turn its update takes, the game's values
    back after that update, nothing kept across frames (no destructor hook needed). Not yet tested.
  - Ported from v1.3.2 too (not yet tested): (1) zoom: camAim's orientation scales the turn by curFov `[cam+0x60]` /
    base `[[cam+0x1B8]+0x44]` (camThirdPersonAimMaxPayne, told by its vtable +0x4C) or `[[cam+0x1B0]+0x44]`: the
    gyro's turn divided by it, both FOVs reported to the core (ZoomStrength applies). The game has RTTI: vtables by
    name (272: camThirdPersonAimMaxPayne +0xE0F7AC, its +0x4C +0x3B08D0; camThirdPersonAim +0xEC0324, camAim
    +0xE0F51C, camFirstPersonAim +0xEC5BCC, camFirstPersonPedAim +0xEC050C). (2) Aim assist, always off (no setting, the user's choice):
    in camThirdPersonAimMaxPayne's aim update (272 +0x3AE419) the AcquireLockOn call (+0x3A66C0) is skipped (to
    +0x3AE442) and the `cmp byte [edi+0x1DEA], 0` keyboard-and-mouse check (+0x3AE454) reads true; `[cam+0x268]` (sticky
    blend) zeroed and the slowdown factor (+0xFE69EC; 276: 0xFE99EC) kept at 1, as in issue #63. Not ported: their own
    stick pipeline (UnifiedStick) and touchpad, and the CControl gamepad lock (only for mouse input from the pad).
  - **User-confirmed: works well** (DualSense, Steam Input off; build 1.0.0.272, new profile): gyro alone, no shaking.
    Log: ~150 aim updates/s plus subCam updates during blends (75-628 per 30 s), nearly all turned; free aim on every
    aim update; follow (unarmed) not yet seen. Open: the zoom FOVs read 0 (camera_fovs fails: the metadata at
    [cam+0x1B8]/+0x1B0 or its +0x44 don't hold a sane FOV in 272), so no zoom compensation yet; the pause flag reads 1
    in the front end while cameras update (gyro off there, harmless).
  - Steam build 1.0.0.276 (`.tbm` and `.rkstr` sections, Rockstar launcher): all five module patterns match once
    (camAim::Update +0x3A8850, camFollowCamera::Update +0x805B30, assist site +0x3AEA29, slowdown +0x3AE91C,
    IsPauseMenuActive +0x4FAC70). First start crashed at once in `nativepad::hk_create_file` (access violation on
    `mov eax,[fs:0x2C + tls_index*4]`): a game thread with no implicit TLS array (created skipping the loader's thread
    attach) opened a file, and the hook's `thread_local` read faulted. Fix in core: every hook-side `thread_local`
    flag/depth is now `ThreadValue<T>` (`core/thread_value.hpp`, a TlsAlloc slot, keeps GetLastError), and
    `bluetooth_read`'s buffer and event are per call. Then no crash; gyro turns 100% of camera updates (~236/s).
  - Zoom FOV 0 explained: the player's camThirdPersonPedAim (276 vtable +0xE8C794) holds fov 45 at +0x60 and its
    metadata pointer at +0x1B8 is only 2-aligned (0x1C10F3D6, 0x1C10D036...: packed parser data), so `mem::rdp`'s
    alignment check dropped it. The game reads it unaligned: 276 +0x3AF9E7 `mov eax,[esi+0x1B8]; movss xmm0,
    [esi+0x60]; divss xmm0,[eax+0x44]`, then scales helper +0x20/+0x24 by it. Fixed with `rdp(..., 1)`. Then read
    in game (276): on foot 45 of 45 (x1.000), some cameras 45 of 60 (x0.717) and 43.1 of 40 (x1.084), the sniper scope
    7.5 of 45 (x0.158). The game's own cur/base scale is cancelled before the turn, so GyroLib's zoom is the only one.
    **User-confirmed** (DualSense, Steam Input off): the scope slows the gyro; with zoom compensation off it doesn't
    slow at all (very high sensitivity in the scope), as expected since the game's own scaling is cancelled.
  - Jump on gyro activation (user, L2 as gyro activation, Steam Input on and off): sometimes the aim jumped far (up
    right) the moment the gyro came on. Cause: each camera slot takes "the gyro's turn since its own last update"; the
    game alternates several camThirdPersonPedAim objects (two addresses taking turns in the log) and reuses freed
    cameras' addresses, so a camera idle for seconds got all the gyro turn made meanwhile in one update. Fix: a slot
    not updated for over 0.1 s (`kStaleCamera`) restarts from now, like a new camera. **User-confirmed**: no more
    jumps (DualSense, L2 activation).
  - Crash after alt-tab (exclusive fullscreen 3840x2160, `Fullscreen 1` in graphics.xml): about 4 minutes in the pause
    menu, out of focus (no presents), then back: two ResizeBuffers (3840x2108, then 3840x2160, both S_OK). 3 s later,
    an access violation in d3d11.dll+0x11647B (read of 0x58: a null object) on the game thread. The minidump's stack
    holds only d3d11.dll and MaxPayne3.exe frames (game renderer around +0xB0F21A): no winmm.dll, gyro4all.dll or
    gyrolib.dll. The panel was closed. The same resize pair at start-up did not crash. Not shown to be ours; not
    tried vanilla. Next: try borderless/windowed, or the same alt-tab without Gyro4All.
  - With Fusion Fix 2.1.4 (developer build, installed by FusionFixHub): the game starts `FusionFixHub.exe` from its
    own folder as the bridge of the DLAA / FSR upscalers (the ASI's strings: `FusionFixHub.exe`, `--upscaler`,
    `Bridge: ...`). Gyro4All handed its session to `FusionFixHub.exe` (`session: handed to ...\FusionFixHub.exe`)
    about 13 s after start, and the gyro stopped in the game. Fix: `FusionFixHub.exe` joins the helper exes that never
    take the session (`is_crash_reporter`, `dllmain.cpp`); the log then shows `session: kept (...FusionFixHub.exe,
    started by this process, is a helper)`.
  - `camAim::Update matched 0 times` / `camFollowCamera::Update matched 0 times` leave the gyro as right-stick input.
    Fusion Fix 2.1.4 does not cause it: with it, as `winmm.dll` or as `gyro4all.asi` next to the exe (Ultimate ASI
    Loader), both patterns matched and the cameras were hooked; its source has no patch in either function. The issue
    #63 sidecar (`plugins\MaxPayne3.Gyro4All.asi`) does: it writes a 30-byte jump at camAim::Update +0x23
    (exe+0x3A8873..0x3A8891, inside our pattern) and a 5-byte one on camFollowCamera::Update's helper call
    (exe+0x805B63, our pattern's +51). The log names that module when it is loaded and the patterns fail
    (`mp3_engine.cpp`, `resolve`). On any miss the log also dumps the bytes at both updates' 1.0.0.276 addresses
    (exe+0x3A8850, exe+0x805B30) and names the module of any jump or call from there out of the exe
    (`log_known_sites`).
  - With no camera hook, the stick fallback attached to `socialclub.dll`'s DirectInput
    `GetDeviceState` reads (the Social Club overlay, thread of its own), not the game's. The game itself polled
    XInput (the DualSense shown as XInput controller 0, 1358 polls answered). So the gyro as right stick went to the
    overlay's reads. Fix (`dinputpad.cpp`, `overlay`): DirectInput controller reads called from `socialclub.dll`,
    `gameoverlayrenderer(64).dll` or `DiscordHook(64).dll` are left alone: no "the game reads controllers itself", no
    stick fallback, no panel idling; the log notes the first one (`read by an overlay`). Builds and unit tests pass
    (x86 and x64); not yet tested in game.
  - Gyro4All renamed to `.asi` inside Ultimate ASI Loader's `plugins\` folder: it made `plugins\Gyro4All\` (settings,
    log) and could not load GyroLib (`cannot load ...\plugins\Gyro4All\gyrolib.dll (error 126)`). Not supported, by
    decision: the install goes next to the exe (`gyro4all.asi` or `winmm.dll`), as the instructions say. The rage
    module's warning about the issue #63 ASI (`MaxPayne3.Gyro4All.asi`) skips Gyro4All itself under that name.
  - Fusion Fix's own notes: the 2.1.4 build reads only `plugins\MaxPayne3.FusionFix.cfg`, not the old `.ini`.
    FusionFixHub replaced Ultimate ASI Loader 7.1.0 with 10.0.5 (`dinput8.dll`). With 10.0.5 plus Gyro4All the game
    crashed twice, 7-9 s after start: our `DirectInput8Create` hook called the loader's export, whose slot for the
    system dinput8.dll was still null (the system dinput8.dll was not loaded in the process). Cause not found yet.
    Next: the loader's log (`dinput8.ini`, `[GlobalSets] DebugLog=1`), and a start without Gyro4All.
  - Not ported: the director's subCam during blends, the sibling helpers (+0x150/+0x158/+0x15C/+0x160: cover,
    shootdodge, bullet time), aim-assist bypass, CControl gamepad lock (+0x1DEA), FOV factor cancel (curFov
    `[cam+0x60]`, base `[meta+0x44]`). camAim's Update fov argument read 1.000 at 45 degrees.
- 2026-11-26 **x86 build: the Unreal Engine (UE4) and Unity modules, camera probes included, are linked into the
  32-bit `winmm.dll`.** Built and unit-tested on x64 and x86 (1491 checks each); not yet run in a 32-bit game (none
  installed here). What changed:
  - Unreal (`ue.cpp`): every layout constant comes from the pointer size `P`. UObjectBase: Flags `P`, Index `P+4`,
    Class `P+8`, Name `2P+8`, Outer `Name+8` (case-preserving 12-byte names: pointer-aligned after the name; x86
    `+0x1C`); x86 values 0x04/0x08/0x0C/0x10/0x18, x64 unchanged. FChunkedFixedUObjectArray counts at `2P` (x86 +0x08),
    FFixedUObjectArray at `P`, chunk and name-block pointers `P` apart, FUObjectItem strides tried on x86
    0x10/0x14/0x18/0x20. FNamePool: CurrentBlock stays 8 bytes before `Blocks` (pointer-sized lock, then CurrentBlock and
    the cursor). Reflection search ranges on x86: SuperStruct from 0x1C, ChildProperties from 0x24, FField Name
    0x14/0x10/0x18/0x1C and Next 0x10/0x1C/0x20/0x0C/0x14 (FField: vtable, Class +4, Owner +8 (8 bytes), Next +0x10,
    Name +0x14; UProperty: Name +0x10, UField::Next +0x1C), object property ElementSize `P`, sizeof(FProperty) from
    Offset_Internal + 0x1C (0x50 in 32-bit UE 4.25+), FunctionFlags from +0x40, PropertiesSize at ChildProperties + `P`,
    TArray Num at +`P`. The probe's raw scans start at sizeof(UObject) (x86 0x1C). The XOR-encoded FUObjectArray search
    is x64 only (UE5, x64 code idiom). ProcessEvent and UpdateRotation are `__thiscall` on x86 (called and hooked as
    `__fastcall` with an unused edx). ProcessEvent's FunctionFlags test reads the same in 32-bit code;
    UpdateRotation's shape has its own x86 matcher (`ue_update_rotation_match_x86.hpp`, hde32), which follows `this`
    copied out of ecx (`mov esi, ecx`, the usual 32-bit MSVC start). Detection also takes `<Project>-Win32-Shipping.exe`
    on x86 (and `Binaries\Win32` next to `Content\Paks`, as before).
  - Unity (`unity_runtime`): the managed object header is `2P` (x86 8 bytes), arrays keep the length at `3P` and the
    elements at `4P` (x86 12 and 16), strings the characters at header + 4. Mono's and IL2CPP's exports and the
    `Input.GetKey*` internal calls are cdecl on x86, the default of the function pointer types. Detection now also
    takes Unity before 2017.2 (the player linked into the exe, no `UnityPlayer.dll`): `<exe stem>_Data\Managed\
    UnityEngine.dll` (most 32-bit Unity games; x64 ones of that age too).
  - Tests: `tests/update_rotation_x86_tests.cpp` (x86 UpdateRotation and ProcessEvent shapes on hand-assembled 32-bit
    code), run by both builds (`tests/hde32_x64.c` compiles MinHook's hde32 into the x64 test exe).
  - Next: a 32-bit Unity game (Mono) and, if one can be found, a 32-bit UE 4.25+ game: `Probe=1`, check the log's
    `ue: layout` / `unity: ... runtime attached` lines and the probe's verdicts.
- 2026-11-25 **Genome: ELEX II's current Steam builds, DX12 and DX11.** After a reinstall the Steam release is a newer exe
  (time stamp 1669133930, D3D12 by default; the one first tested was 1652720224) and Steam's DX11 mode is a separate copy of
  the game in `<root>\ELEX2DX11` (`system\ELEX2.exe` time stamp 1651007840, D3D11, its own `data`), which needs its own
  install (`ELEX2DX11\system\version.dll`): without it the DualSense isn't shown to the game there ("my controller is not
  working"). Both builds: every ELEX II code shape matches once (`tools/genome/shapes.py`), every offset read from their
  code (other addresses: aim mode `+0x4EDD10` / `+0x4ECA70`, camera admin `+0x1AC5780` / `+0x1991F00`), the panel on D3D12
  / D3D11; tested in game (gyro, aim view, menus, buttons; user: "Default run works just fine", DX11 "works fine").
- 2026-11-25 **Genome: unknown builds fall back to the gyro as right stick; `tools/genome/`.** Compared with the other
  engine modules (layout, hooks, logs, docs in line), Genome lacked one thing 16 of 22 modules have: when its code shapes
  don't match a build (a game patch, another store's build), it reported "camera layout not known" and the gyro stayed
  off. Now, like Northlight's and Asura's "no camera hook", it reports `no_camera` with view 1 (the core sends the gyro
  to the game as right-stick input; menus still gate it where the UI state stack or Risen 3's game mode is known):
  `GenomeEngine::hooked_layout()` (camera layout, heading offsets, player chain, the admin's and movement's classes; not
  while the code is still encrypted) and Risen's route when its code read fails. Log: `genome: no camera hook for this
  build ...`. Tested in ELEX II with the test build's `GenomeForceNoCamera=1`: the core's blind stick fallback turned the
  camera (with the stick's acceleration, as expected of stick emulation), no gyro in menus (the UI state stack); user:
  "worked as expected".
  - `tools/genome/` (README): `shapes.py` checks the module's code shapes against a build offline, the patterns parsed
    from the module's own source (no copy to drift; in ELEX II the frame builder, turn function, angle call and aim
    mode each match once); `pe.py` (exports parsed by hand: pefile stops at 8192, Risen's `Game.dll` has 10,858; named
    disassembly, references, RTTI vtables, strings, `dump` of a running game for Risen 3's encrypted exe);
    `heapstates.py` (the cued state search that found ELEX II's aim mode, generalized: roots and the player's property
    sets by camtrace address expressions, exact and tolerant-float candidates per round; re-run on the saved ELEX II
    snapshots it finds the camera distances again); `phases.py` and `test-switches.patch` (the test-only switches:
    synthetic yaw/pitch/stick/tremor, `GenomeForceNoCamera=1` for the fallback; never committed into `src`).
- 2026-11-25 **Genome: ELEX II's aim view from the game's aim mode.** ELEX II aims with its gameplay camera
  (`cam_game_alt`), so its *Ranged aim* view never came on. Tested in game (Steam, DualSense via USB adapter, Steam Input
  off): with *Default* Off and *Ranged aim* Always on the gyro works only while aiming; user: "It works".
  - Found by cued snapshots (aim with LB, then RT, three rounds; the exe's data, the camera admin two levels deep, the
    player's property sets one level): exact-value search found only a manager's "changed" flag
    (`ELEX2.exe+0x1AA6200`, a lock-protected object at `+0x1AA5A50` whose methods set it after each change: not an aim
    state); a tolerant float search found the camera admin's target distance (`+0x400`/`+0x418`/`+0x41C`: 250 -> 100 with
    a pistol) and current distance (`+0x318`/`+0x320`: 352 -> 222). The names in the exe led further: camera modifiers
    by condition (`CamModTargetDistance_Cond_RangedAim`, `..._HybridAim`, `..._HeavyWeaponAim`, `..._RangedAimJetpack`,
    `CamModFOV_Cond_RangedAim`) and the script function `IsInAimMode` (registered `0x93D478` -> `0x8BF5A0` -> the entity's
    `0xB43340`: property set 0x57 through the entity's vtable +0x110, dynamic_cast to `gCCombatSystem2_PS`, then
    `0x4EBD50`).
  - `gCCombatSystem2_PS::IsInAimMode` (`ELEX2.exe+0x4EBD50`): aim object `[ps+0xA0]`; aiming when its state (+4) isn't 0
    (1 aiming, 2 shooting) or its cool-down after a shot (+0xB0, seconds) is above 0. In the snapshots: LB rounds 1 in every
    aim snapshot, idle 0; the RT round (aim and shoot) 2, 2 (cool-down 0.85, 0.35), then 0 between shots, as the game's
    zoom goes off between shots. The module reads the three offsets from that function's code (one match in ELEX II, none
    in ELEX 1) and finds the player's `gCCombatSystem2_PS` by its class; while aiming, view 1 becomes view 2. A 0.75 s
    linger to bridge RT's gaps was tried and dropped (user: "RB is all that matters": the aim button; RT's gaps stay);
    without it: "Works great now".
- 2026-11-25 **Gyro only while aiming: GyroLib's per-view Activation Mode, no new setting; Risen gets a Magic view.**
  GyroLib 1.4.0 saves Activation Mode per view (Off / Always on / Hold to enable / Hold to disable / Toggle), so a game
  whose aim has its own view needs nothing new: the default view Off, the aim view Always on (explicitly: a view
  inherits its parent's settings, Off included). Tested in ELEX (user: "Can confirm it works in Elex 1"): gyro only
  while `cam_ranged*` (held aim). Risen: the magic and cast input modes (18, 19) now give a *Magic* view (id 3) whose
  parent is *Ranged weapon* (2), so one setting there covers bow, crossbow and spells; the game's own mode is the toggle
  (drawn until put away); tested in Risen (user: "Separate ranged/magic profiles are working as expected now!"). A bow
  aiming oddity the user saw in Risen also happens without Gyro4All (the game's own). Documented in README (after the sensitivity profiles) and the ELEX / Risen rows of GAMES.md.
  ELEX II: see the next entry. Risen 3 has the same *Ranged aim* view as ELEX (not tried).
- 2026-11-25 **Genome: Risen (2009; the 2023 64-bit release, Steam) supported, in the same module through its own route
  (`genome_risen1.cpp`); core: several game DLL names.** Tested in game (Steam, DualSense through a USB adapter shown as a
  wired DualSense, Steam Input off, the game in controller mode, Gyro4All as `version.dll` in `bin`): default camera, bow
  aiming, stick + gyro, menus; user: "it was not affecting any in-game menu, or main menu. gyro worked fine in default
  camera and with aiming too"; with the small-turn fix below: "everything feels good now". Synthetic gyro and stick (a test build's switches, not committed): yaw and pitch in the
  right senses, pitch exact (0.0499 a frame for 0.05), stick 22.0 deg/s + gyro +-4.3 = 26.3 / 17.7 measured.
  - Layout: `<root>\bin\Risen.exe` with the engine in DLLs of its own (`Engine.dll`, `Game.dll`, `GUI2.dll`,
    `SharedBase.dll`...), data in `<root>\data\compiled`; D3D9 (`Engine.dll`); XInput 1.4 `XInputGetState` by ordinal 2
    from `Engine.dll` (no keystrokes); `SharedBase.dll` imports `VERSION.dll` (loaded early: the proxy's name), `fmod`/
    `binkw64` `winmm.dll`. The message pump: `Engine.dll` `PeekMessageA` (the game thread), `GUI2.dll` `PeekMessageW`.
    Their names share no prefix: **core** `Engine::module_prefix` may now list several, separated by `|`
    (`engine.dll|game.dll|gui2.dll`; `hooks.cpp` splits it; whole file names work as prefixes). Not the same engine
    generation as ELEX/Risen 3: no `gCCameraTargetMovement`, `gCCharacterMovement_PS` v1, a constraint-solver camera
    (`gCCameraTypeConstSolver`, `gCCSConstraint*`): none of the code shapes apply, hence its own route behind
    `GenomeEngine` (detected by the `bin` layout; every `Engine` call handed to `risen1::`).
  - `Game.dll` exports about 10,800 C++ names, `Engine.dll` 14,800 (pefile caps exports at 8192: the scratch tools parse the
    table by hand). Every function the route uses is found by its exported name, and the few offsets from those functions'
    own code, each checked (the log line lists them).
  - The camera (guided search, a breakpoint, then the code): the view's yaw is the player's own rotation (the camera
    follows from behind; the guided search's yaw-only quaternions were the player's, `gCCharacterSensor`, `eCRigidBody_PS`...),
    its pitch the camera admin's elevation `gCCameraAdmin +0x310` (float degrees, + looks down; an identical copy in the
    solver). Dead end: `eCCameraBase` (Engine.dll vtable `+0x9871C0`) pitch +0x9C / yaw +0xA0 are derived each frame from
    the solver's look direction (`Engine.dll+0x4F64D0`, caller `Game.dll+0x7AFDE0` <- solver `0x7B8670`): a write there
    froze the game once; a one-hit breakpoint showed the writer.
  - Input (`gCActionAdmin`, an engine module on the heap; `this` taken from its exported `ProcessBegin`, which runs once a
    frame): `AnalogInput(axis, int)` adds raw counts at `+0x2F0 + 4 x axis` (axes 1/2 the mouse, ignored in controller mode
    `+0x411`; 3/4 the right stick); `ProcessBegin` turns them into `gSAction`s (`id, state 4 = axis, 0, value`): stick X
    TurnRight 8 / TurnLeft 7, Y TurnUp 9 / TurnDown 10, value = deflection x camera sensitivity (`+0x414`) x frame time x
    `+0x3E8`/`+0x3EC` (0.8), positive; each through `SendActionEvent` (`0x802B40`): `gCCameraAdmin::OnAction` first
    (pitch: elevation += value x 0.075, -65..75, when the camera type's `+0x19` allows; camera type `+0x180`, its flags
    +0x18 orbit, +0x19 pitch, +0x1C character rotation), then the action key script, then, unhandled,
    `gCCharacterControl::OnAction` (TurnRight stores the value at `+0x14`, TurnLeft its negation, when `type +0x1C`). Then
    `ProcessBegin` calls `gCCharacterControl::ProcessMovements` (only when `+0x400` is 0 and the session's GUI bit is
    clear): yaw = `+0x14` x (mouse SensitivityX x 0.003 + 0.002) rad (`eSMouseOptions`, Engine.dll export: SensitivityX
    0.5 by default, InvertX -1), a weighted average of five frames (1, 0.666, 0.4436, 0.2954, 0.1967; sum 2.6017: nothing
    lost), `bCMatrix::RotateLocalAxisY`, `gCCharacterMovement_PS::SetAlignmentLookAt(forward, true)`; `+0x14` cleared.
  - The gyro goes in the same way: `ProcessMovements` hooked; before it, the gyro's queued yaw and pitch are sent through
    `SendActionEvent` as the same axis actions (units: radians / the turn scale, from the game's own sensitivity and
    invert getters found in `ProcessMovements`' code; pitch degrees / 0.075). The character's `+0x14` is a store: when the
    gyro's yaw reaches it, the stick's value from this frame is added back (`merged` in the status line).
  - Small turns: `gCCharacterMovement_PS::ProcessControledRotationLookAt` rotates the player by `GetAngleUnitDeg(current,
    look-at)` (SharedBase.dll: acosf of a float dot, stored at `+0x184`) when under 1 degree (`CalcNewRotationAngleAndVelocity`
    only eases bigger turns). Near 0 that angle only takes 0.0198, 0.028, 0.034 ... 0.056 degrees: the gyro alone reached
    92% at 0.05 degrees a frame and **nothing** at 0.005 or 0.015 (0.7 and 2 deg/s at 144 fps: slow aiming lost). Fixed by
    hooking Game.dll's import of `GetAngleUnitDeg` and returning atan2(|a x b|, a . b) for that one call (its return
    address `Game.dll+0x8EB56F`, read from the code); the sign stays the game's (an exact-zero `HasZeroMagnitude` test and
    level vectors: tiny turns keep their sense). Measured: 0.0050 a frame for 0.005 (left too), 0.0149 for 0.015, 0.0498 for
    0.05; idle drift 0.01 deg/s. Dead end: hooking `CalcNewRotationAngleAndVelocity` for immediate turns (`+0x4D4`), not
    the path small turns take.
  - Menus: the input mode `gCActionAdmin +0x3E0`, written by each `Set<Mode>ModeActionMap` (the value read from each
    setter's first `mov dword [rcx+0x3E0], imm`): 1 pause menu, 2 normal, 3 inventory, 4 character, 5 log, 6 map, 7 loot,
    8 pickpocket, 9 item request, 10 craft, 11 dialog, 12 quick slot, 13 trade, 14 lockpick, 15 melee, 16 bow, 17
    crossbow, 18 magic, 19 cast, 20 levitate, 21 beast, 22 nautilus, 23/24 modal dialogs. Gyro in 2 and 15-22 (view
    *Ranged weapon* in 16/17); seen in game: the inventory's tabs switch 3/4/5/6, the pause menu 1, the bow 16. Cameras seen:
    `cam_normal`, `cam_inventory`, `cam_ranged`, `cam_ranged_bow` (aiming).
  - Not done: zoom compensation (no FOV source looked for), the stick fallback (`view_angles`: none), the GOG build,
    `winmm.dll` as the name, Steam Input on, a mouse player (the gyro's units don't depend on it).
- 2026-11-25 **Genome: Risen 3: Titan Lords (Steam, 64-bit Enhanced Edition) supported, in the same module; D3D9
  settings panel fixed (core).** Tested in game (Steam, DualSense through a USB adapter shown as a wired DualSense,
  Steam Input off, the game's gamepad option on, Gyro4All as `version.dll`, a downloaded 2014 save loaded fine): camera,
  aiming, stick + gyro together, menus; user: "everything felt fine".
  - Same module, not a separate one: Risen 3 (`Risen3.exe`, time stamp 1437990428, VS2010, D3D9, imports `VERSION.dll`
    and `WINMM.dll`, XInput 1.3 ordinals 8/2/3) has ELEX's camera and movement code in an older build: the same classes
    (`gCCameraAdmin`, `gCCameraTargetMovement`, `gCCharacterMovement2_PS`, `eCEntityProxy`, `eCCameraBase`), camera names
    (`cam_normal`, `cam_ranged*`), turn struct (turn +0x20, remaining +0x1C, factor +0x24, the same clamp) and the same
    spurious-turn bug (synthetic tremor 0.60 deg/s with the filter off, 0.08 on). New entries in the code-shape lists:
    - frame builder `Risen3.exe+0x468DBF`: `lea rcx,[rbx+0x1C0]; call getter 0x4E5DC0` (`lea rax,[rcx+0x130]`);
      `lea rcx,[rbp-x]; movss xmm1,[rax+0x70]` (pitch) `mulss [deg2rad]`; call; the same again with `[rax+0x6C]` (yaw
      offset). Admin pitch +0x360. Camera target: `cmp rdi,[rbx+0x78]; je; mov [rbx+0x78],rdi; test rdi,rdi`.
    - turn function `Risen3.exe+0x3383A0` (`mov rax,rsp; mov [rax+0x18],rbx; push rbp/rsi/rdi; ...; movaps xmm7,xmm2; mov
      rbx,rdx; mov rdi,rcx`): **no movement object**, the heading is in the property set itself at +0x48 (`lea rcx,
      [rdi+0x48]` before the rotation `0x76D580`; ELEX: `[ps+0x48]` points to an object with the heading). TurnShape
      look_at 0 = in the set itself (`heading_in`). Remaining: `movss xmm7,[rbx+0x1C]; comiss; jae; mov al,1; jmp; xor al,
      al; ucomiss; je`.
    - angle function `Risen3.exe+0x1B9D30`, by its call in the movement job `0x33BF8E` after the heading's copy (`mov eax,
      [rbx+0x48]` x3: the pattern matches twice, filtered by the heading offset).
    - camera target slot 2 `0x4661A0`: `lea rsi,[rcx+8]` (proxy; ELEX `lea rdi`); GetEntity a thunk to eCEntityProxy's slot
      1 (handle +8); `mov edx,0x69; ... call [r8+0xD8]`. **0x69 is not the movement** but the animation controller
      (`eCAnimation3Controller_PS`); the movement is type 0x68. The module now takes the camera target's type only if its
      set is a `gCCharacterMovement2_PS`, else finds the type by that class once (`movement_ps`, logged).
    - camera update: `CProcessor@gCCameraAdmin` slot 2 calls it directly (`sub rsp,0x28; cmp byte [enabled],0; je; mov
      rcx,[rcx+0x18]; test; je; call 0x1C6810`), no vtable slot: hooked inline (MinHook). Admin static
      `Risen3.exe+0x1027180`, owner +0x30 as in ELEX.
    - Steam DRM (SteamStub, a `.bind` section): `.text` is encrypted on disk (entropy 8.0) and decrypted by the wrapper's
      entry point, after Gyro4All's DllMain. With a `.bind` section the module reads the code on the first frame
      (`read_code`). Static analysis used a dump of the running game's image.
    - Menus: Risen 3 has no gCUIState stack (`gCHudModule2`/`gCHudSystem2`, older); its tabbed menu (inventory, map,
      character) keeps `cam_normal` and the camera update running (the world too), the pause menu stops the world but not
      the camera update. Found by cued snapshots (static data and HUD objects, two levels): a global game mode mask
      (`Risen3.exe+0xBE49CC`; setter `0x1CF840` `cmp ecx,[mode]; je; mov [mode],ecx; mov [next],ecx; ret`, getter,
      `IsMode(mask)`): 0 gameplay and aiming, 0x20 the menu, 1 the pause menu, 2/0x10 while loading. Read from the
      setter's code (not in ELEX's code); the gyro is off while it isn't 0. Verified with synthetic gyro input in each
      state: aiming 3.03 deg/s, menu and pause 0.00.
    - FOV: render camera static `Risen3.exe+0xFBA2E0` (+0xCC/+0x64 as in ELEX): 60 degrees, 45 aiming (eased).
  - **Core, D3D9 panel:** the panel attaches only to a render target that has presented (`overlay.cpp` attach, added
    with Alan Wake 2's early D3D11 swapchain, `7db91cf`); D3D9 devices never counted their presents, so the panel
    never attached in D3D9 games (the Create+Options combo did nothing). `panel_host.cpp`: the D3D9 present hooks now
    mark the captured device as presented. Verified in Risen 3 (the panel opens).
  - Dead ends: one menu flag for both of Risen 3's menus in the HUD objects (the pause menu and the tabbed menu are
    different mechanisms; only the game mode covers both).
  - Not tested: Risen 3 dialogs (expected off: the game mode or a dialog camera), the GOG build, `winmm.dll` as the name;
    ELEX and ELEX II with this build (their code shapes and derived values checked offline; their code paths unchanged
    except where a Risen 3 alternative was added).
- 2026-11-25 **Genome: ELEX II (Steam) supported; the gyro's yaw now turns the heading after the game's turn; menus
  from the UI's state stack.** Tested in game (both games, Steam, DualSense through a USB adapter that shows it as a wired
  DualSense, Steam Input off, Gyro4All as `version.dll`): camera, aiming, stick + gyro together, menus; user: "everything
  works fine".
  - **ELEX II** (`ELEX2.exe`, time stamp 1652720224, D3D12, imports `VERSION.dll` and XInput 1.3 ordinals 2/3/8): the
    same classes as ELEX (`gCCameraAdmin`, `gCCameraTargetMovement`, `gCCharacterMovement2_PS`, `eCCameraBase`,
    `CProcessor@gCCameraAdmin`; no `eCEntityProxy` RTTI). None of ELEX's signatures match, so each finder now has a list
    of code shapes (`kFrameShapes`, `kTurnShapes`, `kAngleShapes`, two property set call orders, two processor slot 2
    shapes), each unique in its exe (checked offline on both exes). ELEX II's layout, all read from code:
    - frame builder `ELEX2.exe+0x4A20E5`: `lea rcx,[rbx+0x1E8]`; five movaps; call state getter `0x7A53C0` (`lea rax,
      [rcx+0x158]; ret`); `lea rcx,[rbp-x]; mov rdi,rax; movss xmm1,[rax+0xFC]` (pitch) `mulss [deg2rad]`; call;
      `movss xmm6,[rdi+0xE0]` (yaw offset). Admin pitch +0x43C, yaw offset +0x420 (the yaw = pitch - 4 check of ELEX
      doesn't hold: dropped).
    - camera target: admin +0x80 (ELEX +0x78), read from its store just before the frame builder (`cmp rdi,[rbx+0x80];
      je; mov [rbx+0x80],rdi`; ELEX `cmp rbx,[rdi+0x78]; je; mov [rdi+0x78],rbx`), no longer a fixed offset.
    - camera target slot 2 `0x4A0FD0`: proxy +8; `call 0x312600` (GetEntity, not virtual: `mov rax,[rcx]; test; je;
      mov rax,[rax]; ret`: handle at proxy +0); `mov edx,0x66; mov rcx,rax; mov r8,[rax]; call [r8+0x110]` (the
      entity's GetPropertySet at vtable +0x110, tables +0x30/+0x38 as in ELEX). ELEX calls its GetEntity directly too
      (`0x2005C0`, a thunk `mov rax,[rcx]; jmp [rax+8]`, followed to eCEntityProxy's slot 1).
    - turn function `ELEX2.exe+0x5F5790` (prologue `mov r11,rsp; mov [r11+0x18],rbx; push rbp/rsi/rdi; ...; mov rsi,
      [rcx+0x48]; movaps xmm8,xmm2; mov rbx,rdx; mov rdi,rcx`): heading at movement object +8 (`lea rcx,[rsi+8]`
      before the rotation call `0x839DE0`), turn struct turn +0x20, remaining +0x1C, factor +0x24 (same as ELEX). Called
      from job threads, not the main thread.
    - angle function `ELEX2.exe+0x5E00D0` (same algorithm, `minss/maxss` clamp, tail-jumps to acosf), found by its call
      in the movement job `0x5F4790` right after the heading's copy (`add rax,8` checked against the heading offset).
      The spurious turn exists in ELEX II too: synthetic tremor 0.51 deg/s with the filter off, 0.07 with it on.
    - camera update: `CProcessor@gCCameraAdmin` slot 2 `0x4A1700` no longer is the callback but schedules it (`mov
      rax,[rdx]; mov r9,rdx; mov r8,rcx; lea rdx,[callback 0x1011C0]; mov rcx,r9; jmp [rax+8]`); the callback has
      ELEX's shape (`mov rcx,[rcx+0x18]; test; jne thunk 0x1018A0: jmp [rax+0x140]`): update slot 40 (ELEX 37). Admin
      static `ELEX2.exe+0x1AC2500`, owner at +0x30 as in ELEX.
    - camera names: `cam_game_alt` in third person **and** while aiming (no `cam_ranged`): one view. FOV: the render
      camera (static `eCCameraBase` `ELEX2.exe+0x1AA84A0`, +0xCC/+0x64 as in ELEX) stays 65 degrees while aiming; the
      visible "zoom" is the camera moving closer, nothing for zoom compensation. The game's render camera getter
      (`0x3B1B00`, ELEX `0x272F20`: `mov rax,[rcx+0x468]; test; cmovne rcx,rax; mov rax,rcx; ret`) can return an
      override at +0x468; live it pointed at the static camera itself.
    - aim signals seen (not used, two aim rounds): movement object +0x8D byte 0 -> 1, +0x160/+0x174/+0x260 0 -> 1.0;
      camera admin +0x324/+0x32C 50 -> 100, +0x3F8/+0x3FC 0 -> -62/-20; `gCPlayerControlsAdmin` (static
      `ELEX2.exe+0x1AC6980`) +0x68/+0x6C 0.06 -> 0.03 (the game halves its stick speed while aiming).
  - **Yaw route changed (both games):** the queued gyro yaw now turns the heading right after the original turn function
    returns, in the same call (`turn_heading`), instead of being added to the turn struct's turn (and, factor >= 0, its
    remaining turn). Why: the function's clamp (`if factor >= 0 and turn has remaining's sign and |turn| >= |remaining|:
    turn = min(|remaining x factor|, |turn|)`). ELEX II's factor is 10 in normal play; with the stick held (turn
    1.375 deg/frame, remaining 0) the old route made remaining = the gyro's yaw, so every frame with a same-signed yaw
    was cut to 10 x yaw (~0.3 deg): the stick turn alternated 1.4/0.3 deg a frame (stutter, even with the controller
    on the desk), and the gyro's own yaw was cancelled while the stick turned (stick + gyro right 50.8 deg/s, stick +
    gyro left 51.1). Per-frame trace and synthetic stick (test build) before/after: sd 0.55 -> 0.002 deg/frame, gyro
    +-0.03 deg/frame exactly added. ELEX regression with the same test: stick + gyro smooth (sd 0.002), aiming
    `cam_ranged` follows the synthetic gyro at 1.68-1.80 of 1.80 deg/s, spurious filter 0.48 -> 0.00 deg/s.
  - **Menus from the UI's state stack (both games):** static `gCUIModule` (found by vtable in the exe's data; ELEX II
    `0x1AE1E80`) -> `gCUISystem` (+0x70, found by its class) -> array of `gCUIState*` +0x10, count +0x18 (found as the
    first array of `gCUIState`), name char* at state +0x10. Gameplay `Game`; on top: `PauseMenu`, `GameMenu` (ELEX II's
    inventory/map/skills tabs), `QuickSlotWheel` (ELEX II's weapon wheel), `GameWorld` (ELEX's inventory). The gyro is
    off when anything is on top of `Game` (only when the bottom state is named `Game`); ELEX II keeps `cam_game_alt` and
    the camera update running behind its menus, so the camera couldn't tell (the user's first ELEX II test: gyro moved
    the camera in the menu and the weapon wheel, where pitch also lagged). Nothing in the exe's `.data` separated the
    menus (snapshot diff); the stack is on the heap.
  - Dead ends: the yaw through the turn struct (above); ELEX II's LT is the jetpack, not aim (the first synthetic "aim"
    test flew; the jetpack turns smoothly with the stick, sd 0.08); a whole-`.data` snapshot diff for menus (nothing).
  - Not tested: ELEX II dialogs (expected off: a UI state or a dialog camera), the GOG builds, `winmm.dll` as the name.
- 2026-11-25 **Genome: the layout read from the game's code instead of fixed offsets (for other builds and ELEX 2).**
  Each offset comes from an instruction in code found by class (RTTI vtable) or a short signature, with a cross-check;
  what a build doesn't give turns only its feature off, logged (`genome: layout from code: ...; not found: ...`).
  Sources: camera frame builder `ELEX.exe+0x312DBE` (`lea rcx,[rdi+0x1C0]`; call state getter `0x564E50` = `lea rax,
  [rcx+0x170]; ret`; `movss xmm7,[rax+0x70]` pitch; after `call cosf`, `movss xmm7,[rbx+0x6C]` yaw; check yaw = pitch -
  4); turn function `0x414B70` (signature now wildcards `mov r14,[rcx+0x48]`; `movss xmm7,[rbx+0x20]` ... `comiss xmm6,
  [rbx+0x24]` turn/factor, `movss xmm7,[rbx+0x1C]; ucomiss; je` remaining, `lea rcx,[r14+0xC]` heading; checks
  remaining = turn - 4, factor = turn + 4); `gCCameraTargetMovement` vtable slot 2 (`lea rdi,[rcx+8]` proxy; `mov edx,
  0x66 ... call [r8+0xF0]` property set type and getter slot); `eCEntityProxy` slot 1 (`mov rax,[rcx+8]` handle); the
  live entity's own property set getter (`mov r8,[rcx+0x30]` ... `mov rax,[rcx+0x38]`, read once per entity vtable);
  `CProcessor@gCCameraAdmin` slot 2 -> thunk `0x5C070` (`jmp [rax+0x128]`: update slot 37). Pitch is also only written
  while it reads within +-90. Still fixed (checked before use): admin `+0x30` (processor owner), `+0x78` (camera
  target, by vtable), render camera FOV `+0xCC`/`+0x64` (cot check). Every pattern matched once in the 2018 Steam exe
  and gave the old values (offline and in the game's log); user-tested in game, DualSense via the USB adapter, Steam
  Input off: works as before.

- 2026-11-26 **The Gyro4All settings window is translated into GyroLib's six panel languages (en, fr, de, es, it,
  pt) and follows GyroLib's choice.** `settings_ui::draw` (owner thread, every renderer including DX12, where
  `api_frame` builds the frame and `dx12_present` only renders) reads `gl_get_language(ctx)` once per frame, so a switch
  in GyroLib's language combo shows on the next frame and the choice persists through `gyrolib.ini`; no setting of our
  own, no ABI change. `gl_text` serves only GyroLib's keys, so the texts live in `src/panel/settings_text.hpp`: one row
  per text with the six languages side by side, a `static_assert` refuses a missing row or an empty translation.
  Terms follow GyroLib's `localization/*.json` ("Adapt to Zoom" = its `ZoomCompensation` name per language). INI keys
  and values, button names (GyroLib doesn't translate them either) and the F10 tab names (`ADS`, `ALT_ADS`, `OTHER`,
  `Exploration`: registered in English by Gyro4All) stay English. Widgets get language-independent IDs
  (`"<text>###<key>"`). Only Latin-1 characters: ASCII quotes instead of curly German ones, which the panel's default
  vector font may lack. Built x64 and x86; not yet checked in game (layout of the longer German/Portuguese rows).
- 2026-11-24 **Genome engine module (`src/engines/genome/`): ELEX (Steam, `system\ELEX.exe`, time stamp 1521487194,
  image 0x1843000). User-tested with a DualSense through a USB adapter that presents it as a wired DualSense, Steam
  Input off (XInput translation) and on: camera, aiming (bow, gun, flamethrower), no drift; installed as `version.dll`.**
  - Static triage: x64, no DRM wrapper, MSVC RTTI kept (~3,500 classes), engine linked into the exe. Imports
    `VERSION.dll` (and `binkw64`/`fmod64`/`iggy_w64` import `winmm.dll`, so `winmm.dll` should load too: untested).
    `XINPUT1_3` by ordinal: 2 (`XInputGetState`), 3 (`XInputSetState`), 8 (`XInputGetKeystroke`). Config
    `data\ini\ConfigDefault.xml` (`Camera AziSpeedScale/ElevSpeedScale`, `Relax*`, `FoV=85`).
  - Camera: static `gCCameraAdmin` at `ELEX.exe+0x12ED600` (ctor `0x30A1C0`, called from the static initializer
    `0xA75330`; found at run time by its vtable `+0xBAD528` in `.data`, checked by `+0x30` = itself). Per-frame update:
    vtable slot 37 (`0x30EEB0`, `void(admin*)`, main thread, called by its `CProcessor`); hooked to see pauses (it stops
    in the pause menu and while loading). `+0x1C0` camera name (`cam_normal`, `cam_ranged`, `cam_ranged_dist`
    (flamethrower), `cam_ui_world` (inventory), `cam_dialog_npc_1_dist8`); camera state at `+0x330` (getter `0x564E50` on
    `+0x1C0`): `+0x350` yaw-only base frame (copied every frame from the heading; writes undone), `+0x39C` yaw offset
    (degrees, game keeps 0; a write is kept and turns the view, not used), `+0x3A0` pitch (degrees, + down: the pitch
    source, written directly). View = base x yaw offset x pitch (`0x312DE9..0x31302F`), eased (~0.3 s).
  - Heading: camera target `+0x78` (static `gCCameraTargetMovement` `ELEX.exe+0xDE3708`, vtable `+0xBAD4A0`, slot 2
    `0x309F50`) -> entity (`[[target+0x10]]`, `eCDynamicEntity`) -> property set 0x66 (`[entity+0x30]` byte table at
    `type+1`, `[entity+0x38]` array) = `gCCharacterMovement2_PS` -> `[+0x48]` object D -> `D+0xC` horizontal unit
    heading (base frame forward via `0x411070` -> `0x5F0E10`). Heading = atan2(x, z), + = right.
  - How the game turns it: movement job `0x413D80` (worker thread, reached by a jump from a job dispatcher at
    `0x413D52`) calls `0x413720` -> `0x413000(PS, move input global +0x12D9034, turn input float global +0x12D9028
    (degrees), info)`: wanted heading T = heading x rot(turn input); the job stores angle(heading, T) (`0x72DE0`:
    normalize both, dot clamped, `acosf`; sign from a 2D cross product, 0 taken as +) at `D+0x118`, the body's
    remaining turn at `D+0x114`, factor `D+0x11C` (-1; +1 while aiming). Main thread: `0x414150` -> `0x414B70(PS,
    D+0xF8, dt)` rotates the entity by the remaining turn and the heading by the turn (`0x5F10F0`/`0x5F13D0`), with a
    clamp when factor >= 0: at most the remaining turn. Watched with the right stick: the stick drives the turn, the
    yaw offset stays 0.
  - Final route: `0x414B70` hooked (first-bytes signature), gyro yaw added to `D+0x118` (and to `D+0x114` when the factor
    is >= 0, else aiming was clamped to the body's lag: "sensitivity fine for under a second, then very low"). Pitch
    written to `+0x3A0`. Stick fallback off while that route runs (`view_angles` false: the turn shows a frame later,
    the fallback took every turn for an undone write and drove the right stick: jumpy camera).
  - **The drift (game bug):** with no turn input T equals the heading bit for bit, yet `acosf(dot)` of the normalized
    pair can give 0.000345 rad (dot one ulp under 1), signed + (cross exactly 0). Vanilla rests where the dot rounds to
    1; every gyro turn lands on a new heading, a third of which make that spurious turn next frame: creep right
    0.4-1 deg/s with the gyro on (also with the pad on the desk, any GyroLib noise). Fix: a positive turn equal to
    `0x72DE0(heading, heading)` (the game's own function, found by its call in the job) is dropped. Automated A/B with
    synthetic tremor (a temporary `GenomeTestNoise` switch, removed): 0.90 deg/s off, 0.00-0.03 on.
  - FOV: static render cameras `eCCameraBase` (`ELEX.exe+0x12C2970`, `+0x12C2AE8`, `+0x12C2C60`, alike): `+0xCC`
    vertical FOV in radians (60 deg, 45 aiming a bow), `+0x64` = cot(FOV/2). Reported for *Adapt to Zoom*; reference =
    the third-person FOV once steady 0.5 s (the game eases back after aiming), or `ZoomReferenceFOV=`.
  - Dead ends: direct heading writes (kept, but the movement job races them: lag and ~0.6 deg/s creep); the yaw
    added to `0x413000`'s turn-input argument (`0x413720` runs from five callers a frame and the first, not the job's,
    took it: no yaw at all); a yaw "step" (holding back yaw under 20-100 millidegrees) cut the creep but quantizes the
    gyro; the right-stick rest offset (dead zone `eCWinGamePadInput+0x350` = 0.265, offset 0.056: not it); mouse input
    (a Raw Input listener saw none). `guided.py` lost its first run: the comparison took 3 min while the user moved;
    a patched copy took pose 2's snapshot at once and used `--ref` = the admin's camera forward.
- 2026-11-24 **Core: `XInputGetKeystroke` translated (`xinput.cpp`).** ELEX reads every button with it (ordinal 8) and
  only the sticks with `XInputGetState`: with the DualSense shown as XInput the sticks worked and no button did.
  Hooked by name and by ordinal 8 (`xinput1_3`/`xinput1_4`; not in `xinput9_1_0`), inline on `xinput1_3` for protected
  exes. Our slot: key events from the translated state's changes (14 buttons, triggers past 30, 8-way stick
  directions past XInput's dead zones), repeat after 400 ms every 100 ms for the key pressed last; `XUSER_INDEX_ANY`
  then falls through to real pads; real pads' events dropped while GyroLib's panel has the controller. User-verified in
  ELEX (Steam Input off).

- 2026-11-26 **Alien: Isolation (`AI.exe`): Cathode engine detected; module `engines/cathode/` (x86), no camera hook
  yet.** Static triage: x86 (machine 0x14c), large-address-aware, PE timestamp 1424169373 (2015-02-17), plain sections
  `.text/.rdata/.data/.rsrc/.reloc` (no protector section), 1075 `...\BUILD\game\source\CATHODE\<file>.cpp` build-path
  strings (e.g. `camera_entities.cpp`, `display_entities.cpp`, `activity_entities.cpp`), and
  `data\ENV\%s\DEV\cathode_memdump_%X.txt`. Data layout: `DATA\ENGINE_SETTINGS.XML` ("hierarchical settings exposed by
  the engine"), `DATA\ENV\GLOBAL`, `DATA\ENV\PRODUCTION\<level>` (e.g. `BSP_TORRENS`, the exe opens
  `%sCOMMANDS.PAK` and `%s\MATERIAL_MAPPINGS.PAK` per level). Detection = `ENGINE_SETTINGS.XML` + `ENV\PRODUCTION` in
  `DATA\` next to the exe (folder checks only). First run in generic mode (before the module): D3D11 swapchain (panel
  renders, feature level 11.0), XInput1_3 imported (`XInputGetState` ordinal 2 patched), DInput8 imported later, the game
  opens the DualSense over HID itself (vendor 1356), the main thread pumps `PeekMessageW` (about 1650 calls per 10 s),
  Present called from `AI.exe+0x623F48`. The module reports `no_camera` (the gyro as
  right-stick input) until the camera is found: next step `tools/camtrace/guided.py` (the name `camera_entities.cpp`
  suggests Cathode camera entities own the view).
- 2026-11-26 **Alien: Isolation: the view's source found and write-tested: the "Follow" camera controller's angles.**
  Tested with the user in gameplay (first-person), game in front, read and written from outside (camtrace), no
  Gyro4All writes. Route:
  - `guided.py` on the whole memory picked a wrong reference first (heap blocks 0x100 apart that jump to exact
    values like 90/45: GPU constant-buffer slots, not the view; result only noise). `--exe-only` gave a good one:
    `exe+0x1365da0` (forward unit vector, Y up, yaw = atan2(x, z), pitch = asin(y)), with render matrix copies at
    `exe+0x1357e40..`, `exe+0x15d1000..` and a yaw-only block `exe+0x17f9b10` (forward, then the eye position: likely
    the audio listener). Then `guided.py --ref exe+0x1365da0` on the heap: yaw angle copies (radians) and camera
    quaternions; all write tests undone within a frame (copies).
  - `bp` (cdb, x86 context; camtrace's bp now uses `$ip`/`$csp` and parses 32-bit registers) on the radians yaw copy:
    written at `AI+0x3561b` as `func_4332e0([obj+0x1d8] + 0x2c)` (`obj+0x204`, pitch `+0x208` via `+0x1dc`). The
    record there is a camera object (vtable `exe+0xdc64f8`) holding three camera states 0x28 apart (`+0x04` current,
    `+0x2c`, `+0x54` previous): quaternion (x, y, z, w), eye position, **vertical FOV in degrees** (47 at the time),
    near 0.05, far 1000. Its `+0x2c` state is filled each frame by `0x429a20`: active controller from `0x4293b0`,
    then `0x42e5f0` (controller output), then the modifiers (`0x42ada0`), then copied to `+0x04`. Writing a rotated
    quaternion into all three states: undone (rebuilt every frame).
  - The controller (`esi` at `0x42e5f9`): vtable `exe+0xdc65f0`, name string "Follow" at `+0x38`, target camera
    pointer at `+0x34`, its own state copy at `+0x0c`. `0x42e5f0` builds the view with sin/cos of angles from
    `0x429de0`/`0x429f10` and a look-at (`0x428b70`); `0x42e040` updates the angles: **`+0x1fc` yaw and `+0x200`
    pitch, smoothed toward the targets `+0x204`/`+0x208`**, the stick input added at `0x42e36e`/`0x42e3a8`, wrapped
    with `fmod` (`0xa6e08a`).
  - **Write test, kept and the view followed:** `+0x1fc` and `+0x204` += 0.35: view yaw 172.17 -> -124.83 (+63 deg:
    yaw in half-turns, 1.0 = 180 deg; adding turns the forward vector's atan2(x, z) up). `+0x200` and `+0x208` +=
    0.05: view pitch -14.49 -> -18.99 (pitch in quarter-turns, 1.0 = 90 deg, growing looks down). Absolute view yaw =
    180 * `[+0x1fc]` + degrees(`[+0x20c]`) (2.356 rad = 135 deg at the time, a base heading). Floats at `+0xb4`/`+0xb8`
    = -0.85/0.85 (likely the pitch limits, +-76.5 deg) and `+0xac`/`+0xb0` = 1/-1.
  - No static pointer path to the controller (`ptrs`: 5 heap pointers, none held from the exe's data): the module
    must find it by vtable (`exe+0xdc65f0`, check "Follow" at `+0x38`) with a heap scan, again after loads.
  - The camera's vertical FOV in degrees is at `[ctrl+0x34]+0x20` (the `+0x04` state's FOV); not used (no zoom
    compensation for this game).
- 2026-11-26 **Alien: Isolation: gyro turns the camera directly (`engines/cathode/`), tested in game by the user.**
  The module checks the exe's PE timestamp (0x54E3199D) and uses vtable `exe+0xDC65F0`; a background heap scan finds
  the Follow controllers (1 found, about 1.5 GB scanned in 141 ms); the active one is the controller whose `+0x0c`
  quaternion matches its camera's `+0x2c` one (|dot| > 0.99). `apply` adds yaw/180 to `+0x1fc`/`+0x204` (wrapped to
  (-1, 1]) and -pitch/90 to `+0x200`/`+0x208` (clamped to `+0xb4`/`+0xb8`). Log: "Follow camera controller ... drives
  the view", stick fallback off; during a load the controller briefly stopped matching (the gyro went to the stick
  fallback for ~2 s) and was picked up again. User: yaw and pitch both turn the right way, and after more play
  everything works as is (added to GAMES.md). No zoom compensation for this game: not useful there (user's call).
  Pad, connection and Steam Input state not reported.

- 2026-11-26 **Resident Evil 6 (Steam, `BH6.exe`): static triage and first live read; generic mode (stick fallback)
  runs, no engine module yet.** x86, image base 0x400000, no ASLR, D3D9 (`Direct3DCreate9`), XInput 1.3 through the
  delay-load table, DirectInput 8, `steam_api.dll`; no Themida, WinLicense or Denuvo strings (not proof of no packer:
  the sections are plain `.text/.rdata/.data/.rsrc`). `Engine=` detection says none (`mt_engine.cpp` matches only
  `re5dx9.exe`).
  - Same MtDTI scheme as RE5: vtable slot 4 is `mov eax, dti; ret`, name at dti+4, parent at dti+0x10. DTIs are
    registered by `push size; push parent; push "name"; mov ecx, dti; call 0xe67920`-style stubs (sPlayer's DTI at
    VA 0x17d0470, object size 0x4190; uCameraCtrl's at 0x17d26f0, size 0x4b70).
  - Singleton pointers (exe+RVA): sPlayer +0x13d0468, sPad +0x146e8e8, sBioCamera (< sCamera) +0x146e23c (its +0x34
    is the first player's uCameraCtrl), sKeyboard +0x146e94c, sMouse +0x146e974, sCutscene +0x13cf344.
  - sPlayer +0x24 = Leon (uPl00LeonAsia < uPl00Leon < uPlPlayer < uPlayer < ... < uCoord), +0x28 = Helena, as in RE5.
    Player +0x3324 = uCameraCtrl (RE5: +0x1040), +0x4e50 = uPlIntel (RE5: +0x2d64), +0x4de8 = rCameraQFPS resource.
  - uCameraCtrl: +0x1b0/+0x1b4/+0x1b8 = uCameraQFPS (as RE5's +0x1b0), +0x80 = the owner player, +0x4c = FOV (37 in
    free look), +0x48 = aspect 1.7778, eye +0x50, up +0x60, target +0x70 (RE5's eye +0x30, target +0x50, FOV +0x24:
    the block moved by 0x20 or 0x28). +0x18 = uEventMotionCamera, +0x1c = Helena's uCameraCtrl.
  - The pad index byte (RE5 player+0x2db1) was not found by a Leon-vs-Helena diff: Helena's candidate bytes read 0xff
    in 32-bit words, not a single byte; needs a second look. Later in the same session +0x1b0 read 0 (camera handed
    to something else, probably a menu or cutscene).
  - sPlayer's slots depend on the campaign: Ada's campaign left +0x24/+0x28 empty and held Ada (uPl06AdaA) at +0x3c
    (and +0x3df4). The player is therefore taken from the camera: sBioCamera +0x34 -> uCameraCtrl -> +0x80.
  - **The view is the uCameraQFPS's** (guided recording, Ada, right stick only; then write tests, user watching):
    +0x294 = yaw in radians (-pi..pi; the view's atan2(x, z) equals it within 1 degree), +0x290 = pitch blend -1..1
    (+ up); +0x29c and +0x298 are copies the game rewrites (writes to them did nothing). Writes to +0x294 (+0.5 rad:
    the view turned 28.6 degrees) and +0x290 (+0.5: -1.7 -> 13.8 degrees) are kept, in free look and while aiming
    (+0.3 rad turned 17.2; blend +0.3 and -0.6 moved the pitch to 8.9 and -25.2). Aiming: QFPS +0x2cc = 1 (and +0x2dc
    = 2). Pitch vs blend on still frames, quadratic: free look -2.71 b^2 + 30.5 b + 1.52 (rms 0.07 degrees, -31.7 to
    29.3), aiming -5.35 b^2 + 59.15 b + 4.62 (rms 0.56, -60.3 to 58.5). FOV uCameraCtrl +0x4c: 37 free, 33 aiming.
    The player's +0x40 is not a quaternion here (NaN).
  - New engine class `src/engines/mtFramework/re6_engine.cpp` (`Engine=MTFrameworkRE6`, detects `BH6.exe`); the
    MtDTI helpers moved to `mt_dti.hpp`. Every camera other than the uCameraQFPS (cutscenes, scopes, vehicles) leaves
    the gyro to the stick fallback. Only the first viewport is read.
  - First in-game test (user; Helena, then Leon): the module found the player and the uCameraQFPS, yaw and pitch
    written in free look and aiming, zoom 37 -> 33 (x0.98). A rifle's scope switched the uCameraCtrl to a
    uCameraCallback (stick fallback). Scope recording + write tests: the uCameraCallback's +0x1b8 is a uCameraWep00,
    and the uCameraCtrl's +0x1b8 keeps the uCameraQFPS, whose +0x294/+0x290 still hold the view (yaw within 0.35
    degrees; pitch 58.49 b + 1.75, 0.14 rms over -0.29..-0.19; FOV 6.4; +0x2cc = 1). Writes kept: +0.1 rad turned the
    scope, blend +0.15 / -0.3 moved -13.9 -> -5.6 -> -25.4 degrees. The module now writes that uCameraQFPS through a
    scope (aim curve).
  - Helicopter (Ada's campaign; `StickFallback=0` in the user's ini, so the gyro did nothing there): the uCameraCtrl
    runs a uCameraCallback whose +0x1b8 is the aircraft, uSm5060 < uSmPlHarrier < uSmPlAircraft < ... < uCoord. Two
    modes: a free camera, and L2 = first-person machine gun where only an on-screen crosshair moves (like Stellar
    Blade's cover minigame, `ScreenPoint=`; not yet recorded). Free camera: the yaw is the aircraft's own rotation,
    uCoord quaternion at +0x60 (position +0x50; RE6's uCoord, not RE5's +0x40); a write of +15 degrees about the
    vertical was kept and the view turned 14.2, then back. The view's pitch equals uSm5060 +0x3558 (radians) exactly,
    but it is a copy: writes were undone within 50 ms. The pitch's source is not found yet (candidates: the action
    cSmPlHarrierAct_Drive at +0xf6c, the guns uWp1357/uWp1359 at +0x4124.., uIdHarrier at +0x451c). Not in the module.
  - Second recording (aircraft 0x8000 bytes, its twin at +0x18, the callback, the action, the four guns, both
    uIdHarrier): only +0x3558 (and a derived +0x4174) follows the pitch. Static read: +0x3558/+0x355c are written by
    BH6.exe+0xb74638 (function 0xb73b30: [aircraft+0x30a4] = the player, its +0x3324 = uCameraCtrl, vfunc +0x48 = the
    camera's matrix, inverted, pitch and yaw extracted by 0xe4e4c0 / 0xe4fbc0) and +0xbaa004 (function 0xba9aa0, from
    a matrix returned by vfunc +0x50). So +0x3558 is the camera's own pitch read back: the source is in the camera
    path. Next: WriteWatch (`WriteWatch=on` at start) on the uCameraCtrl's target y (+0x74) in the helicopter, and
    follow the writes back.
  - Not needed: a wider recording (whole uCameraCtrl 0x4b70, callback 0x3000, player, uPlIntel) showed the aircraft's
    own matrix (+0x90/+0xa4/+0xd0/+0xe4) following the pitch: the helicopter pitches itself. Write test of the
    quaternion rotated about its own x axis: +10 -> view -9.9, -20 -> +20.6, +10 -> -10.0, all kept. The nose pitch
    (local +z) spans exactly -30..30 (the game's clamp); view pitch = nose pitch - 12 (sd 0.39), view yaw = nose
    heading - 3.5 (sd 1.0); the aircraft also rolls (up.x +-0.5). The module now writes the helicopter's quaternion
    (world yaw, local pitch, clamped to +-30), with no zoom compensation there (its FOV goes 50 -> 20). The L2
    machine-gun mode (a crosshair moving on screen) is not told apart yet: it gets the same writes.
  - L2 machine gun recorded (crosshair left/right, then up/down, then released): L2 zooms the uCameraCtrl FOV (+0x4c)
    50 -> 20 and changes the aircraft's +0x3710/+0x3718 (5 -> 21, 59 -> 132; integers, probably a mode); up/down
    still pitched the aircraft (view -43..17, +0x3558 following), left/right still turned it (view yaw 80..110). The
    crosshair's own screen position was not found among the recorded floats. The module now adds zoom compensation in
    the helicopter (current FOV against the widest seen since the helicopter took the view).
  - In-game test of that build (user, DualSense shown as XInput controller 0; connection and Steam Input state not
    stated): the helicopter works in both modes (the user: "perfect"; turning the aircraft in the L2 mode is fine, no
    separate crosshair needed), and the rifle's scope works with yaw, pitch and zoom compensation. Still untested:
    split screen, the pitch curves with characters other than Ada, and whether the turn direction was checked in free
    look (not reported as wrong).
  - Aim only (as RE5, after a player's report there that fast free turns of the character's camera break some of the
    game's mechanics): the gyro turns the view only while aiming (L2, `+0x2cc = 1`), through a scope and in the
    helicopter (both its modes, a vehicle like RE5's mounted gun), which is the one view, view 1 "Aim only" (the
    Default view is gone). Free look, cutscenes, events, other cameras and no camera found have no gameplay view: the
    gyro rests (no stick fallback any more). The free-look pitch curve is no longer used. Builds and unit tests pass;
    not yet tested in game. Unlike RE5 there is no action (event) gate: RE6's cutscenes ran other cameras in the
    tests above; whether a QTE keeps the uCameraQFPS with `+0x2cc = 1` is not checked.
    In game (user, DualSense, with and without Steam Input): works.
  - A player's report (Steam Controller 2026, logs with and without Steam Input, Gyro4All 1.13.0): "the gyro is taking
    the right stick camera as a source". Both logs show `view=default (no gameplay camera: gyro as right stick)` for the
    whole session and never the `mt: sBioCamera at ...` line, so the slot at `exe+0x146e23c` read 0 all along: the
    module fell back to the stick. Their BH6.exe is another build: PeekMessageW is called from `BH6.exe+0xB2EF8E`
    (ours `+0xB3555E`, PE timestamp 2018-01-09, Steam build 10112070). In our build sBioCamera's MtDTI is registered
    at `0x17c3164` (parent pushed `0x186e260`), getDTI at `0x4fa560`, its one vtable `0x151a394`, and code reads the
    slot as `mov eax, [slot]; mov eax, [eax+0x34]` (`0x470d87`). Fix: while the slot holds no sCamera, the module
    searches the exe's data (every 5 s at most) for a dword pointing to a heap object whose vtable is in the exe and
    whose MtDTI class is `sBioCamera`, and uses it as the slot (logged). The other offsets (`+0x34`, `+0x80`,
    `+0x1b0`, `+0x290`, ...) are still this build's, checked by class name: if they moved too, that build finds no
    camera and the gyro rests. Builds; the search is not yet run in game.

- 2026-11-24 **x86 (32-bit) build of Gyro4All and GyroLib; builds, unit tests and a 32-bit smoke test pass, not yet
  tested in a game.** Same version and features as x64; the zip is `Gyro4All-v<version>-x86.zip`.
  - **GyroLib x86** (`tools/build-gyrolib-x86.sh`, into `third_party/GyroLib-<ver>/sdk/...-windows-x86`; GyroLib ships x64
    only). Source: tag `v1.4.0` cloned into `third_party/GyroLib-1.4.0/src`, checked against the x64 SDK's
    `BUILD_INFO.txt` commit `32fb2f169f07a207c366f1c6cb6e0d714bc7e53a`. There is no `sdl-changes` folder in the repo:
    the install step names it so; the sources are `third_party/patches/` and `third_party/SDL/`. GyroLib's
    `tools/build_sdl.ps1` builds SDL3 **3.4.16** (official tarball, SHA256 `7322236C...CF77C68`) with four patches:
    `SDL3-steam-touchpads-upstream.patch` (upstream backport: real left/right touchpad contacts of the 2015 Steam
    Controller), `SDL_hidapi_steam.c.origins.patch` and `SDL_hidapi_steam_triton.c.origins.patch` (physical-origin
    metadata for the Steam and Triton drivers, `gyrolib.controls.*` properties), `SDL3-window-mouse-filter.patch` (per-window
    raw-mouse and message filter, GyroLib's mouse bridge), plus headers `gyrolib_controls.h` and `gyrolib_mouse.h`.
    None touch DualSense/DS4 sensors or Bluetooth, but the official SDL3 x86 lacks the mouse filter and the origins, so
    the script builds the same tarball with the same patches (read from `build_sdl.ps1`), `-A Win32`. All four are
    architecture-neutral (pointers cast through `uintptr_t`, `SDLCALL` callbacks).
  - GyroLib options as its x64 SDK: `GL_SINGLE_DLL`, `GL_BUILD_SDL`, `GL_BUILD_PANEL` **and** `GL_BUILD_OVERLAY` on. No
    32-bit game is DX12, but `gl_overlay_create` is also the Steam Input mouse bridge of the gyro4all.dll panel
    (`overlay.cpp`, `attach_bridge`, every non-DX12 game); with the overlay off that row would be missing. Result: the
    x86 `gyrolib.dll` exports the same 158 names as x64 (only C++ mangling of pointer types differs).
  - Two GyroLib fixes for Win32, ours (`tools/gyrolib-x86/gyrolib-x86.patch`, applied to the clone): the SDL loader's
    `/INCLUDE:gyrolib_sdl_loader_anchor` needs x86's leading underscore (every SDL test failed to link with
    `LNK2001 gyrolib_sdl_loader_anchor`); and the Steam Input bridge (`steam_runtime.cpp`) was compiled only under
    `_WIN64` (x86: stubs returning NULL), now `steam_api.dll` on x86 (same flat `__cdecl` exports), its test fixture
    too. Candidates to report upstream.
  - Tests: 49 of 49 GyroLib tests pass on Win32 (incl. `steam_loaded_runtime`) except `runtime_three_file_distribution`,
    skipped without PowerShell 7 here (CI runners have it).
  - **Gyro4All x86** (`ARCH=x86` in `build-gyro4all.sh`, `test-gyro4all.sh`, `package-only-gyro4all.sh`;
    `deploy-gyro4all.sh` picks it from the exe's PE machine, `0x14c`). `src/CMakeLists.txt`: `GYRO4ALL_X86` from
    `CMAKE_SIZEOF_VOID_P`, MinHook with `hde32.c`, `/NODEFAULTLIB:MSVCRT` (GyroLib's `/MD` loader shim pulled
    `__except_handler4_common` from vcruntime), and only `engines/generic` (`engine_registry_x86.cpp`): every other engine
    module reads 64-bit layouts and joins the x86 list only once ported and tested. Generic = no camera, the default
    view with `no_camera` (blind stick fallback through the XInput translation), `sees_menus` false.
  - Core changes: **proxy** (`proxy.cpp`): the x64 forwarder (8 `INT_PTR` arguments) would corrupt the stack on x86
    (`__stdcall` pops 32 bytes whatever the real count); x86 uses one naked thunk per export (`mov eax, index; jmp`)
    that jumps to the system function with the caller's stack untouched; one export list for both
    (`GYRO4ALL_EXPORTS`). An export the system DLL lacks returns 0 / `ERROR_PROC_NOT_FOUND` without popping its arguments
    (count unknown; nobody imports a version.dll function from winmm.dll). PE and IAT code generic
    (`IMAGE_NT_HEADERS`, `IMAGE_THUNK_DATA`, `ULONG_PTR` slots) in `hooks.cpp`, `mem.cpp`, `deps.cpp`, `rtti.cpp`.
    `rtti.cpp`: x86 complete object locators have signature 0 and plain addresses (x64: 1 and RVAs). `mem.hpp`: user
    space ends at `0xFFFF0000` on x86 (large-address-aware exes under WOW64), pointer alignment 4. `writewatch.cpp`:
    x86 registers, xmm from the FXSAVE area, callers through the ebp chain. Steam Input's virtuals are `__thiscall` on
    x86 (`__fastcall` with an unused edx parameter), vtable slots `/ sizeof(void*)`, `steam_api.dll`. `overlay.cpp`'s
    jump decoder (log only) no longer copies 8 bytes into a 4-byte `uintptr_t` on x86. `deps.cpp` names the x86
    Redistributable.
  - Proof: x64 and x86 `gyro4all_tests` 1480 checks and the new `gyro4all_proxy_tests` 32 checks (a DLL from
    `proxy.cpp`+`proxy.def` alone, as winmm.dll and as version.dll, against the system DLLs: results, and on x86 the
    stack balance) pass; x64 and x86 `winmm.dll` export the same 197 undecorated names; no x86 build warnings. Smoke test:
    a 32-bit windowed exe that imports winmm.dll ran 8 s with the x86 zip: `engine: ... using Generic`, PeekMessageW
    hooked on the game thread, GyroLib ABI 1 / SDK 1.4.0 loaded, `gyro: SDL reader started`, overlay hooks, clean exit.
    No controller was connected, so the gyro itself is untested.
  - Not done: no game tested; the x86 zip ships the x64 profiles too (keyed by exe name, harmless); README/GAMES don't
    mention the x86 zip yet (until a game works). CI x86 steps added (`build.yml`, `nightly.yml`, `release.yml`), not yet
    run on GitHub. Next: a 32-bit game in generic mode (Resident Evil 5 chosen), then an engine module for it.
  - **Resident Evil 5 (Steam, `re5dx9.exe`, D3D9, SteamStub), first run (user, DualSense, Steam Input on):** the x86
    build loads and runs. The stub import table (no name tables) is detected as a protected exe by itself, so hooks go
    inline: `PeekMessageW` hooked on the game thread, GyroLib and SDL start, DualSense motion arrives (about 400
    samples/s), the gyro reaches the blind stick fallback. Steam Input on: `xinput: DualSense Wireless Controller not
    shown: Steam Input handles the controller`, the game reads Steam's virtual XInput pad (slot 0). The game's
    `steam_api.dll` (2009) has no Input exports, so GyroLib's Steam Input reader stays unavailable. **No F10 panel:** in
    inline mode `overlay::install` hooked only the System32 DXGI factory and returned before `panel_host::install`, which
    itself skipped D3D9 when inline (`perf: present: -`, no `panel: captured` line). Fix: inline mode now calls
    `panel_host::install`, which hooks the System32 `d3d9.dll`'s IDirect3D9 vtables (`CreateDevice`/`CreateDeviceEx`,
    shared by every object of that DLL) on a thread, before the game makes its device; a `d3d9.dll` wrapper next to the
    exe is loaded first, as for DXGI. Vulkan and OpenGL stay unhooked in protected exes. Second run: `panel: captured
    D3D9 device ... (CreateDevice)` and `panel: D3D9 Reset` through the hooks, still no panel: `overlay::attach` loads
    gyro4all.dll only for a target that has presented (`target_has_presented`, added for Alan Wake 2's unused D3D11
    swapchain), and only `dxgi_present` recorded that, so no D3D9 game (x64 too) got the panel since. Fix: the D3D9
    present hooks (`draw` in `panel_host.cpp`) record the device's presents. **Verified in game (user, DualSense, Steam
    Input off: the game opens the pad's HID itself, the WMI check sees `IG_`, DualSense shown as XInput controller 0):**
    `panel: D3D9 renderer ready`, F10 opens the panel, and the gyro turns the camera as right-stick input (blind stick
    fallback, defaults). Next: an MT Framework engine module for direct camera writes.
  - **RE5 camera search (yaw found, pitch not yet).** No C++ RTTI for game classes (only Havok's); MT Framework's own
    DTI: object vtable slot 4 is `getDTI` (`mov eax, <MtDTI>; ret`), MtDTI +4 name, +8 next sibling, +0xC first child,
    +0x10 parent (DTI tree walk, scratch scripts). Camera classes: `uCamera` > `uCameraBase` > `uCameraAnimation`,
    `uCameraCtrl`, `uCameraMotion`, `uCameraQFPS`, `uCameraVehicle`, `uCameraWep`, `uCameraCallback`; `uFreeCamera`,
    `uMotionCamera`; singletons `sCamera`, `sBioCamera`. `uPLCamera` is a light (`uPointLight` child), not the player's.
    Players: `uPl00ChrisNormal`, `uPl01ShebaNormal` (`uPlayer : uCharacter : uPawn : uWork : uBioModel : uModel :
    uCoord : cUnit`), one live object each; Sheva's +0xC points to Chris's. **Yaw: in RE5 the camera's turn turns the
    player; the player's `uCoord` quaternion at +0x40 (x, y, z, w; yaw only) is the source:** a +0.8 rad write was kept
    and Chris and the camera turned (user, in game). Its copies are rewritten every frame: the Euler vector at +0x13b0
    (radians; written at `re5dx9.exe+0x75892D` from `call 0x48a7f0`, which converts +0x40's quaternion; found with
    WriteWatch, 1247 hits, one writer) and copies at +0x13c0 and in other objects. The position is at +0x30. Guided
    search pitfalls: the biggest group of view copies was the player's joint matrices (no pitch), and `0x256bf600`-like
    copies are a ring of render buffers that goes stale; the frustum's near-plane normal next to the camera-mode objects
    was a usable view reference. camtrace: 32-bit thread stacks (WOW64 TEB at +0x2000), guided reference prefers copies
    pitched in both moves. Alt-tab back into exclusive fullscreen hung RE5 twice (main thread spinning in its own
    D3D9 event-query wait after Present, `re5dx9.exe+0x559a0`; no Gyro4All frame on any stack; once before any write):
    play windowed/borderless while testing. **Camera object (`uCameraCtrl`, one per character; +0x140 = its
    character):** +0x18 far, +0x1C near, +0x20 aspect, **+0x24 vertical FOV in degrees (45)**, +0x30 eye, +0x40 up,
    +0x50 target (the final view). Pitch trail (WriteWatch, one writer each): +0x50 <- +0x660 at `re5dx9.exe+0x4428A8`
    <- +0x3d0 (eye +0x3b0, up +0x3c0) at `re5dx9.exe+0x44276F`, which only adds the character's movement delta; before
    that `call 0x838720` (ecx = +0x380) transforms a local offset by the character's world matrix (+0xfe0, yaw only).
    More pitch dead ends (all rewritten within a frame, write tests): the mode's local eye (+0x270 of ctrl+0x380, never
    written while tilting) and local target (+0x260, rewritten at `re5dx9.exe+0x43FB56` as a smoothed back-projection of
    the world eye/target through the inverse character matrix: a feedback loop); the world target ctrl+0x3d0 rotated
    about the eye (+11.5 deg pulled back to 2.65 at once); `re5dx9.exe+0x43B0B7..0x43B2DE` only rescales and pushes the
    eye/target copies at ctrl+0x610 (collision). Chris's object: +0x2850 aim point (y follows pitch, 81.8 per deg) =
    +0x2830 origin + the +0x2840 offset (length 1500), rotated in place at `re5dx9.exe+0x768980` from stack values each
    frame; writing +0x2840's pitch is undone. Next: the rotation's inputs before `re5dx9.exe+0x768880` (its caller
    `re5dx9.exe+0x776BFC`), likely the aim pitch angle. Next: pitch (the camera's aim; no stored angle found yet in 0x10700000-
    0x108c0000), then the engine module.
  - **MT Framework module `src/engines/mtFramework/` (2026-11-24/25):** detects `re5dx9.exe`; player
    `[[exe+0xe340a4]+0x210]` checked as sBioMain/uPlayer each step. Yaw written into the uCoord quaternion (+0x40):
    tested by the user (DualSense, Steam Input off), first inverted, fixed (a positive quaternion angle turns left).
    The external sampler saw sBioMain+0x210 point at other units now and then (uOm084b, uInfiniteLight) from another
    thread; on the game thread between frames it stayed on Chris (no log churn). More pitch dead ends: the uPlIntel
    (Chris+0x2d64) angle +0x6e0 stays 0 (the aim rotation at `re5dx9.exe+0x76883b` turns by it: no pitch there);
    Chris+0x290c (stick-integrated, clamped +-1 by `[0x11b27b4]+0x448/0x44c`; copy +0x2908) belongs to a lock-on/aim
    branch: a write is kept but nothing moves, in free look and aiming.
  - **RE5 pitch found, by following the right stick forward (WriteWatch, no debugger).** The game's XInput call
    (`re5dx9.exe+0x37b72`, thunk to `XINPUT1_3!XInputGetState`) copies the state into its pad object (pad manager
    `[exe+0xe49c40]`, pads at +0x34 + i*0x2c0, the XInput one is slot 1: type byte +7 = 3, XInput index +0x10;
    `re5dx9.exe+0x38190` stores sThumbRX/RY as ints at +0x174/+0x178, LX/LY +0x17c/+0x180, buttons +0x15c).
    `WriteWatch=r:` on pad1+0x178 (heap): one reader, the getter `re5dx9.exe+0x399970` (stick Y of pad index), six
    callers; execute watches (4 s each, game in front) showed `re5dx9.exe+0x4456d2` running in free look (~120/s), in
    the camera function `re5dx9.exe+0x4454e0` (this = the camera). **Pitch: `uCameraQFPS +0x1d0`**, a float in -1..1
    (clamped there); while `+0x634` is set the stick adds into it (`re5dx9.exe+0x445c3a`), otherwise it is set to the
    stick's Y each frame. Path: Chris +0x1040 = his `uCameraCtrl` (+0x140 back to Chris), +0x1b0 the camera it runs
    (+0x1b4 the same). Write test +0.4: kept, the view tilted up and stayed (user). It is no angle: the camera blends
    three poses with it (`re5dx9.exe+0x446be9`; poses of 0x30 bytes, +0x00 target, +0x10 eye, +0x24 FOV): -1 the low
    one, 0 the middle, +1 the high, at +0x450/+0x420/+0x3f0 when +0x1b1 is 1, else +0x4e0/+0x4b0/+0x480. Sweep
    (writes -1, -0.5, 0, 0.5, 1): the uCameraCtrl view pitch (+0x50 target - +0x30 eye) was -29.8, -18.8, -6.6, 11.3,
    27.8 degrees, exactly the negated pitch of the blended poses' target - eye. The module now writes the pitch:
    `view_pitch(blend)` from the poses, the new blend solved by bisection, the limits at -1/+1 through `limit_turn`,
    `view_angles` for the stick fallback's follow check; another camera class or `+0x634` clear: the pitch as right
    stick. Not tested in game yet. Other camera modes (aiming, uCameraWep?) and zoom compensation (uCameraCtrl+0x24
    vertical FOV; the poses' +0x24 change with the blend) to do.
  - **RE5 free-look gyro tested; aiming found and written (2026-11-25).** User test (DualSense, gyro always on): yaw
    and pitch work in free look. With the gyro on only while L2 is held (`activation.trigger`), the pitch went to the
    stick the whole time: aiming clears `uCameraQFPS +0x634` exactly while L2 is held (Gyro4All's "GyroLib enables the
    gyro" lines are debounced 1 s, so they lag it). The camera function (`re5dx9.exe+0x4454e0`): with `+0x634` clear and
    the stick centred the blend decays to 0 (`re5dx9.exe+0x445aef`), so it is no place to write. **Aiming** (sampled
    read-only, 45 s): the camera switches to pose set 1 (`+0x1b1` = 1, poses at +0x3f0) and sets the blend to
    `-Chris+0x2dc8` each frame (`re5dx9.exe+0x4455cd`; the other branch, `-Chris+0x2908`, is taken when
    `re5dx9.exe+0x399af0` returns 0 for the pad, likely not a pad). `+0x2dc8` holds when the stick is released and is
    copied from the player's `uPlIntel` (Chris+0x2d64) `+0x6d8` at `re5dx9.exe+0x7607a9` (also `+0x2dc0`/`+0x2dc4`
    <- `+0x674`/`+0x678`, `+0x1954` <- `+0x670`). The aim is clamped to `+-sParameter+0x29c` (0.997; `sParameter` at
    `[exe+0xdb27b4]`, clamp at `re5dx9.exe+0x7879b2`). Aim view pitch from pose set 1: -50.1/-44.4/-6.2/41.2/48.1
    degrees at -0.997/-0.8/0/0.8/0.997, equal to the sampled `uCameraCtrl` view. Write tests while aiming: `+0x2dc8`
    undone within 0.1 s; **`uPlIntel+0x6d8` kept** (-0.8: view +41.2, +0.8: -44.4; user saw both); the quaternion yaw
    (+30 degrees) kept and the view followed. FOV `uCameraCtrl+0x24`: about 43 in free look, 33 to 36 aiming. The
    module now writes the aim's pitch while aiming (limit from sParameter), the blend in free look, and reports the
    FOV for zoom compensation (unzoomed = the FOV last seen out of the aim, or `ZoomReferenceFOV=`). Not tested in
    game yet.
  - **RE5 player slot: `sPlayer`, not `sBioMain+0x210`.** User test of the aim build (DualSense): gyro pitch and yaw
    work in free look and aiming, until a cutscene: after it `sBioMain+0x210` held Chris for one frame, then a
    `uBioShadow` for good (it is any unit's slot; earlier it also held uOm084b, uInfiniteLight, Sheva), so the gyro fell
    back to the stick. Chris's holders (scan of every pointer to him): `sPlayer` (static pointer `exe+0xdb27dc`) +0x24
    = Chris, +0x28 = Sheva, +0x3c `uBefPlayer`, +0x40 `uAftPlayer`. The module now takes the player from `sPlayer+0x24`.
    Tested (user, DualSense, about 19 minutes): gyro pitch and yaw in free look and aiming through many cutscenes
    (`uCameraCallback`, `uCameraAnimation`: the pitch goes to the stick while they run, the camera comes back after) and
    three area loads (a new Chris object each time, found again at once).
    Playing as Sheva (`uPl01ShebaCos4`, Chris `uPl00ChrisCos2` as AI): `sPlayer+0x24` is still Chris, so the gyro turned
    the AI's camera (yaw lost, pitch as stick). The pad's character has its pad index at `+0x2db1` (Sheva 1; the AI
    partner 0xff and `+0x2da8` = 1, the camera code's own test with `+0x2d9c` = pad manager `+0x614`): the module now
    takes the `sPlayer` player (+0x24 or +0x28) whose `+0x2db1` isn't 0xff. In game as Sheva (user, DualSense): the
    log finds Sheva and writes yaw and pitch in free look and aiming; the user reported only the scopes going to the
    stick.
    Split screen (Chris on keyboard and mouse, Sheva on the DualSense): both players have a pad index (Chris 0, Sheva 1;
    `+0x2da8` 0 on both), so the module took Chris: the gyro and Gyro4All's stick camera turned Chris while the pad's
    buttons drove Sheva. The game's pads (`sBioPad < sPad`, `[exe+0xe49c40]`): slot 0 type 0 (keyboard), slot 1 type
    3 (XInput), its XInput slot at pad `+0x10` (0, the slot Gyro4All shows the DualSense in). With two controllers
    both pads would be XInput, so the module takes the player whose pad is XInput and reads the slot Gyro4All shows
    the gyro's controller in (`xinput::shown_slot`, new), else the first on an XInput pad, else the first with a pad.
    Only that one player gets the gyro. In game (user, DualSense shown as XInput controller 0): Chris alone, then
    split screen with keyboard and mouse: the user reports the gyro on the DualSense's player in both; the log found
    `sBioPad` and took Chris, yaw and pitch written in free look, aiming and both scope kinds. Two pads: not tested.
    Mounted machine gun (the truck scene: cutscene, turret, a short cut, turret again; right stick only, L2 does
    nothing): the module wrote Chris's quaternion and the pitch went to the stick, so the gyro turned Chris off the
    gun. The `uCameraCallback`'s `+0x1b8` is a `uCameraVehicle`, its `+0x1b0` the gun (`uWp2d`, also `player+0x18`).
    Read-only samples and write tests: `player+0x1024` follows the yaw in radians but is rebuilt each frame (writes
    undone); the gun's own yaw-only quaternion `uWp2d+0x40` is the yaw relative to the truck (180 degrees on getting
    on; writes stick, the stick continues from them; the stick stops it at 180 +-80, the game doesn't clamp writes;
    the truck's `uOm1303_S109_Truck` quaternion stays identity). The pitch is `uPlIntel+0x6d8` again (+-0.997, writes
    stick), not linear: -0.3 degrees at 0, about 30 degrees per unit up (-0.6: +18) and 14.6 down (0.9: -13.4). FOV 35
    (50 in a later section). After the short cut the callback's `+0x1b8` holds the player (like a scope) with the
    `uCameraVehicle` at `+0x1cc` and `player+0x18` = its gun; during the cut itself `+0x18` isn't the gun. The module:
    `Mode::Gun` when the callback runs a `uCameraVehicle` whose gun is a `uCoord`, or runs the player while it is
    attached to the gun of the `uCameraVehicle` at `+0x1cc`; the yaw rotates the gun's quaternion, clamped to 180 +-80,
    the pitch the aim with that two-slope line. In game (user, DualSense): Chris stays on the gun in both turret parts;
    the log found the gun each time through `+0x1b8` (the `+0x1cc` path not seen in that run). Not checked: a rifle
    scope after this change, other mounted guns (their limits may differ).
    Ground machine gun (grabbed with L2): the camera stays the `uCameraQFPS`, aiming (pose set 1), so the module wrote
    Chris's quaternion (he holds the gun; it didn't turn). `player+0x18` is the gun (`uWp2f`; null on foot). Read-only
    sample (497 rows): the gun's quaternion `+0x40` follows the view's yaw (r 0.998; Chris's stays put), its
    `+0x13b4`/`+0x13c4` the same yaw in radians, -65..135 degrees (the stick's stops, 2.3562 = 3pi/4); `+0x13e0` holds
    (0, 0.6109, 0): the rest yaw, 35 degrees, the middle of that range. The pitch is the aim as on foot (r -0.991),
    already written. The module: when `player+0x18` is a `uWp2f` the yaw rotates its quaternion, clamped to its rest
    yaw (`+0x13e4`) +-100 degrees. In game (user, DualSense): a second ground gun (rest yaw -90) turns with the gyro
    and stops like the stick.
    Grab QTEs (an enemy holds the player): the gyro kept turning. A read-only recorder of every MT class the player
    points to (logged on change) shows `player+0x10f8` is its current action, `cPlAction_pl_act_<name>` (walk, run,
    wait, back, turn_l, weapon_ready_be, weapon_fire, item_get_first...; other events: `cOmDoorEventPL_ActOpenHand`,
    `uOmTreasureBox::cEventOpen`). During a neck grab it is the enemy's `cEm10ActNeckHang_PL` (the camera a
    `uCameraCallback` for its 2 s, `player+0x2774` the `uEm10`), then `pl_act_plaga_stick_out`. The game's player
    actions (from memory): 191 `pl_act_*` names, among them `damage_*` and `die_*`. The module: while the action's
    class starts with `cEm`, no gameplay view (`view_id` 0: the gyro off). In game (user, DualSense): the log turned
    the gyro off and back on for `cEm10ActNeckHang_PL` (3 times), `cEm32PlEvent_TongueCatch` (3),
    `cEm80ActNeeOk_PL` and `cEm80ActKataWait_PL`, each until the player's own action came back.
    Aiming pitch (L2): a user reported the aim turned faster than free look, mostly up/down. The pitch was solved
    through the camera poses (66 degrees per aim unit at the centre, 32 near the ends; the model matches the view
    within 0.3 degrees). The gun's line (`uLaserSight` at `player+0x26dc`, unit vector at `+0x310`) is linear instead:
    about 61.5 degrees per unit up and 73.5 down (stepped aim writes; the scope fit agrees, 62.5 up and 71 down). The
    module now solves the aim pitch on the gun's line. In game (user, DualSense): with Adapt to Zoom off, a turn
    of the same degrees moves the aim as far as in free look; with it on, the log shows the FOV 45 to 33 while
    aiming and the gyro x0.72, so the faster feel on screen is the narrower FOV, which Adapt to Zoom covers.
    Aim view (a user's suggestion): aiming (L2), a scope and the mounted and ground guns are view 2 "Aim" (inherits
    view 1), so its sensitivity can be set apart. In game (user, DualSense): the log switched to view 2 on each L2
    press and back to view 1 on release, and the panel's view 2 settings were saved to `gyrolib.ini`.
    Aim only (a player's report: with the gyro always on, fast free turns of the character's camera break some of the
    game's mechanics): the gyro now turns the view only while aiming (L2, a scope, the mounted and ground guns), which
    is the one view, view 1 "Aim" (the Default view is gone; view 2 settings of the build above are not read). Free
    look, cutscenes, a grab QTE and no player found have no gameplay view: the gyro rests (no stick fallback any more).
    The free-look blend writes and the pose solver were removed. In game (user, DualSense USB, the controller not under
    Steam Input): gyro off in free look (applied yaw/pitch unchanged there), on from the first frame of each L2 aim,
    through the scope and on the truck's mounted gun; per-frame turns small and smooth, no jump on entering the aim.
    Ground gun and grab QTE not seen in this run.
    Truck scene cuts (user: the gyro moved freely in 2 or 3 short cutscenes between the gun's turns): those cuts run a
    `uCameraCallback` with the player as its sub-camera (taken for a scope) or with the gun's `uCameraVehicle` still at
    `+0x1cc` and the player on the gun (taken for the gun). A logged trace of every action change (`player+0x10f8`)
    told them apart: the player's own actions are all `cPlAction_pl_act_*` (wait, walk, turn_l/r, weapon_change,
    weapon_ready_begin/loop/end, weapon_fire), also through both scope kinds and on the mounted gun; in the cuts the
    action is the event's: `uOmJeep::cActPlActEv00` (the scene's opening cut, 20 s), `uOmJeep::cActPlActBtn` then
    `cActPlActResult` (button prompts, FOV down to 14.2 and 5.8), `uOmJeep::cActPlDmgFire` (hit on the gun, about
    2 s), `aS109::cActEvPlBikeAppear` (free look). The player-scope rifle this time had a `uCameraWep` at `+0x1cc`
    from its second entry. The module now treats any action that is not a `cPlAction_*` (these, and an enemy's grab
    `cEm*`) as an event: no gameplay view, the gyro off. In game (user, DualSense USB, the controller not under Steam
    Input): the gyro stayed off through the opening cut (`cActPlActEv00`), three `cActPlActBtn` prompts and two hits
    on the gun (`cActPlDmgFire`, 2 to 3 s), and came back on the gun after each (user: fixed).
    Scopes (sniper rifle, as Sheva): the `uCameraCtrl` runs a `uCameraCallback` (the same object cutscenes use) whose
    `+0x1b8` is a `uCameraWep` (`+0x1cc` too; `+0x1b8` holds the player for a frame or two on entering the scope); the
    `uCameraWep` holds no poses. The pitch still comes from `uPlIntel+0x6d8` (-0.997..0.997, r = -0.998 with the view),
    linear in it: two guided passes (read-only, 400 and 880 samples) fit view pitch = -2.3 - 66.4 * aim degrees
    (62.5 up to -71.1 down; 1.6 degrees rms, residuals from the frame's lag and the scope's sway, no curve fits
    better). Yaw is still the quaternion (within 2.6 degrees of the view's). The rendered FOV is still
    `uCameraCtrl+0x24`: 33.0 unzoomed, 26.2 and 10.6 at the zoom levels. The module now writes the aim through a
    scope (mode Scope, a line instead of the poses) and reports that FOV for zoom compensation; a `uCameraCallback`
    with any other sub-camera leaves the pitch to the stick. In game (user, DualSense, as Sheva, about 4 minutes):
    six scope entries all found as `uCameraWep` and written, zoom compensation x0.289 at FOV 13.7 and x0.224 at 10.6
    (unzoomed 45.0). The user then found another scoped rifle still on the stick: its `uCameraCallback` holds the
    player itself at `+0x1b8` (834 of 834 samples), no `uCameraWep`, and zooms down to FOV 5.3 (33.0 unzoomed); its
    pitch is the same aim on the same line (fit -2.5 - 67.3 * aim, 1.5 degrees rms, aim -0.997..0.997 for 62.3 up to
    -71.5 down). The other `uCameraCallback` runs of that test were most likely this rifle, not cutscenes. The module
    now also takes a callback running the player as a scope. In game (user, DualSense, about 2 minutes): one
    `uCameraWep` scope and three player scopes, all written, none on the stick; zoom compensation x0.715 at FOV 33.0,
    x0.224 at 10.6. Whether a cutscene's `uCameraCallback` runs the player
    or a `uCameraWep` (and would get the aim written) is not known.
  - **WriteWatch on a 32-bit game's stack crashes it:** `WriteWatch=r:xi+e` (RE5's XInputGetState buffer, on the game
    thread's stack) crashed RE5 twice on arming, Windows logging an unhandled 0x80000004 (single step) outside any
    module: most likely a hit in WOW64's 64-bit code, which reads and writes the 32-bit stack where the game's handler
    can't see it. The x86 build now refuses input buffers on the caller's stack ("not armed"). The pad object's copy
    (heap) is the one to watch there.

- 2026-11-24 **Halo 3 / ODST: stray weapon pickups with the gyro on; turn now written on the game's thread (Halo 3
  confirmed by the user).** Report (1.12.0, DualSense Edge, activation Toggle on a back paddle): over a weapon, pressing
  another button (melee, crouch) picked the weapon up; not in Halo 2. Same with Gyro4All's XInput translation (Steam
  Input off) and with `XInput=0` plus Steam Input's XInput, as soon as the gyro was on, so not the translation. A log
  showed `stick fallback: the game undid the gyro's camera writes 8 frames in a row`: the main-thread writes to the
  player control (`+0xd4`/`+0xd8`) raced `halo3.dll`'s update on its own thread. How that became a pickup is not known.
  Change: `write_in_update` on for Halo 3 and ODST (Halo 4's hook at the update's start, found through its unwind entry,
  so no new signature). User test (1.13.0 test build, Edge shown as XInput, Steam Input off; their ini also had
  `StickCamera=1`, `NativeFlickStick=1`, `XInputTouchpadBack=1`): no stray pickups in about 4 min of Halo 3. Log:
  `Halo 3's player-control update starts at halo3.dll+0xF7DF0 (48 8b c4 48 89 58 08 48): hooked`, `runs on thread 11760`
  (not the main thread), no `the game undid` line, hook removed `MH_OK` on unload. ODST not tested yet.

- 2026-11-23 **1.13.0**: GyroLib 1.4.0 (calibration limits, speed deadzone; entry below), the GitHub Actions release and
  nightly pipelines and `SHA256SUMS.txt` with every release (entry below). GyroLib 1.4.0's new settings tested by the
  user with a DualSense in Red Dead Redemption 2 and Shadow of the Tomb Raider (connection and Steam Input state not
  noted); the CI pipelines not yet run on GitHub.

- 2026-11-23 **GyroLib 1.4.0 (answer to GyroLib issue #3, drift of a worn DualSense whose bias wanders).** SDK
  downloaded from the v1.4.0 release, all three files OK against its `SHA256SUMS.txt`; pinned in
  `tools/gyrolib-sdk.sh`. ABI 1 and INI schema 0.2.0 unchanged, no Gyro4All code change needed to build; 1480 unit
  checks pass. New shared settings (`gyrolib.ini`): `calibration.active_residual_limit_dps` (0.15, 0-2, the residual
  automatic calibration accepts during active gyro use), `calibration.active_time_constant_s` (8, 1-30),
  `calibration.manual_reference_limit_dps` (0.5, 0-2, window around a manual calibration); per view
  `gyro.speed_deadzone_dps` (0 = off, 0-10). Small movement stabilization (`gyro.tightening_dps`) now works with
  smoothing off; the Smoothing expander is always shown. GyroLib's panel draws the three calibration limits in a "..."
  popup beside Automatic calibration (advanced group `GL_ADVANCED_CALIBRATION`, only while it is "Any time"), so
  Gyro4All adds no panel code; the footer's reset row (where Gyro4All's cog button sits) is unchanged. `host.cpp`
  logs the mode and the three limits at start (`gyro: automatic calibration N, during play residual limit ...`).
  TROUBLESHOOTING's drift row now points at Active drift limit (the residual limit's panel name), then stabilization or the speed deadzone.
  **Tested by the user with a DualSense** (2026-11-23, in Red Dead Redemption 2 and Shadow of the Tomb Raider; connection and Steam Input state not noted; whether it was
  the worn DualSense of issue #3 not noted: GyroLib reproduced its 0.18 deg/s residual only in simulation).

- 2026-11-23 **CI/CD on GitHub Actions.** `tools/fetch-deps.sh` fills `third_party/` (GyroLib SDK zip
  from the GyroLib release, checked against `GYROLIB_SDK_SHA256` in `tools/gyrolib-sdk.sh`; shallow clones of MinHook
  v1.3.4, ImGui v1.92.9b, Vulkan-Headers v1.4.309). Packing lives only in `tools/package-only-gyro4all.sh`
  (`package-gyro4all.sh` = build + pack); it now writes `build/release/SHA256SUMS.txt` beside the zip and takes
  `RELEASE_NAME` for the zip name. Workflows: `build.yml` (reusable, `windows-2025`: fetch, build, unit tests, pack,
  artifact `gyro4all-release`), `release.yml` (manual; version from `src/CMakeLists.txt`, fails if tag `v<version>`
  exists, creates a draft release with generated notes, zip and SHA256SUMS.txt), `nightly.yml` (03:00 UTC + manual;
  rolling prerelease `nightly`, zip `Gyro4All-nightly-<yyyymmdd>-<sha7>`; scheduled runs skip when the `nightly` tag
  already points at the head). Not yet run on GitHub: the runner's MSVC (VS 2022 on `windows-2025`) differs from the
  dev PC's VS 2026, so the first CI build is the first test of that compiler. A nightly DLL logs the CMake version.

- 2026-11-19 **ACE COMBAT 7 (`Ace7Game.exe`, UE 4.18, 2021 build, SteamStub `.bind` section, no Denuvo sections):
  static triage for the EVERSPACE route (gyro flies the plane).** Reflection works (pawn `AcePlayerPawn_f04e_s03_C`,
  PC `NimbusPlayerControllerBP_C`, camera manager `NimbusPlayerCameraManagerBP_C`); the game opens the DualSense over
  HID (nativepad). Probe (Ctrl+F7, 3 captures; the turns came from the left stick, i.e. the plane, the camera orbits it
  at radius ~5700-8300): every candidate an output, including `Pawn.RootComponent(SceneComponent).RelativeRotation`
  (overwritten, unlike EVERSPACE 2 where the root kept the write). The flight model is native C++, not reflected:
  RTTI-style names `CAce7FlightEngineBase`, `CAce6FlightEnginePlayer`; tuning names `PitchEaseDurationExpert`,
  `RollEaseDurationExpert`, `YawEaseDurationExpert`, `InputDampingFactor_Expert` (stick input eased into the
  attitude). So `Function=K2_AddLocalRotation` on the root is expected to be overwritten by the flight engine each
  tick. **Tested, fails** (DualSense, Steam Input state not noted): the test profile (`Object=Pawn.RootComponent`,
  `Function=K2_AddLocalRotation`, `Recenter=0`) resolved the call (`K2_AddLocalRotation` 0xA8 bytes, `bTeleport` +0xA0;
  `ProcessEvent` vtable[63], `FunctionFlags` +0x88: the 4.20 fix works on 4.18 too) and ran without faults, but with
  the left stick released the plane doesn't turn. The follow check had logged `confirmed` while the player flew with
  the left stick (it only discounts the right stick and mouse): a false positive in flight games. `guided.py --up z`
  twice (6 then 4 poses, the plane flown with the left stick): nothing usable. A flight game breaks its assumptions:
  the plane never rests (the view drifts between poses), pitch moves came out under 5 degrees (pitch tests dropped),
  and passing over the vertical flips the view's yaw by ~180 (poses lost). Survivors were only "any unit" noise
  (constant 0/1 floats, i2/i4). The game eases the camera back behind the plane after the stick is released (the
  player's note), so `guided.py` got `--settle` (seconds before each read; default 0.7 as before). Third run
  (`--settle 3`, 4 poses): the reference it picked (307 copies) jumped between a few fixed directions (pose 2 and 3
  equal to pose 0 within 0.1 degrees, its negation listed as the second group): not the view. Groups that looked like
  the camera (x180, x172, at 0x23e48233160 / 0x23e5e355160 in that session) weren't used; survivors again noise.
  **Found with WriteWatch (new Unreal names `pawn`, `root`, `camera`; `root+16c` = RelativeRotation yaw):** one writer,
  `exe+0x16EFC7F` (engine `SetRelativeLocationAndRotation`), called from the pawn's flight update `exe+0x816BB0`:
  `exe+0x1CD2280(pawn+0x1408, &loc, &rot)` then `SetActorLocationAndRotation` (`exe+0x156C070`). The flight engine is
  `fe = [pawn+0x1410]` (`pawn+0x1408` holds it at +8); the getter reads a float matrix at `fe+0x20` (rows right
  +0x20, up +0x30, forward +0x40, position +0x50; Y up, the engine's own units) and converts it with `exe+0x1CD0870`
  (pitch = asin(-fwd.y), yaw = atan2(fwd.x, fwd.z), roll = atan2(right.y, up.y)). `fe+0x20` is copied each tick from
  `fe+0x70` (`exe+0x1CD40B2`, end of the flight tick `exe+0x1CD3D80`, simulation object `fe+0xB0`); `fe+0x70` is
  written by `exe+0x1CE33F7`, `exe+0x1CE37BD` (from `fe+0xCC0`) and `exe+0x1CDB98E` (from `fe+0xF50`). Eight matrices in
  `fe` hold the forward row (+0x40, +0x90, +0xCE0, +0xDC0, +0xE10, +0xEB0 negated, +0xF00, +0x12A0); no quaternion.
  Write tests (yaw about world Y, 15 degrees, 3 times, game running): `fe+0x20` and `fe+0x70` alone undone within
  0.1 s; all eight kept; **`fe+0xCC0` alone (rows +0xCC0/+0xCD0/+0xCE0) kept every write: the source.** The player saw
  the plane point the new way. Not yet checked: whether its velocity turns with it, and roll/pitch writes. Note for
  external tests: camtrace's `Proc` needs `write=True` or writes fail silently. Leads (before this was found): `bAlignPlayerPlaneToCamera` / `bAlignCameraToPlayerPlane` (reflected names, owner
  unknown), the flight engine's attitude through `tools/camtrace/`.
- **Flying with the gyro, three tries, all reverted (not implemented for now; the user found none natural).** Tested with the
  user's pad in game; connection and Steam Input state not recorded.
  1. Writing the orientation `fe+0xCC0` in the plane's own axes (1:1): the plane turns, but like a pointer: the flight
     model never sees a maneuver (no bank, G, wing vapour, camera lag), the world seems to turn around the plane.
  2. Same plus a roll from the gyro's turn rate (Bank), then with the turn smoothed so the bank leads it (TurnLag):
     the pointer and the added bank felt like two motions fighting.
  3. Steering through the flight engine's control inputs toward where the gyro points (a P+D controller on the
     error): no tuning felt natural.
  Flight engine control inputs (floats -1..1 at `fe`, write tests 0.5 held 1.5 s, stick untouched, game not rewriting
  them while written): `+0x220` pitch (+25 deg nose up; -0.5: -20), `+0x224` rudder (+-5.2 deg yaw), `+0x228` turn with
  bank, the stick's X (+0.5: +51 deg of the game's atan2(fwd.x, fwd.z) yaw, i.e. Unreal yaw left), `+0x1A8` also turns
  (+23.5 deg: a processed turn command?). `+0x22C` isn't rewritten by the game (a test left it at 0.5; restored).
  Angular velocity `+0x1F0/+0x1F4/+0x1F8` (pitch, yaw, roll, rad/s, r=0.96 with the matrix) is an output: writing it
  does nothing. Earlier code (MatrixRows/MatrixAxes, Pointer=, LocalTurn=, Bank=, TurnLag=, Steer=, WriteWatch names
  `pawn`/`root`/`camera`, guided.py `--settle`) was dropped with it; the profile is disabled in the test install.

- 2026-11-18 **EVERSPACE 2: works, the ship turned 1:1 through `ProcessEvent` (new profile key `Function=`)** (no version
  bump; tested with a DualSense, Steam Input off, connection not noted). The ship's root takes the turn only through
  the engine: `Function=K2_AddLocalRotation` on `Pawn.CollisionRoot0` (`MovementRootComponent`), `bTeleport` set, so
  the physics body moves too; the view stays the ship's (camera confirmed following, no faults over ~5 min).
  `profiles/ES2-Win64-Shipping.ini` (`Property=RelativeRotation` only read, `Recenter=0`). Code (`ue.cpp`
  `call_rotation_function`): the UFunction from `UStruct::Children` (ChildProperties - 8; `UField::Next` = Outer + 8),
  its parameters from its ChildProperties (`K2_AddLocalRotation`: 0x128 bytes, rotator +0x0, `bTeleport` +0x120),
  `UFunction::FunctionFlags` found on it (+0xB0 here: Native, BlueprintCallable, HasOutParms set), `ProcessEvent` by
  shape: the vtable entry testing both `FUNC_Native` and `FUNC_HasOutParms` at that offset
  (`ue_process_event_match.hpp`, unit-tested); here vtable[79], exe+0x1241F90, tests at +0x59 and +0x1DD. Called under
  `__try` (a fault turns calls off for the session). Bug on the first try: the vtable scan read entries with `rdp`,
  which rejects unaligned values (function addresses), and stopped at entry 2. No stick fallback for `Function=` views.
- 2026-11-18 **EVERSPACE 2 (Steam, UE5, `ES2-Win64-Shipping.exe`, double rotators): ship flight, routes tried first.**
  Third-person camera orbits the ship (radius ~2800); the view is the ship's orientation. Pawn `BP_Ship_Player_C`
  (-> `BP_ShipBase_C` -> `BP_PawnBase_C` -> `ESPawn`), flown by `ESPawn.ShipMovement` (+0x378, `ShipMovementComponent`);
  `ESPawn.PhysicsAngularDamping` (+0xEE8): the ship is a physics body. Tried (all with a DualSense, Steam Input off):
  - generic `ControlRotation`: ignored (gyro accumulated, nothing turned).
  - probe (Ctrl+F7, 11 captures): every candidate an output (`CameraTPRotationPivot`, `CameraLastTargetRot`,
    `SpringArmTP*`/`SpringArmFreeLook` +0x2D8, `PC+0xAD0`, camera POVs); `CollisionRoot0.RelativeRotation`
    (`MovementRootComponent`, the root) and `Camera.TransformComponent0.RelativeRotation` kept but the view didn't follow.
  - `Pawn.CollisionRoot0` `RelativeRotation` + `WorldRotation=1` (ComponentToWorld at +0x1D0): written, no turn (physics).
  - `ShipMovementComponent.ControlInputRotator` (+0x9D8; consumed into `LastControlInputRotator` +0x9F0, -1..1):
    turns the ship, but as steering input with the ship's inertia (feels like stick fallback).
  - `ShipMovementComponent.AngularVelocityDegLocal` (+0x188, deg/s local): recomputed every frame, no turn.
  `CurrentShipRotation` is a string in the exe but not a reflected property (pawn or ShipMovement). External memory
  reads (`guided.py`) failed with access denied (error 5) while the game ran elevated; fine after a normal restart.
  `guided.py` twice: no result (1st: moves 3-6 didn't turn; 2nd: the 132-copy reference was reused during the 205 s
  comparison and read 0/0, 90/0 after). No quaternion in `ShipMovementComponent` (first 0x1400 bytes). The root
  (`pawn+0x1B8`) quaternion has ~3800 double copies in memory (every attached component's transform), none laid out
  as Chaos `X` then `R` except ~6 view-like structs (camera position, ship position, the quaternion twice, then
  direction vectors): not the physics particle. Next: a teleporting rotation through
  the engine (`SceneComponent.K2_AddLocalRotation` with `bTeleport` via `ProcessEvent`, not implemented), or
  `guided.py` from an elevated prompt for non-reflected state.

- 2026-11-18 **Death Stranding 2 (Steam, Nixxes, Decima): the crash reporter took the log**. The first run's
  `Gyro4All.log` was `crs-video.exe`'s (Nixxes's crash reporter, next to `DS2.exe` with `crs-handler.exe`): the Nixxes
  layout check is per folder, so every exe there is detected as Decima, and the helper opened (truncated) the log and
  logged `PeekMessageW not imported` (it has no game loop). `DS2.exe` was no longer running, so the game may have
  crashed; its own log was lost. Fix: `DecimaEngine::is_launcher` is true for `crs-*.exe`, which stay plain proxies.
  Verified next run: the log is `DS2.exe`'s, `session: kept (crs-handler.exe ... is a helper)`.

- 2026-11-18 **Death Stranding 2: On the Beach (Steam, Nixxes, Decima) works on foot** (**user test**: gyro turns the
  camera; DualSense USB, read by the game itself through Sony's `libScePad.dll` over HID, Steam Input not in its path).
  PeekMessageW frames on the game thread (`DS2.exe+0xEF058`). `.text` not packed: static reading of the exe works.
  - **HFW's route doesn't apply**: `kCompAngles` matches twice (`DS2.exe+0x9146A9`, `+0x9149FD`, source `+0x470`/`+0x478`),
    but DS2 subclasses the component (`DSThirdPersonPlayerCameraComponent`, one live; the base class has none, so the
    vtable search found 0) and those angles never change while the camera turns. The component keeps a derived view
    matrix at `+0x70` and the camera position at `+0xC0`; `+0xE0` (HFW's FOV) is 0 here.
  - **Camera**: found by correlating every float two pointer levels from the component with the matrix heading while the
    user turned (Python, ReadProcessMemory, no debugger; `guided.py` needed ~16 GB with the game at 7.8 GB). **Pitch and
    heading are radians at `DSCameraMode+0xF90` / `+0xF94`** (one live instance; Death Stranding DC's camera mode has them
    at `+0xC10/+0xC14`); `PlayerGame+0x5AC/+0x5B0` holds a copy. Write test: heading +0.35 and pitch +0.15 kept, the
    component matrix and PlayerGame's copy followed. Signature `kDsModeAngles` (vmovss xmm0,[reg+P]; vmovss xmm15,[reg+H];
    vsubss xmm0,xmm0,xmm8; call): 2 matches (`DS2.exe+0xE28931`, `+0xE35AEA`), both `+0xF90/+0xF94`. Module: a Nixxes exe
    with the `DSCameraMode` class and that code takes the DS2 route (mode found by vtable on a background thread, angles
    turned as HFW's: pitch +, heading -, pitch within ±80).
  - **FOV**: Death Stranding DC's render projection search from the mode finds 45.7 vertical (73.7 horizontal, as DS DC
    in third person) in several objects at depth 3. Bug found: `fov_pattern` let a NaN `1/tan` through (`fabs(NaN) >
    1e-3` is false) and the first run took a 25.4 vertical false match; now NaN fails. **Zoom compensation works** (user
    test, `ZoomSource=Auto`, `ZoomReferenceFOV=0`): 45.7 unzoomed found at once, the FOV follows the game's zoom
    smoothly (about 38-39 on the quick zooms seen, down to 21.3), gyro x0.89 at 41.2; widest seen stays 45.7.
  - Not tested: vehicles, menus/map (the mode stays live there: the gyro may turn the camera behind a menu), cutscenes,
    aiming, first person.

- 2026-11-18 **Horizon Forbidden West Complete Edition (Steam, Nixxes port, Decima) works** (**verified in game by the
  user**: gyro 1:1 on foot, L2 aims with the gyro at once, zoom compensation with L2 and Concentration; DualSense USB, read
  by the game itself over HID, Steam Input not in its path: the Steam Input reader saw no controller). No Denuvo, Themida
  or anti-cheat strings; MSVC RTTI present. Mounts, gliding, menus and cutscenes not tested.
  - **Detection**: the exe stems didn't match and HFW has no `data\`/`Packed_DX12\` archives, so Unreal's scan ran
    ("engine's data still can't be read"). Now any exe with `LocalCacheWinGame\package\streaming_graph.core` next to it is
    Decima (`nixxes_layout`); the Nixxes route is taken for it (HZD's stem still picks HZD's).
  - **Dead ends**: HZD's local-player signature and DS's mode getter match 0 times. `comp+0x70` (HZD's orbit mode) is
    null and there's no `CameraOrbitFollow` class; `ThirdPersonPlayerCameraComponent_ExportedGetCurrCameraMode`
    (`exe+0x11A5C10`) returns `[[comp+0x248]]+0x20`, a `CameraModeResource` (data, not state). Write tests (all rewritten
    within a frame): the component's matrix `comp+0xB0` (rows right, forward, up; follows the view), its `CameraEntity`
    (`comp+0x48`) `+0xF0`/`+0x130`, the entity's `CameraEntityRep` `+0xB8`/`+0xF8`, `[[comp+0x3E0]+0x58]+0x38`, and 29
    forward-vector copies that followed three turns. Heading copies `comp+0x498`/`+0x49C` (and the `+0x490` angle set)
    are derived too. An angle search's first filter let huge constant floats through (`fmod` of them passes any wrap
    test): bound |x| first.
  - **Camera**: the component (one instance, found by its vtable `exe+0x1959038` from RTTI) keeps the view as float
    radians: **pitch `comp+0x4D0` (+ up), heading `comp+0x4D8` (+ left)**, the vector (pitch, roll, heading) the camera
    update loads at `exe+0x1188B72`. Write tests: both kept, the view followed by 20 degrees. The heading isn't the view's
    world heading (about 79 degrees off in one run), only its changes matter. Offsets by signature (`kCompAngles`): two
    identical blocks match (`+0x3C0 <- +0x490`, `+0x490 <- +0x4D0`); the source is the one whose angles no block stores.
  - **Memory search fix**: the vtable search (`find_object_by_vtable`) found thread-stack copies of the vtable pointer
    (locals, ours included: `0x6D...` addresses while loading; "several" in game). It now skips allocations holding a
    guard page, and logs the instance count.
  - **L2**: the camera mode (`[[comp+0x248]]`) changes and for about 2 s the view barely follows the angles (recorded:
    the gyro moved `+0x4D8` by 7 degrees, the view by 1.7; then 1:1). A right-stick touch ends it (user test). Same fix
    as HZD (`camera_waits_for_stick`, 3 s after a mode change), but HFW reads the pad itself: `host.cpp`'s 100 ms touch
    now goes through the stick outputs (native HID reports, XInput, DirectInput) when the legacy Steam reader isn't used.
  - **FOV**: `comp+0xE0` (and `+0xDC`) degrees: 70 unzoomed, 60 L2, 25 Concentration, blending; `+0xD8` keeps the one
    before. Taken as vertical (HZD's unzoomed render was 67.7; a render-projection search was inconclusive); the
    tangent ratio zoom compensation uses is the same either way. Offset fixed, no signature yet.
  - **Death Stranding 2** (Nixxes, PC since 2026-03; not installed, exe name unconfirmed): detected by the same layout
    if it ships it, and given this route. Not tested.

- 2026-11-17 **Horizon Zero Dawn (Steam, 2020 PC port) works with a DualSense through Steam Input** (**verified in game by
  the user**: camera after several save loads and fast travel, 1:1 at x1, L2 aim, zoom compensation, panel with the pad;
  DualSense, Steam Input on, official layout). Builds on the 2026-11-16 entry (detection, legacy Steam Input reader).
  - **Camera**: players global `exe+0x714C920`, index global `exe+0x26F0870`, player `[list+0x48+8*idx]`, soldier
    `[player+0x68]`. The soldier's `CameraEntity` and its `ThirdPersonPlayerCameraComponent` move between runs and save
    loads: seen as a pointer in the entity (`+0x470/0x500/0x600/0x640`), held inside it (`+0x730/0x840/0xa60/0x10d0`), and
    only pointed to from an object of it (`entity+0x28 -> +0x230/0x238/0x2b0`, `+0x180 -> +0x220`, `+0x290 -> +0x10`); the
    soldier has two `CameraEntity` pointers (`+0x1d0`, `+0x2d8`). `hzd_camera_mode` searches all of those by RTTI class
    (throttled, cached while the classes match) and, failing that, a background `ReadProcessMemory` sweep for the one
    object with the component's vtable (`find_vtable` from RTTI: `exe+0x1e3ce68` in this build; exactly one instance live).
    Mode `[comp+0x70]` (`CameraOrbitFollow`), its matrix at `mode+0x108` (rows right, forward, up); two or more modes
    alternate (aim, normal).
  - **Decima's crash reporter** (`coredumps`) closes the game on any first-chance access violation, so every HZD read and
    write goes through `ReadProcessMemory`/`WriteProcessMemory` (`quiet_read`/`quiet_write`), never SEH-guarded reads.
  - **L2 (bow)**: the component swaps to another orbit mode and blends from the one it left; the component's own view
    matrix (`comp+0xC0`, same layout) is held for about two seconds after the bow is drawn while the aim mode turned with
    the gyro (recorded live: the mode's heading moved, the view's didn't), and touching the right stick released it (user
    finding). Now, for 1.5 s after a mode change the mode left is turned too, for 3 s the component's matrix too, and the
    first gyro turn in that window gives the game a 100 ms right-stick touch toward it through the hooked
    `GetAnalogActionData` (`Engine::camera_waits_for_stick`). Which of those released the hold isn't isolated.
  - **FOV**: `comp+0xE8` is the horizontal FOV in degrees (recorded live: 100 unzoomed, 85.7 with L2, down to 35.9 with
    Concentration on R3; 67.7, 55.1 and 20.5 vertical at 16:9). Dead end first: Death Stranding's projection-pattern search
    stopped at its 20000-object cap, and a wider one found several matches, one fixed at 60 degrees, and the old world's
    after a save load.
  - **Sensitivity**: Steam motion turned 1.26x too far through Gyro4All's sensor pacer (Steam motion has no sensor
    timestamps; GyroLib reports it as source SDL, so the skip keys on the legacy reader). A duplicate-poll check
    (`new_steam_frame`) came first. Table test: one pad turn read 349 degrees at GyroLib's scale.
  - **Input while the panel is open**: HZD takes mouse buttons from a `SetWindowsHookExA` mouse hook (wrapped: no button
    events while the panel has the mouse), `GetAsyncKeyState` (inline hook) and Raw Input (filtered). It doesn't open a
    DirectInput mouse (the inline `DirectInput8Create` hook for games that look it up stays). The pad: the game reads
    Steam Input through the C++ interface, so `GetDigitalActionData` (vtable slot 12) and `GetAnalogActionData` (15) of
    the game's `ISteamInput` get a private vtable: held while a panel captures the controller and until every button is
    released after it closes (the press that closes it doesn't reach the game).
  - **Panels with the pad**: the reader's `controls` callback maps the game's 21 action handles (action set
    `GamepadSetting`; touchpad as Back, so Options+touchpad opens the panel) to SDL ordinals. GyroLib's overlay navigates
    only with an SDL controller, so the Steam pad's d-pad, cross and circle reach it as arrow keys, Enter and Escape. The
    Gyro4All window took an open SDL controller with no input (Steam's virtual one): the Steam reader now comes first, and
    L3+R3 works from it.
  - Not done: Steam Input off (the game reads no controller then, 2026-11-16 entry), other pads.

- 2026-11-14 **Unreal: `PauseConditions=` replaces the built-in MOVE_Flying pause** (builds, 1441 checks pass; not
  tested in game yet). Since 2026-10-25 `read_scene` paused the gyro whenever the pawn's
  `CharacterMovement.MovementMode` was 5 (MOVE_Flying), found for Dead Island 2's scripted scenes; that entry already
  named the risk, and a fork hit it (Daemon X Machina's Arsenal hovers in MOVE_Flying: gyro off at every take-off).
  Now a character in flying mode doesn't pause anything by itself; a profile lists its own scripted-scene states in
  `[Gyro4All] PauseConditions=` (comma-separated, any holding pauses; `Root.Sub...Property` with the `Object=` roots
  PC/Pawn/Camera/ViewTarget and `@Class` steps, alone or with `== != < <= > >=` and a number/true/false). Parsing in
  `ue_profile.cpp` (`parse_pause_condition`, `load_pause_conditions`, unit-tested: every form, 15 bad inputs, list,
  `[GyroUE]`), read again on profile change; `ue::read_number` (bool bitfields, ints/bytes/enums by element size,
  float/double, objects as set/unset). The generic `IsInActiveCutscene` check stays (a flag no game sets in play).
  `profiles/DeadIsland-Win64-Shipping.ini` gets `PauseConditions=Pawn.CharacterMovement.MovementMode==5`, the same
  rule as before. Log: `scene: pause condition '...' holds: gyro paused` / `scripted scene over`; `... can't be read
  from <class>` once per class. To verify: DI2 (Epic), the gyro stops in a scripted scene and works after it.

- 2026-11-13 **NativeFlickStick: no restart, and the flick stick settings show without touching the stick** (builds,
  1410 checks pass; **verified in game by the user**).
  - Before: GyroLib's panel shows its flick stick settings only while the host declares `GL_HOST_NATIVE_STICK_SUPPRESSION`,
    and `nativepad::frame` declared it only after 15 samples of the right stick held past 12000 agreed with SDL. A user
    who restarted and opened the panel without moving the stick found no flick settings. `NativeFlickStick` itself was
    read once in `host_configure`.
  - Now `nativepad::frame` declares it as soon as the game reads the selected controller through a known report layout
    (`layout_of`: `0x01` USB, `0x31`/`0x11` Bluetooth with a valid CRC) and no mismatch was seen. The stick check keeps
    running on the raw bytes (`handle_report` returns the stick before centring), so it still verifies (logged) or, on a
    clear mismatch, withdraws the capability for that controller.
  - The read hooks were already installed unconditionally and Sony controllers always followed (`hk_create_file`), so
    `NativeFlickStick` now applies on save: `check_settings_file` re-reads it and calls `nativepad::set_suppression`
    (`g_suppression` is now atomic). `StickCamera` still needs a restart.
  - To check in game: a game with its own PlayStation support (`XInput=1`), DualSense USB and BT, Steam Input off; tick
    the setting in the Gyro4All settings window, then open F10 without moving the stick and look for the flick options;
    the first flick must not also turn the game's camera.

- 2026-11-13 **1.11.1** (MSVC 14.51, 1410 checks pass; `Gyro4All-v1.11.1.zip`). Since the last 1.11.0 zip: Unity
  `ObjectName=`/`YawObjectName=` for pitch and yaw in two instances of one class (Neon White), and the Unity AutoProbe
  waits for gameplay (`PlayerTurnGate`, 45 s fallback); both below, not yet verified in game. The zip also carries the
  uncommitted Glacier look changes and the untracked `PowerWash Simulator 2.ini` (a probe-learned profile) from the
  working tree.

- 2026-11-13 **Neon White (Unity Mono, `Neon White.exe`): the probe's profile turned only the yaw; pitch and yaw are in two
  instances of one class** (fix builds, unit tests pass; **not yet verified in game**).
  - The game has two `MouseLook` components (the classic per-axis script): one turns the yaw (`rotationX`, its
    `rotationY` stays put; `FirstPersonDrifter.mouseLookX` points at `Player`), the other the camera's pitch (`rotationY`).
    The probe verified each axis on its own instance (`pitch MouseLook.rotationY, yaw MouseLook.rotationX`, both 1 per
    degree), but wrote only `ObjectType=MouseLook`; the runtime took the first instance for both axes, so the gyro's pitch
    went to the yaw instance's unused `rotationY`. The first stick turn then rejected it ("MouseLook rotationY didn't").
  - **Fix:** new `[Unity]` keys `ObjectName=`/`YawObjectName=` (the GameObject's name each instance sits on). The probe
    writes them, with `YawObjectType=` repeating the class, when pitch and yaw are in two instances of one class whose
    GameObjects have different names (logged: "pitch and yaw are in two ... instances"); `ProfileObject` picks only an
    instance on that GameObject. Other probe results (Transforms a script holds) don't record instances yet.
  - **Unity AutoProbe started on splash/loading screens:** in Neon White the search by itself started 7 s after launch on a
    splash camera (cursor locked, `lockState=1`, no UI focus), 13 s before the first level; such runs use up searches
    (`kMaxDiscoveries`) and the 120 s window of "play". **Change (builds, unit tests pass, not yet verified in game):** a
    camera counts as gameplay's for the search by itself only once the player has turned it with the stick or mouse
    (`PlayerTurnGate`, `unity_aim.hpp`: 5 degrees during look input, at least twice as fast as the camera turns without it,
    after 1 s of seeing it without input), or after 45 s of gameplay frames on it (`kGameplayFallbackMs`). The 120 s window
    counts from the first camera that passed, and the gyro waits for a pending search (`probe_discovery_pending`) only on a
    camera that passed; before that it runs as without AutoProbe. Log: `probe: ...: gameplay, the camera may be searched by
    itself`. A fixed 30-60 s delay was considered: it waits too little in games with long menus, too long in quick ones,
    and still searches a 3D title camera with a locked cursor.

- 2026-11-13 **User confirmations (1.11.0):** Cyberpunk 2077 sitting on a chair (workspot) works with the gyro; RAGE's
  vehicle gate (gyro off while the command stays away from the input angles) works in game. `docs/GAMES.md` rows added for
  Outer Wilds and Routine (Routine's profile was learned by the probe, see 2026-11-11; its engine version is not recorded).

- 2026-11-12 **Firewatch (Steam, Unity Mono, `Firewatch.exe`): the probe found no pitch; the look state is a camera mode in
  a `LinkedList`, now reachable by Unity paths; hand-made profile** (1.11.0 build, unit tests pass; **works in game, smooth,
  user's run with a DualSense**; connection and Steam Input state not recorded).
  - **Probe runs (auto and 2 by hand):** yaw verified on `Player Prefab` / `vgPlayerFirefinderController.playerFSM`
    (`PlayerModel`), but every pitch candidate failed: `PlayerCamera`, `vgCameraController.eyeTransform` (`Camera001` in the
    head bone) and the 1:1 correlated floats `vgCameraController.bodyLocalDelta.y`, `bodyLocalOffset.y`,
    `bodyOffsetToApplyToModel.y`, `lastFrameRotation.y` (all recomputed every frame), `AkAudioListener m_Front.y`. Stick
    fallback: "the stick turns nothing": input is Rewired (`Rewired_Core.dll`), which reads the DualSense over HID itself.
  - **The game's look (decompiled locally, Assembly-CSharp):** `vgCameraController.cameraModeStack` is a
    `LinkedList<vgCameraModeInstance>` (newest first, `PushCameraMode` does `AddFirst`). `UpdateCameraStack` (Update) calls
    `vgCameraModeInstance.UpdateMode`, which adds the input delta (`vgCameraTargetSource.UpdateFromInput`,
    `tsMouseInput`, from `vgInputHandler.cameraHorizontalInput/cameraVerticalInput`) to its persistent `localOffset`
    (Vector3, x = yaw, y = pitch, degrees, pitch up: `CalculateCameraRotation` uses `AngleAxis(pitch, Vector3.left)`), sums
    the modes' offsets into `bodyLocalOffset` and sets `PlayerCamera`'s rotation from the player model's. With `rotateModel`,
    `FaceModelToCamera` turns `playerGameObject` toward the camera (`modelRotationSpeed` 100 deg/s) and subtracts that
    (`appliedBodyYaw`) from `localOffset.x`: the yaw float is relative to the body and shrinks back by itself. FOV:
    `baseFOV` + `fovAdjust` (the FOV option, prefs `fovAdjust` / 100); zooms set `goalFOV` (`zoomFOV`, `itemZoomFOV`,
    `mapZoomFOV`, `compassZoomFOV`). Old Mono `LinkedList`1` fields: `first`, `count`; node `item`, `forward` (a ring).
  - **Changes:** `container_objects` (`unity_path.cpp`) walks `LinkedList<>` (`head`/`first`, `next`/`forward`, `count`), for
    profile paths (`name[Class]`) and the probe's deep scan alike. New `[Unity]` key `YawFromCamera=1`: the stick fallback's
    verdict reads the camera's world yaw instead of a yaw float the game turns back toward the body. `profiles/Firewatch.ini`:
    `ObjectType=vgCameraController`, `PitchPath`/`YawPath=cameraModeStack[vgCameraModeInstance].localOffset.y/.x`, both
    `PerDegree=1`, `YawFromCamera=1`, `ZoomReference=baseFOV` (vertical; off by `fovAdjust` when the FOV option isn't 0).
  - **First run with the profile:** the gyro turned both axes, but the stick fallback switched on and off 22 times in a minute
    ("the game undid the gyro's camera writes"): the camera moved a little, froze, moved again. With `YawFromCamera=1`:
    smooth (user).
  - **Probe, measured (profile set aside):** with only the LinkedList support, the probe verified the pitch
    `cameraModeStack[vgCameraModeInstance].localOffset.y` (asked -3.0, moved -3.0, kept) but not `localOffset.x`: no
    candidate (its per-sample change is the input minus the body's catch-up, far from r 0.9), so the yaw went to
    `YawObject=playerFSM` (`PlayerModel`'s Transform), which played with one stick fallback and the body's up switching
    between its own and its parent's.
  - **Probe change:** a verified pitch that is one component of a vector (`offset.y`, `sibling_components`) has its other
    components live-tested as the yaw first, before bodies and Transforms, judged by the camera alone (either sign; the
    value may be taken back; undone by subtracting the test's turn). Passing writes `YawFromCamera=1`. `Source=auto`'s
    confirmation leaves such a yaw out (its change never equals the camera's); a rejection also clears `YawFromCamera`.
    Caveat: an input accumulator the game consumes passes the same way (it works for the gyro too). Measured: the probe
    found `localOffset.x` this way ("asked 3.0, the camera moved 3.0, value rewritten by the game: turned") and wrote the
    same view as the hand-made profile; no stick fallback in the play that followed.
  - **Not tested yet:** modes the game pushes itself (examining items, map, compass, zoom, look-at and animated camera modes):
    the path takes the first (newest) instance of the stack, whatever its source.
- 2026-11-12 **Outer Wilds (Steam, Unity Mono, `OuterWilds.exe`): the probe looped and never got past turn 1 of 3; hand-made
  profile from the game's code** (built, 1207 checks pass; **not run in game yet**).
  - **User's run (1.11.0, DualSense, Steam Input not on the pad):** the search with no input nudged 600 floats for 15 s and
    found none, the body test (`Player_Body`, parent 1) failed ("asked 3.0, moved 0.7, other axis 0.7"), 4 Transform guesses
    failed with "moved -0.6" each; the quiet watch picked `PlayerCamera < Player_Body` but captured no turn, and 20 s later the
    discovery's patience ended it ("a new camera") and searched again: a loop. The stick fallback took over (the game rewrites
    `Camera.main`'s rotation every frame).
  - **Why:** the player stands on a spinning planet, and Unity's world is the solar system: the camera's world angles drift by
    about 0.5 degrees/s and never stand still, and the body's up isn't the world's (`Player_Body` world pitch 39-73 degrees).
    The nudges' settle (0.02 degrees cumulative over 150 ms) never settled, so nothing was nudged; a turn ends only on a still
    camera, so turn 1 never ended; the body test yawed around the world's up, a tilt on a planet, and the drift (-0.6 in each
    test) was all it measured.
  - **The game's look (decompiled locally, Assembly-CSharp):** pitch `PlayerCameraController._degreesY` (degrees, positive up;
    `UpdateRotation` writes `_playerCamera.transform.localRotation = AngleAxis(_degreesX, up) * AngleAxis(_degreesY, -right)`
    every frame, clamped -80..80; `_degreesX` is 0 except ship free look). Yaw: no float;
    `PlayerCharacterController.UpdateTurning` (FixedUpdate) does `_transform.rotation = AngleAxis(input, _transform.up) *
    AngleAxis(planet spin, _transform.up) * _transform.rotation` on `Player_Body`. `_degreesY` wasn't nudged at all (above).
  - **Changes:** a YawParent/YawObject body now yaws around its own up (`add_local_yaw`, engine `turn_body` and the probe's
    `turn_transform`; the same as before for an upright body, unit-tested). Probe: a captured turn also ends once the player
    has let go of the stick for 0.8 s (a drifting camera); a quiet capture with turns isn't ended by the discovery's patience
    unless the camera changed. `profiles/OuterWilds.ini`: `ObjectType=PlayerCameraController`, `PitchPath=_degreesY`,
    `PitchPerDegree=1`, `YawParent=1`, `Look=!_isSnapping, !_isLockedOn`.
  - **First run with the profile (user, same pad):** the profile object was found and the gyro wrote, but after 2 s the stick
    fallback took over ("the game undid the gyro's camera writes 8 frames in a row"), and saved `StickFallbackLearned=` into
    the profile. The undo check judges the yaw, which for a YawParent body was its **world** Euler yaw: on a body standing on
    a planet's side a local yaw barely moves it. Now the body's yaw is added up frame to frame as its twist around its own up
    (`local_yaw_between`, unit-tested); whether the body's yaw really sticks is still to be seen.
  - **Second run (user):** no stick fallback; gyro on with both axes applied. Seated at the ship's flight console the right
    stick doesn't look (the game takes look input only in Character mode, or holding free look; the stick turns the ship),
    but the gyro still pitched `_degreesY`: `Look=` gets `!_shipController._playerAtFlightConsole`
    (`ShipCockpitController._playerAtFlightConsole`; `AllowFreeLook()` = at the console, not in the landing camera). The
    profile reloaded live and logged `gameplay view off: !_shipController._playerAtFlightConsole is false` in the seat. Ship
    free look (`_degreesX`/`_degreesY` while free look is held) isn't covered.
  - **Regression in PowerWash Simulator (user, same day):** with the body's own up, the gyro's yaw on `HeadTurn` (YawParent=1)
    flipped the stick fallback on and off every 1-3 s ("the game undid the gyro's camera writes"); the pitch was confirmed.
    HeadTurn hangs from an upright root and seems to carry the look's pitch too, so its own up is tilted. Now the yaw turns
    around the up of the body's **parent**, and around its own only at the root (Outer Wilds' `Player_Body` has no parent):
    `up_of`, `add_yaw_about`, `yaw_between_about` in `unity_quat.hpp`, engine `body_up`, the probe's `turn_transform`; tests
    for a pitched head under an upright parent and a body on a planet's side. Not rerun in either game yet.
  - **Then Outer Wilds fell back to the stick again** (flapping every 0.5-5 s, right after load) with the parent's up, though
    the earlier run with the body's own up had none: `Player_Body` most likely hangs from some frame there (a sector or an
    attach point; not confirmed). Rule now (`yaw_up_from_parent`): the parent's up only when the body leans from it by a
    pitch alone (its right level in the parent's frame, |right . parent up| < 0.1), else its own up. The engine logs
    `unity: the yaw body turns around ...` when the choice changes, to confirm which one each game takes.
  - **Next run:** `the yaw body turns around its own up (no parent)` (so Player_Body is a root, and the parent theory above
    was wrong), and the stick fallback still flipped on and off every 0.5-5 s. The measure is right now, so the game really
    puts the yaw back: Player_Body is a Rigidbody, and physics sets an interpolated body's Transform from the Rigidbody's pose
    every frame; a Transform write sticks only when a physics step follows it before the next render (the game itself turns it
    in FixedUpdate). Now the engine also writes `Rigidbody.rotation` when the yaw body has a Rigidbody (`body_rigidbody`,
    found once per body, logged). The probe's body test doesn't yet.
  - **Decision (user):** the first fix worked in Outer Wilds; the later ones (the parent's up, the pitch-only rule, also writing
    `Rigidbody.rotation`, a temporary yaw diagnostic) didn't, and are gone. The own-up yaw is now opt-in per profile:
    `YawAxis=Own` (`UnityProfile::yaw_own_axis`), with the first fix's `add_local_yaw` and `local_yaw_between`; every other
    YawParent/YawObject profile (PowerWash Simulator, The Planet Crafter) and the probe's tests are back to the world yaw and
    world-Euler yaw measure they had before 2026-11-12. `profiles/OuterWilds.ini` has `YawAxis=Own`. Note: for a root body
    the later "own up" version was the same math as the first fix (unit-tested before it was removed), so the fallback seen
    with it may be timing (frame rate against physics steps) rather than the code; to be watched.
  - **The first fix restored (`YawAxis=Own`) fell back too:** the stick fallback flipped on and off every 0.5-2 s right after
    load, as with every later version. So the earlier run without fallback was luck or a different situation, not that code.
    **Decision (user):** `YawAxis` removed again; back to the yaw around the parent's up when the body leans from it by a
    pitch alone, else its own (`body_up`, `yaw_up_from_parent`), the `Rigidbody.rotation` write (`body_rigidbody`), and the
    probe's `turn_transform` with the same up. Decompiled facts: `PlayerCharacterController.UpdateTurning` (FixedUpdate)
    turns `_transform.rotation` (so it starts from our write); `AlignPlayerWithForce`/`AlignWithDirection` align the body
    to gravity through angular velocity (`SetAngularVelocity(0)` + `AddAngularVelocityChange`); `OWRigidbody.GetRotation`
    reads `_rigidbody.rotation`. Temporary diagnostic (`g_yaw_debug`, first 120 yaw writes): what the Transform and the
    Rigidbody read back at once, and next frame how far the body turned against the write and whether a physics step
    (`Time.fixedTime` changed) ran in between. Remove it once the cause is known.
  - **Cause found (diagnostic run):** the game keeps every yaw write. Next frame the body had turned exactly what was written
    (to 0.001 deg), with a physics step in between every time, and Transform and Rigidbody read back the same at once. The
    bug was ours: the profile frame clears `state_yaw_` (with `state_pitch_`) before reading the scene, so the "accumulated"
    body yaw was only that frame's turn. With steady gyro motion, each frame's yaw equalled the previous write's base, and
    the stick fallback judged every write undone. A fallback probe write after a pause looked kept, hence the flapping.
    This was in every version since the frame-to-frame yaw measure, including the first fix, and likely is PowerWash's
    regression too (its HeadTurn uses the same measure). Fixed: the sum lives in its own member `body_yaw_`. The
    `Rigidbody.rotation` write is removed (not needed); the diagnostic stays for one more run.
  - **User verdict: works** (no stick fallback in the log, standing on a planet). The diagnostic is removed.
  - **Zero-g with the suit (user):** the gyro turns the view, the right stick doesn't. Decompiled: there the game takes no
    look input on the camera (`PlayerCameraController.UpdateInput` skips when `PlayerState.InZeroG() &&
    IsWearingSuit()`); the right stick goes to `JetpackThrusterController.ReadRotationalInput` (`InputLibrary.yaw`/`pitch`),
    which `ThrusterModel.FireRotationalThrusters` turns into angular acceleration of the body. Not yet known whether the stick
    fails there without Gyro4All too, or because the gyro's Transform writes to Player_Body every frame cancel that rotation.
    **User test:** with the gyro paused the stick turns, so the gyro's writes cancel it. The player's thrusters likely rotate
    by hand (`_usePhysicsToRotate` false: `UpdateManualAngularVelocity` -> `OWRigidbody.AddRotation` ->
    `_rigidbody.MoveRotation(delta * _rigidbody.rotation)` in FixedUpdate); a Transform written outside physics is synced
    only at the next simulation step, which most likely drops that MoveRotation. Now, when the yaw body has a Rigidbody
    (`body_has_rigidbody`, looked up once per body, logged), the engine calls `Physics.SyncTransforms()` right after the
    write. Not yet tested in game.
  - **User verdict: all good** (the stick and the gyro both turn in zero-g; standing on a planet works). The log shows
    `the yaw body has a Rigidbody: physics takes the gyro's yaw at once`. Still open: 5 short stick-fallback spells
    (0.5-2 s each) within about a minute of that session, after 7 minutes without any. Not known where the player was; likely
    zero-g, where the thrusters' spin carries on after the stick is released (rotational inertia), which the fallback's
    verdict doesn't allow for (it only skips frames while the stick is deflected).
  - **User, same day:** PowerWash Simulator works again (so its regression was the yaw-accumulation bug too); in Outer Wilds
    the gyro works standing in the ship.
  - **Probe: angles in the body's frame (user asked to try).** `read_angles` now reads a camera's angles in the frame of the
    body it hangs from (`find_body_parent`: nearest ancestor with a CharacterController or Rigidbody; cached per camera,
    looked up again every 5 s, the bodies listed once per 5 s instead of per call). Pitch and yaw are taken relative to the
    body, plus the body's own yaw summed frame to frame around its up (`angles_in_body` in `unity_quat.hpp`, `body_angles`
    in the probe). `sample_xforms` compares the Transforms in the same frame. For an upright body this equals the world
    angles (unit-tested), so other games should see no change; with no body, still the world's. Tests: upright equals
    world; tilted bodies give the look's own angles; a body yaw adds to the yaw. Not yet run in game: to check, the probe
    finding Outer Wilds' view with no profile, and a game it already handled (PowerWash Simulator) still found.
  - **First probe run with it (user, profile set aside as .bak):** better (the watched turns now got past turn 1: 6 captured),
    but no profile. Two causes. (1) The search with no input never nudged anything ("nudges: 0 value(s)", no nudge line in
    15 s): it waits for every camera of the scene to be still, and 16 cameras there sit on bodies that turn by themselves.
    (2) The pick chose `RemoteViewerCamera < Prefab_NOM_RemoteViewer < Interactibles_TimeLoopRing < TimeLoopRing_Body` over
    `PlayerCamera < Player_Body`, by its drift. `PlayerCameraController._degreesY` scores as a candidate (camera class, on
    the camera rig, word "y"). Fix: each watched camera learns its drift at rest (degrees per second, from reads with no
    look input and nothing nudged; a read more than 3 deg/s off is an event, not drift) and the nudges and the pick see its
    turn with the drift taken out (`watch_drift`, `turned_since_base`). A camera still turning by itself beyond its drift
    for 3 s with no input is left out of the search, logged (`mark_restless`). Not yet run in game.
  - **Next run (user): the probe wrote a profile at the title screen, before the menu** (`ObjectType=OWCamera`,
    `PitchObject=_mainCamera`, `YawParent=3`, Source=auto): the search with no input found no float, so it guessed
    Transforms by name (the camera, its ancestors `CameraSocket`/`Background`/`Scene`), and a 3-degree turn of each stayed
    put on the title camera, which nothing rewrites. The same tests ran at the title in the run before and failed (the
    camera has no body, so neither change above touches that path; likely luck then). Fix: a result of Transforms alone,
    with no float and no player turns measured (`yaw2`, `pitch2` both 0), isn't written (`xforms_write` gives up). None of
    the six Source=auto profiles in `profiles/` is Transforms-only.
  - **Next run (user):** the title screen wrote nothing (fixed). In gameplay the search with no input still nudged 600 floats
    with no camera moving (no `probe: nudge` line, no camera marked restless), and the pick again chose RemoteViewerCamera,
    which really turns with the player's look (it copies the view) and won by its place in the list. Likely `_degreesY`
    wasn't among the 600 of about 22,400 floats: its name scored on "y" alone (score 9). Fixes: "degrees"/"degree" are
    look words for `discovery_score` (now 12) and `look_named`; the pick takes Camera.main when it turned at least 0.7 of
    the best camera's turn; the probe log lists the 20 floats nudged first and the lowest score nudged (diagnostic). Not
    yet run in game.
  - **Probe found it (user's run, no profile):** at the title the Transform guesses passed again and were not written
    (fixed). In gameplay the search with no input verified the yaw on parent 1 but no pitch: `_degreesY` was 80 at the wake-up
    (looking up, at the game's clamp), so a +0.25 nudge was clamped back. The pick took `PlayerCamera < Player_Body` on the
    third watched search (Camera.main preference), and the player's turns verified `PlayerCameraController._degreesY` (asked
    3.0, moved 3.0) and yaw on parent 1. Written: `ObjectType=PlayerCameraController`, `PitchPath=_degreesY`,
    `PitchPerDegree=1`, `YawParent=1` (the hand-made profile's keys exactly), plus `ZoomReference=_playerCamera._viewmodelFOV`
    (`Vertical`), and no `Look=` (the probe can't find those). The ZoomReference is doubtful: it is the viewmodel's FOV (70),
    not the game's look reference `_initFOV`, so it may be off when the player's FOV setting isn't 70. Open: a nudge at a
    clamp could also try the other way.
  - **Still open:** the probe can't find this kind of view by itself: its angles are world Euler angles, and a drifting, tilted
    frame needs them relative to the body's up with the drift subtracted. To check in game: the body yaw sticks (Player_Body is
    an OWRigidbody; the game itself writes its Transform), seated in the ship, zero-g, the map. Zoom: the game scales its own
    look by `fieldOfView / _initFOV`; Camera.main's FOV is read by `ZoomSource=Auto`.

- 2026-11-12 **PowerWash Simulator (Unity IL2CPP, no profile): the probe found a view, lost it, and found nothing again;
  probe notices now stay on screen; the camera's ancestors are candidates** (built, 1205 checks pass; not run in game yet).
  - **The game's look** (probe log, user's run, DualSense, Steam Input not on the pad): camera `PlayerCamera < HeadTurn <
    PlayerCharacter_Default(Clone)` (Camera.main; also `Third Person Camera`, `UIClearCamera(Clone)`, `TimeLapseCamera`).
    Pitch: `PWS.PlayerCameraController <VerticalLookRotation>k__BackingField` (degrees, -1 per degree up; test kept and
    turned 3 of 3). Yaw: `PWS.PlayerCameraController <HorizontalLookRotation>k__BackingField`, `<ThirdPersonHorizontalLook>`,
    `PWS.CharacterVisuals.m_prevHorizontalRotation`, `PWS.CharacterVisualsThirdPerson.m_facingAngleTarget` follow the camera
    1:1 (r=1.000) but the game rewrites all of them: copies. They hold the yaw **relative to the root**: the root's yaw stays
    141.0 while the camera goes 141 -> 146.2 with HorizontalLook 5.15, so the turn is made on `HeadTurn` (parent 1) or below.
    `PWS.PlayerInput <LookRaw>k__BackingField.x/.y` (and `PWS.CursorInput`'s) are the look input: a 0.25 nudge turned the
    camera 4.5-4.65 degrees and kept turning (a rate, not an angle; Rewired namespace skipped). XInput not shown (the game
    reads the pad over HID), so the stick fallback turned nothing.
  - **Why it "disconnected":** an earlier search's body test turned the root (parent 2, the Rigidbody) 3 degrees: the camera
    hangs from it, so it passed and went into the profile as `YawParent=2`; the first stick turns didn't move the root and
    the engine took it back (`Rejected=parent 2`, the profile's only line now). After that no search had a yaw: the body is
    rejected, the Transforms the scripts hold were 200 of the cap (`kMaxXforms`) filled by UI RectTransforms (inventory grids,
    glyphs; the discovery guesses by name were `ContentViewBase.m_contentRoot` and VFX roots) and HeadTurn wasn't among
    them. The last probe-key run captured 4 turns and never tested: most likely under 15 degrees of pitch in total, and the
    "turn up and down" notice is shown for 10 s only.
  - **Probe changes (`unity_probe.cpp`):** (1) a status notice refreshed every second for the whole run, quiet searches
    included: the phase, what to do or not to touch, turn k of 3 with degrees so far, pitch so far against 15, "STOP",
    "LET GO of the controller" while a test waits, "paused" in menus, and the probe key to cancel; the one-off notices it
    replaces are gone (results, cancel and "can't run" remain). (2) The camera's ancestors up to its body are Transforms to
    compare and test for the yaw (`Xform::parent`, result `YawParent=N`, rejection `parent N`): with the player's turns the
    highest one that turns with the camera ranks first; with no turns every ancestor is tried highest first, after the body's
    own test, and a rejected body is skipped, so PowerWash's next search tries HeadTurn. (3) With the player's turns, a body
    whose yaw didn't follow them isn't tested (it only carries the camera). (4) UI RectTransforms are left out and the camera
    rig's scripts' Transforms are collected first. (5) Logged only: `hier` lines (each ancestor's yaw against the camera's)
    and `rot` lines (scripts' Quaternion fields that follow the camera), for where to look if HeadTurn is rewritten too.
  - **Rerun (user, same pad/connection):** the search with no input found it in 17 s: pitch `VerticalLookRotation` (nudge, test
    3 of 3), yaw `YawParent=1` (HeadTurn, the first ancestor guess, test 3 of 3); profile `ObjectType=PWS.PlayerCameraController`,
    `CameraField=m_camera`, `PitchPerDegree=-1`, `Source=auto`; both axes confirmed by the stick (`the stick or mouse turns
    the yaw/pitch that was found: confirmed`). `PWS.PlayerCameraController.m_horizontalLook` is a Transform field holding
    HeadTurn (`m_rigTransform` -> `Rig_PlayerArms < RigOffset < PlayerCamera`). **Bug (user): after a while the game's own
    right stick turns the camera extremely slowly, even at maximum sensitivity, and stays slow with the gyro off; once the
    camera shot up while level with almost no motion.** Not explained by the log (no probe or engine event at that time;
    the user was also changing GyroLib settings: `gyrolib.ini` reloads, bias reset). Guess: HeadTurn is the head's offset
    from the body, and the gyro's yaw on it pushes that offset where the game slows its look (`m_cameraBounds` 30/15,
    `m_RigRotationRange` 32.5/18, `m_staticLookSpeedFactor`). Diagnostic added: F7's dump now has `hier` lines for
    Camera.main and each ancestor (world pitch/yaw and local pitch/yaw under its parent). Asked for F7 dumps while the stick
    is normal and while it is slow.
  - Next: rerun PowerWash with the probe key (turns with clear up/down); see whether parent 1 (HeadTurn) passes and stays
    confirmed by the stick. If HeadTurn is rewritten as well, the `rot` lines or a write to `LookRaw` (an input route) are the
    leads.
- 2026-11-11 **Unity: what PR 32 (MOUSE: P.I. For Hire, external contributor) found, ported onto the existing Unity module;
  the probe now tests Transforms the scripts hold** (built, 1057 checks pass; not run in game: neither MOUSE nor the existing
  Unity games were retested). The PR had been written before the Unity module and replaced it, so it wasn't merged; its
  findings, from the contributor's tests (GameSir Cyclone 2 in DS4 mode, no Steam Input; `XInput=1` and `XInput=2`):
  - **MOUSE's camera** (Unity 6000.3.13f1, Mono, `Mouse.dll`): `Mouse.CharacterMovement.PlayerRotationBehaviour.Update` reads
    the camera rig's `localEulerAngles.x` (`Player.cameraRigController`'s Transform) and the body's `eulerAngles.y`
    (`Player.characterController`, a serialized `MouseCharacterController`) every frame, adds stick/mouse in degrees, clamps
    the pitch to `RotationBehaviourSettings.MinPitch/MaxPitch` (-90/90) and writes both back. No float holds the angles, and
    the camera follows the rig through Cinemachine, so neither `Camera.main`'s Transform nor `YawParent` reach them. Gates:
    `Time.timeScale` 0 (pause); the game's `InputManager` disables the whole Player action map in menus, dialogue and
    cutscenes, so `Player.inputs._controls.m_Player_Look.enabled` is its own "can look"; the hub is a car with `Player`'s
    GameObject inactive. Zoom: `SecondaryWeaponAbilityScope` sets the virtual camera's vertical FOV,
    `CameraFOVController._baseVerticalFOV` is the unzoomed one. Not turned: the boss cannon (`CannonViewfinder`) and noclip.
  - **`Cursor.visible` has no getter in that build** (managed code stripping keeps the setter only): `read_gate` gave no cursor
    at all, so a profiled game turned in menus. Now, only when that getter is missing, `Cursor.lockState` None counts as a
    menu's cursor (Confined doesn't); games that have the getter read exactly as before.
  - **Unity 6 reads gamepads through Windows.Gaming.Input** (`Player.log`: `Using Windows.Gaming.Input`; `RoGetActivationFactory`
    of `Windows.Gaming.Input.Gamepad`/`RawGameController`, imported from `api-ms-win-core-winrt-l1-1-0.dll`) and loads
    `XInput1_4/1_3/9_1_0` only when that fails, so with `XInput=2` the game had no controller (WGI doesn't see the shown
    one). New `Engine::wgi_falls_back_to_xinput()` (Unity only): with `XInput=2`, `RoGetActivationFactory`/`RoActivateInstance`
    in the game modules answer `REGDB_E_CLASSNOTREG` for `Windows.Gaming.Input.*` (log `the game's Windows.Gaming.Input class
    ... refused`); then `Player.log` says `fallback to XInput` and the game reads the shown controller. The PR's
    `GetProcAddress` translation of XInput wasn't taken: `managed_input()`'s export hooks on the XInput DLLs already catch
    calls through run-time lookups.
  - **Profile keys** (`unity_profile.cpp`, unit-tested): `PitchObject=`/`YawObject=` (a path to a component or GameObject whose
    Transform holds the angle; turned with the same world-yaw / local-pitch quaternion turn as `YawParent`; used only when the
    axis has no float or parent, so existing profiles read as before), `Look=` (bool conditions, `!` negates; view off with
    `unity: gameplay view off: <condition> is false`), `ZoomReference=` (path or number; axis below). Paths: a name with no field
    is read through `get_<name>` (fields first, so paths that worked resolve the same way). `CameraField=` now also takes such a
    property. `profiles/MOUSE.ini` written in this format from the PR's findings (ObjectType=Player); untested.
  - **Probe** (`unity_probe.cpp`): the scan also lists the Transforms the scripts hold (component/GameObject fields, one plain
    object deep, up to 200, `xf` lines in `Gyro4All-probe.log`); the capture correlates their own yaw/pitch with the camera's
    (`transform_score`: about 1 degree per degree, same direction); they get a live 3-degree test (phase `Xforms`) only for an
    axis that no float and no camera parent passed: after the float tests, after a failed body test, and with no pitch float
    after 5 turns (floats keep their 3). With no turns measured (the search with no input) the likeliest 4 by field name
    (`transform_discovery_score`: rig/head/camera for pitch, body/character/controller for yaw). Result keys PitchObject/YawObject,
    YawObjectType when the yaw's script differs; rejections are `<class> @<path>`. Cinemachine 2/3 virtual cameras' follow and
    look-at targets now count as the camera's rig (deeper float scan, nudge order).
  - Limits: a Transform the game doesn't read back but the camera hangs from (a holder under the body) also passes the live test;
    its yaw would drift from the body's walking direction. `Source=auto` results are still confirmed by the first real turns.
  - **In game (MOUSE, user, DualSense USB, `XInput=1`, Steam Input not on the pad):** profile read, gyro turns the view, `Look=`
    toggles in menus and the hub; `Cursor.visible` getter missing as expected (`cursor 0, lock state 1`). **Bug: Adapt to Zoom at
    x0.563 on foot**: `the game's field of view 72.5, unzoomed 105.0 (vertical degrees)`. `Camera.fieldOfView` is vertical (72.5),
    but `_baseVerticalFOV`, despite its name, holds the in-game FOV option in horizontal degrees (105 horizontal = 72.45 vertical
    at 16:9); the PR's own code took it as vertical too. Fix: `ZoomReferenceAxis=Vertical|Horizontal` (`unity_fov.hpp`,
    unit-tested); empty = told from the camera (`FovAxisVote`: 30 unzoomed frames where the camera's FOV equals the value in one
    axis, 4x the other's; no compensation until then), and an explicit key the camera contradicts is logged. MOUSE.ini now has
    `ZoomReferenceAxis=Horizontal`. The probe, with a verified camera, now picks `ZoomReference=` itself
    (`fov_reference_match`: a float named fov/fieldofview, not zoom/aim/current/min/max/speed/..., equal to the camera's FOV in
    either axis, base/default/normal names first, reached from ObjectType's object directly or through one of its fields) and
    writes the axis it matched. 1205 checks; not rerun in game yet.
  - Next: rerun MOUSE (on foot x1.0, scope below 1), once without the profile to see the probe find the view and the FOV, and
    recheck one existing Unity game (The Planet Crafter or Subnautica) for no change.

- 2026-11-10 **RAGE (2011, id Tech 5, Steam 9200, `Rage64.exe`): detection.** Gyro4All 1.11.0 loaded (winmm.dll, OpenGL pump thread, panel,
  DualSense samples) but took it for id Tech 6: RAGE has DOOM's `base\gameresources.resources` marker, not TNO's `master.index`/`chunk0.resources`.
  Type info 2856 classes, none of the player's fields; RTTI `idGameLocal` exe+0x1973AB8, `idPlayer` exe+0x19A4D38, `idPhysics_Player` exe+0x1C06E58;
  the exe has the `idUsercmdGenLocal` RTTI name. Change: `base\streamed.resources` + `virtualtextures\` mark id Tech 5 before DOOM's marker.
  Plan: `games/RAGE/MODDING_PLAN.md`.
- 2026-11-11 **RAGE: gyro works on foot** (user-confirmed, DualSense). `idUsercmdGenLocal` exe+0x290BE80, input angles +0x10 (a +30 yaw write
  turned the view). RAGE's own offsets (TNO's are wrong here): physics pointer idPlayer+0x340; the physics object holds repeated
  player-state blocks: command angles short[3] at physics+0x30a6 (SHORT2ANGLE), command time at +0x30c4 (new every tick: the pause gate),
  float view angles at +0x3120 (copy at +0x31b0); deltaViewAngles not located (0 on foot), the check takes view = command. The heap scan
  missed the player: RAGE's idPlayer is 8-aligned, `scan_region` only read 16-aligned qwords (now 8).
  - **Vehicles:** the player's view and command angles freeze while the vehicle camera keeps resetting the input angles to 0; the gyro
    there moved the vehicle camera. Gate: gyro off while the command stays >5 degrees from the input angles for 250 ms (log `idtech: RAGE:
    the player's command no longer follows the input angles`). Not yet tested in game.
- 2026-12-02 **RAGE: zoom compensation (FOV).** Memory diff unscoped/scoped/unscoped: the player's render view holds `fov_x`, `fov_y`
  at +0x18 (85.43/50.53 unzoomed, 27.42/14.22 through a scope, ramping through ~55/30), pointer at exe+0x29b59e0 (no RTTI owner; the
  same build in the Steam and another store's install). Also follows it: `[exe+0x2aaa498]+0xa10`. An 80 -> 25 pair (heap, 3 copies)
  looks like the base and zoom targets. Change: the idTech gate reports fov_y as the current FOV on foot (RAGE only), checked by its
  x/y aspect; reference = widest fov_y seen on foot, or `ZoomReferenceFOV=`. Builds; not yet tested in game.

- 2026-11-10 **RDR2: flick stick 180s in first person turned only 126-136 degrees and drifted; 90s and third person
  exact (user report; flick style 1, snap 1, 150 ms).** Not the Cyberpunk cause (RAGE has one view, no camera matching).
  Read-only sampler `games/RedDeadRedemption2/flick_sampler.py` (active camera at ~1 kHz; stored front `+0x7b0`, else
  the frame's forward row `+0x30`, as `read_view`): third person (`exe+0x339a6c0`) 90.0 and 180.0 every time; first
  person (`exe+0x3396310`, no stored front, the gyro turns its frame) 126-136 degrees on 20 flicks. In each, the game keeps
  the written row up to ~88-106 degrees, then each update moves it back to a heading that trails the turn (88, 91, 95,
  100, 106, 113 degrees from the start, the same in every flick): the first-person camera stays within ~88 degrees of
  the body, which follows at a limited, rising speed; the turn past that edge is lost. Fix (`rage_engine.cpp`): on the
  first-person camera, the yaw an update took back from the last write (at most that write's turn) goes again with the
  next frames' turns (and in `after_frame` on frames without a turn) until the body takes it; dropped by a turn the
  other way, another camera, or after 1.5 s. Log `rage: the first-person camera held back ... carried to the next
  frames` once. Builds, 1034 checks; **user-tested: first-person 180 flicks work** (DualSense shown as XInput, not under
Steam Input; the connection wasn't recorded). Also seen once: right after a first-person flick the view
  eased back ~80 degrees over 1.3 s by itself (not explained).
- 2026-11-10 **Cyberpunk 2077: GyroLib's flick stick (defaults, duration 150 ms; NativeFlickStick=1) turned only 20-50
  degrees instead of 90/180 (user report).** Sensor pacer ruled out (the real `sensor_pacer.cpp` over a simulated 90 degree
  flick delivers it all; here it runs in GyroLib's burst mode anyway) and REDengine's `limit_turn` doesn't limit on-foot yaw.
  Read-only sampler `games/Cyberpunk2077/flick_sampler.py` (body heading at ~1 kHz against the status lines' `applied yaw`):
  the body turned exactly what Gyro4All wrote (-8.5 vs +8.5 over 30 s, no steps back), so no writes lost; the turns were
  +35, -21, -50, +27 degrees in 17-79 ms, i.e. GyroLib's flick itself ended early. Cause, in the log: every flick logged
  `camera on foot -> cinematic` and back 1-2 ms later. The view is classified by matching the FPP camera's orientation
  with the active camera data, a copy a frame older; the matched camera's tolerance (`kContinueDot`, ~20 degrees, MODLOG
  2026-11-05) is less than a flick's turn between them, so one frame read as cinematic (view 0) and GyroLib cancelled the
  flick there. Fix (`red_engine.cpp`): the tolerance of the camera matched last frame is 20 degrees plus the turn Gyro4All
  wrote in the last 100 ms (`note_own_turn` in `apply`). Builds, 1034 checks; user-tested: flicks turn the full 90 and 180 degrees again (DualSense, native pad flick stick; the XInput route is not tested). Repeated left-right flicks drifting a few degrees is GyroLib's free pivot plus circular turning (`flick.snap=0`, `flick.style=0`), not a loss: `flick.snap` 1 or 2 with `flick.style=1` makes them return exactly.
- 2026-11-10 **Cyberpunk 2077: sitting on a chair (a workspot) turned the view in little steps and drifted (gyro Always
  On).** Log: `can't write the first-person view (neither on foot nor seated): gyro as right stick`, then the blind stick
  fallback (default dead zone 0.20 / curve 1.50: pulses to get past the dead zone, and any leftover motion integrated by
  the game; GyroLib's bias read 0 for a while after two `gyrolib.ini` reloads from the panel, not investigated).
  Read-only sampler (`games/Cyberpunk2077/chair_sampler.py`, ReadProcessMemory every 50 ms; follows the FPP camera's
  address in the log, since the game replaces the player's camera at some transitions). On the chair: moveComponent
  `+0x158` 0, FPP `+0x400` 0 (so neither on foot nor in a vehicle seat), FPP `+0x418` 1 (0 on foot, 1 seated), FPP
  `+0x454`/`+0x460` 7/50. The look node turns the head as in a vehicle seat: yaw `+0x1AC` and pitch `+0x1B0`, read back at
  FPP `+0x42C`/`+0x430`, clamped to the FPP limits `+0x3E0`/`+0x3E4` (-47.3/58.6) and `yawMaxLeft/Right` `+0x3E8`/`+0x3EC`
  (62.3/-57.7; yaw grows to the left; the look yaw stopped at 62.3 and -57.6). Held 11.2 degrees for 6 s with the stick
  released: no recentring. Sitting down (~3 s) and getting up (~3 s) the limits ramp (+-80/+-180 <-> the chair's) and FPP
  `+0x430` stays frozen while the look node moves (the camera follows the animation). Fix (`red_engine.cpp`): chair =
  `+0x158` 0, `+0x400` 0, `+0x418` 1; written like the seat (look yaw + pitch) within the FPP's yaw and pitch limits, only
  once the limits have held 300 ms and the look node's totals (`+0x1BC`/`+0x1C0`) match the FPP outputs within 10 degrees;
  no nudges. And whenever the FPP camera is active but its sources can't be written (sitting down, getting up, states not
  known yet) the gyro is off (no gameplay view) instead of the blind stick fallback (`... : gyro off`); the status line says
  why. On-foot view (view 1) on the chair. Builds, 1034 checks; not tested in game yet; `Gyro4All-v1.11.0.zip` repackaged.
- 2026-11-10 **Cyberpunk 2077 (1.10.1, user report): no gyro on foot, `view=cinematic` and `gyro enabled=0` the whole
  session (L2 hold and Always On both).** The log: `gameFPPCameraComponent keeps the active camera's orientation at +0xd0`,
  then `camera on foot -> cinematic` 170 ms later; "on foot" again only for under a second at two moments in 10 min.
  Our 2.50 test had learnt **+0xF0** (world orientation). +0xD0 is `entIPlacedComponent.localTransform`'s orientation
  (relative to the PlayerPuppet), equal to the world one only while the player faces world heading ~0, as on the first
  frame here. `orientation_offset` kept the first offset that matched on one frame, scanning up from +0x90, for that
  class for good. Fix (`red_engine.cpp`): an offset is kept only after it matched through a 10 degree heading sweep;
  until then any offset matching this frame counts (gyro on right away). The vehicles' third-person camera ("matched once
  then not") was likely the same bug: if it is learnt now, it reports no gameplay view (no gyro, no stick fallback), as
  before. Also: the FPP camera learns only on foot (FPP `+0x400` = 0; seated, a head turn in a vehicle facing heading 0
  would sweep the local orientation too), and a kept offset that stops matching is replaced by another that matches
  through the same 10 degree sweep (`... at +0x.. now (... +0x.. stopped matching)`), so a wrong one can't last the
  session; after an offset is kept, other offsets don't count until they replace it. Builds, 1034 checks; not tested in game. `Gyro4All-v1.11.0.zip` repackaged with this fix (version kept at
  1.11.0 on the user's choice; the zip also carries the uncommitted Glacier look changes in the working tree).
- 2026-11-08 **RDR2 (`kSettingAPI_Vulkan` in `system.xml`): GyroLib's panel shows but not the "Gyro4All settings" window; fix
  built, in-game test pending.** No `captured Vulkan swapchain` line: the panel goes through DXGI (`captured D3D12
  swapchain`; why a Vulkan setting ends on D3D12 is not established). The game captures a swapchain for one window, 2.5 s
  later another (same handle slot, new uniquifier: the first window was destroyed). GyroLib's overlay moved to the new
  swapchain, gyro4all.dll stayed on the dead HWND: `follow_window` only saw `g_window`, which the DX12 path never set, and
  `api_set_window` refused DX12 mode. So `GetClientRect` failed, `io.DisplaySize` was 0x0 and `RenderDrawData` returned at
  once with no error. Fix: `overlay::attach` passes the captured DX12 window to `panel_host::follow_window(dx12_window)`
  (a D3D10/D3D11 swapchain the game also makes does not move a DX12 panel) and `api_set_window` accepts DX12 mode.
  Expect `the panel's input moves from window ... to window ...` in the log.

- 2026-11-07 **DUSK (Steam, Unity Mono x64): controller fixed with the game's own `controllermode = ds4`; no code change.**
  Symptom (DualSense, no Steam Input): menu buttons mixed up, in game the view looked up and spun. Not our XInput: the log
  has `DualSense ... not shown: it imports the HID library` (UnityPlayer.dll opens 054C:0CE6), the game reads the pad
  itself. Decompiled `Assembly-CSharp.dll`: input is only Unity's Input Manager (`Input.GetAxis("joystickaxisN")`,
  `GetButton`); `XInputDotNetPure` only for rumble. `MyInputManager.LoadControllerBindings` reads `mappings/<preset>.ini`
  `[SETTINGS] controllermode` -> `Gamepad.Ds4` (right stick axes 3/6, South = button 1) or `Gamepad.X360` (right stick
  axes 4/5, South = button 0). All four shipped presets say `xbox360`; with a PlayStation pad axes 4/5 are L2/R2 resting
  at -1, hence the view pinned up and turning. User set `controllermode = ds4`: fixed (and `DualSenseAsDualShock4=1`
  learned). Gyro view: `MyMouseLook` `xRotation`/`yRotation` (shipped as `profiles/DUSK.ini`). Gyro4All's XInput can't
  serve this game: Unity's legacy joystick input doesn't see an XInput-only pad and the Input Manager axes
  (`GetAxis`/`GetButton`) aren't hooked (The Forest only covers `JoystickButton` keys). `docs/GAMES.md` row added.

- 2026-11-07 **1.11.0 — Unity engine module** (MSVC 14.51, 1022 checks pass; `Gyro4All-v1.11.0.zip`). Since 1.10.1: new
  Unity module (Mono and IL2CPP, `src/engines/unity/`): `Camera.main`'s rotation as the generic view, `[Unity]` profiles
  for script floats or a body's Transform, the camera probe (with the input-free search `probe_discover`), new profiles
  (Metal, Risk of Rain 2, Subnautica, TheForest, Viewfinder; Borderlands4 for Unreal), and the probe crash fix below.
  Mostly build and unit tests; each entry says what ran in game. Unity entries from 2026-11-06 on.
- 2026-11-07 **The Planet Crafter Demo (Unity 6000.0.59, Mono): the automatic probe crashed the game (twice). Fixed, built;
  last fix not run in game.**
  - Discovery scanned 572 scripts (2110 floats), nudged 244 look-named floats: none turned the camera. Fallback body test:
    the camera's body is 1 level up (CharacterController/Rigidbody), `yaw on parent 1` passed (asked 3.0, moved 3.0). Crash.
  - Crash 1 (`Player.log`: `Transform:get_rotation_Injected` <- winmm): `unity_probe.cpp`'s body test pitch stage turned
    `g.camera`, the **Camera component**, as a Transform (also in the undo on probe key / lost gameplay). Fix:
    `body_target()` (camera's own Transform for pitch, the parent for yaw) and `body_undo()`. Retest: both stages passed
    (asked 3.0, moved 3.0, kept), profile written (`[Unity] YawParent=1`, `Source=auto`).
  - Crash 2 (`end()` -> `release_scene()` -> `mono_gchandle_free`, dump symbolized with cdb): this Mono
    (`mono-2.0-bdwgc.dll`, Unity 6) has pointer-sized GC handles; the classic `mono_gchandle_*` take/return 32 bits, so the
    handle was truncated (0x2D6A3401600 -> 0xA3401600). Fix (`unity_runtime.cpp`): use the `_v2` exports
    (`mono_gchandle_new_v2`, `_new_weakref_v2`, `_get_target_v2`, `_free_v2`) when all four exist, else the classic ones
    typed 32-bit. IL2CPP unchanged. Older Mono games with handles below 4 GB never showed it.
  - Debug note: the PDB name was stored as literal `%%%winmm.pdb%%%` (`/PDBALTPATH:%_PDB%` via the VS generator); now
    `/PDBALTPATH:$<TARGET_PDB_FILE_NAME:...>`. For older builds copy the PDB under that literal name next to the DLL.
  - Run of the fixed build: yaw and pitch turn, but after looking up with the stick and down with the gyro, the next stick
    touch puts the camera back up. Decompiled: `SpaceCraft.PlayerLookable` is disabled in `Start` (its `Update` never
    runs); `InputOnLookDirection` calls `UpdateRotation`, which clamps `_pitch` to `+-MaxPitch` (80) and sets
    `m_Camera.transform.localEulerAngles = (_pitch, 0, 0)`; body yaw via `transform.Rotate`. So the camera pitch is rebuilt
    from `_pitch` on input, and a write to `_pitch` alone only shows on the next input (why nudges never saw it).
  - New `[Unity]` key `PitchTransform=1` (`unity_profile.cpp`, `turn_pitch_transform`): with a pitch float, the gyro also
    turns the camera's own Transform (after the body's yaw), in turns and recentering. `profiles/Planet Crafter.ini`:
    `ObjectType=SpaceCraft.PlayerLookable`, `PitchPath=_pitch`, `YawParent=1`, `PitchTransform=1`, `PitchLimit=80`.
    1024 checks; not run in game.
  - Automatic version (`probe_pitch_state`, `PitchStateMatch` in `unity_candidates.hpp`): for a view whose pitch is on the
    camera's Transform (`YawParent=`, no pitch float), floats of MonoBehaviours on the camera and ancestors are scanned
    once per camera; after each of the player's own turns (look input this frame and last; one sample per 0.5 degree of
    pitch) each float is compared with the camera pitch in four units (-1, 1, +-radians, wrapped 0..360; 0.05 degree
    tolerance). A float matching 5+ times over 10+ degrees, missing at most a quarter as often, is written with
    `PitchTransform=1`, `Source=auto`; the Source=auto check confirms it. Dropped after >3 misses and more than a quarter.
    `reject_auto_view` also clears `PitchTransform`. 1034 checks (`test_unity_pitch_state`); not run in game. The shipped
    manual profile means the watch only runs without it.
- 2026-11-07 **The Forest (Steam, Unity 5 Mono x64, Rewired): no controller in game even with `XInput=2`. Fixes built, not run
  in game; the controller is still open.** DualSense, no Steam Input.
  - `unity=failed`: this `mono.dll` doesn't export `mono_array_length` (required), so the whole Unity module was off. Now
    optional; `Runtime::array_length` reads `MonoArray.max_length` at +24 (32 bits). 1013 checks.
  - `XInputTrace=1`: `unity: Mono runtime attached`, `camera=true`, target `Camera.main (Mono)`. `xinput1_4.dll!XInputGetState
    called from (no module: generated code)`: a Mono P/Invoke stub calls the export directly, no game module imports it, so
    the import hooks never saw it. New `Engine::managed_input()` (Unity: true) -> `Settings::export_hooks`: inline hooks on
    the exports of xinput1_4/1_3/9_1_0. `XInputTrace` can't hook those any more (MinHook refuses a second hook; logs `could not
    be hooked`); the `the game polls XInputGetState` line and per-slot counters show the calls instead.
  - In game: slot 0 answered (1343 polls in 10 s), the menu moves with the stick and shows (A), but A does nothing. The stick
    goes through Rewired (`UICamera.GetAxis = TheForest.Utils.Input.GetAxis`), confirm through NGUI's
    `UICamera.submitKey1 = KeyCode.JoystickButton0` via `UnityEngine.Input.GetKeyDown`, which is Unity's own Raw Input + HID
    code in `TheForest.exe` and never sees an XInput-only pad. Fix: `hook_legacy_keys` (`unity_engine.cpp`) hooks the native
    `Input.GetKeyInt/GetKeyDownInt/GetKeyUpInt` (via `mono_lookup_internal_call`, Mono only) and answers `JoystickButton0..9`
    / `Joystick1Button0..9` from `xinput::shown_buttons` in Unity's Xbox order (`unity_legacy_keys.hpp`). `Input.GetButton`/
    `GetAxis` not covered. 1022 checks; not run in game.
  - Open: `TheForest.exe` was gone ~30 s after the last log line, shortly after the probe started nudging 600 floats among
    56212 scripts; unknown whether the user closed it. Rewired (2016) keeps its Windows code in `Rewired_Windows_Lib.dll` as
    a DES-encrypted resource: not decrypted.

- 2026-11-07 **Risk of Rain 2: UI focus and the still-camera wait (DualSense, no Steam Input).** Focus named real menus and
  the HUD no longer counted (`GenericMenuButton (Singleplayer)`, `SettingsEntryButton`, ..., with `MPEventSystem` (pad));
  between menus focus is gone ~1 s, and 2.6 s before the stage loads.
  - Run 1: the search started in the intro: `Scene Camera < Main Camera` is `Camera.main` and stands still while
    `Menu Main Camera` follows the pan, so the still-camera wait can't see the intro. On the stage the gyro was on (`70/s,
    99% turned`) but the camera never settled within the 10 s played (a pad in hands), so no profile was written.
  - Run 2 (build that still counted `Selectable`s): search at 1.5 s on the intro (`Cursor.visible=0 lockState=1` from the
    start, so the cursor rule allows it); the stage's new camera `Scene Camera < Main Camera(Clone)` was never searched: its
    HUD counted as a menu (`6 interactive UI elements`) for the whole minute of patience. By hand the probe verified the
    expected `RoR2.CameraRigController`, `CameraField=sceneCam`,
    `_cameraMode.camToRawInstanceData[InstanceData].pitchYaw.pitch/.yaw`, -1 and 1.
  - Changes (builds/unit tests only): until a camera has had its search the gyro waits (`probe_discovery_pending`); a menu
    ends a search without counting it; 3 s after focus goes the search restarts; the start notice is gone (it showed over
    the intro). **Nothing can say for sure that a scene is gameplay, so the search no longer relies on one try:** it waits
    for a still camera (`ViewStillness`: within 0.5 degrees for 1.5 s; the intro pans ~0.85 deg/s; 20 s patience); it
    belongs to one camera (a new camera or a menu ends it); it returns on each new camera with no wait, once 30 s later on
    the same one, and when the quiet watch sees the player turn that camera (the one real proof of gameplay). Up to 12
    searches per session.
  - Open: a first-input signal could filter the intro, but the core has no button state for engine modules. A search that
    finds a menu's own script would write a profile whose object goes away with the menu (never seen).
  - **Dead end (never run in game):** counting 3+ active `Selectable`s as a menu; a HUD easily has that many, and being
    wrong costs the gyro in gameplay for a minute (focus being wrong only costs a search).

- 2026-11-07 **Unity: the camera is found with no profile and no player input (`probe_discover`). Builds and unit tests only,
  except Viewfinder.** In none of the Unity games tried was the default camera right. Unreal has one look state
  (`ControlRotation`); Unity has none: `Camera.main`'s Transform is usually the game's output, not its state, so writing it
  gets undone or, as in Viewfinder, sticks and leaves the game's state behind. Class names are per game, so a catalogue
  wouldn't reach most games.
  - **Search with no input:** in gameplay, perspective camera, mouse captured, 1.5 s on the same camera; the gyro waits.
    Floats scored by name words and by being on a camera's rig (`discovery_score`, unit-tested; settings, limits, old
    values and effects on top skipped) get +0.25 for 100 ms, 16 at a time, split in half when a camera moves. One value
    left: the camera's turn gives its axis and units per degree (`nudge_per_degree`) and it must be kept by the game. Then
    the 3-degree live test decides; the profile gets `Source=auto`. Budget 15 s, up to 4 searches, one per camera.
  - **Yaw with no float** (classic script's `body.Rotate`): the nearest ancestor with a `CharacterController` or `Rigidbody`
    gets the live test, `YawParent=N`; pitch stays on the camera's Transform. Also serves the manual probe. Risk: a car's
    Rigidbody under its camera would take the yaw; only the check below catches it.
  - **`LookStateCheck` (the first real turn is the proof):** with stick or mouse and no gyro in the frame, 20 degrees of
    camera turn with under 25% in the state, twice in a row, removes the `[Unity]` keys, adds the object to `Rejected=` and
    searches again (nudging can't tell the look state from an effect added on top).
  - **Nothing found:** the old Scan, Pick, Capture and Test run quietly up to 5 min per camera with the gyro on and no
    notices; a new camera ends a watch that saw no turn. Ctrl+F7 starts the normal probe. A float profile with no
    `PitchLimit=` stops at 89 degrees.
  - **Viewfinder by hand (array fix):** verified `ObjectType=PlayerHeadRotation`, `PitchPath=pitch`, `YawPath=yaw`; camera
    `Player World Camera < ScreenShaker < Head < Player Body < ...`. `MoveScreenTexturesWithLook.previousHeadRotation` failed
    as `rewritten by the game`, as it should. Bug shown: `PitchPerDegree=-1.0638`, `YawPerDegree=0.7811` from the correlation
    with a lagging camera (yaw 22% short while passing the 1-degree tolerance); the live test's own measure now replaces the
    correlation's and snaps to -1 and 1.
  - **In game, profiles deleted (user):** *Viewfinder found with no input*: `PlayerHeadRotation.pitch/.yaw`, exactly -1 and 1,
    13 s after the camera appeared; stick turns confirmed both; user confirms the camera. The search went on for a second
    candidate (`PlayerMovement._lookInputVector`, `KinematicCharacterMotor._transientRotation`); now it stops at one per axis
    (a failed test comes back), a turn over 16 degrees or still going is no angle, Quaternion/Matrix4x4 fields aren't scanned.
    *Risk of Rain 2 not found* and it searched while loading/in the menu (it keeps `lockState=1` and draws its own cursor):
    used its 4 tries before gameplay. Now an active GameObject in any `EventSystem.currentSelectedGameObject` = a menu: no
    search / generic view there, up to a minute per camera; 8 tries. Open: a mouse-driven menu has no focus.
    Why it wasn't found: the state is `rig._cameraMode.camToRawInstanceData` (a `Dictionary`) -> `InstanceData.pitchYaw`; the
    scan stopped at one reference and `kTypeClass`. Scripts named like a camera or on its rig now go 3 references deep
    through arrays, `List<>` and `Dictionary<,>` values; paths gained `name[Class]`. `RoR2.CameraModes.prevGyroAngle` (the
    game's own gyro code?) not looked into.
  - **Deliver At All Costs:** `Cursor.visible=0 lockState=2` (Confined), so the cursor rule keeps the gyro off
    (`camera without mouse look`) and this search doesn't run there.
  - To verify: Viewfinder profile-less result, stick+gyro mixing, the wait's feel, Deliver, how far the name words reach.

- 2026-11-07 **Viewfinder (Epic, IL2CPP): the probe never gave its instructions, and the stick breaks the view after gyro use.**
  Fixes built, not run in game.
  - **Probe, our bug on every IL2CPP build without `il2cpp_array_addr_with_size`:** log had `probe: started` and nothing
    else. `Runtime::array_element`'s fallback put elements at offset 24 (`max_length`); `Il2CppArray` is object 16 + `bounds`
    8 + `max_length` 8, elements at 32. Element 0 read the length as a pointer, the last was lost, one camera = empty list,
    `scan_step` retried silently for ever. Fixed (with a layout check); also a start notice, a camera-count log line, and a
    notice + end after 5 empty tries. The fallback also serves `ObjectType=` lookups.
  - Stick+gyro hypothesis (from `global-metadata.dat` v31): `PlayerHeadRotation` has floats `pitch`, `yaw` (and
    `ProcessLookInput`, `UpdateHeadTransform`, ...). The generic view writes the camera's world rotation and leaves those
    floats behind. (Confirmed by the entry above.)
  - Cursor rule seen: `lockState=1` in gameplay; pause gives `lockState=0` and `no gameplay view (camera without mouse
    look)`. The status line's `applied pitch=-91` is the gyro's running sum, not the view's pitch. 942 checks.

- 2026-11-07 **Deliver At All Costs, first run of the new Unity build (Epic, IL2CPP, DualSense): no F10 panel, and the gyro
  turned the opening cutscene.**
  - **Panel, a core bug:** `panel: captured D3D11 swapchain` twice: the game's window, then 0.5 s later a second window that
    never presents (made just before Epic's `EOSOVH-Win64-Shipping.dll` hooked imports; which module is not established). It
    replaced the target. `overlay::attach` won't load `gyro4all.dll` for a target that doesn't present (Alan Wake 2 guard,
    2026-10-30) and `adopt_presented` required the DLL already loaded: neither could go first, so no `F10 pressed` line and
    the pad shortcut's panel closed at once. Fixed: adoption needs only a target idle for 500 ms (a D3D12 swapchain still
    can't be adopted). Any D3D10/D3D11 game; Viewfinder may have had it. Second run: `the panel moves to it`, `gyro4all.dll
    loaded`; the panel not confirmed by the user.
  - **Cutscene:** metadata has Rewired, `Slate` cutscenes, `DAAC.UI.CinematicManager`, `IsPlayingCinematic`,
    `IsGameplayInputEnabled`, `DisableMouse`, `CursorLockMode`.
  - **Dead end (removed at the user's request): "gyro off on each new camera until the stick or mouse turns it"**: it also
    failed on its own terms (`the camera answers look input` switched the gyro on, the fixed-camera verdict parked it 28 s
    later; likely a shot cut while the stick moved).
  - **New rule (user's idea), a hypothesis:** a hidden cursor with `Cursor.lockState` other than Locked means no mouse look
    -> `view_id` 0 (parked camera). Logged as `unity: Cursor.visible=... lockState=...` on every change. Profiles aren't
    subject to it. Kept: the fixed-camera windows split motion with/without look input; a camera turning less than twice as
    fast with it doesn't count. Next candidates if Deliver locks the cursor: Rewired's mouse state, `IsGameplayInputEnabled`.

- 2026-11-07 **Unity module: review against the plan and Unreal, fixes, and a new probe (build and unit tests only).** 937
  checks. Replaces what the entries below say about the managed probe and the pitch clamp.
  - Facts checked in the binaries: x64 `mono_string_chars` is `rcx+0x14`, `mono_string_length` `rcx+0x10` (old offset 12 read
    the monitor pointer as length, so names read empty or wrong). `System.Type.GetFields`, `Type.get_FullName`,
    `MemberInfo.get_Name`, `FieldInfo.get_FieldType` are abstract in RoR2's `mscorlib` and `mono_runtime_invoke` doesn't
    dispatch virtually, so the first managed probe couldn't have worked (it never ran). Viewfinder's and Deliver's
    `GameAssembly.dll` export the native reflection (`il2cpp_class_get_fields`, `il2cpp_field_get_offset`/`_flags`/`_type`,
    `il2cpp_type_get_type`, `il2cpp_class_from_type`, `il2cpp_gchandle_*`, ...), only `il2cpp_array_addr_with_size` is missing.
    In `RoR2.dll`, `PitchYawPair` is a value type and `InstanceData` a class, so the shipped profile's writes reach the game.
  - Engine fixes: `g_follow.ignored` never ended and skipped pause/cursor; the follow check compared yaw plus pitch to yaw
    moved (looking up/down alone counted as ignored); the pitch clamp read back in the same frame as the write (now next
    frame, 3 in a row, `limit_turn`); `PitchLimit=` didn't apply to profiles; a profile value was copied into 8 bytes with no
    type check (a `Vector3` overwrote the stack); a destroyed object's wrapper still read valid (now `m_CachedPtr` and a weak
    GC handle); `Cursor.visible` ignored `lockState`; `resolve_api` was all-or-nothing and permanent (now only Camera and
    Transform required, retried 30 s); one log line per frame on an exception. `EngineFrame::no_aim_camera` is gone.
  - Fixed-camera verdict measures motion between the end of the mod's write and the next frame, so the gyro's own writes no
    longer count (before: anything under ~37 deg/s at 75 FPS did). Window dropped if pause/cursor/focus/panel closed it. Look
    input needs 300 ms; pitch counts. **Open:** it still needs stick or mouse input, which a pad player may never give in
    Deliver, so the gyro keeps turning the scene camera until they do.
  - New probe (`unity_probe.cpp`): floats of all active non-Unity scripts (value types, one object reference deep) through
    native reflection; picks the camera that turns with stick/mouse; correlates each float with yaw/pitch over 100 ms samples
    (also gives units per degree); live test of the best 12 per axis; writes `[Unity]` and applies at once. New profile keys
    `PitchPath`, `YawPath`, `YawObjectType`, `PitchPerDegree`, `YawPerDegree`; `CameraField` optional. `Probe=`, `ProbeKey`
    as in Unreal (`core/probe_key.hpp`), `AutoProbe` when the camera ignores writes or the stick fallback lasts over 3 s.
  - Not done: known candidates before `Camera.main` (Cinemachine, Starter Assets, Standard Assets), choosing among cameras,
    yaw around the rig's up axis (likely cause of Viewfinder's turned world), an automatic zoom reference FOV.

- 2026-11-06 **Unity Mono/IL2CPP module, first implementation (build and unit tests only; 866 checks).** Detects
  `UnityPlayer.dll`, resolves the loaded Mono (`mono-2.0-bdwgc.dll`, `mono-2.0-sgen.dll`, `mono.dll`) or IL2CPP
  (`GameAssembly.dll`) exports on the game thread. Both enumerate assemblies and invoke `Camera.get_main`,
  `Component.get_transform`, `Transform.get_rotation`/`set_rotation`, `Camera.get_fieldOfView`/`get_orthographic`,
  `Time.get_timeScale`, `Cursor.get_visible`. Generic turn = world-Y yaw * current quaternion * local-X pitch (negative X is
  up), roll preserved. Missing exports or a camera ignoring writes -> right-stick fallback.
  - Risk of Rain 2 (Unity 2021.3.45f2 Mono): `UnityCrashHandler*` is a helper (`is_launcher`); the message pump is in
    `UnityPlayer.dll` so `module_prefix` is `Unity`. `Camera.main` moves a UI/crosshair camera, not the aim. In `RoR2.dll`
    `CameraRigController.sceneCam` is the displayed camera and `LateUpdate` rebuilds its Transform; the look input is
    `CameraModes.CameraModePlayerBasic.InstanceData.pitchYaw` via `_cameraMode.DebugGetInstanceData(@).pitchYaw` (pitch down
    positive, yaw right positive). Added `[Unity]` ObjectType/CameraField/PitchYawPath, managed field access and the shipped
    RoR2 profile. Method lookup walks base classes; Mono/IL2CPP field getters copy a value type into caller storage (no box),
    so the profile copies the two-float PitchYawPair directly. **User confirms gyro aiming works.** Zoom compensation reads
    `sceneCam`'s vertical FOV. NativeFlickStick enabled (flick uses the same pitchYaw path; restart required).
  - Deploy script recognizes the Unity exe by its `_Data` folder (not `unins000.exe` by size).
  - Rewired (decompiled) P/Invokes `CreateFileW`, `ReadFile`, `ReadFileEx` in `Rewired_Windows.dll`, bypassing UnityPlayer's
    import table: native-pad tracking now uses function hooks in normal games too (GyroLib/SDL excluded by caller) and wraps
    ReadFileEx's completion routine so its report is edited before managed code sees it; Raw Input gets the same panel/flick
    edits. Targets the reported panel input leak and native vertical look; needs the in-game retest.
  - First IL2CPP game (Viewfinder): `unity=failed` because `GameAssembly.dll` doesn't export `il2cpp_array_addr_with_size`
    (the other 16 required are there). Optional now, with an x64 `Il2CppArray` fallback (first written wrong, fixed in the
    2026-11-07 Viewfinder entry). Deliver At All Costs has the same export set.
  - Viewfinder: gyro turns the camera but pitch had no limit (the game's controller clamps; the Transform write bypasses it).
    The generic view now learns the clamp (a pitch write that comes back pulled toward zero; starts at +-89;
    `unity: learnt the game's pitch clamp`); `PitchLimit=` pins it. To re-verify: aim past where the mouse stops.

- 2026-11-14 **RDR2 "drift": closed on our side as the reporter's sensor.** No other user (nor our own pads) reports it.
  Upstream request drafted for GyroLib: a configurable active-use residual limit (today 0.15 deg/s), with tightening apart from
  smoothing and an optional speed deadzone as secondary asks. Workarounds meanwhile: set the pad down with L2 released, or Small
  movement stabilization 2-3 deg/s with Smoothing 5 ms.
- 2026-11-14 **RDR2 "drift", reporter's fresh-install log (1.11.1, DualSense on USB at 1000 samples/s, not under Steam
  Input): a wrong bias learned at start and never refined while the gyro is always on.** Repro: pad on the table, game loaded
  with the pad, drift at once; opening GyroLib's panel (Start+Options) and closing it with the mouse stops it "for quite a while".
  - The bias is learned in the first 3 s, while the Rockstar launcher has focus (`focus: ... (bias=(0.00 ...))` at start, `(0.39
    -0.13 0.08)` when the game is in front), then stays exactly the same in every status line for 90 s, with `still=1`
    (pad on the table) and the gyro on.
  - With the pad lying still, the status lines' cumulative `applied` grows from yaw 2.4 pitch 6.8 to yaw 7.0 pitch 20.3 in
    30 s: about 0.15 deg/s yaw and 0.45 deg/s pitch written by the gyro. That is the drift: the gyro path with a bias that is off,
    not the game's stick.
  - The panel suspends the gyro (outside active use: 2 s constant), so the still pad gets its real bias; closing with the mouse
    only matters because the pad isn't touched. The log ends 2 s after the panel closes, so the new bias isn't in it.
  - No `calibration.automatic menus only -> any time` line, so `calibration.automatic` wasn't 1 at start (2, or 0 if GyroLib's
    own default won on a new `gyrolib.ini`): not known, their `gyrolib.ini` wasn't sent.
  - Side note: XInput's sticks rest at LX 899 and RX 642..899 (DualSense raw about 131 of 255), LY/RY 0.
  - Why it is never refined: at the default sensitivity 2.5 that drift is a residual of about 0.18 deg/s pitch and 0.06 yaw
    against the bias. GyroLib keeps reading the pad whatever the activation, but while the gyro is in use (always on here;
    L2 held with Hold) it accepts only residuals within 0.15 deg/s of the current correction, so 0.18 is rejected for good,
    even with `still=1`. Outside active use (L2 released, panel open) it would learn with the 2 s constant, but only when the
    stillness tests pass (mean under 3 deg/s, noise under 0.9 deg/s RMS, acceleration noise under 0.025 g, within 0.35 deg/s
    of the first stable window), which a hand-held pad rarely does. So with Hold, any bias change of over 0.15 deg/s
    since the pad last lay still stays until it lies still again with L2 released.
  - The reporter always plays with Hold on L2; the fresh install ran Gyro4All's default Always on, so this repro is the
    always-on case. Their earlier L2 log (backup, 2026-11-10) shows the same pad's bias wandering while lying still with L2
    released: 0.44, 0.49, 0.53, 0.55 deg/s on X over about three minutes. A bias that moves like that while the pad stays in
    hand is never followed (no stillness with L2 released, the 0.15 guard with L2 held).
  - Candidate fix (not built, and no help for Hold users, who already get the 2 s path with L2 released and the pad set down):
    while GyroLib reads the pad as lying still for a few seconds, report it to GyroLib as not in use
    (menu open, camera not allowed), so a pad set down refines the bias with the 2 s constant, as the panel does. Risk: a hand
    steady enough to pass the stillness tests would freeze the camera and teach GyroLib hand motion as bias (what the 0.15
    guard prevents). To ask upstream: accept larger residuals in active use after a long stillness.
- 2026-11-14 **RDR2 "drift": the reporter's DualSense itself drifts.** In 007 under Steam Input there is no drift with Steam's
  default gyro settings, but with Steam's gyro speed deadzone at 0 it drifts every time, and Steam's anti-drift doesn't remove
  it. Fits the `pad reads` slides in their traces: the raw reading wanders away from the bias while the pad is held, more than
  GyroLib's active-use correction accepts (0.15 deg/s). What we have and don't, in GyroLib 1.3.1 (still the latest release):
  - No hard speed deadzone (Steam's "Gyro Speed Deadzone"): GyroLib says on purpose that calibration adds no dead zone to output.
  - `gyro.tightening_dps` (0..10, default 0) is the soft version (Steam's "Precision Speed"-like): below the threshold the vector
    is scaled by speed/threshold, so output goes as speed squared. It applies only while smoothing is on (its value is kept
    while `gyro.smoothing_ms=0`, and the panel hides it). Panel labels (English): "Small movement stabilization" is
    `gyro.tightening_dps`, "Smoothing limit" is `gyro.smoothing_threshold_dps`. The reporter has smoothing 0 and tightening 0. Workaround to try:
    `gyro.smoothing_ms=5`, `gyro.tightening_dps=2..3` (5 ms only filters speeds under half of `smoothing_threshold_dps`, 2.5 deg/s).
    Not tested in game. TROUBLESHOOTING's drift row says so.
  - Not done in Gyro4All: a deadzone on GyroLib's output (integrated degrees per frame) would duplicate GyroLib's filtering.
    To ask upstream: tightening independent of smoothing, and an optional speed deadzone for worn sensors.
- 2026-11-14 **RDR2 "drift" after a reconnect: cause found in our own log. After the controller is reopened, GyroLib's bias is
  (0.00 0.00 0.00) and the saved manual calibration is not applied to the new endpoint.** Own test: 1.11.0, DualSense about 480
  samples/s (Bluetooth, likely), not under Steam Input, Hold on L2, saved manual calibration in `gyrolib.ini`. At start the
  bias is restored at once (0.23 -0.05 -0.63, close to the saved 0.21 -0.17 -0.70). Two reopens (`xinput: not shown: no
  controller`, `gyro: GyroLib's sample count restarted ...: the controller was reopened`): both times every status line
  reads bias (0.00 0.00 0.00), with the gyro on, for over two minutes, and automatic calibration never brought it back. It
  came back only with a manual "Recalibrate gyro" in the panel (opened 02:37:28, `gyrolib.ini changed, reloaded` 02:37:39):
  then (0.21 -0.17 -0.70), the same as the saved record. With the pad's real bias of about 0.5 deg/s on the reporter's pad and sensitivity 2, that
  is about 1 deg/s of drift while aiming, until the pad is set down. Matches the reporter's repro (USB port change), and the
  "random" cases if the connection drops briefly. The host only logs the reopen; it resets nothing.
  - The reporter said a manual recalibration didn't seem to help, while it fixed it here (Bluetooth). Not explained: they may
    have calibrated before a later reconnect, with the pad in hand (a failed measurement keeps the last result), or hit the
    identity case below on USB.
  - Why focus loss fixes it for the reporter isn't proven: GyroLib suspends the gyro and learns outside active use with a 2 s
    constant, so a pad held still while unfocused gets the bias back. The game's own menu only closes Gyro4All's gate.
  - Suspect in GyroLib: the manual record is keyed by VID/PID/serial; "if two connected endpoints claim the same calibration
    identity, its saved record is removed and reuse is disabled for that context's lifetime" (SETTINGS.md). A reopen where the
    old endpoint is still registered when the new one appears would hit that. Not verified.
  - Host fix (built, unit tests pass, not tested in game): `restore_after_reopen` in `host.cpp`. On a reopen, once motion is
    back (source set, over 200 samples, at least 1 s later), if the bias reads (0 0 0) it loads `gyrolib.ini` again
    (`gl_load_settings`) for the saved manual record; 5 s later it logs the bias, and if it is still zero shows a notice to
    recalibrate. Log lines in ADVANCED.md. Whether `gl_load_settings` applies the record to an already-registered endpoint
    (and whether the identity case below blocks it) is what the in-game test must show. Also worth reporting upstream.
  - In-game test (1.11.1, same DualSense over Bluetooth, about 480 samples/s, not under Steam Input, saved manual record
    present from the start): one reopen (pad off and on). GyroLib applied the saved record to the new endpoint by itself:
    `the reopened controller kept its calibration: bias=(0.21 -0.17 -0.70)` 0.4 s after motion came back, so the reload never
    ran. That revises the reading above: in the earlier session the record was most likely written only at 02:37:39 (that
    session's recalibration), so before it the pad had only a learned bias, which a reopen drops to zero. The fix's
    reload and notice (the no-record case) are still untested, and so is a USB port change (the reporter's repro).
  - Later: the no-record notice shows in game (own test). The notice and the reload run only for SDL motion (Steam Input
    samples never get a local bias). Open question: the reporter has a saved record, yet a USB port change drifts every time
    and focus loss (Ctrl+Esc) stops it. Either GyroLib drops the record on the new endpoint (two endpoints with one identity
    during the port change, or a different USB identity) and relearns while unfocused, or it is not the gyro: the game reads
    the pad itself (DirectInput, foreground-cooperative, and raw HID), and focus loss makes it reacquire. The `focus:` lines
    now carry the bias, so the reporter's log tells the two apart: bias zero before the Ctrl+Esc and non-zero after it means
    the gyro; a correct bias throughout means the game's own input.
- 2026-11-14 **RDR2 "drift": the reporter found a 100% repro.** Moving the controller to another USB port while the game runs
  starts the drift; switching focus away (Ctrl+Esc to the Start menu) and back stops it; opening and closing the game's own
  menu does not. Same build as the trace work (new trace lines). Not reproduced here yet, no code changed. Candidates, from
  what differs between focus loss and the game's menu:
  - **The game's own DirectInput read of the DualSense:** RDR2 reads the pad through DirectInput (`GetDeviceState`, DIJOYSTATE2,
    from the exe) besides the XInput controller Gyro4All shows; `dinputpad` only idles that read while the panel is open. After a
    replug the game may keep a stale or mis-mapped device whose axes don't rest at centre; the device is foreground-cooperative,
    so focus loss unacquires it and the game reacquires (a menu doesn't). Would not depend on the gyro at all.
  - **Gyro4All's XInput controller:** `xinput::selected_gamepad` looks the SDL pad up again on a new instance, but a stale stick
    state after the replug isn't ruled out; the `xinput: sticks in the last 10 s ... (now RX .. RY ..)` line shows it.
  - **GyroLib's bias on the new endpoint:** a new SDL endpoint restarts calibration (the saved manual one only if the serial is
    readable); with the pad in hand it may keep a wrong bias. Focus loss suspends GyroLib (outside active use: 2 s constant),
    the game's menu only closes Gyro4All's gate. The trace's B lines show it.
  - Test: gyro off (no L2) after the replug: if the view still slides, it is the stick path, not the gyro.
- 2026-11-10 **RDR2 "drift", reporter's third report: "almost always, very noticeable" after switching to defaults, "random and
  barely noticeable" with their backed-up files.** The backup holds an older `winmm.dll` (an earlier build also labelled 1.10.1,
  size differs from the 1.10.1 release zip: the log line can't tell the two apart), their `gyrolib.ini` and the game's
  `system.xml`. Not established which "defaults" they mean (Gyro4All files, the game's settings, or both).
  - Their `gyrolib.ini`: Hold on L2 (`gyro.activation=3`, `activation.trigger=1`, `activation.trigger_threshold=0`), smoothing
    0, tightening 0, sensitivity 2, `calibration.automatic=2`, and a saved manual calibration
    (`calibration.device.<id>.manual`, bias about 0.49 -0.16 0.06). A fresh `gyrolib.ini` has no manual reference: GyroLib then
    learns only under the stricter limits (mean under 3 deg/s, noise under 0.9 deg/s RMS) and, during active use, only within
    0.15 deg/s, so a pad that is always hand-held may keep a wrong bias. That fits "almost always", unconfirmed.
  - Their trace (backup setup, old build, no B lines): applied against raw fits r > 0.999, gain 2.0, zero points x 0.517,
    y -0.028, matching the logged bias (0.48-0.53, -0.03). The scan finds only short slides of 0.2-0.5 deg, all `pad reads`.
    The pad's own zero moves between sessions: y -0.14 and z +0.09 on 2026-11-06, y -0.03 and z -0.09 here.
  - `system.xml` differs only in graphics and display (DLSS, Reflex On + Boost, 160 Hz, HDR off); nothing in it reaches the gyro
    path. The game's targeting and lock-on settings live elsewhere, and their defaults (aim assist on) would pull the aim while
    L2 is held: still the main game-side suspect if "defaults" meant the game's.
  - A trace shows what Gyro4All asked of the camera, not where the camera went: the RAGE module has no `view_angles`, so the
    game's own turns (aim assist) can't be separated from the gyro's yet.
- 2026-11-06 **RDR2 "drift", reporter's update and a long-session trace.** Rare and random, usually after sudden movements,
  "as if the gyro occasionally leaks"; "menus only" didn't help (on RAGE a saved "menus only" becomes "any time" at the
  next start, `host.cpp`), switching back to "any time" it almost disappeared. A bias knocked off by a sudden movement is
  open again (the trace below had no such event). Added to the trace: `B` lines (GyroLib bias, calibration state, still flag,
  gate, 10 Hz) and `M` lines (F9, with a notice); `tools/motion_trace_drift.py` lists bias changes, slides labelled `bias off`
  or `pad reads`, the time since the last fast motion, marks. Only checked on the older trace and unit tests.
- 2026-11-06 **RDR2 "drift" on L2 hold: the reporter's `MotionTrace=60` shows the turn comes from the pad's own motion, cut
  by the Hold gate; learned bias, GyroLib and sensor pacing add nothing.** 1.10.1, DualSense 1000 samples/s, no Steam
  Input; 8 presses in 60 s (first deliberate, left out; 3 had a jerk before the gate opened, 4 none). No code changed.
  - Applied vs raw gyro over 500 ms windows: r > 0.998, pitch gain 2.0, yaw 2.5, zero points x 0.534 y -0.141 = the logged
    bias; totals agree to 0.002 deg; same gain at low rates (no tightening active).
  - The jerk: peak 12-15 deg/s, ~2 deg of pad pitch in the 400 ms before the gate on two presses (0.7 on the third), gate
    opening at its end (much smaller than the simulation below assumed). Edge bump (first 150 ms): with a jerk pitch up to
    0.62 and yaw up to 1.41 camera deg, without at most 0.07. Slide while held: with a jerk pitch +0.18..+0.54 deg/s, yaw
    -0.15..-0.19 (0.6-2.0 deg per press), without +0.05..+0.12 / ~0; always the opposite sign of the jerk, fading over
    seconds: most likely what the reporter calls drift.
  - Reading: the pad tilts during the pull with the gate closed, then creeps back while open, so only the return reaches the
    camera. Hand settling vs sensor effect can't be told (no accelerometer lines). A ramp on the gate would remove the bump,
    not the slide. Next: reporter tests with the pad on a table and `gyro.tightening_dps` ~0.5-1 (needs smoothing on); a
    lower trigger threshold should open the gate before the tilt. Their `gyrolib.ini` is still missing.
- 2026-11-05 **RDR2: "drift" while aiming with the gyro on L2 hold, worse on a quick pull (reporter); not reproduced by the
  user, cause not confirmed.** 1.10.1, Steam, DualSense 1000 samples/s, 60 FPS, no stick fallback. No code changed.
  - **Sensor pacing ruled out:** the real `sensor_pacer.cpp` over a simulated jerk out and back (40-300 deg/s peak, 30 ms
    each way, 1 kHz, 60 FPS, tremor 0-3 deg/s, all phases): at most 0.05 deg vs GyroLib's turn.
  - **Candidate 1, the activation edge (fits quick vs slow):** Hold opens the gate at the trigger threshold, mid-jerk, so
    part of a net-zero motion gets through the same way each press (simulated 0.2-0.75 deg at 40 deg/s peak, 1.6-5.6 at 300;
    jerk assumed). Possible fix: a short ramp after the gate opens. (Later trace: the jerk is much smaller; see above.)
  - **Candidate 2, the game's lock-on** (test with Lock-On Mode = Free Aim). **Candidate 3, bias learned from the hand-held
    pad:** `sees_menus()` is false on RAGE so "menus only" becomes "any time"; GyroLib read the pad as still during a hold
    and bias x went 0.55 -> 0.43 deg/s between status lines (GyroLib: 0.15 deg/s and 8 s constant in active use, 2 s
    otherwise; whether a suspended Hold counts isn't documented; the host never calls `gl_set_auto_calibration_allowed`).
    Ruled out for the later trace.

- 2026-11-05 **007 First Light: the L2 stall after a long session is a transition camera on a recycled entity, not the
  camera list; list check and more logs added** (853 checks; **not tested in game**). Reporter (1.10.0, ~90 min, DualSense
  USB/basic BT, no Steam Input): gyro dead at the start of each L2 aim from 23:36 on, fine on L1, the same aim works until
  L2 is released.
  - The 2026-11-03 hypothesis (camera list longer than the 64-entry buffer) is **refuted**: all 12 logged transitions had `4
    cameras in the list`, no failed transition in the session.
  - Log: for the first hour the transition camera is entity 0xD5 (no orbit state, `turn_all` runs). From 23:36 the same
    camera comes up as `orbit camera 13070112`: entity 0x112 (generation 07 to 28, a new one on nearly every press; also
    0x114), ~500 ms per press. Those stretches asked 371.7 deg and the view moved 17.7; 15 of 17 lines `NOT FOLLOWED`. The aim
    camera 1304006B right after follows (178.8 asked, 202 moved). Entity 0x105 was a transition camera in an earlier session
    and an orbit camera in this one. Mouse/keyboard mode ruled out (input 0 on all 27 lines).
  - Cause (inferred): `orbit_of` only checks that the entity's state and limits look valid. The rig with limits -85..85
    appears at 23:12 (0x103, 0x105, 0x10F, 0x111, 0x112, 0x114); component arrays seem to keep values when an entity is
    freed, so a transition camera that gets one of those entities finds a valid-looking state, the write lands in a slot
    nothing reads ("100% turned"), and `turn_all` never runs. Depends on which entity the camera gets.
  - Fix (`glacier_look.cpp`): an active camera with a state but missing from the orbit update's list is treated as a
    transition camera: `turn_all` runs and its own state and point are still turned. A hedge: the list held 4 entries while 5
    different cameras had been active, so not proven that every active orbit camera is listed (then it keeps turning and the
    list's cameras turn along). An empty/unreadable list says nothing (old behaviour). Static check on a local build with a
    different update address (exe+0x52DEC0 vs reporter's exe+0x52DDE0): one thunk, a virtual method, so the list belongs to
    one system object.
  - New log lines: `glacier: gyro press for N ms ...` (first 20 presses and any 250 ms+ before the view responded, up to 300);
    `glacier: camera <handle> has an orbit state the orbit update doesn't use` (once per entity); `glacier: orbit update's
    list, new set: ...`; `the orbit update's list object changed` (up to 20). The transition line gains `on an old orbit
    state`, `(ended N ms ago)`, duration, follow check, list entities (first 12 and any with unturned frames / old state /
    unfollowed view, up to 300); `orbit camera` line gets `in the list`/`list unknown`; `NOT FOLLOWED` up to 200. The 30 s
    status adds gyro frames by kind, degrees asked vs moved, presses and slow presses, list length.
  - Check in the test log: `old state` frames now `followed`; any long aim-camera stretch `on an old orbit state` (then the
    list misses aim cameras); any `gyro press` still slow on plain `orbit` cameras (a further cause).
- 2026-11-05 **RDR2 (Steam): Gyro4All ran in the launcher `PlayRDR2.exe`, never in `RDR2.exe`; launchers now hand the session
  over with any engine, also when the game starts through another program** (853 checks; verified with a fake launcher,
  `bash tools/launchertest/run.sh`; real game not yet). User log: only `Gyro4All 1.10.0 in ...\PlayRDR2.exe`, `engine: RAGE
  (detected)` (RAGE detection looks at the folder: `common_0.rpf`, `shaders_x64.rpf`), `rage: PlayRDR2.exe is not the known
  RDR2 build`. On Steam PlayRDR2.exe starts the Rockstar Games Launcher (another folder), which starts RDR2.exe later; a
  non-Steam RDR2.exe does the same itself. Causes in `dllmain.cpp`: (1) engines with their own frame thread
  (`Engine::frame_source`, RAGE) returned before the session handle was kept and the CreateProcess hook installed; (2) the
  CreateProcess handover only covers an exe of the same folder started by this process, only before the first gyro frame.
  Fix: session and CreateProcess hook set up before `frame_source`; the handover runs while this process has never turned a
  camera; plus a takeover window: the session owner keeps a shared-memory block (`Local\Gyro4All-session-<folder hash>`:
  state, ack, owner pid, deadline) open for 180 s (`kLauncherHandoverSeconds`, no setting). A later game exe of the folder
  (engine detects it, not a known launcher) that finds the session taken claims it while open; the owner stops at its next
  gyro frame (log/session handles closed, ack; GyroLib stays loaded, no longer polled, because destroying it could leave the
  XInput hooks' pad pointers dangling); the new process waits up to 3 s for the ack. The window closes for good when the
  owner turns a camera. Fake launcher: both runs (direct, and through `relay\Relay.exe` in another folder) end in
  `Gyro4All 1.10.1 in ...\RDR2.exe`, the second with `session: taken over ...`. Risk: a tool of the game's folder that an
  engine detects, started within 180 s while the game is in its menus, takes the session.
  - Then on Steam (`RDR2.exe` 1.0.1491.50): `rage: RDR2.exe is not the known RDR2 build` 7 s after start. Read-only scan:
    director `[exe+0x3ea05e8]` (camera `+0x7a0`, vtable `exe+0x339a6c0`, unit front `+0x7b0`), zoom vtables `exe+0x3399308` /
    `exe+0x3399c08`, projection `exe+0x3ec0aa4`: same data offsets as the Rockstar copy. First guess (check ran before the
    anti-tamper unpacked) -> check retried every 500 ms (note after 60 s); still failed. Real cause: `build_ok()` read the
    vtables' first entry with `mem::rdp()`, which requires 8-byte alignment, and the Steam copy's aim vtable starts with
    `exe+0x41e88c` (read as 0). Fix: `mem::rdp(vtable, 1)`. Tested in game (Steam): "matches the known RDR2 build after 0.0
    s", camera found, gyro turns it (99% of updates), zoom compensation on aim and binoculars part of the time.
  - Same session: stick fallback started three times in 18 s ("the game undid the gyro's camera writes 8 frames in a row",
    cause not in the log, possibly binoculars). Each saved `StickFallbackLearned`, the last from 0.5 s of data after a 97%
    model was an 80% one (curve 3.00). Fix (`stick_fallback.cpp`, `take_save`): save only if the fit is at least the one
    saved earlier this session minus 0.02 (a model restored from the profile has no fit, so the first good one replaces it).
    853 checks; not tested in game. Open: why the game undoes the writes there.
  - Log: the 10 s `xinput: sticks in the last 10 s ...` line (`xinput.cpp`) filled logs with idle copies; now written the
    first time and when the game starts/stops asking for our slot, otherwise at most once a minute and only when something
    happened (stick axis range over 1000, a button, or the gyro's stick).

- 2026-11-05 **1.10.1 — Cyberpunk 2077 frame rate, RE4 remake crash with the DX12 panel** (MSVC 14.51, 853 checks;
  `Gyro4All-v1.10.1.zip`). Since 1.10.0: REDengine safe-read page check uses `QueryWorkingSetEx` instead of `VirtualQuery`
  and the camera system is kept between frames (Gyro4All's frame 9-12 ms growing -> ~120 us); a camera that matched last
  frame keeps matching within ~20 degrees, so fast turns no longer flip to "cinematic" for a frame (both user-tested). DX12
  panel: the captured swapchain gets a private vtable (RE4 crash below).
- 2026-11-04 **RE4 remake: crash ~10 s after start with REFramework and the DX12 panel on; the captured swapchain now gets a
  private vtable** (853 checks; standalone D3D12 test; verified in game by the user). re4.exe 1.5.9.0 access violation with
  REFramework (own and official nightly), log ending after "DX12 panel ready". Runs without Gyro4All, with the panel off,
  and with OptiScaler as `dxgi.dll`. Panel on: Steam overlay off + REFramework crashes; overlay on + no REFramework runs.
  - Cause (four WER minidumps, cdb): stack overflow on the present thread (reported as an access violation in `nvwgf2umx`):
    thousands of `hk_present` -> Steam's Present hook (`gameoverlayrenderer64!OverlayHookD3D3+0x1440..`) -> `hk_present`.
    Steam's overlay DLL is loaded even with its overlay off; it hooks the Present of every new swapchain, keeping one saved
    original. REFramework hooks D3D12 ~10 s in with a dummy device/factory/swapchain; that creation bypassed our factory
    hooks (no "set aside" line), Steam read dxgi's shared swapchain vtable, found our `hk_present` in slot 8 and took it as
    its original; dxgi's Present (inline-hooked by Steam) and ours then called each other. With OptiScaler's `dxgi.dll` the
    swapchain is its wrapper with its own vtable: no loop.
  - Fix: `com::make_private` gives the captured DX12 swapchain its own copy of its vtable with our hooks
    (`overlay::hook_dx12_swapchain`; the copy runs to the end of the code-pointer run: 357 entries + the RTTI entry). dxgi's
    shared vtable is no longer patched for DX12. The hooks call whatever the shared slot holds at call time (another hooker
    still runs; if the slot holds our own hook too, they call the saved original). The D3D10/11 path (`on_other_swapchain`)
    still patches the shared vtable with the creation set-aside; if no copy can be made the shared vtable is patched as
    before (logged). A second swapchain keeps the untouched shared vtable.
  - Dead ends (both crashed the same way in game): (1) when our hook is re-entered from inside its own original on the same
    thread, call the slot's first saved original (that original led back into Steam's hook); (2) call dxgi's real Present
    (slot value from `dxgi.dll` on disk relocated, 25/25 slots matched): Steam hooks the code of dxgi's Present itself, its
    saved original was our hook, so even the real function looped. (Minidumps don't hold code pages, so `u` showed the file's
    unhooked bytes.)
  - First private-vtable build: no loop, but one start froze (REFramework suspending threads) and the next crashed ~27 s in
    (`reframework_crash.dmp`: RIP 0 from `hk_set_color_space1`). REFramework had pointed the swapchain to its own copy of our
    private vtable (logged 3 ms after "Hooked DirectX 12"), so `original_of` didn't recognise the object and called the unset
    fallback `g_set_color_space1`; our Present also used its fallback, skipping REFramework's pointer hook on the shared slot,
    so REFramework re-hooked D3D12 every 10 s. Fix: `com::private_objects` (object -> shared vtable) so `original_of` finds
    the shared vtable when the object's vtable is someone else's copy; `com::slot_hooks` says whether a shared slot holds
    our hook; every fallback set from the shared vtable; a swap logged once ("another module replaced the captured
    swapchain's vtable"). Modules hooking at the time: `RTSSHooks64`, `nvspcap64`, REFramework, Steam's overlay.
  - In game (panel on, REFramework, Steam overlay on): responding 30 s after start, main menu reached, our panel drawn, no
    second re-hook; user confirmed gameplay, F10 panel and REFramework's menu work together. Cyberpunk 2077 (GOG, frame
    generation on) also fine: "hooked through a private vtable", 4K ResizeBuffers, HDR colour space 12, no swap line. To
    retest: a UE5 game with Streamline frame generation, 007 First Light, a game with ReShade.
  - Debugging: our PDB is stored as `%%%winmm.pdb%%%`; copy `winmm.pdb` under that name, `.symopt+ 0x40; .reload /f /i
    winmm.dll`. WER minidumps include module data sections (our globals) but no heap.

- 2026-11-03 **007 First Light: the gyro sometimes stops while aiming (L2); per-aim diagnostics added** (853 checks; not tested
  in game). User log (1.9.0, DualSense USB, GyroLib trigger activation on L2): no gate problem, motion at 1000 samples/s,
  every status block "100% turned". But "turned" only means the write landed: `turn_camera` reported success even when
  `turn_point` skipped the aim camera's point (unreadable, < 0.1 m, > 1e12 m), and nothing checked that the view followed.
  Reporter: with the mouse cursor over the pause menu the game switches to its keyboard layout. The game reads the mouse
  through DirectInput (non-exclusive, background). Hypothesis (unconfirmed): in keyboard-and-mouse mode the aim camera takes
  its aim from the mouse and rewrites the gyro's point.
  - New line per stretch of gyro turns on one active camera (`glacier_look.cpp`, `aim_frame`/`aim_turned`/`aim_end`):
    `glacier: aim|camera <handle> for N ms ...: N gyro frames; point turned/none/unreadable/near/far, rewritten by the game
    N; asked yaw/pitch, view moved yaw/pitch over N frame pairs: followed|NOT FOLLOWED|too little turn to judge; game mouse
    input N, keyboard N, cursor moved N`. The follow check compares the derived view's movement between consecutive gyro
    frames (<= 100 ms apart) with the previous frame's turn; judged from 2 degrees and 10 pairs, NOT FOLLOWED below 50%.
    "Rewritten": the point differs from the one written last frame by more than 1e-3 of its size. Aim lines: first 40;
    NOT FOLLOWED: up to 50. A stretch ends on a camera change, a transition, or 500 ms without a turn.
  - `dinputpad::desktop_input` counts the game's DirectInput mouse/keyboard reads with motion or something held. Camera line
    fix: "once per camera" kept 16 full handles (generation changes on every switch) so it spammed after 16; now 64 entities.
  - **Reporter: the gyro is dead for the first 1-2 s of every L2 aim, then works until release; L1 fine.** That is the zoom's
    transition camera (no orbit state). `turn_all` copied the orbit update's camera list into a 64-entry buffer and turned
    nothing when longer. Fix: up to 65536 entries (static buffer); the transition line now also comes for every transition
    whose frames didn't all turn (up to 50), with the list length. **Refuted by the reporter's log, see 2026-11-05.**
- 2026-11-03 **Halo: The Master Chief Collection (Xbox app, package 1.3528.0.0)**: plan in `games/HaloMCC/MODDING_PLAN.md`.
  `MCCWinStore-Win64-Shipping.exe` is a UE4 shell; each game is a Blam! DLL (`halo1\halo1.dll` ... `halo4\halo4.dll`) loaded
  into the same process. `winmm.dll` loads, XInput translation reaches Halo: Reach, but the Unreal module saw
  `MCCPlayerController` with a `DefaultPawn` ("gyro off: no gameplay view"). New module `src/engines/halo/`: detected by the
  game DLL folders four levels above the exe, ahead of Unreal (the fallback is now `fallback_engine()`, still Unreal); no
  camera hook, so the gyro goes to every game as right stick (blind stick fallback); menus by the mouse cursor only. User
  test: gyro turns Halo CE as right stick, launched via the `HaloMCCShippingNoEAC` entry
  (`explorer.exe shell:AppsFolder\Microsoft.Chelan_8wekyb3d8bbwe!HaloMCCShippingNoEAC`). The normal (EAC) entry fails at start
  with the proxy installed (no log).
- 2026-11-03 **Halo CE (`halo1.dll`, build 2025.08.16) view found statically.** Live searches failed (Z-up engine; copies were
  the camera's up vector / reused buffers; `guided.py` gained `--up z` and `--module <dll>`, camtrace `Proc.add_module`). The
  script functions `get_yaw_rate`/`set_yaw_rate` (via the `hs` function table) read per-player look rates at RVA `0x2ea0610`
  (stride `0x8a0`: yaw 120, pitch 60 deg/s). Input update `+0xa97cf4` turns stick x rate x tick into a per-tick action (yaw
  `+0xc`, pitch `+0x10`, radians); player-control update `+0xa99c1c` adds it: array pointer at `+0x2d8fe70` (`mov rdi,[rip+..]`
  at `+0xa99c3d`), stride `0x58`, unit handle `+0x10`, **desired yaw `+0x1c`** (radians, wrapped 2 pi), desired pitch `+0x20`
  (clamped +-1.49226). Write test +0.349 rad on yaw kept and the view turned: the source. Module finds the pointer by the
  update's `mov rdi,[rip+..]` (`48 8B 3D ?? ?? ?? ?? 33 F6 4C 8B 0D ?? ?? ?? ?? 4C 8B 15 ?? ?? ?? ?? 0F 29 70 B8`, one
  match) when `halo1.dll` loads; writes entry 0 (gyro yaw right = Halo yaw down), only while it has a unit (`+0x10` != -1).
  The string `player control globals` has no code reference here.
- 2026-11-03 **MCC's other six games: the same player control, found statically.** The string `player control globals` names the
  game-state allocation (Halo 2: `0x2f8` bytes in a global; Halo 3+: pointer in the DLL's thread-local block, `gs:[0x58]` ->
  `[_tls_index]` -> slot); every update loads the pitch clamp +-1.49226 and does `yaw += delta`, wraps by 2 pi, pitch at yaw+4.
  Entry 0 (first local player):

  | DLL | globals' pointer | entry stride | unit | desired yaw / pitch | update |
  |---|---|---|---|---|---|
  | `halo1.dll` | global `+0x2d8fe70` | `0x58` | `+0x10` | `+0x1c` / `+0x20` | `+0xa99c1c` |
  | `halo2.dll` | global `+0x15e40d0` | `0xb8` | `+0x18` | `+0x38` / `+0x3c` | `+0x6c3df0` |
  | `groundhog.dll` (H2A multiplayer) | TLS slot `0xb8` | `0x200` | `+0x120` | `+0x138` / `+0x13c` | `+0xa78d4` |
  | `halo3.dll` | TLS slot `0xc0` | `0x110` | `+0xc0` | `+0xd4` / `+0xd8` | `+0xf7df0` |
  | `halo3odst.dll` | TLS slot `0xd8` | `0x2c0` | `+0xc0` | `+0xd4` / `+0xd8` | `+0x113ab8` |
  | `haloreach.dll` | TLS slot `0xd8` | `0x180` | `+0x80` | `+0x94` / `+0x98` | `+0x6375c` |
  | `halo4.dll` | TLS slot `0xb0` | `0x1f0` | `+0x120` | `+0x138` / `+0x13c` | `+0xa8b34` |

  One table in the module (`kGames`): per game a signature of the update (globals load to entry 0's unit read) and one of its
  `yaw += delta` (one match per DLL, rip/branch displacements wildcarded). For TLS games the index comes from the DLL's TLS
  directory and the pointer from scanning every thread's TEB (`+0x58`, via `NtQueryInformationThread`), at most once a second
  while there is no player. First run (Halo CE): the globals pointer is only 4-byte aligned (`...484`) and `mem::rdp`'s
  8-byte check returned 0; with the player missing the module reported a menu, so neither gyro nor stick fallback ran. Now
  read with 4-byte alignment; user confirmed the gyro turns Halo CE (USB, Steam Input off). Halo 2 confirmed 2026-11-04.
- 2026-11-03/04 **MCC FOV (read-only scans with sound cues; zoom scan = snapshots not zoomed, zoomed, not zoomed again, each
  read twice a second apart and required stable while still).** MCC's FOV settings (first/third person, up to 120 deg) are
  per game (ODST showed 83 while Halo 3 was at 100). Each game's module finds the camera FOV, the zoom reference and the
  settings by code signatures (one match each); `ZoomReferenceFOV=` (horizontal degrees) wins, else the setting for the
  camera in use (third-person setting applies while the camera FOV equals it exactly, last mode kept through a zoom). A
  first version using the widest FOV held for 1 s was dropped (after a vehicle with wider FOV, walking read as zoomed).
  - **Halo CE:** FOV 1.36136 rad (78 deg, the default) -> 0.68068 with the 2x zoom: the game divides the angle by the
    magnification (no tan). Rendered camera `halo1.dll+0x2d9b9c0`: position `+0x4`, **FOV `+0x20`**, forward `+0x24`, up
    `+0x30`; written by the camera update `+0xb14c48` (`lea rcx,[rip+..]` at `+0xb14c6b`; signature `4C 8B C2 0F 29 7C 24 30
    48 8B FA 0F 28 FB 48 8B D1 48 8D 0D ?? ?? ?? ?? E8`). Settings (radians) at `+0x2b32cdc` (first) / `+0x2b32ce0`
    (third), found by the static initializer that clears both (`44 21 35 ?? ?? ?? ?? 44 8D 43 F8 44 21 35 ?? ?? ?? ?? 48 8D
    0D ?? ?? ?? ?? 33 D2 4C 89 35 ?? ?? ?? ?? 4C 89 35 ?? ?? ?? ??`). Taken as horizontal (not confirmed by moving the
    slider). Unverified: vehicle camera uses the third-person setting.
  - **Halo 2:** 83 deg = 1.44862 rad -> 0.48287 (a third), so also divides by magnification. Player cameras at
    `halo2.dll+0x15f2978`, stride `0x368`, 4 players, set by `+0x6f1a60` (`lea r14,[rip+..]` at `+0x6f1a7d`). In a camera:
    active byte `+0`, position `+0x4`, **FOV `+0x3c`** (horizontal radians), `+0x40` 1.3333, `+0x50` 1.1717, **zoom scale
    `+0x54`** (1/magnification). Signature `48 81 EC A0 00 00 00 F3 0F 10 0D ?? ?? ?? ?? 4C 8D 35 ?? ?? ?? ?? F3 0F 59 C8 48
    8D 2D ?? ?? ?? ?? 33 F6` (lea at +15). Reference = `ZoomReferenceFOV=` or current FOV / zoom scale (any unzoomed FOV
    is its own reference). Tested in game.
  - **Halo 3:** settings in degrees at `+0x2d3ede4`/`+0x2d3ede8` (`+0x74`/`+0x78` of player 0's profile at `+0x2d3ed70`; 4
    profiles of `0xd78`, constructor `+0x6f8de8`). Render camera `+0x2d2f688`, followed by two FOVs: `+0x2d2f6b0`
    0.91977 -> 0.28672, **`+0x2d2f6b4`** 0.93079 -> 0.31026 (exactly a third). With the setting at 100 (3840x2160)
    `+0x2d2f6b4` read 1.1214286: linear, setting x 9/14 in degrees with pi = 3.14, taken as the **vertical** FOV (same at
    1600x1200: Hor+, ignores aspect); `+0x2d2f6b0` read 1.14514 (unexplained, unused). When paused/in a menu at 2142x1231
    `+0x2d2f6b8` reads 0.0 instead of 1.0. Camera: `lea rcx` to `+0x2d2f688` at `+0x24cc12` (`48 8D 0D ?? ?? ?? ?? 48 03 D3
    E8 ?? ?? ?? ?? 4C 8B 05 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? 48 8B 15 ?? ?? ?? ?? 49 81 C0 A0 00 00 00 48 03 D3 0F 57 DB`),
    FOV `+0x2c`; settings via the profile constructor (`48 83 EC 38 48 C7 44 24 20 FE FF FF FF 4C 8D 0D ?? ?? ?? ?? BA 78
    0D 00 00 41 B8 04 00 00 00 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 90 48 83 C4 38 C3`, lea at +31). `Game` fields
    `fov_settings_at`, `fov_settings_scale` (3.14/280), `fov_vertical`; settings match the camera within 1e-4.
  - **Halo 3: ODST:** neither Halo 3 signature matches. 83 -> `+0x2d735c4` 0.9307858 -> 0.46539 (half), same 9/14 formula,
    other FOV at `+0x2d735c0`. 4 per-player views at `+0x2d73590`, stride `0x2810`, set up by `+0x6b60` (`48 89 5C 24 08 57
    48 83 EC 20 48 8D 1D ?? ?? ?? ?? BF 04 00 00 00 48 8B CB E8 ?? ?? ?? ?? 48 81 C3 10 28 00 00 48 83 EF 01`, lea at +10),
    FOV `+0x34`. Profiles: 4 of `0xeb0` at `+0x2d81860`, settings at `+0x78` (Halo 3's constructor pattern with size `B0 0E`).
    The same view-setup pattern with wildcarded stride also matches Halo 3 (`+0x2d2f680`, stride `0x2820`).
  - **Halo: Reach:** settings (degrees) `+0x2a03cdc` (`+0x8c` into profiles at `+0x2a03c50`, set up by `+0x7aa0`). 3x zoom scan:
    `+0xc9fb08` (copy `+0xc9fc5c`) 0.91977 -> 0.28672 and `+0x291c77c` 1.06949 -> 0.33339; ratio 0.3117, not a third. At
    setting 100 `+0xc9fb08` read 1.1451385 = Halo 3's other FOV at the same setting/zoom, so both share one function of v
    (setting x 9/14 / magnification); the zoom ratio equals tan(v/2)'s (0.3114). Fit v' = 2 atan(a tan(b v)), a = 0.6725665,
    b = 0.6814241 (exact at 100 and zoomed, 0.08% off at 83; true formula unknown). Module: view at `+0xc9fae0` (`lea rcx`
    at `+0xc3729`, `49 8D 97 D0 F5 FF FF 45 8B C6 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B 2D ?? ?? ?? ??`), FOV `+0x28`
    converted back with the fit (`fov_fit_a`/`_b`); settings via the profiles' setup (`48 83 EC 40 48 C7 44 24 30 FE FF FF
    FF 48 89 5C 24 58 48 8D 1D ?? ?? ?? ?? BF 04 00 00 00 48 8B CB E8`, lea at +18) then `+0x8c`; match tolerance 0.2%.
  - **Halo 4:** settings `+0x30ebf6c` (`+0x9c` into profiles at `+0x30ebed0`, stride `0xcc0`; Reach's setup pattern). View at
    `+0x10dafe0`, FOV `+0x28` (0.91977 -> 0.28672 at `+0x10db008`), found by a prologue (`48 83 EC 50 48 8B D9 0F 29 74 24
    40 4C 8D 2D ?? ?? ?? ?? 49 63 E8 49 8B CD 48 63 F2 45 8B F9`, lea at +12). Same fit and scale as Reach.
  - **Halo 2: Anniversary multiplayer (`groundhog.dll`, Halo 4's engine; H2A's campaign runs on `halo2.dll`):** gyro confirmed
    (offline custom game, USB, Steam Input off; globals found in one of two threads' TLS blocks). Settings `+0x1b1f4f4` (`+0xa4`
    into profiles at `+0x1b1f450`). Reach's transformed FOV at `+0x10cd108` 0.91977 -> 0.43466 (fit predicts 0.43461 for v/2);
    a horizontal FOV at `+0x11ec68c` 1.44862 -> 0.72431 (no usable code reference). Module uses the view at `+0x10cd0e0`
    (Halo 4's view pattern), `+0x28`, Reach's fit.
  - Halo CE/2 zoom tested in game; the other games' zoom compensation was builds only at the time.
- 2026-11-04 **Halo 4: fatal error on loading a checkpoint; gyro writes now made on the game's thread.** Loading a checkpoint
  showed MCC's "fatal error" (`UE4Minidump.dmp`, cdb): `int3` at `halo4.dll+0x3bda47` after "game_state: failed to verify hash
  for in-place gamestate - this is an unrecoverable error!" (checkpoint load `+0x607c8` -> in-place load `+0x49470` -> hash
  check `+0x49a60`; game state `0xae6000` bytes at the pointer in `+0x27c6090`, hash header at `[+0x27c60a8]+0x2d0ac`, copied
  by `+0x49df8`). Only `halo4.dll` and `groundhog.dll` have that string. The player-control globals are inside that state,
  and Gyro4All wrote them from MCC's main thread while the game runs on its own: a write between the copy and the hash check
  breaks it.
  - First fix dropped (user rejected: these games must keep direct writes): no writes + gyro as right stick.
  - Fix: `Game::write_in_update` (Halo 4, groundhog). The main thread queues the turn (radians, mutex); an inline MinHook hook
    at the start of the player-control update (found from the signature via `RtlLookupFunctionEntry`, chained entries
    followed: `halo4.dll+0xa8b34`, `groundhog.dll+0xa78d4`; both prologues `mov rax,rsp; mov [rax+10h],rbx; ...`, one direct
    caller) adds it to entry 0's yaw/pitch on the game's thread. The update takes floats in xmm, so the hook enters through
    a thunk saving rcx/rdx/r8/r9 and xmm0-3, then jumps to MinHook's trampoline. Removed on DLL unload
    (`LdrRegisterDllNotification`) and by `find_game` on any module change. `view_angles` returns false while hooked so the
    stick fallback can't take over (hook writes land next tick and would look undone).
  - Second report with the hook: same fatal error, same stack; the hooked update never ran, so **the mod wrote nothing before
    this crash**. **Confirmed by the user: the same save fails without Gyro4All** (`winmm.dll` renamed): the save was already
    damaged (broken hash written in an earlier session by the main-thread race). The hook stays to keep new saves intact.
    Still to test: the update runs on the game thread (log line), gyro turns, checkpoint reached with gyro on loads. An
    unrelated `halo3.dll` dump (`+0xbca3` -> `+0x269936`) not looked at.
- 2026-11-04 **MCC's pause menu found** (read-only; sound-cued scan, 5 phases, exe and game DLL writable sections, in Halo 2 then
  3). With MCC's pause menu open (pad, no cursor) the gyro kept turning the view. Bytes that followed the menu in both:
  `exe+0x3e4efef` (set 1 at `exe+0x1e8074`, 0 at `exe+0x1e8b41`, ~30 readers) and `exe+0x3e4efe3`. The function at
  `exe+0x1e1780` sets `+0x3e4efe3` to 1 when any shell UI flag (`+0x3e4efe2`, `+0x3e4efef`, `+0x3e4efe5`, `+0x3e4efe4`,
  `+0x3e4eff0`) is on or the count `+0x3e4efe8` > 0: the aggregate "the shell holds the game" flag. Signature from
  `exe+0x1e1789` (six `cmp byte ptr [rip+..],0` with `je`/`jne`, the `cmp dword`, `mov byte ptr [rip+..],0` at +0x3f and `...,1`;
  81 bytes, one match in `.text`). Module reads it on the first frame (`shell_paused`): `EngineFrame::paused` stops the gyro
  and drops turns queued for the game's thread. Confirmed in logs: gyro stops/returns with the menu in ODST and H2A
  multiplayer (which doesn't pause). The flag is also 1 on ODST's loading screen. Multiplayer and MCC's other overlays unchecked.
- 2026-11-04 **Halo 3: ODST black screen after resuming: not Gyro4All.** After resuming the campaign it loads, then stays black
  while MCC's menu works (the log showed the window losing focus to an `explorer.exe` XAML shell window). Same without
  Gyro4All (`winmm.dll` renamed away), also after reverting to checkpoint and restarting the mission.
- 2026-11-03 **1.10.0 — One panel on the controller at a time** (MSVC 14.51, 851 checks; tested by the user in a DX11 and a DX12
  game, 007 First Light the DX12 one). With the Gyro4All settings window expanded, the d-pad also moved GyroLib's panel behind
  it (in DX12 games GyroLib's DX12 frontend has its own ImGui context reading the pad through SDL; GyroLib 1.3.1 has no call
  to stop that). Now expanding the window closes GyroLib's panel (`gl_overlay_set_open(0)` in DX12, `gl_set_panel_open(0)`
  otherwise), folding reopens it (`overlay::sync_settings_window`, from the panel ABI 9 calls `settings_event` /
  `settings_expanded` / `close_settings`). The window then runs alone (frames, capture, Escape and 250 ms heartbeat kept;
  `gyro off: Gyro4All settings open`; pad idle for the game). The menu key closes everything; GyroLib's Back+Start opening its
  panel folds the window. The folded button moves gamepad focus into the window when clicked, is no longer navigable
  (`NoNav`), and a fold with no GyroLib window clears the nav focus (in DX12 it kept focus; Cross/A on any GyroLib row expanded
  the window again; pre-existing). Square/X is no longer fed to the Gyro4All window's ImGui (held, it opened ImGui's window
  switcher; GyroLib's own DX12 context still does, titled "Untitled": GyroLib's to change).
- 2026-11-02 **1.10.0 — Zoom compensation: ZoomStrength, manual zoom levels, live ZoomReferenceFOV** (MSVC 14.51, 851 checks;
  `Gyro4All-v1.10.0.zip`; tested in game). Reviewed draft PR #13 (MERLev, Mass Effect 3 LE; written pre-1.9.0, duplicated what
  main had landed: `EngineFrame::fov` vs `zoom_fov`, a UE3 `FovPath` on the same `CameraCache` address, `offer_zoom` for every
  view, a vertical `ZoomReference` defaulting to 50.5 that made ME3 1.4x faster unzoomed). Taken: `ZoomStrength`, the zoom
  status line, its tests and the ME3 finding. Credit: MERLev.
  - `src/core/zoom.hpp` (header-only, unit-tested): `zoom_scale` (tan ratio ^ strength), `fov_for_scale` / `strengthened_fov`
    (GyroLib's formula is fixed, so the core reports the FOV that gives the wanted scale), `ZoomLevels` (aim Hold/Toggle, cycle
    with wrap, remember, reset), `ZoomRamp` (linear in log-scale, `ZoomRampMs`). The tan ratio is aspect-invariant.
  - `host.cpp`: `ZoomStrength=` (0..200, default 100) applies to the engine's FOV too; manual zoom (`ZoomAimButton`,
    `ZoomAimMode`, `ZoomCycleButton`, `ZoomLevelsFOV` horizontal degrees, `ZoomRememberLevel`, `ZoomResetButtons`,
    `ZoomRampMs`, `ZoomSource=Auto|Manual`; reference `ZoomReferenceFOV=` or 90) makes view 1 zoom-capable in any game
    (`sync_zoom_support`), all reloading on save (`load_zoom`). Logs `zoom: level N of M (F degrees)` / `not aiming`; status
    `status: zoom: <source> field of view ...`. A profile on the aim button works together with it.
  - `Engine::settings_changed()` (new, on save): UE3 and Glacier re-read `ZoomReferenceFOV` (they read it only in
    `configure()`); Unreal now also falls back to Gyro4All.ini's generic `ZoomReferenceFOV=`. `fov::game_window_aspect()`
    (core, cached 500 ms) replaces UE3's and Glacier's `window_aspect()` (an `EnumWindows` every frame). Panel: the
    `ZoomReferenceFOV` help said "vertical degrees" while every engine reads horizontal (fixed); new rows for all the above.
  - **Mass Effect 3 LE:** rendered unzoomed FOV is 100 horizontal (`Camera.CameraCache.POV.FOV`), `PlayerController.DefaultFOV`
    is 85 (main's automatic reference made unzoomed play ~1.3x faster with Adapt to Zoom). Profile `[Unreal3]
    ZoomReferenceFOV=100`. To verify: ME3 (strength 75), a game without FOV source with manual levels, live panel edits.
- 2026-11-02 **DX12 panel in HDR: device removal found and fixed (007 First Light, HDR10).** Summary of the hunt (all
  diagnostics removed; vendored ImGui DX12 backend byte-identical to GyroLib's copy again; verified: F10 opens without crash
  with the game started in HDR10):
  - **Root cause: zero `MipLevels` in the two composite SRVs.** Both explicit `D3D12_SHADER_RESOURCE_VIEW_DESC`s left
    `Texture2D.MipLevels` 0 (invalid); the device was removed (`0x887A0001`) right after creating them (the later
    font-texture/upload-buffer `0x887A0005` and the null dereference in the stock backend were secondary). Now `nullptr`
    like GyroLib's Composer.
  - Earlier suspects: the dxc-built DXIL composite shader (exonerated; the composite is now compiled at runtime with
    D3DCompile/DXBC exactly like GyroLib's composer, `overlay_hdr.hpp`; the old note "D3D12 can't consume DXBC" was wrong).
    Sync/lifetime bugs fixed to GyroLib's DX12 frontend model (`overlay.cpp`): unbounded fence waits (now a removed device fails
    at once, else `SetEventOnCompletion` + 5 s timeout, then the renderer disables itself: the game can't freeze on a device
    loss); no one-outstanding-submission rule (`wait_submissions()` before every submission); GPU objects released while in
    flight (`shutdown()` waits first, and skips cleanup if the wait fails on a healthy device); zero-init `FillMode` and
    `RenderTargetWriteMask` in the PSO desc; per-frame PSO-create retries (now failures are remembered per format/size);
    `ImGui_ImplDX12_CreateDeviceObjects()` called after Init; every HRESULT checked and logged once.
  - Format at startup: `init()` built ImGui for RGB10A2 when the colour space already said HDR10, then rebuilt for the
    composite's RGBA8 target on first open; now RGBA8 from the start like GyroLib, waits for the last submission before any
    mode-dependent replacement, rejects a backbuffer index outside the buffer count. The panel's ImGui context is selected on
    the render worker (`api_dx12_present`/`before_resize`/`lost`), since the DX12 backend keeps renderer data in the current
    context.
  - The temporary `Dx12Composite` INI gate is gone: the composite is the normal path on scRGB/HDR10; the SDR fallback is only
    for MSAA swapchains or a failed composite, logged once. `pick_mode` checks the colour space against the backbuffer format
    (HDR10 = PQ on RGB10A2, scRGB = G10 on FP16). Log must say `the window drawn as HDR10` with no DEVICE_REMOVED.
- 2026-11-01 **Gyro4All's own settings window in the panel (g4a ABI 6), DX9–DX12 + Vulkan + OpenGL**:
  - GyroLib's panel (its DX12 frontend in gyrolib.dll, or the static `gl_panel_draw` this DLL draws in non-DX12 games) has no
    host-extension API and ImGui objects must not cross gyrolib's ABI. So the Gyro4All settings (Gyro4All.ini) get their
    **own ImGui window in gyro4all.dll**, drawn next to GyroLib's panel whenever that is open (F10): folded it is a small
    "Gyro4All settings" button at the top centre; clicking expands the window. One code path for every API.
  - `gyro4all_panel.h` **ABI 5 -> 6** (both DLLs ship together): `create` gains `const g4a_settings* settings, uint32_t flags`
    (G4A_CREATE_DX12 = the DLL draws no gl_panel, only the Gyro4All window); new `dx12_present` / `dx12_before_resize` /
    `dx12_lost` in `g4a_api`. `g4a_settings`: `get` (effective value, profile wins, utf-8) / `set` (writes [Gyro4All] in
    Gyro4All.ini via `settings::set_string`). winmm side: `panel_host::attach_dx12(ctx, hwnd)` + `dx12_present/before_resize/lost`.
  - **DX12 renderer** (`src/panel/panel_dx12.cpp`, ImGui's DX12 backend): drawn inside the game's Present on winmm's render
    worker (`overlay.cpp render_job`), **after** `gl_overlay_dx12_render` on the same queue. Own RTV heap, command
    allocators/list/fence per buffer index, no backbuffer reference between frames; `dx12_before_resize` releases RTVs before
    ResizeBuffers; `dx12_lost` from `release_job`. SDR: direct into the backbuffer. **scRGB (FP16) and HDR10 (RGB10A2)**: the
    window is rendered into an SDR RGBA8 texture and composited over a per-frame copy of the backbuffer in-shader (no
    hardware blending), UI white 203 nits, using GyroLib's own `overlay_hdr.hpp` shader verbatim (HDR10: PQ-decode the copy,
    Rec.709 -> Rec.2020, PQ-encode; pixels without UI are discarded). Compiled at runtime with D3DCompile (DXBC), like GyroLib's
    composer (the dxc/DXIL build removed the device in 007, see 2026-11-02). Root signature: param 0 = table of two SRVs
    (panel, scene), param 1 = {whiteNits, pq}; PSO rebuilt when the backbuffer format changes. `pick_mode` returns Hdr10 for the
    explicit PQ colour space (12), same rule as the D3D11 panel (no auto-detect: an RGB10A2 swapchain stays SDR until the game
    calls SetColorSpace1; the first pick_mode only knew scRGB and drew [0,1] colours straight into the PQ backbuffer in 007).
  - `overlay.cpp`: the DX12 swapchain hooks `SetColorSpace1` (slot 38) and tracks `g_dx12_color_space`. `attach()` loads
    gyro4all.dll in DX12 games too. `hk_wndproc` forwards every message to **both** frontends (capture = union; a consumed
    WM_INPUT still gets `DefWindowProcW`). `panel_main.cpp`: in DX12 mode `api_frame` never calls `gl_set_panel_open` (the overlay
    owns the open state; its 250 ms heartbeat closes it; on timeout it only stops drawing). Escape closes the static panel only.
  - Settings shown (via the `g4a_settings` callbacks), grouped: XInput (Off/Auto/Always), XInputNintendoLabels,
    XInputTouchpadBack, NativeFlickStick, StickCamera + Speed/SpeedPitch/Deadzone/Curve/Edge/EdgeSpeed/EdgeRamp/InvertY/
    PassButtons, the ADS/ALT_ADS/OTHER sensitivity profiles (button + mode combos), ZoomReferenceFOV, SensorPacing +
    SensorPacingDelayUs, Notices. Each (?) help says live vs restart: only the pacer (`load_pacer`) and stick camera
    (`load_stick_camera`) reload via the per-second settings-file watcher; the rest is read in `host_configure` (restart).
  - Fixes from testing: the windows call `BringWindowToDisplayFront` every frame (GyroLib's panel is opaque and a click
    focuses it, which buried the Gyro4All window), but only while no popup is open (otherwise combo dropdowns, their own
    windows, were buried: selects "never opened"). `settings::set_string` edits Gyro4All.ini line by line replacing the
    commented `;Key=default` in place (`WritePrivateProfileString` doesn't count a commented line and appended a duplicate;
    unit-verified for commented defaults, active keys, LF/CRLF, insertion before the next section, missing file). Sliders and
    checkboxes take the real defaults as fallbacks (StickCamera: speed 360, pitch 200, deadzone 10, curve 2.0, edge 90, edge
    speed 720, edge ramp 400; SensorPacing=1, delay -1, Notices=1, XInputTouchpadBack=1). Profile-button selects use two fixed
    naming sets chosen by the connected controller's name (dualsense/dualshock/playstation/ps4/ps5: L2 R2 L1 R1 L3 R3 Cross
    Circle Square Triangle; else LT RT LB RB LS RS A B X Y; shared Back Start d-pad Touchpad Misc paddles) because
    `gl_get_button_label` fell back to positional "South/North..." in game; the stored value matches by SDL ordinal, so a value
    written with the other set still displays.
  - **Gamepad access (ABI 7, `toggle_expanded`)**: ImGui's gamepad nav cannot cross windows, so winmm.dll polls an L3+R3 chord
    while the panel is open (`host.cpp`) and folds/unfolds through the panel API. Unfolding moves nav focus into the window
    (`FocusWindow` + `RestoreFocusedChild`); folding returns focus to GyroLib's panel by name ("GyroLib###GyroLibPanel"), only
    meaningful in shared-context games (in DX12 that window lives in gyrolib.dll's context).
  - The window replicates **GyroLib's own scaling recipe** (MIT source `src/panel.cpp gl_panel_draw`): `scale = clamp(max(1,
    dpi, height/1080), 0.75, max(0.75, min(3, height/760)))`, `PushFont(nullptr, 18*scale)`, centred geometry `min(w-24s,
    960s) x min(h-24s, 870s)`, header bar 44*scale. The folded button sits in the middle of the footer on the "Reset all
    settings" row (centre ~32*s above the bottom edge), left-aligned at the 22*s inset; recomputed from the same geometry so it
    also works in DX12 games where GyroLib's window is invisible to this DLL. The expanded window opens above it with GyroLib's
    header style (opaque, TitleBgActive bar, a × button, content at (22*s, bar+18*s)). The cog icon is drawn ImDrawList
    geometry (ImGui's default font has no U+2699).
  - Verified: build + 709 unit checks. In-game (F10 window, live edits persisting, resize, Streamline swapchain recreation,
    gamepad/mouse) to test per game, as with every panel change.

(Record exact class/function/property names, signatures, offsets, UE versions and what worked or failed.)

- 2026-10-08 **GyroLib accepts external samples**: `gl_register_endpoint(ctx, &gl_endpoint)` + `gl_submit_sample(ctx, endpoint,
  &gl_sample{sensor_ns, arrival_ns, gyro_dps, accel_g})`. Endpoint ids nonzero and unique (max 32); motion qualifies after 2+
  increasing sensor timestamps with arrivals <= 100 ms apart; stale after 150 ms. SDL reader: `gl_sdl_create(ctx, 0)`; the host
  must pump SDL events on the owner thread. Steam: `gl_steam_runtime_create` borrows the loaded `steam_api64.dll`.
- 2026-10-08 **Games that ship Sony's `libScePad.dll`** (Pacific Drive) already drive the DualSense natively. Alternative sensor
  source: hook `scePadReadState` + `scePadSetMotionSensorState` and feed `gl_submit_sample`. Coexistence confirmed: with
  gyroprobe's SDL reader running (11 min alongside gameplay, ~460 samples/s, 0 dropped) the game's haptics and adaptive
  triggers kept working (USB, Steam Input off), so the libScePad hook fallback isn't needed.
- 2026-10-08 **gyroprobe** (`tools/gyroprobe`, built against the GyroLib 1.2.2 SDK): headless `SdlInput` sees the DualSense over
  USB, ~490 samples/s. Before calibration a stationary pad drifts ~0.6 deg/s, so the mod must calibrate. GyroLib settings
  (`gyroprobe --settings`): `calibration.automatic` defaults to **0 = Off** (1 = menus only, 2 = any time) (why calibration
  never ran); `ui.menu_key` defaults to **F10**; pad shortcut Back+Start = Create+Options (check it doesn't also trigger game
  actions). Settings needing host support: `camera.recenter_button`, `flick.*` (suppress the game's right stick),
  `gyro.zoom_compensation` (FOV).
- 2026-10-08 **Pacific Drive + UE4SS v3.0.1-1028** (`dwmapi.dll` + `ue4ss\`, UE 4.27): AOB scan OK except
  `ConsoleManagerSingleton`; Lua mods start. **UE4SS's GUI console crashes the game at startup** (stack overflow: UE4SS,
  `gameoverlayrenderer64`, SCSKiller `d3d12`, ReShade `dxgi`, `nvoglv64` recursing); fix `GuiConsoleEnabled = 0`.
  BPModLoaderMod created an empty `LogicMods` folder.
- 2026-10-08 **Pacific Drive camera path (probe v1-v3, USB, Steam Input off):**
  - PC `BP_PlayerController_MainCharacter_C`, pawn `PDP_MainCharacter_C` both on foot and in the car (no vehicle possession; at
    the main menu the pawn is `DefaultPawn`), FOV 90. **On foot:** camera rotation == `ControlRotation`; `SetControlRotation`
    moves the view in exact degrees; `AddYawInput(10)` -> +25 (`InputYawScale=2.5`, `InputPitchScale=-2.5`).
  - **In the car:** view target = attach parent = `BP_PlayerCarNew_C`, active camera `FirstPersonCamera`. `ControlRotation`
    changes but the camera doesn't. Stick look writes `CameraControllerRotation_Target` (FRotator on the car, @0xB00), smoothed
    into `_Current` (@0xAF4), copied into `FirstPersonCamera.RelativeRotation`. **Direct writes to `_Target` work**: yaw +10 /
    pitch +5 land exactly, `_Current` follows in ~50 ms, holds 3+ s. The BP clamps yaw at **±140**; pitch limits not measured
    (seen -19.8..+11.5).
  - Auto-recentering (`IsAutoControlling` @0xB68, `Camera_AutoControlAmount_current/_target` @0xC28/0xC2C, `TimeNotSteering`)
    pulls a gyro-moved view back while *driving*: **bug (user)** the gyro stopped moving the view while driving (R2) after a
    while, a stick look brought it back. v0.2.2 added profile keys per view: `OnGyro=Prop:value,...` (scalar writes on the view
    object whenever the gyro moves it), `Watch=Prop,...` (log on change), `Dump=1` (all properties once); Float/Double/Int/Byte/
    Bool. Pacific Drive InCar: `OnGyro=IsAutoControlling:0,Camera_AutoControlAmount_target:0,Camera_AutoControlAmount_current:0`:
    **fixed, user-verified while driving** (the watch log showed the BP re-arming auto-control 6 times, OnGyro cancelling ~3 ms
    later). Other car properties: `CameraControllerRotationSpeed` 55, `CameraYaw/PitchMinMaxAngles`, `AutoRecenteringSpeedSlow/
    Fast` 0.3/1.3, `TimeSteering/TimeNotSteering`.
  - Apply rule: pawn attached to `BP_PlayerCarNew_C` -> deltas to `car.CameraControllerRotation_Target`, else
    `SetControlRotation(GetControlRotation() + delta)`; real degrees in both, no `InputYawScale`. Probe keys: avoid **F11**
    (windowed toggle); F10 was Steam's screenshot key (user moved it).
- 2026-10-08 **GyroUE v0.1-0.2.1 in Pacific Drive: works** (user: on foot and in the car; stops in menus/pause; no crashes).
  - Standalone `version.dll` proxy (UE4SS disabled); gyro frame from an IAT hook of `PeekMessageW` on the game thread. Shape-scan
    found GUObjectArray (exe+0x54722B0, stride 0x18) and FNamePool.Blocks (exe+0x5435D10). Layout matches UE4SS: SuperStruct
    0x40, ChildProperties 0x50, FField.Next 0x20, Name 0x28, ElementSize 0x3C, Offset_Internal 0x4C, sizeof(FProperty) 0x78;
    engine class `DrivingGameEngine`. (First build missed sizeof(FProperty): the size loop started unaligned and skipped 0x78.)
  - Main menu: PC `BP_MainMenu_PlayerController_C`, pawn `DefaultPawn`, cursor=1 -> camera off. Pause: `WorldSettings.
    PauserPlayerState` set. v0.2.1: no gameplay view while the pawn is a `DefaultPawn` (SpectatorPawn derives from it); v0.2
    had applied a tiny turn to the main-menu camera when the cursor was hidden.
  - v0.2: in-game settings panel (GyroLib DX12 overlay, F10 / Create+Options). Gated by `gyrolib.ini`: with `ui.menu_key=` empty
    and `ui.gamepad_menu_shortcut=0` no graphics hooks are installed (read in DllMain). Hooks inside our module (no inline
    patching): IAT of `CreateDXGIFactory`/`1`; factory vtable CreateSwapChain (10) and CreateSwapChainForHwnd (15), which capture
    the swapchain and its DIRECT queue; swapchain vtable Present 8, ResizeBuffers 13, Present1 22, ResizeBuffers1 39; WndProc
    subclass forwarding to `gl_overlay_win32_message`. Works next to ReShade + RenoDX + SCSKiller + Steam overlay (swapchain
    captured ~0.7 s after start). Without a renderer (non-DX12) the panel is force-closed so it can't hold the gyro invisibly.
    Limitation: gamepad input still reaches the game while the panel is open. The panel saves to `gyrolib.ini` and GyroUE
    reloads it (1 s poll). Automatic calibration ("Menus only") works (bias ~(0.10..0.24 -0.08..-0.19 -0.25..-0.65) deg/s,
    matching gyroprobe). `gl_diagnostics.calibration_state` stays 0 (tracks manual calibration only). Toggle activation and
    per-context settings (`context.2.inherit=1`) work; car/foot switching correct.
- 2026-10-08 **Second game: Returnal (Steam 1649240), UE 4.25.1 licensee, MODULAR build** (264 `Returnal-*-Win64-Shipping.dll`).
  No anti-cheat (EOS SDK for co-op); ships `libScePad.dll`; has ReShade (`dxgi.dll`, RenoDX), SCSKiller (`d3d12.dll`), Streamline.
  - **v0.3** for modular builds: every import hook applies to the exe + all `<Project>-*.dll` modules, later-loaded modules are
    patched from hooked `LoadLibrary*`; memory scans cover all game modules. `version.dll` imported by Core, `PeekMessageW` by
    ApplicationCore/Core, DXGI by DXBridge/StreamlineD3D12RHIPreInit (loaded later). **No profile or game code needed:**
    GUObjectArray in `Returnal-CoreUObject…dll+0x2F6D28`, FNamePool in `Returnal-Core…dll+0x5C2950`, same 4.25+ layout, engine
    `GameEngine`, PC `BP_PlayerController_C`, pawn `BP_PlayerCharacter_C`; generic ControlRotation view active.
  - **Panel bug (v0.3.2):** Returnal calls `ResizeBuffers` on a different thread than `Present` (RHI thread vs another);
    GyroLib only accepts render calls on its one render thread, so `before_resize` returned -1, the panel kept backbuffer
    references and the image froze on the black loading screen. Fix: while the panel is closed, release GyroLib's backbuffer
    references at the end of every frame on the render thread. (A cross-thread resize *with the panel open* still failed; solved
    by the render worker in 0.4.4.)
  - **User test (v0.3.2): ~7 min combat, works, no crashes**; pause/menus gate the gyro; user set `gyro.activation=3` (hold)
    with `activation.trigger=3` (L2 or R2, 0.2). Triggers read through SDL work while the game reads the pad via libScePad;
    haptics and adaptive triggers OK.
  - **Panel shortcuts:** a physical F10 didn't open the panel (system key, not delivered as a normal WM_KEYDOWN; my SendInput
    test had worked). Create+Options opened and closed it at once (Options also opens the game's pause menu; GyroLib closes the
    panel when owner snapshots are older than 250 ms). **v0.3.3:** GyroUE polls the configured F-key (`GetAsyncKeyState`) on the
    game thread, toggles with `gl_overlay_set_open`, no longer forwards that key's messages; Returnal gets
    `ui.gamepad_menu_shortcut=0`. Physical F10 confirmed, but only from menus/pause, not during gameplay (user accepted;
    undiagnosed then, probably the render-thread problem found in 0.4.x).
  - Generic installer `tools/deploy-gyroue.sh "<Win64 dir>" [remove]` (never overwrites `gyrolib.ini`, refuses to replace a
    foreign `version.dll`).
- 2026-10-08 **GyroLib updated to 1.3.0** (drop-in: ABI 1, INI schema 0.2.0 unchanged; fixes: "Recalibrate gyro" works, manual
  calibration more tolerant and saved per SDL sensor, Steam mouse Block/Convert). Host rule: report menu state independently of
  camera permission (`menu_open` = cursor; `camera_allowed` separate). SDK pinned in `tools/gyrolib-sdk.sh` (used by the build
  and deploy scripts). v0.3.4 logs the SDK version. Performance: `bench/BENCHMARKS.md`; no measurable FPS impact in Returnal.
- 2026-10-08 **Third game: Cronos: The New Dawn (Bloober Team), UE 5.4.4, monolithic.**
  - GyroUE 0.3.6, no profile: GUObjectArray exe+0xAD91670, FNamePool exe+0xACADED0; UE 5.4 layout FField.Next 0x18 / Name 0x20
    / ElementSize 0x34 / Offset_Internal 0x44 / sizeof(FProperty) 0x70. ReShade + RenoDX present; DX12 panel works. Main menu
    `view=none` (correct). Gameplay: PC `SHPlayerControllerPlay_BP_C`, pawn `CronosCharacterPlay_BP_C`. The generic view writes
    `ControlRotation` (applied yaw reached -220) **but the camera doesn't move** (PC prefix `SH` = Bloober's Silent Hill 2 Remake
    framework).
  - 0.3.7 generic probe (`Probe=1`): F7 snapshots every float/double/rotator (nested structs to 3 levels) of PC, pawn, PCM, view
    target and components; F8 logs changes. **Result (right stick):** the stick does not change `ControlRotation`; changed
    rotators are all outputs (`SHPlayerCameraManagerPlay.ViewTarget/CameraCachePrivate/LastFrameCameraCachePrivate.POV.Rotation`,
    PCM `TransformComponent0.RelativeRotation`, `Animation.LastAimRotation`; also SpringArm `TargetArmLength` 180 -> 102 looking
    up, anim `AimOffset.Y`): the look state is non-reflected C++. 0.3.8: the probe also diffs raw memory of every probed object
    and logs aligned floats/doubles equal to the POV yaw/pitch. **Raw result:** the look state is the pawn's **`View`
    (`SHCharacterPlayViewComponent`)**: two non-reflected **double rotators at +0x2A0 and +0x420** equal the POV in both runs.
  - 0.4.0: views can target any object and raw offsets: `Object=Root.Sub...` (Root = PC, Pawn, Camera, ViewTarget), `Offsets=`,
    `RotatorSize=24|12`. Cronos profile: `Object=Pawn.View`, `Offsets=0x2A0,0x420` (both get the delta). **User test: works,
    "perfectly acceptable"**; stick still works; pause gates the gyro.
  - Calibration gap: Cronos menus show no cursor with a gamepad (`cursor=0`), so "menus only" auto-calibration rarely ran.
    **0.4.1:** `menu_open = !pc || cursor || paused || no view` (generic); verified, bias learned in the main menu within 10 s.
  - **F10 panel missing in one session** (worked in 0.4.0) with HDR on + RenoDX. 0.4.2 added logging (F-key requests, panel
    state, render results, ResizeBuffers HRESULTs); 0.4.3 re-inited on a real-format change, **but its log disproved the format
    hypothesis** (every ResizeBuffers keeps 2 buffers format 24). **Real cause: UE moved Present to another thread** after the
    3rd ResizeBuffers; `gl_overlay_dx12_render` returned -1 "render requires initialized render thread"; the 0.4.2 retry made
    it worse (shutdown from the new thread failed, init failed "already initialized"), panel disabled for the session. Probably
    also why F10 failed in Returnal gameplay.
  - **0.4.4: render worker.** Every GyroLib render call (init/render/before_resize/shutdown) runs on GyroUE's own thread; the
    presenting/resizing thread hands the job over and waits. Worker stuck 5 s disables the panel. 0.4.4 still didn't open F10:
    the "skip GyroLib while closed" optimisation was the cause (GyroLib refuses/closes the panel when the render side is stale
    > 250 ms). **Rule: call `gl_overlay_dx12_render` every frame, even while closed.** 0.4.5 verified (HDR on, RenoDX, ReShade):
    panel works in menus and game, Present hook cost with the panel closed avg 16-20 us (p99 29-42 us), open 4-7 ms (GyroLib's
    own draw/fence wait). Fallback idea (not needed): detect the failure, disable the panel for the session with a clear log
    line.
  - 0.4.6: probe lines labelled with the profile path of each object (`Pawn.View(SHCharacterPlayViewComponent)`), roots tried in
    order PC, Pawn, Camera, ViewTarget, so the part before "(" can be copied into `Object=`.
- 2026-10-08 README.md written for GitHub (contents, install, profiles, probe walkthrough, GyroLib MIT notice, third-party
  table); deploy ships `licenses/` (GyroLib SDK licenses, `SDL-CHANGES.md`, `GyroUE-LICENSE.txt`) as GyroLib's THIRD_PARTY.md
  requires.
- 2026-10-09 **Gears of War: E-Day** (Xbox/Game Pass GDK build, UE 5.6, `Content\FairlightConcept\Binaries\WinGDK\GoWEDay.exe`;
  encrypted/ACL'd, pefile/dumpbin can't read it; Themida-protected). Already present: UE4SS as `dwmapi.dll`, ReShade as
  `dxgi.dll` (+ RenoDX), `EACbegone.bat`.
  - First reports: default `version.dll` wrote no log (the DllMain gate only accepted `*-Shipping` / `*-Win64-*` exe names);
    renamed to `winmm.dll` it failed with "entry point `timeGetDevCaps` not found" (the DLL exported only version.dll's 17
    functions). **0.4.7:** gate also accepts exes under `Binaries`; the proxy exports version.dll + all 180 named winmm.dll
    exports (`proxy.def`) and forwards to `System32\<own file name>`, so the same DLL works under either name; `deploy-gyroue.sh`
    takes `PROXY=winmm.dll`. **0.4.8:** the exe-name/location gate is gone; a mutex `Local\GyroUE-<hash of the lowercased install
    folder>` makes the first process that loads the proxy the only one running GyroUE; later ones are plain forwarders.
  - 0.4.8 log: loads, but `hook: PeekMessageW not imported by any loaded game module yet`. 0.4.9 dumped the import table: **the
    exe's PE import directory is a protector stub** (RVA 0xfbe4795, 52 DLLs with 1 slot each and no name table); the real
    imports are resolved later by the protector (SecureEngine/Themida, `SecureEngineSDK64.dll`) into its own table, after our
    DllMain. No IAT hook can work (not PeekMessageW, not LoadLibrary, not DXGI factory). VERSION.dll *is* in the stub list.
    Options: inline hook (MinHook), scan the protector's table, a timer thread. 0.4.9 also accepts API-set DLL names and matches
    slots by resolved address when there is no name table.
  - **0.5.0 (user chose inline hooks):** MinHook **1.3.4** (BSD-2) in `third_party/minhook-1.3.4` (`git clone --depth 1 --branch
    v1.3.4 https://github.com/TsudaKageyu/minhook third_party/minhook-1.3.4`), static lib. `hooks::init` detects the stub (imports
    present, no name tables) and switches to inline mode (every `hooks::add` with a named DLL hooks that export; LoadLibrary hooks
    skipped); `GYROUE_INLINE=1` forces it. Releases ship `licenses/MinHook-LICENSE.txt`. Two silent runs (02:08, 02:18) remained
    unexplained (a still-held instance mutex, or the user deleting the log); 0.5.1 added `GyroUE-boot.log` (one line per loading
    process: time, version, pid, thread, exe, outcome; restarts past 64 KB).
  - **0.5.1 run: inline hooks work** (MH_OK on `USER32!PeekMessageW` and ReShade's `dxgi.dll!CreateDXGIFactory/1/2`); gyro frame
    ran on the game thread; first host frame took 2.43 s (GyroLib/SDL init). **Crash:** AV in `system32\dxgi.dll+0x2c459` via
    GoWEDay -> `sl_interposer` (Streamline) -> **our inline `CreateDXGIFactory*` hook** -> `RTSSHooks64` -> system dxgi (four
    layers chained on those exports: Streamline, ReShade, RTSS, us). **0.5.2:** in inline mode the overlay no longer hooks dxgi
    exports; a thread started from DllMain loads `System32\dxgi.dll`, creates its own factory and patches that **real factory's
    vtable** (CreateSwapChain 10, CreateSwapChainForHwnd 15). Build emits `version.pdb`. **0.5.2 run: no crash, F10 panel works**
    (user), auto-calibration ran. Gyro not applied: **GUObjectArray never found** (only FNamePool at `GoWEDay.exe+0xEBA1CD0`);
    UE4SS also fails several AOBs here but its object cache works.
  - **0.5.3:** GUObjectArray scan also tries strides 0x28/0x30 and, after ~10 failures, scans writable+executable sections every
    10 s (logs the section table and up to 8 header-valid candidates). Result: sections unnamed R-X, RW- data at rva 0x0E497000
    (FNamePool in it), **.themida RWX**, **.boot R-X**; no object-array header anywhere. Explanation from
    `ue4ss/UE4SS_Signatures/GUObjectArray.lua` (a custom signature for the Steam build): "The global holds an XOR-encoded
    FUObjectArray pointer, not an inline array." (`0F BA EF 19 83 E0 FB 89 46 ?? 48 8B 0D <rel32> 48 BB <imm64 key> 48 33 CB 75
    ?? B9 B8 00 00 00`: mov rcx,[global]; mov rbx,key; xor rcx,rbx; ...; mov ecx,0xB8 = sizeof(FUObjectArray)). UE4SS 3.0.1 failed
    with it on the Xbox build too (also GMalloc, FName::ToString/ctor, StaticConstructObject, FUObjectHashTables, GNatives,
    ConsoleManager, GameEngineTick).
  - **0.5.4:** `ue.cpp` scans the executable sections for the generic idiom `REX.W 8B /r [rip+disp32]` -> `REX.W B8+r imm64` ->
    `REX.W 33/31`, keeps up to 8192 unique (global, key) pairs, decodes `*global ^ key` and accepts it if a valid ObjObjects
    header + 16 live items sit within the first 0xB8 bytes (`object_array_stride()`). Run: `0 XOR-encoded pointer loads` (code
    virtualized or the scan didn't cover it). **0.5.5:** the code scan logs MB/regions/faults; new last resort: a background
    thread scans every committed `MEM_PRIVATE` `PAGE_READWRITE` region (raw prefilter on Max/Num/MaxChunks/NumChunks, then the
    stride check), at most every 30 s, 10 times; `module_offset()` prints `heap 0x...` for non-module addresses. Tested with a
    fake heap FUObjectArray.
- 2026-10-09 **GyroUE 0.5.6-0.5.7:** the DLL carries a Windows version resource (`src/GyroUE/version.rc.in`, configured by CMake
  from project(), so the version still lives only in CMakeLists.txt); the Comments field was removed in 0.5.7 (user request).
- 2026-10-09 **Gears of War: E-Day WORKS (user-verified, 0.5.5 renamed to `version.dll`): gyro turns the camera and the F10 panel
  works.** Pad/connection/Steam Input not reported.
  - 0.5.5 as `winmm.dll` didn't load at all (like the 02:08/02:18 runs). Running then: RTSS + RTSSHooksLoader64, MSI Afterburner,
    NVIDIA Overlay, Steam. `RTSSHooks64.dll` statically imports WINMM.dll. Hypothesis (unconfirmed): an injected DLL sometimes
    loads System32 winmm.dll first, so ours is never mapped. `version.dll` loaded first try. **Use `version.dll` for Gears.**
  - Code scan: 224.5 MB in 3 regions, 0 faults, **0 XOR-encoded loads** (the Steam-build idiom isn't native code in the Xbox
    build). **Heap scan found GUObjectArray:** `heap scan found ObjObjects (1.37 GB in 1959 regions, 344 ms)`, stride 0x18, 75910
    objects, ~30 s after start (scan starts at the 3rd failed init). Layout: SuperStruct 0x40, ChildProperties 0x50, FField.Next
    0x18, Name 0x20, ElementSize 0x34, Offset_Internal 0x44, sizeof(FProperty) 0x70; engine `GameEngine_2147482572`.
  - Front end: pc `FairlightPlayerController_FrontEnd_BP_C`, no pawn (view=none, calibration runs). Campaign: pc
    `BP_PlayerController_Campaign_C`, pawn `BP_Pawn_Marcus_Casual_Holster_LipScar_C`, **generic ControlRotation view works, no
    profile**. Perf: idle avg 90 us p99 274 us; active avg 109 us p99 373 us; Present hook avg 25 us p99 59 us.
  - Open then: why winmm.dll sometimes doesn't load; the 30 s delay before the heap scan finds the array.
- 2026-10-09 **0.5.7 deployed to Cronos, Pacific Drive, Life is Strange Remastered (`LIS\Binaries\Win64\LiS-Win64-Shipping.exe`,
  UE4SS as dwmapi.dll) and Out of Sight** (`Binaries\Win64` holds two full builds, `OutOfSight-Win64-Shipping.exe` and
  `OutOfSight.exe`; one runs at a time; ReShade 6.7.3 + RenoDX, a d3d12.dll, D3D12 Agility). No anti-cheat in any. Saves backed
  up with `um backup` first.
- 2026-10-09 **GyroUE 0.5.8:** with `Probe=1`, results go to `GyroUE\GyroUE-probe.log` (recreated each session, header with the
  F7/F8 steps and how to read rot/raw lines); `GyroUE.log` only gets `probe: snapshot #N ...` / `probe: diff of snapshot #N`.
- 2026-10-09 **GyroUE 0.6.0: probe for non-experts.**
  1. **Follow check (always on):** each frame compares the gyro rotation written (|yaw|+|pitch|) with how much the camera's POV
     moved (`PlayerCameraManager.CameraCachePrivate.POV.Rotation`, `ue::camera_pov`, offsets cached per class; `CameraCache`
     fallback). 2 s windows with >= 10 deg of gyro: ratio < 0.2 = ignored, > 0.5 = followed. Only when view target == pawn (or
     a profile view with ViewTargetClass), not paused, no cursor. 3 ignored windows and none followed -> one warning
     (`camera: the gyro turned X ... the game ignores it. ... put [GyroUE] Probe=1`); 3 followed -> `camera: confirmed`.
  2. **Automatic capture (Probe=1):** snapshot once the POV has been still 0.5 s (min 1.5 s after the last capture); when the POV
     has turned > 30 deg yaw and is still again for 0.3 s, a scored diff, unless the gyro wrote more than 20% of the turn
     ("discarded"). Re-snapshot if the pawn changes or after 2 min. Up to 8 per session. F7/F8 still work and switch the
     automatic capture off.
  3. **Ranking + suggested profile:** each diff with |yaw| >= 10 deg is scored. Candidates = reflected rotators and raw
     float/double (pitch, yaw) pairs that now equal the POV pitch/yaw (0.6 deg) and whose yaw changed. Ignored with a reason:
     `Camera` root (output), RelativeRotation / raw offsets inside the SceneComponent part (transforms), PC.ControlRotation (the
     default view), nested struct properties. Usable ones that hit every scored diff (all but one from 4 on) are grouped per
     object (raw offsets of one size together) and ranked Pawn > ViewTarget > PC, more rotators first, named before raw. From 2
     scored diffs on, written to `profiles\<exe>.suggested.ini` and the probe log.
  Read-only. Cronos validation: with only `Probe=1` the probe wrote `profiles\Cronos-Win64-Shipping.ini` itself after 5 scored
  captures: `Object=Pawn.View Offsets=0x2A0,0x420 RotatorSize=24`, exactly the manually verified profile.
- 2026-10-09 **GyroUE 0.6.1:** on-screen notices (`notify.cpp`): a GDI box at the top centre of the game's largest visible window
  (layered 225 alpha, click-through, NOACTIVATE/TOOLWINDOW/TOPMOST, own thread + message loop on first use, 250 ms timer to
  follow the window, hidden when the game isn't foreground, font = client height/40 clamped 16-36 px Segoe UI). Renderer-agnostic;
  not visible in exclusive fullscreen. `Notices=0` turns it off. Follow check is off after its first verdict.
- 2026-10-09 **Crash in Cronos with 0.6.1 at startup: EXCEPTION_STACK_OVERFLOW** (cdb + pdb): endless recursion
  `hk_create_swapchain_hwnd -> d3d12!Ordinal196 -> hk_create_swapchain_hwnd`. The d3d12.dll is **SCSKiller 1.2.4 (D3D12 proxy,
  "shader compilation stutter killer")**. **Bug in `patch_vtable` since the first panel versions:** we hooked factory vtable slot
  15, SCSKiller hooked the same slot after us (saving ours as its original), and on the next factory patch_vtable saw a foreign
  function in the slot and patched it again, saving SCSKiller's function as our original. **0.6.2:** each slot is patched once
  and the original kept per slot address (`g_slot_originals`); every hook calls `original_of(object, index, fallback)`
  (CreateSwapChain 10, CreateSwapChainForHwnd 15, Present 8, ResizeBuffers 13, Present1 22, ResizeBuffers1 39). Test `chain.cpp`
  (a second hooker overwrites slot 15 after us): 0.6.1 loops, 0.6.2 calls it once.
- 2026-10-09 **GyroUE 0.6.3-0.6.4:** probe-ready notice reworded (30 s). `GyroUE\GyroUE.ini` (all games in that folder): created
  with the defaults if missing, never overwritten, not shipped (like gyrolib.ini); `[GyroUE] Probe=0`, `Notices=1`; `setting()`
  reads the game's profile `[GyroUE]` first (override), then GyroUE.ini, then the default. If the game had no profile when it
  started and the result has a usable view, the probe writes `profiles\<exe>.ini` itself ("created by the camera probe ... NOT
  VERIFIED") and keeps updating it; otherwise `<exe>.suggested.ini`. A result with no usable view never becomes the profile.
- 2026-10-09 **Life is Strange Remastered probe test (0.6.4-0.6.13; DX11, UE4 <= 4.24).** Non-stock layout: `SuperStruct=0x40
  ChildProperties=0x48 FField.Next=0x28 FField.Name=0x18 ElementSize=0x34 Offset_Internal=0x44 sizeof(FProperty)=0x70`; GUObjectArray
  exe+0x35A3908, FNamePool exe+0x358C390; PC `LiSPlayerController_BP_C`, pawn `MaxCharacter_BP_C`, camera `LiSPlayerCameraManager`,
  view target mostly scripted `CameraActor_10xx`.
  - **0.6.5-0.6.6:** every snapshot had **0 values** because `field_type()` read the FFieldClass at a hard-coded +0x08; and
    **LiS is UE <= 4.24 (UProperty objects, no FField)**: the "FField" layout detected (Name 0x18, Next 0x28, ChildProperties
    0x48) is really UObject::NamePrivate / UField::Next / UStruct::Children; the property type is its UClass at +0x10 named by the
    UClass's own UObject name (+0x18). `detect_layout` now finds FField::ClassPrivate (0x08-0x40), tries FFieldClass::Name at +0
    then a UClass name at +0x18 (`g_field_class_name`); the layout line says "FField properties, UE 4.25+" or "UProperty objects,
    UE <= 4.24" and `Field.Class=`. Empty snapshots say "layout problem" instead of the misleading "press F7 first". Other games'
    detection is unchanged (every UE 4.25+/5 game read `StructProperty` with the old +0x08 first).
  - **0.6.7:** GyroUE-boot.log removed (0.5.1 diagnostic). The probe reads LiS (~3300-3780 values per snapshot). Every scored turn
    matched the same rotations: PC.ControlRotation, Camera ViewTarget/CameraCachePrivate POV, TransformComponent0 transforms, and
    **raw float rotators `LiSPlayerCameraManager` +0x33CC and +0x33FC**.
  - **0.6.8-0.6.9:** gyro output paused while an automatic capture runs (`probe_capturing()`, so the pad can stay in the hands);
    a turn only counts if the right stick was deflected (> 0.3) since the snapshot (`gl_get_flick_input`; otherwise "ignored:
    the right stick wasn't used (cutscene or scripted camera)"); raw rotators of the Camera root past the engine's
    PlayerCameraManager part (`engine_part_size`) are candidates (rank 1, like PC). "Put the controller down" removed from the
    notice. Probe wrote `Object=Camera Offsets=0x33CC,0x33FC,0x3ACC RotatorSize=12` (new candidates
    `LiSPlayerCameraManager+0x3ACC` and `Pawn.LiSCamera+0x1B0`); next session `camera: confirmed`.
  - **Interpretation errors (kept as lessons):** 0.6.9 concluded +0x33CC/+0x33FC were outputs the game rewrites because they equal
    the POV after one frame; **wrong**: GyroUE writes before the game ticks, the game reads our value, integrates it and writes
    the result back, so they always equal the camera including the gyro. A read-back after one frame can't tell "integrated and
    written back" from "overwritten" (so a "drop outputs by read-back" idea is invalid). Also `camera: confirmed` was a false
    positive from camera motion by the stick; 0.6.11: follow-check windows in which the right stick moved aren't judged.
  - **0.6.10:** every change of the gyro gate is logged with its reason (`gyro on` / `off: mouse cursor shown` / `off: game
    paused` / `off: no gameplay view`, plus the view target class). **A/B with `Offsets=0x33CC,0x33FC` (0.6.11): only pitch
    moves the camera** (follow check: "turned the profile's raw offsets by 1274 degrees but the camera moved only 90"): LiS
    splits axes: **pitch from +0x33CC/+0x33FC, yaw (following Max) from +0x3ACC**, and while Max walks the game turns +0x3ACC
    toward her walking direction (auto-recentering).
  - **Manual probe (F7 standing, walk without touching the camera, F8):** the walking camera is the camera mode object
    `PC.TP_Walk_Manual_C_<n>`; its `SmoothedAutoManualRatio` fell toward 0 (0.0719 -> 0.0025): the blend between the automatic
    follow camera (0) and manual control (1). The gyro isn't manual input for the game, so walking blends to auto and the follow
    camera wins the yaw. **0.6.12:** path step `@Class` = first subobject of that class (`ue::find_subobject_of_class`, cached),
    for instance names that change every session; `OnGyro=` entries may carry an object path (`Root.Sub.Name:value`, resolved like
    `Object=`); a failed write is logged once. LiS profile: `OnGyro=PC.@TP_Walk_Manual_C.SmoothedAutoManualRatio:1`.
    **Verified (user): gyro yaw and pitch, fixed cameras and following Max, also while walking.**
  - 0.6.13: `profiles/LiS-Win64-Shipping.ini` added to the repo (shipped); no test code in the repo (test programs live in the
    scratchpad).
- 2026-10-10 **Switch Pro Controller judder (user, Cronos and Luto).** With GyroLib/SDL (Steam Input Block) the camera isn't
  smooth; Steam's gyro-to-mouse (Pass through) is; the DualSense shows almost no difference. gyroprobe with the Switch Pro: ~200
  accepted samples/s, 3 IMU samples per report arriving together every ~15 ms (~66 reports/s); the DualSense gives ~460/s. At
  frame rates above ~66 fps GyroLib outputs rotation only on frames where a burst arrived and 0 on the others; `gyro.smoothing_ms=20`
  barely helped (its filter steps only when samples arrive).
  - 0.6.14 pacing per burst (`Pacing=1`, `PacingMaxMs`, 50 from 0.6.15): "improved a bit, nothing like Steam Input mouse".
    Luto with Steam Input on gave only ~67 samples/s (the Steam-filtered isolated reader loses ~2/3); with it off ~200/s but the
    per-frame burst cadence was unchanged: a non-zero output every 21-27 ms (~5 samples each) at ~83 fps.
  - 0.6.16 `MotionTrace=1` (30 s to `GyroUE\motion-trace.csv`: every accepted sample via `gl_set_sample_observer`, every frame with
    raw and paced yaw/pitch; `tools/motion_trace_report.py`). Trace (Luto, Switch Pro BT, Steam Input off): 198 samples/s, sensor
    interval regular (5.24 ms; sensor timestamps drift ~0.7 s over 30 s against the host clock), arrivals bunched in the transport
    (~45 bursts/s instead of ~66 reports/s, gaps median 25.4 ms, p10 2.9, p90 38, max 68; 1-4 reports at once), the hook ran ~143
    times/s at ~85 fps (Luto pumps messages twice per frame). Raw: 73% of updates had no rotation, speed CV 1.99; 0.6.16 pacing: 26%,
    CV 0.78.
  - 0.6.17 jitter-buffer pacer: each update's rotation is split over its samples weighted by gyro speed, queued and played back at
    the measured sample rate with speed nudged x0.5-2 to keep `min(gap_mean + 0.5 sigma, PacingMaxMs)` queued; active only when
    `gap_mean > 1.5 x update interval` (DualSense unaffected); `tools/sim_pacer.py` replay: CV raw 1.56, 0.6.16 0.75, 0.6.17 0.44
    (empty slots 51% / 9% / 2%), queue delay median 18 ms. User: "clearly smoother, but not at the level of Steam Input".
  - **Decision:** stop investing in GyroUE-side pacing; the jitter belongs to acquisition/timing, which GyroLib owns. Pacer kept as
    a stop-gap (`Pacing=0`), later removed with GyroLib 1.3.1. Reported to GyroLib: (1) BT burst delivery should play back in sensor
    time with a small adaptive delay; (2) the Steam-filtered isolated reader delivers ~67 instead of ~200 samples/s. References:
    SDL's HIDAPI Switch driver, JoyShockMapper/GamepadMotionHelpers.
- 2026-10-10 **GyroUE 0.6.18: ships as `winmm.dll` by default, `version.dll` the fallback name** (user: winmm has wider support).
  The DLL exports both sets and forwards by its own file name. `deploy-gyroue.sh` defaults to `winmm.dll` (`PROXY=version.dll`
  for the fallback; Gears of War: E-Day needs it).
- 2026-10-10/11 **Release numbering:** production was 0.6.18, so what followed shipped as **0.6.19** (0.6.20/0.6.21 were local test
  builds); then user decided on **GyroUE 0.7.0** (minor bump: guard-page fix, `WorldRotation=1` + probe ranking + Severed Steel
  profile, GyroLib 1.3.1 with the GyroUE pacer removed, dependency check `deps.cpp`), and **0.8.0 = 0.7.0 merged into
  `feature/xinput-translation`** (minor bump for the XInput translation).
- 2026-10-10 **0.6.19: guarded reads no longer swallow stack guard-page hits** (from PSButtonsUE, "Luto crash with v0.1.0").
  `guarded_copy`, `guarded_store`, `scan_xor_loads`, `scan_heap_region` used `__except(EXCEPTION_EXECUTE_HANDLER)`; a plausible
  pointer landing on another thread's stack guard page raised STATUS_GUARD_PAGE_VIOLATION and swallowing it cleared PAGE_GUARD,
  so that thread couldn't grow its stack and the game later crashed in ntdll (UE 5.5.4). New `guard_filter` in `ue.cpp`: re-applies
  PAGE_GUARD to the faulting page (VirtualQuery + VirtualProtect on `ExceptionInformation[1]`) and handles it; AV and in-page
  errors as before; anything else is no longer swallowed. Latent bug; no GyroUE crash attributed to it.
- 2026-10-11 **Severed Steel (Demo, UE 4.27.2, `ThankYouVeryCool-Win64-Shipping.exe`, DX11).**
  - **Crash at startup (0.6.18, also on the full game):** log stops inside `gl_sdl_create`; AV reading 0x0 in `MSVCP140+0x12590`
    (`_Mtx_lock`) called from `gyrolib.dll`. The game ships VC++ runtime 14.24 next to its exe; the process loads that copy and
    `gyrolib.dll` (dynamic CRT, MSVC >= 14.40) gets it too. Known MSVC break: 14.40+ constructs `std::mutex` with a constexpr
    constructor that old `msvcp140` (< 14.40) can't lock. Our `winmm.dll` uses the static CRT. Workaround verified: rename the
    game's `MSVCP140.dll` and `MSVCP140_2.dll`. Real fix belongs in GyroLib (static CRT or `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR`);
    reported upstream by the user. (This became the `deps.cpp` check.)
  - **Camera:** the generic view does nothing; the probe's profile (Pawn raw 0x1284,0x818), ReplicatedControlRotation and all raw
    Pawn rotators are ignored (0x7EC/0x818/0x1284 snap back every frame, 0x1278 keeps our writes but isn't read). Every moving
    rotator in the manual probe is a copy of `PC.ControlRotation` (= POV) or yaw - 90.
  - cdb write breakpoint on `PC.ControlRotation.Yaw` (`ba w4`): besides ours, the only writer is `APlayerController::
    SetControlRotation` once per frame, called natively (first thought Blueprint). `PlayerCharacter` (native under
    `ALSBaseCharacter`, 419 reflected properties) has +0x1D20 in an unreflected gap; writing it is ignored. Static disassembly: the
    tick reads look input `+0xBD8` (yaw) / `+0xBDC` (pitch), calls two functions (pitch at preferred `0x141705510`) that turn the
    `FirstPersonCamera` component (`+0x12A0`) from its current world rotation (`ComponentToWorld` quat at comp+0x1C0, cached
    rotator at comp+0x190; pitch clamped to StandingPitchMin/Max pawn+0x14A4/0x14A0) via `SetWorldRotation`, then
    `Controller->SetControlRotation(camera world rotation)` (vtable +0x688). The input handlers run after our PeekMessage frame.
    (An earlier "no location can drive this camera" conclusion was wrong: **the persistent state is the camera's world rotation**;
    writing RelativeRotation alone failed because the game rebuilt it from the stale ComponentToWorld the same frame.)
  - USceneComponent (UE 4.27, float): RelativeRotation +0x128, WorldRotationCache +0x180 (quat) / +0x190 (rotator),
    RelativeRotationCache +0x1A0 / +0x1B0, ComponentToWorld +0x1C0. **One-shot proof (cdb noninvasive, `ed` with float bit
    patterns):** RelativeRotation yaw +45 plus the matching quaternion at +0x1C0 kept, `PC.ControlRotation` followed by itself, the
    user saw the camera turn 45 degrees and the stick keeps working.
  - **`WorldRotation=1`** (view option with `Property=RelativeRotation`): `ue::add_world_rotation` finds ComponentToWorld by value once
    per component class (16-byte aligned quat in the SceneComponent part equal to quat(RelativeRotation), skipping the two caches),
    checks each frame that the stored quat still matches (else skips the frame and logs the reason), adds the delta (pitch within
    +-89) and writes rotator and quaternion. The probe now offers an attached component's `RelativeRotation` whose world rotation
    matches it (CameraComponent first; root components stay outputs). **Verified (user, DualSense): smooth and correct**
    (`Object=Pawn.FPCamera Property=RelativeRotation WorldRotation=1`; `camera: confirmed` 3 s in). The probe, run with no profile
    and 3 scored captures, wrote exactly that. Profile `profiles/ThankYouVeryCool-Win64-Shipping.ini`; README lists the msvcp140
    rename note. Regression check on Cronos (UE 5.4.4): same pick as before, works. ADVANCED.md: Example 3 + key docs.
  - Note: quitting cdb with `qd` from inside a `ba` command string ended the game process; detach with `bc *; .detach; q`.

- 2026-10-11 **GyroUE 0.6.19: dependency check before loading GyroLib (`deps.cpp`).** GyroLib (1.3.0, 1.3.1) links the VC++ runtime as
  DLLs (MSVCP140, MSVCP140_2, VCRUNTIME140, VCRUNTIME140_1; linker 14.51) and delay-loads SDL3.dll; Windows shares a DLL by name,
  so a copy the game already loaded, or one next to its exe, is what GyroLib gets. Standalone repro with 1.3.1 (static-CRT exe +
  gyrolib.dll + the demo's 14.24 runtime copies): `gl_sdl_create` segfaults, with the system 14.51 runtime it works (upstream
  repro). `deps::check_gyrolib()` (in `start_gyro()` before `LoadLibrary(gyrolib.dll)`) reads gyrolib.dll's linker version and
  imports (mapped as image resource), finds the copy of each runtime DLL it would get (already loaded > exe folder > System32)
  and reads its version from the module's version resource (not GetFileVersionInfo: version.dll is one of our proxy names).
  MSVCP* older than 14.40 with GyroLib built by 14.40+ = blocking (GyroLib not loaded, gyro off for the session, game starts,
  `deps:` log lines + 45 s notice naming the files and the fix: rename the game's copies, or install the Redistributable).
  Older than the build tools but 14.40+ = log warning only; SDL3.dll already loaded by the game = warning with both versions;
  otherwise one `deps:` info line per runtime DLL. Tested on the Severed Steel demo (blocked cleanly with 14.24 copies, works
  with them renamed).

- 2026-10-11 **GyroUE 0.8.0: SDL controller shown to the game as XInput** (branch `feature/xinput-translation`). Goal: games that
  only read XInput (UE's `XInputInterface`) and run without Steam Input (Epic: Luto) ignore a DualSense / Switch Pro except for the
  gyro. New `xinput.cpp` answers `XInputGetState` for one slot with the SDL state of GyroLib's selected controller
  (`gl_output.physical_id` / `gl_get_selected_device` -> `gl_get_endpoint` -> `gl_sdl_endpoint_for_instance` ->
  `SDL_GetGamepadFromID`), `XInputSetState` -> `SDL_RumbleGamepad` (refreshed every 500 ms, 1 s), `XInputGetCapabilities`,
  `XInputEnable`, `XInputGetStateEx` (ordinal 100, adds Guide 0x0400). State built on the game thread right after `gl_update`,
  read under a mutex by the hooks.
  - Findings: **Luto (UE 5.5.4) imports `XINPUT1_4.dll!XInputGetState/SetState` by name through the delay-load table**; `hooks.cpp`
    now also walks `IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT` (an unresolved slot points to the linker stub inside the module; patched
    before the first call, original resolved later from `hooks::source_dll()`). The **Windows SDK's `xinput.lib` imports by
    ordinal** (xinput1_3/1_4: 2 GetState, 3 SetState, 4 GetCapabilities, 5 Enable, 100 GetStateEx), hence `hooks::add_ordinal`.
  - Only game modules are patched, so SDL in GyroLib never sees the virtual pad (no feedback loop); that is also why it's off in
    inline-hook mode (protected exes). UE only re-polls empty XInput slots after `WM_DEVICECHANGE`
    (`bNeedsControllerStateUpdate`), so we post `WM_DEVICECHANGE(DBT_DEVNODES_CHANGED)` to the game thread's `UnrealWindow`s when
    the pad appears or goes (whether needed isn't proven).
  - Settings (`GyroUE.ini`, profile overrides): `XInput` 0 off / 1 auto (default) / 2 always; `XInputNintendoLabels` (swaps A<->B,
    X<->Y unconditionally; the first version used `SDL_GetGamepadButtonLabel`); `XInputTouchpadBack` (touchpad click = View).
  - Auto mode keeps it off when the pad is Xbox-type or has a Steam handle, when any real XInput slot is connected (watcher thread,
    1 s), or when the game reads pads itself: `libScePad*.dll` or a non-GyroLib `SDL2/SDL3.dll` loaded, `RegisterRawInputDevices`
    usage page 1 / usage 4,5,8, `CreateFileW` on `\\?\hid#vid_<selected pad vendor>`, or `DirectInput8Create` (observed from game
    modules only). It waits 2 s after the pad appears. While translating it declares `GL_HOST_NATIVE_STICK_SUPPRESSION` and zeroes
    the right stick when GyroLib asks (`suppress_native_right_stick`, flick stick).
  - **Tested:** Luto, DualSense (Epic, no Steam Input): works, every input; both delay-load slots patched before the first call;
    shown 2.8 s after the SDL reader started; frame cost unchanged (idle ~58 us, active ~70 us). Switch Pro over Bluetooth: basic
    input works. **Terminator: Resistance** (UE4, Steam; `XINPUT1_3.dll` by ordinal in the regular table): works perfectly
    (DualSense). Decision: ship as **alpha with the default mapping**; extra buttons (DualSense mic, Edge paddles/Fn, Switch
    Capture; PS/Home via `XInputGetStateEx`) left unmapped.
- 2026-10-11 **Native pad libraries detected from import tables.** The Outer Worlds: Spacer's Choice (Epic, UE4,
  `IndianaEpicGameStore-Win64-Shipping.exe`, native DualSense) imports `libScePad.dll` **through the delay-load table**
  (`scePadInit/Open/ReadState/SetTriggerEffect`), so 0.7.0 could show the pad as XInput and then withdraw it. New
  `hooks::imported_dlls()` (regular + delay-load imports of game modules); auto mode treats an import of `libScePad*` or
  `SDL2/SDL3.dll` as native support (checked in DllMain and each watcher pass). **Tested (user, DualSense, Epic):** all good,
  `not shown: it imports Sony's pad library`, game's native input untouched, generic gyro works.
- 2026-10-11 **Hogwarts Legacy (Steam, UE 4.27, `HogwartsLegacy.exe`, UE4SS also installed), GyroUE 0.8.0.**
  - **Engine not readable:** GUObjectArray found (exe+0x97EB7E0) but `detect_layout` failed with `ue: core classes not found`. Added
    diagnostics (`ue: core classes missing: ...`, plus a 20 s notice after 60 s without readable engine data). Log: `9929 of 96600
    objects are classes (first: Object, p, i, e, s, r, i, ...)`: names decoded from wrong memory. **Root cause: a false FNamePool.**
    The exe image holds three qwords equal to name block 0; GyroUE took the first (rva 0x9754380: CurrentBlock 0, block 1 null,
    blocks 2+ set 0x20000000 apart); the real pool is at **rva 0x97AF290** (CurrentBlock 131, blocks every 0x20000). Fix in
    `find_name_pool`: a candidate must have every block up to CurrentBlock set and the next four null. Layout then detected
    (`SuperStruct=0x40 ChildProperties=0x50 Field.Class=0x8 Next=0x20 Name=0x28 ElementSize=0x3C Offset_Internal=0x4C
    sizeof(Property)=0x78`; FField 8 bytes larger than stock from Next on, detected at runtime).
  - **XInput:** the DualSense was shown at +3 s and withdrawn at +18 s when the game opened its HID device; the exe **imports
    `hid.dll`** (stock UE doesn't). Auto mode now treats a `hid.dll` import as native support.
  - PC `BP_Phoenix_Player_Controller_C` (ControlRotation +0x2B0), pawn `BP_Biped_Player_C`, view target
    **`BP_ThirdPersonCameraStackActor_C`** (gameplay). Follow check only judged when the view target is the pawn; `player_camera()`
    now also accepts a view target class whose camera turned 30+ degrees while the right stick was held (`camera: view target X turns
    with the right stick`). Calib stayed 0 (no menu calibration happened yet).
  - **Camera hunt:** probe picked `ViewTarget.CameraStackBehaviorConvertToTranslation_<n>` raw float rotator +0x1C8, but the number is
    per-session generated and the value is rewritten every frame (another output). Probe fix: a path step named `<Class>_<digits>`
    is labelled `@Class` when it resolves to the same object. Read-only `ReadProcessMemory` delta hunt (12 snapshots between stick
    turns, roots = camera stack, pawn, PC plus one pointer away): PC `ControlRotation` (+0x2B0) is an output;
    **`BehaviorStack` (class `CameraStack`, subobject of the view target, also view target +0x340) holds a float rotator at +0x68
    (P,Y,R) mirrored at +0x80**, about 3 degrees above the final pitch (the base rotation before offsets/smoothing; why exact-match
    probing missed it). One-shot proof (`WriteProcessMemory`): +45 yaw at +0x6C/+0x84 and +10 pitch at +0x68/+0x80 moved the camera and
    stayed. Profile `profiles/HogwartsLegacy.ini`: `Object=ViewTarget.BehaviorStack`, `Offsets=0x68,0x80`, `RotatorSize=12`.
    Lesson: a camera's state can be a smoothed/offset copy of the POV, so a delta-based scan finds what exact matching doesn't.
- 2026-10-11 **Probe with live test (0.8.0).** The passive probe accepted any rotation holding the camera's values outside known
  output locations, so outputs became the profile, while offset state was never seen. User's design: test every candidate by writing.
  - Candidates (`follows()`): a rotator that holds the POV's exact pitch/yaw **or changed by the POV's turn** (tolerance
    max(0.6, 3%) per axis), reflected or raw, float or double; `probe_groups()` groups raw rotators of one object+size, reflected
    one by one, usable first, passive "outputs" after.
  - Live test (`run_live_test`, Probe=1 automatic only), after 3 scored captures, up to 40 groups: camera at rest 600 ms, 250 ms null
    window (no drift > 0.2), write +3 yaw via the same `apply()` a profile uses; pass if the POV turns +3 (+-0.5) within 700 ms and holds
    150 ms, then undo and the camera must come back; then the same in pitch. Fail: `overwritten (output)` or `kept, camera didn't
    move`. Round 2 retests passes (a pass in round 1 only is `inconsistent`). Stick, pause, cursor, focus loss or another view
    target aborts and undoes (3 retries). A verified group becomes the profile (or `.suggested.ini` if the game had one), header
    `VERIFIED LIVE`; otherwise up to 8 captures, then only an unverified `.suggested.ini`. **An unverified guess is never written as
    the game's profile any more.** The gyro stays paused until the probe is done.
  - First run (Hogwarts) verified the wrong camera: `ViewTarget.Camera` (CameraStackCineComponent) raw 0x1B0,0x1D0 moved the camera but
    turns in place (no arm, free camera); BehaviorStack +0x68/+0x80 was missed because its offset to the POV depends on pitch. Fixes:
    groups need `max(2, (n+1)/2)` scored diffs; **orbit check**: each capture measures the POV location's movement for the turn
    (radius = chord / (2 sin(angle/2)), median logged); with radius >= 30 units (third person) the candidate's +3 yaw must also move
    the camera at least 40% of the expected chord, else `kTurnsInPlace` (first person skips). `ue::camera_pov_location`.
  - **Second run (Hogwarts, 3 captures, orbit radius median 205): correct** — `ViewTarget.BehaviorStack` raw 0x68,0x80 moves the camera
    in both rounds (10.7/10.8 for an expected 10.6); `ViewTarget.Camera` rejected (moved 0.0 of 10.6); outputs overwritten. The
    generated profile equals the hand-verified one. **Regression checks:** Severed Steel demo (first person, radius 0):
    `Pawn.FPCamera.RelativeRotation` (WorldRotation=1) ranks first, equals the verified profile. Cronos (UE 5.4.4, third person,
    doubles): `Pawn.View` raw 0x2A0,0x420 (RotatorSize 24) moves the camera (9.8 for 9.6), equals the verified profile. (One attempt
    ran the old 0.6.19 `version.dll` loaded first, one GyroUE per process; redeployed as `version.dll`.) The live-test probe
    reproduced all three verified profiles by itself.
- 2026-10-12 **Luto: flick stick and `XInputNintendoLabels` tested (user: works).** GyroLib flick stick (`context.1.flick.mode=2`) works
  with the translated pad: `GL_HOST_NATIVE_STICK_SUPPRESSION` advertised while shown as XInput, virtual right stick zeroed when
  GyroLib asks.
- 2026-10-12 **`XInput=2` keeps the game from reading PlayStation/Nintendo controllers itself** (before, double input in games with
  native DualSense). `libScePad.dll` (Pacific Drive, It Takes Two) imports exactly the `hid.dll` set that Hogwarts, Cronos,
  Banishers, Days Gone and Jedi: Fallen Order import from their exe (those most likely link Sony's library statically). With
  `XInput=2` the `CreateFileW` hook (installed in auto and always modes, also patched into a separate `libScePad*.dll` via
  `hooks::add_with_pad_library`) refuses HID paths of Sony (054C), Nintendo (057E) and the selected controller with
  `ERROR_ACCESS_DENIED`; `RegisterRawInputDevices` joystick/gamepad entries are dropped; Bluetooth HID paths (`_vid&0002054c_pid&...`)
  are parsed too. `XInput=2` also stays off while a real XInput controller is connected (DS4Windows/DSX/Steam Input/Xbox pad).
  **Tested (DualSense): Pacific Drive and Cronos work, no double input.** Bluetooth untested then.
- 2026-10-12 **Native flick stick (`NativeFlickStick=1`, off by default (user), `nativepad.cpp`).** GyroLib's flick stick in games with
  their own DualSense support without giving it up for `XInput=2`. Switching native/XInput at runtime rejected (the game keeps its
  HID handle; fake disconnect may pause; suppression changes with views/aim context). All eight native-DualSense games checked
  read through Sony's pad library, which opens with `CreateFileW` and reads with `ReadFile` + `GetOverlappedResult(Ex)` (It Takes
  Two's older `libScePad.dll` only `ReadFile`). `nativepad.cpp` owns the `CreateFileW` hook (moved from `xinput.cpp`;
  `nativepad::refuse_pads` / `opened_vendor`) and adds `ReadFile`, `GetOverlappedResult(Ex)`, `CloseHandle` (game modules +
  `libScePad*.dll`); Sony handles opened with read access followed (max 8); pending overlapped reads matched by `OVERLAPPED*`.
  Layouts: `0x01` RX/RY bytes 3-4, `0x31` (DualSense BT) 4-5 + CRC32 at 74, `0x11` (DS4 BT) 5-6 + CRC32 at 74 (CRC of 0xA1 + bytes
  0..73); reports whose CRC fails are left alone. The layout counts as checked when the report's right stick agrees with SDL's
  (byte*257-32768, tolerance 48) in >= 15 deflected frames (and >= 4x the misses); 30+ misses dominating -> never suppressed.
  - Pacific Drive first test: flick works but the stick still turned the camera: libScePad reads **640 bytes = ten 64-byte USB
    reports** per read and only the first was centred. Fix: the device's `InputReportByteLength` (`HidP_GetCaps` on the game's
    handle, fallback 64/78 by report ID) splits each read, every report centred. Second test: reads of 768 bytes (12 reports,
    ~490/s), 15/15 layout check, suppression follows GyroLib. **Cronos (Sony library linked, USB): works (user).** Bluetooth
    (`0x31`), DualShock 4 and the separate DLL over Bluetooth to verify.
- 2026-10-13 **Mortal Shell (Epic, UE 4.25+, `Dungeonhaven-Win64-Shipping.exe`): DualSense shown as a DualShock 4
  (`DualSenseAsDualShock4=1`, `nativepad.cpp`). Works USB and Bluetooth (user: almost every button checked).**
  - The game links an old Sony PC pad library (`WinDualShock`) that knows only the DualShock 4 (PID 05C4 / 09CC / 0CE6 in the exe);
    it opens the DualSense but ignores it. `XInput=2` can't help: UE's `XInputInterface::SendControllerEvents` never ran while its Sony
    plugin is active (corrected below).
  - What the library checks before accepting a DS4 (exe disassembly): `HidD_GetAttributes` PID; `HidP_GetCaps` Input >= 64, Feature
    >= 0x35; feature value caps must contain (page 0xFF80, usage 0x43, report 0xA3, count 0x30) and no (0xFF04, 0x27, 0x06, 0x34),
    a device field >= 0x13; feature 0x12 (address), 0xA3 (firmware 49: hardware version LE16 at 0x23 >= 0x3100), `SetFeature 0x14`,
    feature 0x02 (calibration 37). On rejection its cleanup frees uninitialised pointers (heap corruption 0xC0000374). The first crash
    also had GyroUE zero-filling the caller's whole stated buffer length: now only the DS4 report size.
  - Emulation: identity 054C:09CC "Wireless Controller"; caps 64/32/64 with 27 synthetic feature value caps; 0x02 from the DualSense's
    0x05, 0x12/0x81 address from 0x09, 0xA3 synthetic; SetFeature swallowed. Input: each 64-byte DualSense report rewritten in place
    as a DS4 USB report (sticks, buttons, triggers, IMU, timestamp /16, touch, cable/battery). Output: DS4 0x05 (motors 4-5, RGB
    6-8) -> DualSense 0x02 (48 bytes: enable bits, motors 3-4, RGB 45-47) in our own buffer. **Bluetooth:** the library accepts
    054C:05C4/09CC only with `HidD_GetAttributes` VersionNumber (decimal digits) >= 23 (Windows reports 0x0000 over BT), so we report
    0x0100; the game's buffers use the spoofed 64-byte input length while the device's is 78: we read into our own buffer and convert
    0x31 (USB layout shifted by one; 0x01 basic report also handled). Output 0x31, tag 0x02, effects one byte later, CRC32 seed 0xA2
    at 74; output length 547; feature reads use the device's feature length. Diagnostics kept: `input:` lines for Raw Input
    registrations, HID devices opened and Raw Input sources, first read of every followed HID handle.
  - **Learned, not a user setting (tested BT, no profile, auto):** first start showed the notice and the DualSense worked as an Xbox
    controller; GyroUE wrote `profiles\Dungeonhaven-Win64-Shipping.ini` (`[GyroUE] DualSenseAsDualShock4=1`) and the second start used it
    as a DualShock 4. Switching identity in the same session is a **dead end** (the Sony library only looks for controllers at startup,
    two passes 0.5 s apart, even with `WM_DEVICECHANGE`). Option C: `nativepad::dualsense_ignored()` = the game opened a DualSense,
    never read one, and has none open 5 s after the first open (a supporting library keeps its handle and reads at once: Pacific Drive
    0.5 s, Cronos 20 ms); with a Sony library among the imports (`xinput::sony_library()`, auto mode) the host writes the key into the
    profile, shows a 15 s notice (restart) and translates that DualSense to XInput for the session. The probe keeps the profile's
    `[GyroUE]` section when it rewrites it; a profile without camera views doesn't count as existing. Profile
    `profiles/Dungeonhaven-Win64-Shipping.ini`; generic camera confirmed (DX11, no panel).
  - **Auto mode: Sony-library signs only apply to PlayStation controllers.** `native_sign`: Sony (libScePad imported/loaded, hid.dll
    imported) blocks only vendor 054C; Any (own SDL, Raw Input gamepad registration, DirectInput, the game opening the pad's HID
    device) blocks every pad; the HID-open sign is ignored when a Sony library is present (its enumeration opens every HID device).
    **Jedi: Fallen Order (Steam), Switch Pro, `XInput=1`: works** (its Sony library opens 057E:2009 once while enumerating); the earlier
    DualSense-as-DS4 test there also worked.
  - **Correction: Mortal Shell does poll XInput** (UE's `XInputInterface`, call at exe+0xE7FA3B). `XInputTrace=1` (MinHook inline hooks
    on `XInputGetState/Ex` in every loaded xinput DLL, each calling module logged once) showed the exe calling `xinput1_3!XInputGetState`
    directly. Cause: **`EOSOVH-Win64-Shipping.dll` (EOS overlay) rewrites the exe's import slots for `XInputGetState` and
    `LoadLibraryW/A/ExW/ExA` ~2 s after start**, after we patched them. Fix: `hooks::verify()` (watcher thread, every second) checks every
    patched slot; a rewritten slot is logged once and, for XInput imports only, patched again (`patched again` / `left to it`; our hook
    keeps calling the real export, so EOS's XInput hook is bypassed). Any EOS (Epic Store) game can do this. Switch Pro `XInput=1` then
    worked perfectly.
- 2026-10-13 **Build: GyroUE 0.8.1** (user's version), `GyroUE-v0.8.1.zip`: DualSense shown as DualShock 4 (USB and Bluetooth), learned
  and saved in the profile; Mortal Shell profile; auto mode translates non-Sony controllers in games with a Sony library; XInput
  imports an overlay rewrites are taken back; diagnostics `XInputTrace=1` and `input:` log lines.
- 2026-10-15 **Refactor: engine-neutral core + engine modules** (still 0.8.2; names/layout unchanged). `src/GyroUE/` became
  `src/core/` (object library `gyro_core`, no include path to `engines/`: dllmain, proxy, hooks, overlay, xinput, nativepad, notify,
  deps, log, perf, new `engine.hpp/.cpp` (the `Engine` interface, `select_engine`), `settings.cpp`, `mem.cpp`, `util.hpp`, engine-neutral
  `host.cpp`) and `src/engines/unrealEngine/` (`ue.cpp`, `ue_engine.cpp`, `ue_probe.cpp`); `src/engine_registry.cpp` lists the modules;
  `src/CMakeLists.txt` holds the version. Engine-specific bits behind `Engine`: modular-build DLL prefix (`hooks::init(prefix)`), the
  window class receiving WM_DEVICECHANGE (`UnrealWindow`), the Probe= block of a new GyroUE.ini. Engine choice in DllMain: `Engine=<name>`
  in `[GyroUE]`, else the first module whose `detect()` matches (Unreal: `*-Win64-Shipping.exe`/`*-WinGDK-Shipping.exe`, or
  `..\..\Content\Paks` / `..\..\..\Engine\Binaries`), else Unreal; log `engine: Unreal (detected)`; `settings:` line split in two. The
  build script reconfigures when the cache came from another source folder. Verified: clean /W4 build, same 197 exports, same zip list;
  not tested in game.
- 2026-10-15 **Build: Gyro4All 0.9.0** (user's version): GyroUE renamed to Gyro4All on top of the split. `Gyro4All-v0.9.0.zip`. Renamed
  everywhere except history and the GitHub URLs (repo keeps the name gfgerard/GyroUE for now, user's decision): install folder
  `Gyro4All\`, `Gyro4All.ini`, logs, INI section `[Gyro4All]`, notices, version resource, session mutex `Local\Gyro4All-<hash>`,
  namespace, macros, scripts `tools/{build,package,deploy}-gyro4all.sh`, zip name. The DLL is still `winmm.dll`/`version.dll`.
  Compatibility: `settings::read` takes a key from `[Gyro4All]`, else `[GyroUE]`; writes go to `[Gyro4All]` (wins); the probe keeps both
  sections. `settings::migrate_from_gyroue` on start copies `GyroUE\GyroUE.ini` -> `Gyro4All\Gyro4All.ini`, `gyrolib.ini` and
  `profiles\*.ini` (never over existing files) then renames `GyroUE\` to `GyroUE.migrated` (log `settings: GyroUE folder found`).
  Gyro4All also takes GyroUE's mutex (`Local\GyroUE-<hash>`) so an old GyroUE proxy under the other name stays a plain proxy;
  `deploy-gyro4all.sh` recognises both DLLs and `remove` keeps `GyroUE*` folders. Migration verified with a scratch test (10/10);
  not tested in game.
- 2026-10-15 **RE Engine recon: Resident Evil 7 biohazard (Steam)**, first non-Unreal target (static analysis; nothing installed).
  - **Build**: `re7.exe` 1.0.0.7, PE timestamp 2026-03-24, the post-2022 "RT"/DX12 build. Engine version = **type database (TDB)**
    version: header `TDB\0` + u32 version in the exe's `.data`. **RE7 = TDB 70** (pre-RT DX11 build was 49; RE2/RE3 RT 70, RE8 69,
    RE4/SF6 71, DD2 73, MHWilds 81, RE9 83, per REFramework `TDBVer.hpp`/`GameIdentity.cpp`). Layout of types/fields/methods depends
    on it. **Protection**: no Denuvo/Enigma; `.bind` section = SteamStub. No anti-cheat. To check: IAT hooks from DllMain survive
    SteamStub.
  - **Loading**: imports WINMM (2), VERSION (3), DINPUT8 (REFramework's proxy name), XINPUT1_3 (4), `USER32!PeekMessageW`, dxgi, d3d11;
    D3D12 dynamic; HID.DLL + SETUPAPI (native PlayStation pad); delay-loads steam_api64/openvr_api. So the standalone `winmm.dll` proxy and
    the per-frame `PeekMessageW` hook should work; **REFramework is not needed** (MIT, a usable reference like UE4SS; studied at commit
    d052e8f).
  - **Reflection (UE equivalents)**: TDB found by `TDB\0` + version; managed singletons (`REGlobals.cpp`: `48 8D ? ? ? ? ? 48 B8 00 00 00
    00 00 00 00 80`, fallback TDB types deriving from SingletonBehavior); native singletons (`via.SceneManager`, `via.Application`); VM
    context (`REContext.cpp`: `48 8B 0D ? ? ? ? BA FF FF FF FF E8`). Gameplay objects are `via.GameObject` with component lists.
  - **RE7 camera (REFramework `re8_vr.lua`, `RE7.lua`, `RE8VR.cpp`)**: local player `app.ObjectManager` (managed singleton) field
    `PlayerObj`; camera component `app.PlayerCamera` (DLC: `app.CH8PlayerCamera`, `app.CH9PlayerCamera`), updated in `lateUpdate`.
    Fields: `<CameraRotation>k__BackingField` (quaternion, no shake), `CameraRotationWithMovementShake`, `CameraRotationWithCameraShake`,
    `PrevCameraRotation`, `CameraCtrlParam.CameraRotation`, `BaseTransSolver` (`CurrentController` -> `<rotation>k__BackingField`
    quaternion, `IsVerticalRotateLimited`; `CameraControllers[]`; `<currentType>k__BackingField`, 0 = MaximumOperatable = player has the
    camera, else scripted/cutscene). Upper-body pitch: `app.PlayerUpperVerticalRotate.doLateUpdate`; pad `app.Pad.update`. The TDB string
    pool also has PSVR plumbing (`ExternalCameraRotation(Enable)`, `<TrackingRotation>k__BackingField`, `IsTrackingApplyDisable`,
    `HmdTrackingController`, `GamePadTrackingController`, `IsVRMode`) and native pad types (`DualSense`, `DualSenseDevice`,
    `PSGamePadDevice`, `DualShock4RemotePlay`). Nexus RE7 mod 166: separate H/V sensitivity, ~25% stick deadzone. No existing gyro mod found.
  - **Plan**: offline `tdbdump` (TDB 70 parser after REFramework's `RETypeDB.hpp`); `src/engines/reEngine/` (detect: `re_chunk_000.pak` +
    `TDB\0`; TDB reader, singleton lookup, scene = ObjectManager.PlayerObj -> `app.PlayerCamera`); apply = rotate the controller's
    persistent `<rotation>` quaternion (yaw about world up, pitch about local right), verifying which field the game integrates the stick
    into, and test `ExternalCameraRotation` as an additive alternative; gate on `currentType != 0` and pause via `via.Application`/GUI.

- 2026-10-15 **`tools/tdbdump.py`: offline RE Engine TDB dumper** (Python stdlib; reads the exe only). TDB 69/70 first (layouts from
  REFramework): header `tdb70::TDB` (string pool pointer at 0xD0; 0xC8 in TDB 69), `RETypeDefVersion69` 0x50 bytes with 18-bit ids,
  `RETypeImpl` 0x30, `REField` 8 bytes (declaring:18, impl_id:20, **offset:26**), `REFieldImpl` 12, `REMethodDefinition` 16,
  `REMethodImpl` 12; string offsets masked with the next power of two of the pool size minus 1. **On disk the TDB is not
  initialised** (`initialized` = 0 at +8; table pointers are header-relative; method code pointers and `managed_vt` are 0), so offline
  gives names, types and field offsets only; the runtime module reads the initialised TDB. RE7 (TDB 70): 78687 types, 147763 fields,
  507723 methods; names match REFramework's RE7 scripts. Field base = int32 before the managed vtable (see below).
  - **RE7 camera objects (field offsets from the field base)**: `app.ObjectManager` (<- `app.SingletonBehavior`1`, static `_Instance`):
    `PlayerObj` +0x38. `app.PlayerCamera` (<- `app.DoomsBehavior` <- `via.Behavior`; DLC `CH8PlayerCamera`/`CH9PlayerCamera`):
    `<CameraPosition>` +0x20, `<CameraRotation>` +0x30 quat, `<CameraFov>` +0x40, `<OperatedCameraRot>` +0x60, `<DesiredCameraRot>`
    +0x70, `<inputHorizontal/VerticalRotationSpeed>` +0x84/+0x88, `<deltaHorizontal/VerticalRotation>` +0x8C/+0x90, `<IsControlledByAnimation>`
    +0x94, `Camera` +0xA8, `_CameraJoint` +0x1A0, `_CurrentXRotateLower/UpperLimit` +0x1B0/+0x1B4, `AdditionalHorizontal/VerticalRotation`
    +0x2A4/+0x2A8, `CameraRotationWithMovementShake` +0x490, `...WithCameraShake` +0x4B0, `IsGunAim` +0x4D0, `CameraCtrlParam` +0x538,
    `BaseTransSolver` +0x540, `CameraType` +0x548, `PrevCameraRotation` +0x570. `BaseTransformSolver`: `<rotation>` +0x10 quat,
    `<currentType>` +0x20 (`CameraTypeEnum`: MaximumOperatable, PivotRotation, ElasticRotation, ElasticRotationForCounter, HalfAnimation,
    HalfAnimationNoResetAngle, FullAnimation, InterpRotation2FullAnim, Return2MaxOperatable, QuickTurn), `CameraControllers` +0x30,
    `CurrentController` +0x50. `CameraController`: `<rotation>` +0x10 quat, `<weight>` +0x20, `<state>` +0x24, `XRotateLowerLimit/Upper`
    +0x74/+0x78, `IsVerticalRotateLimited` +0x7C. `CameraControllerParam`: `CameraRotation` +0x40, `HorizontalRotationSpeed` +0x90.
    `app.PlayerUpperVerticalRotate`: `CameraRotation` +0x250 (body follows the camera; not an input). `ExternalCameraRotation`/
    `TrackingRotation` are VR-only, not a gameplay input path.
  - Apply candidates planned: (a) `AdditionalHorizontal/VerticalRotation`; (b) rotate `CurrentController.<rotation>` when
    `currentType` is MaximumOperatable (chosen, works); (c) `delta*Rotation` (recomputed each frame; needs a hook).

- 2026-10-15 **RE7 first install (Gyro4All 0.9.0, `winmm.dll` next to `re7.exe`; saves backed up as `re7-saves`).** The proxy loads despite
  SteamStub; import-table hooks work; XInput hooked; overlay captured the D3D12 swapchain (ResizeBuffers from two threads). **The gyro
  frame never ran:** RE Engine's main thread (the DllMain thread, window owner) sits blocked in `GetMessageW`; the game loop runs on another
  thread, so no empty-queue `PeekMessageW` ever happens there (the `PeekMessageW` source is Unreal-specific). REFramework hooks the
  `via.Application` entry functions (`sdk/Application.cpp`: table by `89 81 ? ? ? ? 48 8B ? 48 81 C1 ? ? ? ?`, stride 0xD0 below TDB 74).
  - **RE Engine module step 1: the frame hook (works).** Core: `Engine::frame_source(FrameFn)` (true = the engine calls the gyro frame
    itself on its game thread; the core skips its `PeekMessageW` hook; same 0.5 ms limiter and perf; default false). `src/engines/
    reEngine/` (`gyro_re`, `Engine=RE`; detect = `re_chunk_000.pak` next to the exe): `re_tdb.cpp` finds the TDB header by `TDB\0` + version
    in writable sections (RE7: `re7.exe+0x7208840`); **the header's `initialized` field stays 0 in RE7**, so "ready" = types table is an
    absolute pointer. `via.Application` = type 49307; its instance via the runtime type's vtable[1] getter (`REType` at typedef+0x40) from
    a startup thread under `__try`; the entry table found by shape at instance+0x100..0x1000 (stride 0xD0, name +0x18, priority u16 +0x20,
    function +8; must contain BeginRendering and EndRendering). RE7: **301 entries**; gameplay ones `UpdateHID`(154), `PreupdateBehavior`
    (181), `UpdateBehavior`(187), `UpdateMotion`(200), `LateUpdateBehavior`(214), `PrepareRendering`(222), `BeginRendering`(245),
    `EndRendering`(268). Hook = swap the entry's function pointer; `FrameEntry=` picks it (default `LateUpdateBehavior`, original
    `re7.exe+0x5AEAF60`). In game (RE7, DualSense): TDB ready 0.5 s after start, first gyro frame on the game update thread, GyroLib 1.3.1
    loads, SDL 470 samples/s, DX12 panel ready.
  - **Step 2: scene, camera, controller.** Singletons via REFramework's REGlobals pattern over the exe's code (`48 8D ?5 disp32 48 B8 00..00
    80`): **145 static slots** in RE7; a slot's object type = `*(*(obj))` compared with the TDB types table; `app.ObjectManager` at
    `re7.exe+0x8FE9418` (filled ~2 s after start). **Field base = int32 just before the object's REObjectInfo: 0x50 for behaviours (not
    0x48 as ReClass suggested), 0x10 for plain objects**; native components vary. Player: `ObjectManager`+0x38 `PlayerObj` -> `transform`
    at +0x18 -> components chained via `REComponent` +0x18 (owner +0x10); ~85 components on Ethan. `<CameraRotation>`, the solver's
    `<rotation>` and `CurrentController.<rotation>` are the same quaternion. Free look: solver `currentType` 0, controller
    `app.PlayerCamera.MaximumOperatable`; scripted scenes: `ElasticRotation` (2), `FullAnimation` (6, IsControlledByAnimation=1),
    `InterpRotation2FullAnim` (7). Quaternion forward +Z, up +Y; **positive yaw (atan2(fx,fz)) turns left, positive pitch looks up**.
    **Write tests: rotating `CurrentController.<rotation>` turns the camera and stays** (the game rebuilds the others each frame); yaw =
    world-up rotation pre-multiplied, pitch = local-X post-multiplied; the game clamps pitch to -58/+75, but a rotation past the pole flips
    yaw 180, so we clamp first. `AdditionalHorizontal/VerticalRotation` stayed 0. Module: view 1 = free look; paused =
    `app.DoomsBehavior.IsPause` (+0x1); recenter levels pitch; status `camera=<controller> type= anim= aim= pause= yaw= pitch=`.
    **User-verified (Steam Input off): controller and gyro work, direction right on both axes, gyro stops in pause and cutscenes.**
  - **Controller:** RE7 creates DirectInput and imports HID.DLL but reads neither the DualSense nor the DualSense shown as a DualShock 4;
    auto mode hid the pad and then learned `DualSenseAsDualShock4=1`, which the game also rejected (no controller with Steam Input off).
    Shipped `profiles/re7.ini`: `XInput=2`, `DualSenseAsDualShock4=0`. Static analysis of `re7.exe`: native support for the **DualShock 4
    only, found through DirectInput**: one routine (`re7+0x29051D0`) walks HID interfaces, opens each, keeps the one whose
    HidD_GetAttributes VID/PID equal a DirectInput device's (`IDirectInputDevice8` `DIPROP_VIDPID`), then flags it a DS4 only if DirectInput
    vendor is 054C and the HID caps have the DS4 descriptor's shape (input >= 0x40, output >= 0x20, feature >= 0x40, >= 9 input value caps,
    >= 45 feature value caps, ...). So `DualSenseAsDualShock4=1` can't pass (DirectInput still says 0CE6); a DS4 emulated by another program
    doesn't work either. Faking DirectInput VID/PID and caps for PlayStation prompts only: not worth it; RE7 stays on `XInput=2`.
  - **Core flaw it showed:** auto mode learned `DualSenseAsDualShock4=1` from "Sony library + DualSense closed unread" and never undid it.
    Fix: `learn_dualsense` also writes `DualSenseAsDualShock4Learned=1` and learns nothing when the profile already has the key;
    `nativepad::learned_ds4_rejected()` (opened, closed unread, none open 5 s later) makes `xinput.cpp` show the DualSense as XInput
    regardless of native signs, and `unlearn_dualsense` writes `=0` and removes `Learned`. Values set by the user or a shipped profile are
    never changed. Tested in RE7 (XInput shown 5 s after start, profile rewritten to `=0`).
- 2026-10-15 **Build: Gyro4All 1.0.0** (user's version: first engine besides Unreal). `Gyro4All-v1.0.0.zip` (8 profiles incl. `re7.ini`).
  New since 0.9.0: the RE Engine module, `profiles/re7.ini`, learned DS4 identity taken back when rejected, `tools/tdbdump.py`; docs for
  the RE Engine install folder, RE7, `FrameEntry=`, CREDITS (REFramework layouts).
- 2026-10-15 **RE Requiem (`re9.exe`, Steam app 3764200): TDB 83 and its player camera** (not released). Saves backed up as `re9-saves`.
  The user had REFramework (`dinput8.dll`), ReShade + RenoDX, Ultimate ASI Loader as `version.dll` (RTX40MFG.asi), DLSS-G -> FSR3, DSX.
  - **Protected exe**: sections `.xtext`, `.xtls` (333 MB, the real code), `.trace`, `.sbss`; the import table is partly a decoy. Import-table
    hooks still work for kernel32 (nativepad sees the game read the DualSense) but not for graphics: the game never calls the
    `dxgi.dll!CreateDXGIFactory2` import, so the overlay never saw a swapchain.
  - **TDB 83 layouts** (ported to `re_tdb.cpp`/`tdbdump.py`): header counts num_types +0x08, num_string_pool +0x58; tables types +0x68,
    typesImpl +0x70, methods +0x78, methodsImpl +0x80, fields +0x88, fieldsImpl +0x90, stringPool +0xD8; type def 0x50 with 19-bit ids,
    runtime type at **0x38** (69/70: 0x40), managed_vt 0x40; names packed 28+28 bits; REField declaring:19 impl_id:19 field_typeid:19;
    REFieldImpl flags:15, offset:26, name:28; methods 0xC bytes, no code pointer; `via.Application` entries from TDB 74: stride 0xC8, name +0x10,
    priority +0x18. Field base and native layouts unchanged. 178180 types. In game: TDB ready 1.3 s after start, **338 entries**
    (two `UpdateBehavior`; the hook takes the first), frame hooked before `LateUpdateBehavior` (`re9.exe+0x2A2220`). **REFramework coexists**
    (swaps the same entries 4 s later, calls ours). The game reads the DualSense itself (report 0x01): no XInput translation.
  - **Native gyro:** `app.CameraInputSubSystem` (`_IsMotionSensor`, `_MotionSensorYaw/PitchDiff`), `CameraInputUserData._MotionSensorSensitivityYaw/
    Pitch`; on PC it works only while aiming (L2); Gyro4All's gyro is off then (ADS controller): no doubled motion.
  - **Camera:** `app.CameraSystem` (`app.AppSingleton`1`, `re9.exe+0xE9A16A8`, 148 slots) -> `_CameraBlenders` -> the `_Role` 0
    `app.CameraBlender` -> `<BusyCameraController>` (`PlayerTPSCameraController` / `PlayerFPSCameraController`; others ADS, Action, Event,
    Fixed, Gimmick, Grapple, Bike, DetailSearch, PhotoMode, ConstTarget). The player controllers' GameObject has an
    `app.PlayerCamera{TPS,FPS}ActionInterpolation` component -> `_RotationInterpolation` (`_PitchRangeDeg` = via.Range -60..60) ->
    `_NextInfo` (`PlayerCameraRotationCalc`) -> **`<CameraRotation>k__BackingField`**: a live write (yaw +20, pitch +15) turns the camera
    and stays. Pause: `app.PauseManager` slot `re9.exe+0xE998348`, `_CurrentPauseTypeBits` (0x1 loading; 0x80 / 0x2 seen briefly; 0x2 matched
    the moments GyroLib's panel had the controller). **Pitch sign is the other way round from RE7**, yaw the same. Module: camera models per
    family (`re_camera.hpp`: `re7_camera.cpp`, `requiem_camera.cpp`), the first whose classes are in the TDB is used (`re: camera model: ...`);
    per-model pitch sign. **User-verified third and first person** (recenter not tested).
  - **Panel at first not available:** `OverlaySystemFactory=1` (hook the real System32 DXGI factory) got the swapchain but with DLSS frame
    generation the game crashed 2 s in Streamline (`sl.interposer` -> `sl.dlss_g` -> `sl.common`), and without it hung (REFramework and
    Streamline hook the same real swapchain). Solved next day:
- 2026-10-16 **RE Requiem: the settings panel works, through Streamline's factory** (automatic, `overlay.cpp`). In import-table mode
  Gyro4All always hooks Streamline's factory when `sl.interposer.dll` loads; the first Streamline factory decides: if the game's own dxgi
  factory import was called before, the panel stays on the import (UE games, user-verified with frame generation on and off); else it uses
  Streamline's (`overlay: the game makes its DXGI factory through Streamline ...`). Protected exes (inline mode) keep the system factory.
  `OverlaySystemFactory=1` became the undocumented diagnostic `OverlayFactory=` (`streamline`, `game`, `system`).
  - Path: `LdrRegisterDllNotification` (or already loaded) -> MinHook on the interposer's `CreateDXGIFactory`, `...1`, `...2`,
    `slUpgradeInterface` -> `hook_factory` on the proxy factory -> `CreateSwapChainForHwnd` returns Streamline's proxy swapchain, which gets
    the usual hooks. The game calls the interposer's `CreateDXGIFactory2` then `...1`.
  - **Dead end 1, device mismatch:** `DX12 init failed (-1): Queue/swapchain device mismatch` (the queue is a Streamline proxy on a proxy
    device while the proxy swapchain's `GetDevice` returns ReShade's). Fix (any mode): when devices differ, try the native objects under
    Streamline's proxies (`slGetNativeInterface`) and use the first matching pair (proxy swapchain + native queue); Present is still hooked on
    the proxy, so the panel draws above frame generation.
  - **Dead end 2, crash toggling frame generation:** the game creates a new swapchain for the same window while we and GyroLib still held the
    old one; `sl.dlss_g` -> `sl.common` crashed in `CreateSwapChainForHwnd`.
  - **Dead end 3, release just before the new swapchain:** fixed OFF -> ON, but ON -> OFF froze (`0x80070005` E_ACCESSDENIED: the window still
    has a swapchain; the game retried every ~12 ms and waited on an error dialog hidden behind its window, seen with `cdbX64 -pv`). With the
    panel off ON -> OFF works: with the panel the proxy outlived the unloading of frame generation.
  - **Fix** (Streamline path only): hook `Release` (slot 2) of the captured proxy swapchain; when its count falls to our references plus
    GyroLib's (ours 2, GyroLib's 1), the game has let go: shut the renderer down and release ours (`the game released its swapchain: ...`).
    `slGetNativeInterface` AddRefs what it returns. The default path holds old swapchains the same way (worth the same fix if a game
    recreates its swapchain). **User-verified** (DualSense, report 0x01): frame generation off/on, ON->OFF and OFF->ON toggles, panel works
    each time, gyro turns the camera, quit normally; `system` hung with FG off.
- 2026-10-16 **Pragmata (`PRAGMATA.exe`, RE Engine, TDB 83): crash ~32 s after the frame hook, Capcom anti-tamper** (Gyro4All alone, no
  REFramework). TDB 83 ready (119105 types), 359 entries, frame hooked before `LateUpdateBehavior` (`PRAGMATA.exe+0x24400`), panel on
  Streamline's factory, then `EXCEPTION_ILLEGAL_INSTRUCTION` at `PRAGMATA.exe+0xCB07FF0`: the last 16 bytes of the RWX `.impdata` section,
  holding `0F 0B` (**UD2**), a planted gadget reached from a job dispatch; no Gyro4All frame on the stack. Sections: `.xcode`, `.sdata` (IAT),
  `.idata` (173 MB RWX, obfuscated code), `.impdata`, `.xtext`, `.ecode`. This is the anti-tamper penalty REFramework's
  `IntegrityCheckBypass.cpp` describes for RE9 (random scheduler job pointers replaced with UD2 gadgets; also a PE-header check and a renderer
  heartbeat): **RE Requiem was only ever tested with REFramework installed**, whose bypass hid it; Gyro4All has never run alone in a
  Capcom-protected RE Engine game. Unknown which write trips it (IAT patches or the entry pointer swap). With an older REFramework (2026-04-18,
  partial bypass: `Could not find thread scheduler corruptor` ...) it crashed ~7 s in; **with a newer REFramework (2026-10-11) the game starts
  and runs, frame hook and F10 panel work**.
  - **Bug: the panel didn't idle the game's pad.** The game calls `CloseHandle(NULL)`; `find_device(nullptr)` matched a free slot, so `untrack`
    dropped the device count to 0 with the DualSense handle open. Fix in `nativepad.cpp`: `find_device` never matches nullptr/INVALID_HANDLE_VALUE.
  - **Camera (TDB offline):** `app.CameraSystem` `_CameraBlenders` +0x28; `CameraBlender` `_Role` +0xC0, `_BusyCameraKind` +0xB8,
    `_BusyCameraController` +0x70 (plain field; Requiem's is a backing field). One `app.PlayerCameraController` (no TPS/FPS split, no
    `PlayerCameraRotationCalc`): `_Blender` +0x188, `_CameraPadInputUpdater` +0x190, `_CameraAngleLimit` +0xE8 (`_DefaultPitchLimit` +0x08),
    `_CameraInputGyro` +0xF0; from `app.CameraControllerRoot`: `<CameraObjectRotation>k__BackingField` +0x10, `<CameraJointRotation>` +0x30,
    `_IsBusy` +0x66. Pause: `app.PauseManager._CurrentPauseTypes` +0x58. Native gyro `CameraInputGyro` (`_EnableOption`, `_SensitivityH/VOption`):
    works only while aiming (L2), a player option; decision: the player turns the game's gyro option off to use Gyro4All's (no doubled motion).
- 2026-10-17 **Per-engine tool folders** `tools/<engine>/` with READMEs: `tools/reEngine/` (`tdbdump.py`, new `camera_finder.lua`),
  `tools/unrealEngine/` (README only). **`camera_finder.lua`** is an automatic camera finder for any REFramework-supported game (like the
  Unreal probe): scan a few thousand objects per frame (cap 60000) from managed singletons and the primary camera's GameObject through fields,
  arrays, `List`1`, GameObject components and component owners, keeping `via.Quaternion` and yaw/pitch/angle/rot floats; 3 captures with the right
  stick (yaw change > 25 degrees, 30 still frames), keeping rotations whose yaw changed like the primary camera's transform (within max(2, 8%));
  live test queued to `re.on_pre_application_entry("LateUpdateBehavior")`: +5 yaw must move the camera 5 +- 1.5, then +5 pitch gives `PitchSign`
  (camera angles from the primary camera's transform assuming it looks down -Z). Output: menu, REFramework log,
  `reframework\data\gyro4all_camera.txt`.
- 2026-10-17 **Pragmata: camera found with `camera_finder.lua`, model `pragmata_camera.cpp`.** The main blender's controller is
  `app.PlayerCameraController`; a write to its `<CameraObjectRotation>k__BackingField` turns the camera and stays. First guessed pitch +1
  from a quaternion diff, **wrong: user-verified pitch was inverted, the sign is -1 like RE Requiem's** (don't infer the sign from a quaternion
  diff, check on screen). Model: `CameraSystem` -> `_CameraBlenders` -> `_Role` 0 -> `_BusyCameraController`; free look when it is an
  `app.PlayerCameraController`; pitch range `_CameraAngleLimit._DefaultPitchLimit` (game: -70..80); pause = `_CurrentPauseTypes` != 0 (0x2 brief
  moments, 0x40 pause menu and while the F10 panel is open). `resolve` needs the plain `_BusyCameraController` field so it never takes Requiem.
  Log: `re: camera model: Pragmata`, slots `PRAGMATA.exe+0xB9BCC90` (CameraSystem) and `+0xB9AD318` (PauseManager) ~6 s after start; controllers
  seen `TitleCameraController`, `ActionCameraController`, then `PlayerCameraController` (`gyro on`). **User-verified** (DualSense, REFramework
  installed): yaw and pitch right; the F10 panel now idles the game's pad (~21,000 reports); **aiming (L2) keeps `PlayerCameraController`**, so
  the game's own gyro option must be off (GAMES.md says so). Pragmata moved to Supported games.
- 2026-10-17 **RE8 (Village): no controller in the first session; core fix in auto XInput.** RE8 (TDB 69, no profile, `XInput=1`) behaves like
  RE7 (DirectInput, HID, opens the DualSense twice and closes it unread). Learned `DualSenseAsDualShock4=1` at +8 s but the pad stayed hidden:
  in `xinput::frame` the `Any` sign (DirectInput) was checked before the Sony branch and only a *rejected learned* DS4 identity skipped it. Fix:
  a Sony-vendor pad with `nativepad::dualsense_ignored()` also skips the `Any` sign (shown as XInput in that session). Expected next start: DS4
  identity rejected like RE7, `unlearn_dualsense` writes `=0`; then ship `profiles/re8.ini` like re7.ini.
  - **RE8 camera (TDB 69, tdbdump):** RE7's camera with renamed fields. Player = `app.PropsManager.<Player>k__BackingField` (via.GameObject; no
    `ObjectManager`/`PlayerObj`) -> component `app.PlayerCamera`: `<cameraRotation>` +0x30, `<IsControlledByAnimation>` +0x94, `<isGunAim>` +0x1c8,
    `BaseTransSolver` +0x548, `CurrentXRotateLower/UpperLimit` +0x278/+0x27c. Solver: `<rotation>` +0x20, `<currentType>` +0x30,
    `<CurrentController>` +0x68. Controller: `<Rotation>` +0x10, `XRotateLowerLimit/UpperLimit` +0x78/+0x7c, `GyroAdjustment`/
    `BaseDeviceOrientation` (RE8 has gyro code of its own). Third-person mode `app.PlayerCameraTPS` (Shadows of Rose / TPS option).
  - **`camera_finder.lua` runs on RE8 (REFramework v1.5.9.1 +514 then v1.5.9 +7):** run 1 visited 82 objects, 0 rotations (empty
    `sdk.get_managed_singletons`; the camera rotations aren't on the primary camera's GameObject but on the **player's**). The REFramework Lua has
    neither `sdk.get_managed_singletons` nor `sdk.get_tdb`: the script now asks `sdk.get_managed_singleton` by name (`app.PropsManager`,
    `app.ObjectManager`, `app.CameraSystem`, ...) and asks every GameObject for known camera components by type (first 30 logged). Run 3 found
    singletons `app.PropsManager`, `app.GameObjectManager`, GameObjects `MainCamera` and **`pl1000`** (player, 65 components), but only 72
    objects visited: a **script bug** (the queue was popped by `queue[head] = nil` and tested with `#queue`, undefined with leading nil holes; fixed
    with an explicit `tail`). Run 4, **first complete automatic run**: 2351 objects, 526 rotations, 10 kept after captures; live test
    **CONFIRMED `primary camera <GameObject>{app.OnPauseCameraCaller}.playerCamera.BaseTransSolver.<CurrentController>k__BackingField.<Rotation>
    k__BackingField` (`app.PlayerCamera.MaximumOperatable`), PitchSign=1**: RE7's rotation with RE8's names, same sign as RE7.
- 2026-10-17 **RE8 camera model: `re7_camera.cpp` now covers Resident Evil Village.** Each field is looked up by RE7's name, then RE8's
  (`either`). Player: `app.ObjectManager.PlayerObj`, else `app.PropsManager.<Player>k__BackingField`. Free look: controller is
  `MaximumOperatable` and not `IsControlledByAnimation`; RE7's `currentType == 0` test only when `app.PlayerCamera.CameraTypeEnum` exists.
  Pause (no `IsPause`): `app.HIDVibrationManager.IsOldPause` (+0x31) / `IsOldPartialPause` (+0x32). In RE8 `app.PlayerCamera` is **not** a
  component of the player (`pl1000`); reached from `app.PropsManager.<Camera>` (via.Camera) -> its GameObject (+0x10) -> component
  `app.OnPauseCameraCaller` -> `playerCamera` (checked to be a PlayerCamera; re-looked up when the GameObject changes). Slots:
  `app.PropsManager` `re8.exe+0xC4C33B8`, `app.HIDVibrationManager` `+0xC4F3E30` (163 slots). **User-verified (REFramework v1.5.9 installed):
  gyro, pause and inventory work**; the learned profile was rewritten to `DualSenseAsDualShock4=0` (RE8 rejects the DS4 identity like RE7);
  shipped `profiles/re8.ini` has only `DualSenseAsDualShock4=0` (auto XInput, not `XInput=2`). GAMES.md: RE8 Supported. Not covered:
  third-person mode (`app.PlayerCameraTPS`); RE8 without REFramework untried.
- 2026-10-17 **Build: Gyro4All 1.1.0** (user's version), `Gyro4All-v1.1.0.zip` (10 profiles incl. `re8.ini`). Since 1.0.0: Pragmata and Resident
  Evil Village supported; nativepad `CloseHandle(NULL)` fix (panel idles the pad again); auto XInput shows a DualSense the game's Sony library
  ignored in the same session even when the game creates DirectInput (RE8); GAMES.md; `tools/<engine>/` research tools.

- 2026-10-17 **Monster Hunter Wilds (demo): TDB 81 added; camera found; left unfinished by decision.** (Online multiplayer: test solo only.)
  - 1.0.0 stopped at `TDB 81 is not supported yet` (`MonsterHunterWilds.exe+0xCA613E0`). **TDB 81 layouts** (`kHeader81` in `re_tdb.cpp`,
    `HEADERS[81]` in `tdbdump.py`): TDB 83 minus two things: numStringPool at 0x54 (83: 0x58; padding u32 before the pointers), and
    `RETypeImpl` names are two int32 (name 0, namespace 4) as in 69/70 (83 packs them 28+28). Everything else is the 83 shape (0x50 type defs,
    19-bit ids, `REMethodDefinition` 0xC, entries stride 0xC8). `type_names` reads packed names only from TDB 83; `tdbdump.py` prints nameless
    array types (TDB 71+) as `<element>[]`. Demo: 293888 types, 629970 fields, 1834223 methods.
  - **Camera classes:** `app.CameraManager` (<- `ace.CameraManagerBase`, static `_Instance`): `_MasterPlCamera` +0x60
    (`app.PlayerCameraController`), `_IsEventCamera` +0x140. `PlayerCameraController`: `_Operator` +0x1C0 (`cPlayerCameraOperator`:
    `_RotAmount` +0x0, `_PadInput` +0x20, **`_GyroInputAmount` +0x30** (the game's own gyro path), `_MouseRotateAmount` +0x40, all vec2),
    `_AutoRotator` +0x1C8, `_MiniComponents` +0x90; base `ace.CameraControllerBase`: `BaseCamParam` +0x10, `AddCamParam` +0x18, `DirectCamParam`
    +0x20, `CurrentParam` +0x28 (`ace.cCameraParam`: `RotationDegree` +0x20 vec2 degrees, `FOV` +0x4C, `<ParamArgument>` +0x30). Pitch range
    `_BasicParam._PitchDegreeRange` +0xF4 (default -80..80, measured -75..75); pause `app.PauseManager._ActivePause` bitset.
    The finder only kept quaternions and yaw-named floats, so it never saw `via.vec2` angles; `camera_finder.lua` now keeps every `via.vec2` as
    two candidates (`.x`, `.y`) and the live test writes +5 degrees to one component.
  - **Controller:** with the game's native DualSense and Steam Input off for PlayStation pads, DirectInput is created and the pad opened but
    never read; XInput was never called (XInput translation shown, `XInputGetState` never called). The controller works in game **only with
    Steam Input on**; then SDL sees no pad (Steam lists the DualSense in `SDL_GAMECONTROLLER_IGNORE_DEVICES`, the game uses the Steam Input
    API in-process, and the removal of that variable did not make SDL see it). New in `host.cpp`: GyroLib's **Steam Input runtime reader**
    (`gl_steam_runtime_create`, borrows the game's `steam_api64.dll`, created once it's loaded, polled every frame between `gl_sdl_poll` and
    `gl_update`; log on change). It works (`motion source 2`, ~85 samples/s) but supplies motion only: the gamepad menu shortcut, gyro
    activation and recenter buttons don't work (F10 does); possible fix `gl_submit_controls` from the game's pad state, not done.
  - **Camera write hunt (all dead ends from our frame hook):** `BaseCamParam.RotationDegree` (x pitch, y yaw, yaw 0..360, turn right = yaw down)
    is an output the game recomputes every frame (`kept=4/2529`); an automatic input test of the operator's vec2 fields (`_MouseRotateAmount`,
    `_GyroInputAmount`, `_RotAmount`, `_PadInput`) moved nothing (the operator recomputes the amounts in the same pass that turns the camera);
    the state test of `BaseCamParam.RotationDegree`, `mcCam_LimitRotation._BeforeRotDeg`, `CurrentParam.RotationDegree` all rewritten. The exe's
    code is **encrypted on disk** (anti-tamper), only readable in memory; REFramework's `get_encoded_pointer` pattern isn't in this build. **Found
    the method base another way** (read-only ReadProcessMemory): encoded offsets are filled in memory (144 methods on PlayerCameraController), all
    multiples of 16; scoring each 16-aligned base by how many `base + offset` addresses follow int3/ret padding gave **base = exe+0x4BF2E0**
    (289/291; next best 77). New tool `tools/reEngine/methoddump.py` (read-only, README 2b).
  - **Disassembly** (rcx VM context, rdx this, r8 &arg, r9 flag; offsets include the field base, 0x50 controller, 0x10 params):
    `get_RotationDegree` (exe+0x8B31120) reads `[[[[this+0x60]+0x48]+0x78]+0x20]` = BaseCamParam -> `<EyeAttachSetting>` (+0x38) ->
    `<AttachParam>` (+0x68) -> **`_AttachDeg`** (+0x10, vec2). `addRotationDegree` (exe+0x8B31500) adds the arg to `_AttachDeg` with angle wrap
    (exe+0x9D41880), clamps pitch to `_PitchDegreeRange` unless r9, then the setter exe+0x532F520, which writes the vec2 into both the
    EyeAttachSetting and LookAtAttachSetting attach params. `overwriteRotationDegree` (exe+0x8B31430) is the same without the addition.
    **Checked live (WriteProcessMemory):** `_AttachDeg` y += 30 on both attach settings turned the camera left ~30 degrees and stayed; x += 10
    looked up ~10. Model `mhwilds_camera.cpp` (registered last; no `app.PlayerCamera`/`CameraSystem`/`CameraBlender` in this game) writes both
    `_AttachDeg`s: yaw right = y down (`kYawSign -1`), look up = x up (`kPitchSign +1`), pitch within `_PitchDegreeRange`, yaw wrapped 0..360.
    **User-verified (DualSense, Steam Input on, Steam's gyro off, GyroLib's Steam Input reader): the gyro turns the camera, but is lost at
    moments (not investigated).** **Left here by the user's decision:** MH Wilds depends on Steam Input entirely and Steam Input already has
    full gyro support for it. Open if picked up: the lost moments (Steam reader motion gaps / source switches), the menu shortcut.
  - Cleanup: removed `prepare_steam_environment` (ignore-list removal) and the `xinput: the game creates DirectInput` line. Kept: Steam Input
    reader lines, `the game opens a DirectInput game controller`, HID-import expiry lines.

- 2026-10-17 **Auto XInput: native-support signs from use, not from imports** (core `xinput.cpp`; 378 checks; MH Wilds exposed it). MH Wilds creates
  DirectInput and imports HID.DLL but never opens a HID device nor reads the DualSense; RE7/RE8 had the same false DirectInput sign.
  - **DirectInput:** `DirectInput8Create` alone no longer counts. `IDirectInput8::CreateDevice` (vtable 3) is patched in place; a created device whose
    type is joystick..1st-person is recorded with `DIPROP_VIDPID` and its `GetDeviceState` (9) / `GetDeviceData` (10) patched; the sign (Any) is the
    game reading one (`it reads a DirectInput game controller (VID:PID, GetDeviceState)`).
  - **hid.dll imported alone** (no libScePad): the Sony sign holds 30 s after the pad appears (Hogwarts opened it at 15 s), then only while the game
    has opened a PlayStation HID device (`opened_vendor(054C)`). Logs `the game imports the HID library but hasn't opened a PlayStation controller
    in 30 s: it doesn't read it itself` / `... its own PlayStation support is back`.
  - Risks: a game reading a DualSense through a statically linked Sony library that first opens it after 30 s gets the Xbox controller until then;
    a game reading through DirectInput is translated until its first read. MH Wilds then showed XInput after 30 s but the game never called
    `XInputGetState`: XInput isn't how it reads pads.

- 2026-10-17 **Resident Evil 2 remake (Xbox/Microsoft Store GDK build, `re2.exe`, TDB 70): works; camera model `re2_camera.cpp` (RE2 + RE3).**
  - **Install:** the GDK exe can't be read from disk (WindowsApps ACL), and in memory is "protected" (import table without name tables): no import
    hooks, XInput translation off. **`winmm.dll` never ran** (REFramework logged a late `Loaded: WINMM.dll` from another path); **`version.dll`
    loads at start** (`PROXY=version.dll`). Launch: `shell:AppsFolder\F024294D.GAMEResidentEvil2biohazard2_8fty0by30jkny!re2`. TDB 70 header at
    `re2.exe+0x7578930`, 80296 types, 302 entries (`LateUpdateBehavior`(215)), frame hooked (original `re2.exe+0x58B1CF0`).
  - **`0 singleton slots in the exe`** (the REGlobals code pattern isn't visible in the protected code): new `managed_object_slots` (`re_tdb.cpp`)
    treats every qword in the exe's writable (then writable+executable) sections that holds a managed object (type definition in the TDB's types
    table) as a slot, rescanned every 2 s (RE2: 1402 objects, 250 ms; `app.ropeway.camera.CameraSystem` at `re2.exe+0x93D9290`). New **`TdbDump=`** (RE
    module setting): writes `Gyro4All\Gyro4All-tdb.txt` with every matching type (parent, own fields with offset and type, statics) and each singleton
    slot's type; without a setting it runs only when no camera model fits (filter `camera`). TDB API `own_fields`.
  - **RE2 camera classes:** `CameraSystem`: `<BusyCameraController>` +0x48 (`CameraControllerRoot`, the camera in use), `<CameraControllers>` +0x8,
    `MainCameraController` +0x98. `CameraControllerRoot`: `<CameraRotation>` +0x40 quat. `TwirlerCameraControllerRoot`: `<IsControllable>` +0x90,
    `IsInputPitchLimit` +0xb0, **`<Pitch>` +0xb8, `<Yaw>` +0xbc (floats, radians)**, `<PitchMin/Max>` +0xc0/+0xc8, `<YawMin/Max>` +0xd0/+0xd4; subclasses
    `PlayerCameraController` (free look; `<IsOpenPause>` +0x128, a `ValueTrigger`1` with value at +0x0) and `PlayerSightCameraController` (aiming).
    Free look = busy controller is either, `IsControllable`, not `IsOpenPause`; turn adds to `<Yaw>`/`<Pitch>` with `kYawSign -1`, `kPitchSign +1`.
    **User-verified, without REFramework: works perfectly**; gyro off in Inventory/GimmickFixed/Title cameras and the pause menu. (REFramework v1.5.9
    in this install stayed at "currently initializing"; not needed.) The controller's quaternion looks down -Z so `read_rotation`'s pitch is inverted
    there (only the status line uses it). GAMES.md: RE2 Supported (`version.dll`).
- 2026-10-17 **RE2: GyroLib's panel didn't idle the game's controller; new `dinputpad.cpp`.** In protected exes `xinput`/`nativepad` were off, so nothing
  idled the pad. RE2 reads the DualSense through **DirectInput** (`DINPUT8.dll` opens 054C:0CE6; the exe only identifies it via HID IOCTLs
  0xB01A8/0xB0193/0xB019C; no `ReadFile`, `ReadFileEx`, Raw Input, or `XInputGetState`; no XInput emulator running). Fix: inline hook on
  `dinput8!DirectInput8Create` -> `IDirectInput8::CreateDevice` (vtable 3) -> game-controller devices' `GetDeviceState` (9) / `GetDeviceData` (10)
  (not mouse/keyboard, not created by Gyro4All/gyrolib.dll/SDL3.dll). The host passes panel state and GyroLib's selected pad: the game's own state
  buffer is remembered while SDL sees the pad at rest for 5 frames (no buttons, sticks |v| < 4000, triggers < 2000) so no knowledge of the data
  format is needed; while the panel has the pad `GetDeviceState` returns that buffer (fallback: DIJOYSTATE/2 buttons cleared, hats centred) and
  `GetDeviceData` returns none. **User-verified in RE2** (only the panel reacts, the game reacts again after closing; ~1200 states idled in 7 s).
  Also: `nativepad` works in inline mode (inline hooks on `kernel32!CreateFileW/CloseHandle`, `kernelbase!ReadFile/GetOverlappedResult(Ex)`); opens by
  Gyro4All, `gyrolib.dll` and GyroLib's `SDL3.dll` (unpacked to GyroLib's own folder under local app data) are never followed (following SDL's handle
  had idled the panel itself); no DS4 identity in inline mode; inline-mode diagnostics. Not done: a button held while the panel opens (buffered
  events dropped).
- 2026-10-17 **One DirectInput path for every game: `dinputpad.cpp` in both hook modes.** Before, unprotected games only had `xinput.cpp`'s DirectInput
  hooks (auto-mode sign, only with `XInput=1`). Now `dinputpad::install()` from `host_configure` (after `xinput::install`) in every game and XInput
  mode: `DirectInput8Create` via the game modules' imports or dinput8.dll's export inline; `CreateDevice` and the controllers' `GetDeviceState/
  GetDeviceData` patched in their vtables (up to 4 vtables for A/W; SDL's DirectInput devices skipped). Panel idling as above in normal exes too;
  xinput.cpp keeps only the sign via `dinputpad::on_read`. Log: `dinputpad: the game opens a DirectInput game controller (VID:PID, type, axes,
  buttons)`. **User-verified** that the same build works in other DS4/DualSense and XInput games, RE2's panel still idles the game.
- 2026-10-17 **Resident Evil 3 (remake) works out of the box with RE2's model** (user-verified; Game Pass build, DualSense, `version.dll`). TDB 70 (87733
  types); `CameraSystem` found through the exe's data (1357 objects), `offline.camera.CameraSystem`. Offsets differ from RE2, all resolved by name:
  `<BusyCameraController>` +0x50, `<IsControllable>` +0xa0, `<Pitch>` +0xc8, `<Yaw>` +0xcc; same signs; reads the DualSense through DirectInput; XInput
  translation off (protected).
- 2026-10-17 **Build: Gyro4All 1.2.0** (user's version, new DirectInput handling), `Gyro4All-v1.2.0.zip` (10 profiles). Since 1.1.0: RE2 and RE3 remakes
  supported (Game Pass builds, no REFramework, `version.dll`); `dinputpad.cpp`; nativepad inline mode; RE Engine singletons from the exe's data and
  `TdbDump=`; MH Wilds groundwork.
- 2026-10-17 **RE Engine `CameraWatch=1` diagnostic; RE3 "camera the gyro can't turn" investigated.** `watch_fields` (`re_camera.cpp`) logs every 500 ms the
  member fields of the active camera object and `CameraSystem` (one level into referenced managed objects) that changed; off by default.
  - RE3's `EventCameraController` (cutscene camera, not a twirler) has no look-around input. In a restricted scene the camera is the normal
    `PlayerCameraController` with narrowed limits (`<PitchMax>/<PitchMin>` +0xe0/+0xd8 `offline.DampingFloat`, `<YawMax>/<YawMin>` +0xec/+0xe8, +-0.262 rad
    around the scene's yaw; `IsInputPitchLimit` +0xc0 = 1). The gyro adds to the same floats, so the game clamps it the same way. (In one run GyroLib never
    enabled the gyro: `context.1.gyro.activation=3` hold with trigger.)
  - Correction (user): the gyro was always on and didn't move the camera. A per-frame write check (`writes=N changed by the game before the next frame=M`)
    showed in normal gameplay 0 of 213 writes changed but in the restricted scene **1487 of 1487** were undone. In that scene the camera is in forced-twirl
    mode: `PlayerCameraController.<ForceTwirlerParam>` (+0xf8: Time, Yaw +0x4, Pitch +0x8, BeforeYaw, BeforePitch, Interrupt, PermitOverwrite, SetPitch,
    SetYaw) holds the forced centre; the game rebuilds `<Pitch>/<Yaw>` every frame from that centre plus an input offset in no reflected field.
    Writing the gyro to `ForceTwirlerParam.Pitch/Yaw` lasted only during the ~0.5 s swing to the scene's aim (then the game nulls it): **dead end, removed.**
  - **Stick fallback (experiment; the origin of core `StickCamera`/stick fallback).** `Engine::stick_fallback(x, y)` every frame after `apply`;
    `host.cpp` passes it to `dinputpad::set_stick`, which adds it to the right stick (Z right, Rz down, within the game's `DIPROP_RANGE`; -32767..32767 in
    RE3's 272-byte DIJOYSTATE2) of what `GetDeviceState` returns (not while the panel has the pad). RE2/RE3 model: a direct write counts as undone when
    next frame the angles are back within half the step (steps > 0.11 deg only); 8 undone in a row start the fallback (the gyro's turn in those 8 frames
    is owed from the first, `starting with the (p, y) deg they lost`). Then `turn()` adds the gyro to an owed turn instead of writing; every frame the owed
    turn loses what the camera actually turned (closed loop), fades 3 %/frame, kept within +-8 deg; deflection = 0.12 + 0.88 * owed/5 deg (0 under 0.3 deg).
    A direct probe write every 90 frames ends it when kept. Status `stick fallback: owed (p, y) deg, stick (x, y)`. `StickFallbackTest=<seconds>` (test
    only): every other period of that length the model skips the gyro's writes and reports them undone.
  - Tests: first run (user: "good enough", small hiccup at the switch); fast turns saturated the stick (RE3 turns at most ~81 deg/s at full stick). Speed
    matching: the stick share = gyro speed / the game's speed at full stick (learnt from what the camera turned for last frame's share; shares over 0.25
    in the same direction only, 5 %/frame, bounded 20..720 deg/s, starts at 81) plus owed/5 deg. Second test: speed matching made little difference and
    **the right stick was almost dead while the fallback ran**: the loop took every camera turn (the player's stick included) off the owed turn and
    deflected the stick the other way; the learnt speed wandered 35..157. Fix: `Engine::stick_fallback(player_stick, x, y)`; while the selected SDL pad's
    right stick is past 6000, only the turn our last share should have made (share * learnt speed * frame time) is taken off the owed turn, and nothing is learnt.
- 2026-10-17 **Stick fallback made universal (core `stick_fallback.cpp`)** (400 checks incl. 7 simulated-game tests). User verdict on the RE2/RE3
  prototype with the stick fix: "Perfect". Core `StickFallback` (no game memory access, unit-tested): `frame(known, pitch, yaw, camera, player_stick,
  now)` before the turn, `direct()`, `turn(pitch, yaw, written)`, `stick(x, y)`, `status()`. A write is undone when next frame the angles are within half
  the step of where the camera would be without it, kept when within half the step of where it would be with it, both after the turn our own stick
  should have made (a probe write judged against bare pre-write angles looked kept because our stick had moved the camera); no verdict while the
  player's stick moves; deltas wrapped to +-180 (Unreal keeps pitch 0..360). Give-up: 45 frames of deflection over 0.5 turning the camera less than 1 deg
  end it for that camera ("the stick turns nothing": the game reads the pad through a path Gyro4All can't change). Learnt speed starts at 90 deg/s.
  - `Engine::view_angles(pitch, yaw, camera)` replaces the RE-only `stick_fallback` (RE models via `Camera::angles`, yaw negated for quaternion
    models; Unreal `read_view_rotation` of the active view, not `WorldRotation`/`Match=Camera` views). Injection on every pad path:
    `dinputpad::set_stick` (Z/Rz), `xinput::set_stick` (the shown controller in `our_state`, or a real XInput controller in `real_state` while selected),
    `nativepad::set_stick` (selected controller's right-stick bytes in the game's own reports, CRC recomputed). Host: `turning` gate,
    `g_stick_fallback.frame` before `apply`, apply only when `direct()`, 0 while the panel has the pad, `status: stick fallback:` line. Removed: the
    RE2-only fallback and `StickFallbackTest=`; kept `CameraWatch=`. Untested then: the XInput and nativepad injection and engines other than RE3.
- 2026-10-17 **Settings panel for D3D11 / D3D10 / D3D9 games: `Gyro4All\gyro4all.dll`.** User's choice: GyroLib's static ImGui panel inside the game's own
  swapchain, in a separate DLL loaded only when needed, 1:1 with the DX12 panel. Why a separate DLL: GyroLib 1.3.1's `panel.h` (`gl_panel_create`,
  `gl_panel_function_key`, `gl_panel_draw(w,h,dpi)`) is in `gyrolib_panel.lib` + `gyrolib_imgui.lib` (ImGui **1.92.9b core only, no backends**), both **/MD**
  while winmm.dll is /MT (LNK2038); moving winmm.dll to /MD rejected (Severed Steel's old MSVCP140 would break the proxy before `deps.cpp` can warn).
  API.md: one owner thread per context, so the static panel's ImGui frame is built on the game thread (`overlay::draw(pad)` in `host.cpp`, right after
  `gl_update`) and only its draw data is rendered on the presenting thread; one lock keeps frame, window messages and renderers apart. Closed panel: no
  ImGui frame. OVERLAY.md: the DX12 frontend adds the Steam Input mouse bridge (`gl_overlay_win32_message`), capture mask, gamepad nav, HDR composition
  and the 250 ms heartbeat. Backends: `imgui_impl_dx11/dx10` honour `FramebufferScale`, dx9 doesn't. `third_party/imgui-1.92.9b` (`git clone --depth 1
  --branch v1.92.9b https://github.com/ocornut/imgui third_party/imgui-1.92.9b`; only `backends/` compiled).
  - Built: `src/panel/` (target `gyro4all_panel`, OUTPUT_NAME `gyro4all`, /MD): `gyro4all_panel.h` (C interface, one export `g4a_get_api(G4A_ABI_VERSION)`),
    `panel_main.cpp` (ImGui context: no imgui.ini, `AddFontDefaultVector`, keyboard+gamepad nav, `NoMouseCursorChange`; Win32 backend with
    `IMGUI_IMPL_WIN32_DISABLE_GAMEPAD`; gamepad keys from the selected SDL pad; capture while open; Escape closes unless a popup is open; input cleared on each
    opening; 250 ms present heartbeat closes the panel), `panel_dx11.cpp` (own device-context state swap, RTV per frame; HDR: `SetColorSpace1` value, FP16 =
    scRGB, else SDR; panel drawn into an RGBA8 texture and composed at 203 nits, HDR10 against a scene copy with PQ decode/encode), `panel_dx10.cpp`
    (`D3D10CreateStateBlock`), `panel_dx9.cpp` (state block + saved targets, own Begin/EndScene, `InvalidateDeviceObjects` before Reset/ResetEx).
    Core: `com.hpp` (vtable slot patching), `panel_host.cpp/.hpp` (loads the DLL with `LOAD_WITH_ALTERED_SEARCH_PATH` once a target exists; D3D9 hooks:
    `Direct3DCreate9(Ex)` imports, IDirect3D9 slots 16/20, device 16 Reset, 17 Present, 121 PresentEx, 132 ResetEx, swapchain 3 Present, nested present
    guard); `overlay.cpp`: non-DX12 swapchains to `on_other_swapchain` (D3D11/D3D10 by `GetDevice`; slots 8, 13, 22, 38, 39); import hooks
    `D3D11CreateDevice(AndSwapChain)`, `D3D10CreateDevice(AndSwapChain)(1)`; F10 via `gl_panel_function_key`; once gyro4all.dll is attached no DX12 overlay is
    created. Wrappers (ReShade): on the first D3D10/D3D11 device (import mode, not `OverlayFactory=game`) the System32 DXGI factory vtable is hooked too
    (`hook_system_factory(lazy)`), same for System32 d3d9.dll; a swapchain/device created inside another hooked creation wins over the proxy around it
    (thread-local creation depth) so the panel draws after the wrapper's effects. DX12 unchanged (lazily hooked factories ignored for D3D12). Known gap vs
    DX12: the Steam Input mouse row/bridge.
  - **First tests (user):** Mortal Shell (DX11) works: Present hook 1.2-1.4 us closed, 15-21 us open; gyro frame ~190 us open vs ~50 us closed. **Finding:
    UE 4.25 DX11 presents RGB10A2 and never calls `SetColorSpace1`**; GyroLib's AUTO rule made the panel HDR10 on an HDR desktop, wrong (DXGI shows a
    swapchain without a colour space as SDR whatever its format, FP16 aside). Fixed: no colour space = SDR, FP16 = scRGB; `output_is_hdr` removed.
    **Freeze on clicking the close button:** ImGui's Win32 backend `ReleaseCapture()`/`SetCapture` sends `WM_CAPTURECHANGED` synchronously, re-entering
    `window_message` on the same thread while it held the non-recursive SRWLOCK: deadlock. Fix: `CRITICAL_SECTION` (re-entrant) and mouse buttons go to ImGui
    directly (`AddMouseButtonEvent`), so the panel never changes the game's capture. **No cursor** (game hides the OS cursor): each frame reads `GetCursorInfo`;
    when hidden ImGui draws its own (`io.MouseDrawCursor`; watch for two cursors in game menus). **Verified in Mortal Shell and Jedi: Fallen Order** (ReShade
    as `dxgi.dll` + RenoDX FP16, Streamline, UE4SS): System32 factory hooked lazily from the device-creation hook, the real swapchain captured inside ReShade's
    creation and ReShade's proxy skipped (`not used: the panel draws on the real swapchain inside it`), `panel drawn as scRGB`. Untested then: DX10, DX9, HDR10,
    exclusive fullscreen, Steam Input mouse gap. The old `GyroUE\` folder was gone before the first start (no migration).
- 2026-10-17 **Build: Gyro4All 1.3.0** (user's version, DX11/DX10/DX9 settings panel), `Gyro4All-v1.3.0.zip`: new `Gyro4All/gyro4all.dll` (loaded only in non-DX12
  games), the panel verified in DX11 (Mortal Shell; Jedi with ReShade/RenoDX scRGB), plus the core stick fallback.
- 2026-10-17 **RE4 remake (`re4.exe`, Steam): TDB 71 and camera model `re4_camera.cpp`** (400 checks; user-verified: "correct functionality"). 1.3.0 stopped at
  `TDB 71 is not supported yet` (`re4.exe+0x97F1DD0`; folder also had REFramework, ReShade, OptiScaler as `dxgi.dll`). **TDB 71:** header is TDB 70's
  (numTypes 0x0C, numMethods 0x10, numFields 0x14, numStringPool 0x50; types 0x60, typesImpl 0x68, methods 0x70, fields 0x80, fieldsImpl 0x88, stringPool 0xD0);
  table sizes give **RETypeDefinition = 0x48 bytes** (69/70/74+ are 0x50), REMethodDefinition 0xC, REField 8, RETypeImpl 0x30; otherwise TDB 74 shapes (19-bit
  ids, impl index bit 38 of the second qword, member_field bits 44..63 of the qword at 0x20 (3000/3000 agree), names two int32). `Tdb::type_size` (0x48 for 71),
  `tdbdump.py` reads 71. 162644 types. **Camera:** `chainsaw.CameraSystem` -> `_CameraControllerList` (`MainCameraController[]`, `_Role` +0x10 Main = 0,
  `_BusyCameraController` +0x28); the player's `chainsaw.PlayerCameraController` and `VehicleCameraController` are `TwirlerCameraControllerRoot` (`_Yaw` +0x98,
  `_Pitch` +0x9C radians, `_YawMin/_YawMax`, `_PitchMin/_PitchMax` DampingFloat; the game's own gyro plumbing `<GyroStartPitch/Yaw>`, `_OldEnableGyro`);
  `CameraControllerRoot._CameraRotation` +0x50, `_IsInputControl` +0x82. Pause `share.PauseManager._CurrentTargetPauseUpdate` +0x30 (u32). Model = RE2's
  twirler on those names (gyro adds to `_Yaw`/`_Pitch` while the pause value is 0; yaw -1, pitch +1). Docs: GAMES row.

- 2026-10-17 **Frostbite module base: Dead Space (2023)** (`src/engines/frostbite/`, `Engine=Frostbite`; verified in game, EA app build `v-1.1.14.17871`,
  DualSense, RivaTuner closed). Frostbite (`Data\layout.toc`, `Data\initfs_Win32`), no anti-cheat, DX12 only, ~400 MB exe with Denuvo + EA OOA, base
  0x140000000, no ASLR; EA app exe code encrypted on disk and imports resolved by the protector, so inline hooks (`Engine::inline_hooks()`).
  `winmm.dll` loads only with RivaTuner closed (`RTSSHooks64.dll` pulls System32's WINMM first); `version.dll` never works (Defender's `MpOav.dll` loads the
  system one first). The EA app makes the install folder read-only on every launch, so files go to `%LOCALAPPDATA%\Gyro4All\<exe stem>\` when
  `<game>\Gyro4All` isn't writable. Reflection (`fb_types.cpp`; layout from Frosty Tool Suite's Bf2042 type classes, read only): TypeInfo (static) +0 info data,
  +8/+0x10 prev/next; info data +0 name, +0x0C flags (kind = (flags>>4)&0x1F), +0x0E size, +0x20 namespace, +0x32 field count, +0x38 parent/fields; found by shape
  (string "DataContainer" -> info data -> the TypeInfo whose links lead to other TypeInfos): ~23,885 types ~5 s after start; `TypeDump=*` writes
  `Gyro4All-types.txt`. The game reads the DualSense through DirectInput8 (`GetDeviceState`, DIJOYSTATE2).
- 2026-10-18 **Tooling used on Dead Space:** core `WriteWatch` (`src/core/writewatch.cpp`; `WriteWatch=on` then an address in the ini while running): hardware
  write breakpoint, `r:` read/write, `x:` execute (with `WriteWatchFields` sampled from rcx), real stack unwind, `di+<off>` = the buffer of the game's last
  `GetDeviceState`, engine-named addresses (Frostbite `cam`), self-disarm after 100,000 hits; works on the protected exe with no Denuvo reaction.
  `dinputpad` logs each place the game reads a controller from. External read-only scripts in `tools/frostbite/` (README): `findimm.py`, `riprefs.py`,
  `funcof.py`, `statefollow.py` + `stateanalyse.py`, `forcefloat.py` (write test), `levelrate.py`, `hop.sh`, `disasm.py`; offline `exefile.py`.
- 2026-10-18 **Frostbite camera model and frame source** (`fb_camera.hpp`, `deadspace_camera.cpp`, `Engine::frame_source`). One model per game in code (no
  profile file). Finds `HybridRotationInputChimeraBehavior` without exe addresses: TypeInfo by name -> its getType (`lea rax,[rip+TypeInfo]; ret`) -> the vtable
  slot holding it (slot 0) -> the update at slot 16 (EA exe+0xFF0040, Steam exe+0xFF00E0); the slot is swapped for a hook (data in the exe). Every camera mode
  change (aim on/off) makes a new behaviour object (the old updates ~0.4 s more); all stop in the pause menu, menus and cutscenes, so "a behaviour updated in
  the last 100 ms" is the gameplay gate. **The game thread stops calling PeekMessageW ~10 s after start**, so Frostbite supplies the frame from its own thread
  woken by each Present (`overlay::on_present`, 50 ms wait, 8 ms timer without Present; ~150 frames/s; the panel opens with F10). Turning the behaviour's rotation
  interface (`[this+0xF8]`, vf48 get / vf70 set, degrees) moved only the camera (Isaac followed in jerks; aiming only the weapon camera moved in a cone): Isaac turns
  from his own input.
- 2026-10-18 **What turns Isaac: the character's action levels.** Global action map (buckets `[exe+0x5605FE8]`, 67 buckets, nodes {u32 hash, u32 index, next}):
  **EIAYaw -> 11, EIAPitch -> 8**; the input state holds floats at **state+0x500 + index*4** (EIAYaw +0x52C, EIAPitch +0x520), hold times at +0x780 + index*4, action bits
  +0xA18/+0xA2C/+0xA40; its aim angles at +0x60/+0x64 are written from the final camera (outputs). **Forcing state+0x52C to 0.5 from outside (`forcefloat.py`) turned
  Isaac and camera together like the stick, on foot and aiming.** The player's input update (EA exe+0x1A55550, Steam exe+0x1A571C0) runs through a 16-byte delegate
  invoker (`mov rdx,[rcx+38h]; mov rcx,[rcx+30h]; jmp <update>`, one of 41) whose address is held in writable data (EA exe+0x5F68B08, Steam exe+0x5EF7B08); this =
  [context+0x30]; P = [[this+0x90]+0x118]; state = [P+0x148]. Turn speed per level (`levelrate.py`): yaw 0.25 -> 11, 0.5 -> 24, 0.6 -> 31, 0.7 -> 43, 0.8 -> 63, 0.9 ->
  105, 1.0 -> ~180 deg/s; pitch ~0.7x, positive = up; positive yaw = right. Writes from outside the update never count (the mapper rebuilds each level every tick,
  `movss [r13+rax*4+0x500],xmm1`, EA exe+0x1CDC0D0); outside forcing worked only because it wrote every ~7 us.
- 2026-10-18 **Dead Space Steam build: code plain on disk** (link time 2023-02-15 02:46 UTC; EA build 02:36). Still the Denuvo layout (random section names, a
  0x13B967FD-byte RWX section), but code entropy 6.55 (EA's 8.00) and a full `.pdata`: disassemblable offline. Layout differs from EA's by a few KB (level store exe+0x1CDDE20,
  input output exe+0x1A56C00); Gyro4All finds everything at run time. New `tools/frostbite/exefile.py`. **Traced offline (Steam):** input update exe+0x1A571C0 ->
  exe+0x1A73A60 (input manager at [this+0x90]) -> exe+0x1A74150 (loops over player-input objects at manager+0x540) -> **exe+0x1A73BE0(P, frame)** -> the mapper exe+0x1CDD2A0:
  first loop each mapping entry's input value from exe+0x1CB46D0, second loop over the action list, **level = clamp(base + value)** stored at exe+0x1CDDE20 (then
  exe+0x1CDC9D0 only sets/clears action bits). In 0x1A73BE0, for the controlled entity: mapper, then **P's vtable slot 16 with (P, dt in xmm1, state in r8)**, then the
  post of the state (exe+0x119ACE0), exe+0x1AEDCA0, slots 12 and 14, per-player snapshots: every consumer comes after slot 16 (exe+0x1A6F150, walks the input components'
  vf48).
- 2026-10-18 **Solution: the gyro as action levels from P's slot 16** (`deadspace_camera.cpp`; **verified in game**, Steam build, DualSense). The input update's invoker is
  swapped for one that, before the game's update, reads P and its state and on the first call checks P's vtable slot 16 (prologue up to `mov eax,[rip+..]`, `mov rsi,rcx;
  mov rdi,[rip+..]` at +0x1A, `sub rsi,rax; xor ebx,ebx` at +0x24) and swaps it for `hk_player`, which adds GyroLib's queued turn to EIAYaw/EIAPitch (only for the
  player's state) through the curves (stick level -> speed, + gyro deg/dt, -> level, capped at 1), then calls the game's. dt = the game's argument (33.3 ms, a 30 Hz
  input tick). The behaviour hook stays only as the gameplay gate; GyroLib runs on the frame thread and only queues the turn. **User: works as expected, smoother and
  correct** (Isaac, arm and camera turn together, on foot and aiming; P's vtable exe+0x3F691E0, 1954 level writes, 209 capped). Open: fast turns beyond full stick
  are capped (180 deg/s yaw, ~110 pitch). **Crash after ~6 min** (the game's minidump): AV in game code exe+0x2480C43 (garbage vtable) on a job thread in the
  character's update during a camera change, no Gyro4All address on the stack, gyro off for 2+ minutes; not ruled out entirely.

- 2026-10-18 **DOOM (2016), id Tech 6: first engine module `src/engines/idTech/`** (Steam build 13954591; no anti-cheat, no packer). Imports `WINMM.dll`, `XINPUT1_4.dll`
  (ordinal), `DINPUT8.dll`, pumps with `PeekMessageA` (core now hooks both). `DOOMx64.exe` is a launcher: with `r_renderAPI "1"` it relaunches `DOOMx64vk.exe`, and as
  first process it kept the session mutex (and the legacy GyroUE mutex and locked log), so the real game stayed a plain proxy; the core now hands the session to a child
  exe of the same folder (`CreateProcessA/W` hooks). In `DOOMx64vk.exe` the DllMain thread never pumps: two other threads do; before the first frame the core adopts the
  thread that gets messages for the visible game window (opt-in `Engine::adopt_pump_thread`). The Unreal fallback found no GUObjectArray and its heap scans stalled frames
  ~400 ms each. The module detects `base\gameresources.resources`.
- 2026-10-19 **DOOM (2016): id's type info in the exe; view angle fields** (`DOOMx64vk.exe`). Static tables `classTypeInfo_t {name, superName, size, 0, variables}` (5653
  classes) and `classVariableInfo_t {type, ops, name, u32 offset, u32 size, ..., comment}` stride 0x48; MSVC RTTI too. Offline reader `tools/idTech/typeinfo.py`. Fields:
  `idGameLocal.playerList` 0xa5d48, `.playerControllers` 0x4a0000, `.gamestate` 0x29a1cc, `.gamePausedTime` 0x49c4c0; `idPlayer.physicsObj` 0x14e58 (`idPhysics_Player`,
  embedded); `idPhysics_Player.current` 0x1aac (`playerPState_t`), `.viewAngles` 0x2040 (3 floats); `playerPState_t.deltaViewAngles` 0x70; `idPlayerController.ucmdTracker1`
  0x32c8 (`usercmd` 0x3c, `viewAngles` 0xe8c); `usercmd_t.angles` 0x10 (`short[3]`). `idUsercmdGenLocal` isn't in the type info. Debug cvars: `g_drawPlayerViewAngles`,
  `pm_minviewpitch/maxviewpitch`; stick cvars `joy_*`. `gameLocal` is a **heap** object (RTTI vtable `DOOMx64vk.exe+0x201E3D8`), the local `idPlayer` (vtable `+0x22A1298`,
  embedded `idPhysics_Player` vtable `+0x28589B0`) is found in the heap by vtable (~110 ms per scan once write-combined and uncached pages are skipped; Vulkan maps ~7 GB
  of GPU memory, scanning it took ~35 s). `viewAngles` follows the camera; `deltaViewAngles` stays 0 (mouse). Senses: yaw positive left, pitch negative up (id convention).
- 2026-10-19 **DOOM (2016): native gyro works in game** (user-confirmed; DualSense). Direct write as in Unreal: `apply()` adds GyroLib's turn to
  `idPlayer.physicsObj.current.deltaViewAngles` (`-pitch`, `-yaw`), pitch kept within +-89 from `viewAngles`, yaw delta wrapped +-180; `view_angles()` reads `viewAngles`.
  The game keeps the delta; gyro frame ~60 us. Right after spawning the game undid 8 writes (intro animation), which started the core stick fallback; it gave up 3 s
  later. The open-loop stick mode (`Engine::stick_speed`) was removed.
- 2026-10-19 **DOOM (2016): the gyro's gate (pause, map, glory kills).** `gameLocal` is recreated with each level: re-confirmed (its `playerList` holds the player)
  whenever the player changes (the first heap candidate at start is another object whose fields stay 0). On the confirmed one: `frameParms` (+0x2bb398) `.isMenuActive`
  (+0x14) = 1 in the pause menu, `.isDialogActive` (+0x12) flickers on its quit dialog, `.advanceTime` (+0x18) = 1 in play; `gamePausedTime` (+0x49c4c0) = -1 while running;
  `gamestate` = 3 in play. On the player: `inhibitFlags` (+0x14c4c) = 0x1f for ~1 s per glory kill and while the map is open, 0x18 for 3-7 s (upgrade screen); the Windows
  cursor shows only in the front end and loading. Gate: paused = isMenuActive or gamePausedTime != -1; no gameplay view = inhibitFlags != 0, deathCamera, or `advanceTime` 0
  (loading, where the game undid writes); flags only from the gameLocal whose playerList holds the player, checked every frame (after a checkpoint load the old one read
  `gamePausedTime` 0, ~4 s without gyro); cursor = shouldConsumeNonGuiInput; `sees_menus()` true again.
- 2026-10-19 **Settings panel (F10) in Vulkan games: works in DOOM (2016)** (3840x2160, 2-image swapchain, format 44; also across swapchain recreation). `src/core/panel_vk.cpp`
  import-hooks `vulkan-1.dll` (`vkCreateInstance`, `vkCreateDevice`, `vkGetDeviceQueue`, `vkCreateWin32SurfaceKHR`, `vkCreate/DestroySwapchainKHR`, `vkQueuePresentKHR`,
  `vkDestroyDevice`, `vkGetInstanceProcAddr`/`vkGetDeviceProcAddr`); gyro4all.dll (`src/panel/panel_vk.cpp`, panel ABI 2) draws with ImGui's Vulkan backend into the presented
  image (render pass load/store, PRESENT_SRC both ways), submits on the game's present queue waiting on its semaphores, and the present waits on the panel's. Headers:
  Khronos Vulkan-Headers v1.4.309 in `third_party/` (build only). **Dead ends inside the game's `vkQueuePresentKHR`:** (1) ImGui's texture upload calls `vkQueueWaitIdle` on
  the queue it was given and froze DOOM: the panel records ImGui's texture requests into its own command buffer (`ImDrawData::Textures = nullptr`); (2) loading ImGui's
  functions through `vkGetDeviceProcAddr` first gave it a broken `vkGetPhysicalDeviceMemoryProperties` (vertex buffers got an unmappable memory type, null mapping write
  -> AV): everything now comes from `vkGetInstanceProcAddr`, and a start-up map test disables the panel instead of crashing.
- 2026-10-19 **Build: Gyro4All 1.4.0** (user's version), `Gyro4All-v1.4.0.zip` (same file list as 1.3.0). New: the id Tech module with native gyro in DOOM (2016); the Vulkan
  panel (panel ABI 2); core: `PeekMessageA` frame hook, launcher hands the session to the exe it starts, `Engine::adopt_pump_thread`, `Engine::sees_menus`. Tested: DOOM
  (2016) Vulkan with a DualSense (gyro, gate, F10 panel, checkpoint loads); Cronos (no regression).
- 2026-10-19 **Settings panel (F10) in OpenGL games: works in DOOM (2016)** (`DOOMx64.exe`, `r_renderAPI "0"`; user-confirmed, also Vulkan re-tested). winmm.dll
  (`src/core/panel_gl.cpp`) import-hooks `gdi32.dll!SwapBuffers` (DOOM imports no `wglSwapBuffers`) and `opengl32.dll!wglSwapBuffers`; `WindowFromDC` gives the window.
  gyro4all.dll (`src/panel/panel_gl.cpp`, panel ABI 3: `g4a_api::gl_present(hdc)`) draws with ImGui's OpenGL 3 backend (own imgl3w loader) in the game's current context
  before the swap, setting/restoring draw framebuffer 0, `GL_BACK`, unpack buffer/skips, colour mask, `GL_FRAMEBUFFER_SRGB`, rasterizer discard, logic op, alpha-to-coverage,
  clip distances; every GL call under SEH (a fault turns the panel off); a context change shuts the backend down in the old context (or a throwaway one). Two input bugs (also
  in Vulkan): (1) clicks did nothing (DOOM reads the mouse through DirectInput; its window gets no `WM_*BUTTON*`): the panel polls the buttons (`GetAsyncKeyState`) every
  frame while open and the game window is foreground; (2) the panel's clicks/motion reached the game behind it: `dinputpad.cpp` now tracks the game's DirectInput mouse and
  keyboard, and while the panel captures them `GetDeviceState` returns zeros and `GetDeviceData` keeps only releases. No sRGB handling (as Vulkan).
- 2026-10-19 **DOOM Eternal (id Tech 7): native gyro through the idTech module** (Steam build 25216728, `DOOMEternalx64vk.exe`; no packer/Denuvo strings). Type info parses
  the same layout (6927 classes); `idPlayer.physicsObjHavok` 0x8a50 (`idHavokPhysics_Player`: `viewAngles` 0x3f10, `current` 0x3f28, `currentGameTime` 0x4298 int64),
  `playerPState_t.deltaViewAngles` 0x80, `idPlayer.inhibitFlags` 0x87fc. No `idGameLocal` class (`idGameSystemLocal` `state` 0x44, `mapInstance` 0x50); the DllMain thread pumps,
  no launcher. The gyro added to `current.deltaViewAngles` turns the camera and holds (user-confirmed). Gate: paused while the player's `currentGameTime` hasn't changed for 60 ms
  (a 60 Hz tick changes it every 16.7 ms; `view_angles` reports nothing after 20 ms without a tick; both on the performance counter since GetTickCount64 moves in ~15.6 ms
  steps); no gameplay view while `inhibitFlags` != 0 (0x1f87f at spawn) and in a new player's first 2 s of advancing game time (the game undid writes 0.05-1.2 s after its
  time started). The stick fallback had started as the pause/map opened with the earlier 150 ms threshold. Tested 5 min: 9 pauses/maps and 3 spawns, gyro on 99% of frames, ~84 us
  per frame, one 0.3 s fallback after leaving a pause. The Vulkan F10 panel works (format 64).
- 2026-10-19 **DOOM: The Dark Ages (id Tech 8): native gyro works** (Steam 3017860, build 25755602, `DOOMTheDarkAges.exe` ~130 MB, `.bind` = SteamStub; ReShade as `dxgi.dll`;
  user-confirmed: DualSense, Steam Input off, frame generation on and off). Type info: `classVariableInfo_t` stride 0x58, `classTypeInfo_t {name, superName, hash, size, 0,
  variables, ...}` 0x58 apart: 9969 classes (`typeinfo.py` and the module try both layouts and keep the one finding more). `idPlayer : idActorPlayer` (0x3a1a0); physics behind a
  pointer `idPlayer.idPlayerPhysicsInfo` 0x2df8 -> (0xa68): `viewAngles` 0x1f0, own `deltaViewAngles` 0x1fc, `current` 0x208 (`playerPState_t` 0xf8, `deltaViewAngles` 0xa4),
  `currentGameTime` 0x5f8, `command` 0x160 (`idUserCmd.angles` 0x1c `short[3]`); no `inhibitFlags` on the player. Detection marker `base\common.resources`. View model:
  `viewAngles = command.angles + current.deltaViewAngles` (mod 360) as in 6/7. `idTechLauncher.exe` (id's Electron mod launcher in the folder) loaded the proxy first and
  kept the session from the game: new `Engine::is_launcher(exe)`. The game reads the DualSense itself (HID.DLL): no XInput. **Limitation:** during some animations (some
  weapons' reloads, spawning) the game recomputes `current.deltaViewAngles` every tick and the gyro's writes are lost there (the mouse still works via the command). **Dead
  end:** holding the gyro 0.5 s whenever the delta changed (98 holds in a row), then whenever a write was undone; kept: no hold (gyro simply has no effect during such an
  animation). Not tried: the gyro as mouse input, or `idUsercmdGenLocal`. Gate: `currentGameTime` frozen = paused, first 2 s of a new player. **F10 panel not working yet:** the
  game presents through Streamline's `streamline\production\sl.interposer.dll` (229 Vulkan exports): no present reaches the import hooks (`renderer not ready`); next: hook the
  interposer's Vulkan exports when it loads (as RE Requiem's DXGI factory).
- 2026-10-19 **DOOM: The Dark Ages: F10 panel works through Streamline's Vulkan interposer** (user-confirmed with frame generation on and off, toggled in game
  without freezes). `src/core/panel_vk.cpp` hooks two paths with the same code (templated on the path): the exe's `vulkan-1.dll` imports and `sl.interposer.dll`'s
  exports inline (MinHook) as soon as it loads (`hooks::watch_dll`, the loader notification `overlay.cpp` also uses for Streamline's DXGI factory): `vkCreateInstance`,
  `vkCreateDevice`, `vkDestroyDevice`, `vkGetDeviceQueue`/`2`, `vkCreateWin32SurfaceKHR`, `vkCreate`/`DestroySwapchainKHR`, `vkGetSwapchainImagesKHR`, `vkQueuePresentKHR`,
  `vkGetInstance`/`DeviceProcAddr`. Each hook calls its own path's original; a hooked call made inside another on the same thread is passed through (`thread_local` depth),
  so the panel draws once per present. Log findings: instance, device, first swapchain and its first presents go through `vulkan-1.dll`; ~1 s later the game makes a new
  swapchain through the interposer and presents only there (why only the first presents reached the import hooks before); the interposer's `vkGetInstanceProcAddr(
  "vkCreateWin32SurfaceKHR")` returns its own function so the surface isn't seen (window from the main-window fallback, right). gyro4all.dll: no device-wide wait inside
  a present any more (own fences only; frames rebuilt when the swapchain's images change under the same handle).
  - **Open bug (input), not reproduced:** with the cursor hidden (gameplay, game raw-input mouse flags 0x230 `RIDEV_NOLEGACY | RIDEV_CAPTUREMOUSE`) neither mouse nor d-pad
    navigated the panel in one session; a diagnostic build in a second session worked everywhere (14 openings). gyro4all.dll now logs the panel's input state 1 s and 3 s into
    each opening (`input +1000ms: ...`). Not retested: DOOM 2016/Eternal (Vulkan without Streamline), RE Requiem.
- 2026-10-19 **Wolfenstein: The New Order (id Tech 5, PC Game Pass 1.14.1.0 and GOG): works.** `GameLaunchHelper.exe` (the Xbox app's generic launcher in every PC Game Pass
  folder) started `WolfNewOrder_x64.exe` and kept the session (no `CreateProcess` hook saw it): it never takes the session now (`dllmain.cpp attach`, before the mutex).
  `WolfNewOrder_x64.exe` can't be read from disk (Game Pass encryption). The game pumps `PeekMessageA` on two non-DllMain threads (`+0x33117B`, `+0x3310C7`); the idTech
  module detects id Tech 5 (`base\master.index` + `base\chunk0.resources`) for the pump-thread adoption, and its scan thread stops after the type info/RTTI log when the
  player's view fields aren't found. id Tech 5 has id's type info (3328 classes, id Tech 6/7 table layout) but none of DOOM's field names; RTTI vtables `idGameLocal` +0xF2FEB0,
  `idPlayer` +0xF512B0, `idPhysics_Player` +0xCEA108. OpenGL panel ready, DualSense shown as XInput (not a Steam game). F10 is only read while the game's process owns the
  foreground window (explorer's XAML window was in front for a while).
  - Live memory: physics via `idPlayer+0x310` (separate allocation); view angles physics+0x488 (copies +0x3584, +0x3590); writing them is undone in 50-100 ms. **WriteWatch**
    showed physics+0x48c written ~62/s by `exe+0x4119CB` in `exe+0x411930` = `idPhysics_Player::SetPlayerInput(cmd, oldCmd, viewAngles)`, and physics+0x3588 by
    `exe+0x60D1A8` in `exe+0x60D130` = `SetViewAngles(angles)` (`delta[i] = angles[i] - SHORT2ANGLE(cmd.angles[i])` at +0x13c, `viewAngles` +0x148, command angles as shorts at +0x60,
    scale 360/65536). **View = SHORT2ANGLE(cmd.angles) + deltaViewAngles**, delta at **physics+0x3578**. A +20 write held and turned the view on foot (~20 degrees, screenshots)
    but not in seated/scripted scenes (the plane cockpit); the delta is set per scene.
  - **Plane turret: the gun follows the input angles, not viewAngles.** Writes to deltaViewAngles held in memory but the screen didn't turn; no game code reads the player's view
    there. The input generator's accumulated floats at **exe+0x1c1cb40** (pitch, yaw, roll; id senses) turn into the command's shorts every tick; the gun turns ~0.4x the command's
    change and stops at its limits, while viewAngles goes 1:1. Writes to the input angles at the turret turned the scene (-60 -> ~24 degrees right). On foot the view follows the
    input angles 1:1. **Change (idTech, id Tech 5): the gyro is added to the input angles**, `view_angles` reports them, the build check compares them with the command (log `id Tech 5
    check, view yaw -102.507 = command 47.763 + delta -150.270: ok`). The stick-only mode, its INI settings, a Turret class check and a "hold the view near the camera" attempt were
    tried and reverted. **User-confirmed on foot and at the plane turret.** Automated tests that focus the game while nobody plays got the player killed at the turret (user-driven
    runs only).
  - **GOG build** (unencrypted, Galaxy64.dll; idPlayer vtable exe+0x10297D8, idPhysics_Player exe+0xE87B58): same layout, but not the input angles at exe+0x1c1cb40 (a value
    search found copies only). In the Game Pass dump the input angles are **idUsercmdGenLocal+0x10** (the one static object with that RTTI vtable, exe+0x1c1cb30, vtable
    exe+0xc90538), same as Wolfenstein II: the id Tech 5 path finds the generator that way (any build or store), falling back to the Game Pass address, then the value search.
    **Works in the GOG build** (user-confirmed; `idUsercmdGenLocal WolfNewOrder_x64.exe+0x1CD5110: input angles at +0x1CD5120`).

- 2026-10-19 **Stick camera (`StickCamera=1`, core): the right stick turns the camera in degrees, past the game's capped stick speed, without mouse emulation.** Some games cap
  the right stick's turn rate; Steam Input's "joystick as mouse" gets past it but the game then switches prompts/UI. Options weighed: mouse emulation (rejected: UI switch),
  rescaling the stick (can't pass 100%), raising the game's own limit (per game), additive boost (idea); **full replacement chosen**: the game reads a centred right stick and Gyro4All
  writes the stick's turn with the gyro's (`Engine::apply`).
  - `src/core/stick_camera.hpp/.cpp` (`StickCamera`, no game memory, unit-tested): radial deadzone, the rest rescaled to 0..1 and raised to `StickCurve`, direction kept; edge
    acceleration from `StickSpeed` to `StickEdgeSpeed` over `StickEdgeRamp` ms while past `StickEdge`; frame time from `SDL_GetTicksNS` capped at 0.1 s. Settings: `StickCamera=0`,
    `StickSpeed=360`, `StickSpeedPitch=200`, `StickDeadzone=10`, `StickCurve=2.0`, `StickEdge=90`, `StickEdgeSpeed=720`, `StickEdgeRamp=400`, `StickInvertY=0` (the `Stick*` values reload
    on save; `StickCamera` at start). Hiding the stick: `xinput::frame(..., suppress_right)` zeroes `sThumbRX/RY` of the shown controller; `nativepad::frame(pad, suppress)` centres the
    stick bytes in the game's own PlayStation reports once their layout was checked against SDL (armed by `NativeFlickStick || StickCamera`). R3 still reaches the game. Steam Input and
    real Xbox controllers: not hidden, so off there (`stick camera: unavailable: ...`). Gate: gameplay view, no cursor, focus, no pause, no panel, no `hold_gyro`; off while GyroLib's
    flick stick uses the right stick (flick keeps priority) and while the stick fallback runs. Lost by design: the game's aim assist, slowdown and invert-Y (`StickInvertY`); a right-stick
    weapon wheel needs `StickCamera=0` or `StickCameraPassButtons` (comma-separated buttons held over 200 ms give the stick back to the game; user request for TNO's R1 weapon wheel).
    Note: `applied pitch` reached ~-395 deg in TNO (its input angles have no pitch limit, so pushing past the view's limit stores turn to undo; affects the gyro too).
  - **First test, TNO:** worked (no UI change), but after ~2 min the stick fallback started because it judged the stick camera's writes (~40 deg/s pitch against the pitch limit) and
    gave that turn back through the game's stick: the camera ran away ~10 s. Fixed: the fallback gets only the gyro's turn; the stick camera's turn counts as the player's stick.
    A `StickFallback=0` switch was added then removed (user: the fallback has to follow the gyro in every game).
- 2026-10-19 **Stick fallback: five closed-loop TNO tries (all dead ends), then an open-loop learner.**
  - Closed loop (`stick_fallback.cpp` rewritten to learn the game's response per axis at 9 deflection points, kept monotonic, steady deflections only, with a sense check). Failures in order:
    (1) learnt the minimum speed (id Tech's stick accelerates while held) and overshot; (2) `sense flipped` spurious on both axes because TNO's stick reaches the camera late and smoothed;
    (3) a pitch limit taught a slow curve and the owed turn pushed back; an inverted vertical axis can't be caught by "held deflection"; (4) the "turns nothing" give-up fired at the pitch
    limit (fix: skip blocked/limit pitch frames); (5) lagged-correlation sense check read lags longer than its window, or the loop's own oscillation, as an inverted axis. Replaced by a
    runaway check (>4 deg owed, deflection >0.3 toward it, camera moving away for 30 frames >8 deg flips the sense). **Dead end: any sense check that correlates deflection and turn inside
    the closed loop.** Also dead: subtracting the turn still "in flight" (Smith-predictor style) made every case worse. Final closed-loop parameters (catch-up 0.35 s, at most +90 deg/s, owed
    leak 0.99) were never confirmed in game.
  - **Open loop (current, `stick_fallback.cpp` + new `stick_response.cpp`):** the deflection comes from the gyro's speed alone (a still gyro is a centred stick). The game's stick model is
    identified online from what the camera does with the deflection given: speed = top speed per axis (signed: inverted look) x shape, `lag` frames late; shapes on a grid (axial/radial x
    dead zone 0..0.35 step 0.025 x curve 1..3 step 0.25), lags 0..10 frames; per candidate a least-squares fit of the camera's turn over 8-frame windows (cumulative sums), weighted by relative
    error and a steady deflection; sums fade with a 20 s half-life; smallest residual wins (3% margin to switch). Used once there are 90 windows of clear deflection and the model explains
    >= 50% of the camera's motion; an axis with too little data keeps the prior's speed scaled like the other. Left out: the player's stick (and 12 frames after), frames with a direct write,
    jumps over 30 degrees, an axis stopped at a limit (found by position). Before learning: the model saved for the game (`StickFallbackLearned=` in the profile, written when it changes, at most
    every 10 s and when the fallback stops), else radial dead zone 0.2, curve 1.5, 160/110 deg/s. Turns under the smallest deflection past the dead zone go out as pulses; at most 2 degrees of
    the gyro's turn wait. Probe verdict: the stick's own turn in that frame is taken as last frame's. Removed: the `StickFallbackYawSpeed/...` settings of a fixed open loop (tested in TNO: its
    defaults, linear 180 deg/s, were far from TNO's curved ~85 deg/s stick). Simulations (`tests/profile_tests.cpp`): camera/gyro speed ratio 0.96-1.11 across linear, UE-like, radial with lag and
    smoothing, noise and recoil kicks, id Tech-like acceleration, uneven 144 FPS; inverted pitch learnt as such; a still gyro centres the stick. 503 checks; ~9 us per frame. `MotionTrace=1` with
    `StickFallbackTest=1` adds `K,x,y,yaw,pitch,used` lines.
  - **TNO test of the learner: the game didn't take the fallback's stick changes.** Camera ran away at TNO's full-stick speed (~120 deg/s pitch) with our stick at 0, and stood still with our
    stick at +-0.7/+-1. Cause: our XInput slot's `dwPacketNumber` only changed with the physical pad's state and id Tech 5 skips a state whose packet number didn't change (it kept the last
    deflection it had taken); the earlier closed-loop tests had the same hidden problem. Fix (`xinput.cpp`): a changed fallback deflection bumps the packet number (like the long-press masks,
    `g_mask_changes`, now also added to our slot's packets). The learner had learnt from that bad data and saved `radial,0.350,1.00,7.0,-5.0,0`, which drove the next session's runaway (a wrong
    sense makes the player tilt against the camera). Guards: a top speed under 20 deg/s is not a stick (model rejected); a model is saved only when it explains >= 70% of the camera's motion
    from 300 windows of clear deflection. 505 checks.
- 2026-10-19 **Wolfenstein II: The New Colossus (id Tech 6, MachineGames; Game Pass 1.5.0.0): native gyro works.** `NewColossus_x64vk.exe` (Vulkan only) can't be read from disk; no anti-cheat;
  the Switch port has native gyro, PC has none. Saves backed up. `engine: idTech (detected)` (by `gameresources.resources`); no scene at first: type info parses (5895 classes) but as in TNO only
  helper structs carry fields; `idPlayer`, `idGameLocal` and the player physics have no class entry. RTTI: `idPlayer` exe+0x29F7858, `idGameLocal` exe+0x2A227B8, **`idHavokPhysics_Player`
  exe+0x2704268** (no `idPhysics_Player`; Havok as in id Tech 7), `idUsercmdGenLocal` exe+0x27837F8 (one static instance at **exe+0x3DB7980**). No gyro strings; input cvars `in_joystick`,
  `in_invertLook`, `in_anglespeedkey`. The Havok physics is embedded in the player at +0xeb68. Turn diffs found player+0xd6ec as a yaw candidate; the `mg6` layout wrote there and every write
  was undone; **WriteWatch** showed it is one element of a world transform of something attached to the player (4x4 matrix multiply at `exe+0x126AEA0`): dead end. A 15 s 4 Hz recording
  found the source as in TNO: **`idUsercmdGenLocal`+0x10 = pitch, +0x14 = yaw** (accumulated, unwrapped), and the view in the Havok physics at **physics+0xff8** (= input angles + a constant
  delta). Live write test: input yaw +30 -> view turned ~30 degrees left and held; pitch +15 looked down. **`mg6`: the gyro is added to the input angles at exe+0x3DB7990** (checked at
  start: the qword at exe+0x3DB7980 must be idUsercmdGenLocal's vtable); `view_angles` reads them. **User on foot: native gyro, no stick fallback, applied yaw up to a full turn in 10 s;** a
  player change (load) was picked up 2 s later. Pause menu/cutscenes/wheels not gated (only focus). New WriteWatch name `player`. Saves backed up (`wolf2-saves-pre-gyro4all`).
  - **Tools** (`tools/idTech/`, research only; README section 2 has the route): `dumpimage.py` (read-only dump of the running decrypted exe), `livemem.py` (RTTI vtables, heap/static
    instances, `turn` snapshots; shared reader), `turndiff.py`, `record.py` (4 Hz spans), `analyse.py` (numpy), `series.py`, `disasm.py` (capstone, from `.pdata`), `poke.py` (the live write test;
    the only one that writes memory).
- 2026-10-20 **Build: Gyro4All 1.5.0** (user's version), `Gyro4All-v1.5.0.zip` (505 checks). Since 1.4.0: the stick camera and reworked open-loop stick fallback (XInput packet-number fix), the
  idTech module's MachineGames id Tech 6 path (Wolfenstein II), the `player` WriteWatch name, `Gyro4All.ini` template spacing.
- 2026-10-20 **Indiana Jones and the Great Circle (MachineGames' id Tech 7 fork; PC Game Pass 1.16.1.0, build `20260527-113405-151882`): native gyro works.** `TheGreatCircle.exe` (Vulkan through
  Streamline) can't be read from disk; no anti-cheat/Denuvo; community route only Lyall's GreatCircleFix. Saves backed up. First run as `winmm.dll`: loads, game thread adopted (`PeekMessageW` from
  `exe+0xE6DD39`), Vulkan swapchain captured; the game also reads the DualSense itself over HID. **`engine: none detected`**: resources are `base\gameresources_pc.resources` (+ `_patch1/2`),
  `meta_pc.resources`, `*.streamdb`; this is now a third idTech marker. Type info from a read-only image dump: id Tech 6/7 layout, 8951 classes but an entity-component game: **no `idPlayer`,
  `idGameLocal`, `idHavokPhysics_Player`, `idPhysics_Player`, `playerPState_t`, `usercmd_t`** in type info or RTTI; RTTI has **`idUsercmdGenLocal`**/`idUsercmdGen` and player jobs. Components with fields:
  `idUserViewAnglesComponent` (0x50; `minViewAngles` 0x0, `maxViewAngles` 0xc, `forcedViewAngles` 0x28, `viewAngles` 0x40), `idActorControllerComponent` (`lookAngles` 0x450),
  `idLocalPlayerComponent` (singleton 0x90), `idPlayingFPSCameraComponent`, `idRigEntityComponent` (`viewAnglesDelta` 0xab4); instances have no vtable (pools). The PC exe keeps the consoles'
  motion aim (`g_setting_motion_aim`, `joy_sixAxisSensitivity`, `joy_sixAxisAimMultiplier`, `joy_sixAxisInvertX/Y`, Switch 2 Joy-Con `joy_mouseSensor*`); untested whether the PC input path feeds
  it from the DualSense.
  - **View source found, as in Wolfenstein II:** `idUsercmdGenLocal` vtable exe+0x35FF948, **one static instance at exe+0x64A9A20**; **+0x9a8 = pitch, +0x9ac = yaw** (accumulated, unwrapped;
    +0x9b4/+0x9b8 per-frame stick rates). Live write (`poke.py exe+64aa3c8 1:30 0:-15`): yaw +30 / pitch -15 held; user-confirmed. Module `Layout::mg7`: chosen when the type info has no
    idPlayer, the RTTI has neither `idPlayer` nor `idHavokPhysics_Player` and has `idUsercmdGenLocal`; the generator is the single qword equal to its vtable in `.data`; the gyro is added at +0x9a8
    (pitch down, yaw left positive); the generator stands in for the player (`find_player`, target `idUsercmdGenLocal`; WriteWatch `player`). **User on foot: works ("perfecto").** Cutscenes: the game
    lets the player look around a little through the same input angles, so no cutscene gate (dead ends looking for one: generator +0x1570 is a sequence counter; a `.data` diff left 166k
    differing dwords; `idCutscenePlaybackComponent.isPlayingCutscene` +0xac never found). Pause menu, journal and map fine with only the focus gate. Other singletons for a later gate:
    `idPauseGameComponent` (`requestPauseCount` +0x10), `idUIMidnightInfoComponent.isRunning`. GAMES.md row added.
- 2026-10-20 **idTech: no store-specific exe addresses** (the three MachineGames/id Tech 5 games were found in Game Pass builds). Detection (marker files, type info, RTTI) was
  store-independent; exe offsets were not. **Wolfenstein II (`mg6`)**: input generator = the single qword in `.data` equal to `idUsercmdGenLocal`'s RTTI vtable, angles at +0x10; the Havok
  physics offset (+0xeb68) is tried first, else searched in the player's first 0x20000 bytes (`idHavokPhysics_Player at idPlayer+0x... (not +0xeb68)`); the gyro no longer needs it to write.
  **TNO (id Tech 5)**: Game Pass input angles exe+0x1C1CB40 tried first; when the check finds the player's structure right (view = command + delta) but the input angles wrong, the scan searches
  `.data` for the single float triple equal to the command's angles (SHORT2ANGLE, within 0.01, command yaw away from 0); the player offsets (idPlayer+0x310, physics +0x488/+0x43c/+0x343c,
  state +0x13c/+0x60) are still Game Pass's: a different build logs MISMATCH and the gyro stays off. **Indiana Jones (`mg7`)**: by vtable (`single_static`, shared lookup). **Sections**:
  `Image::load` took `.text/.rdata/.data` by name only; a DRM wrapper with renamed sections (Denuvo, as in Dead Space) left no scene: a missing section is now the largest of its kind.
  Other engines reviewed (RE, Frostbite, Unreal): no exe addresses in code. **Profile names were store-specific:** Game Pass builds run `<Project>-WinGDK-Shipping.exe` and never found the
  `-Win64-` profiles: new `Engine::profile_aliases` (Unreal: -Win64- <-> -WinGDK-) and `settings::use_profile_alias` (log `settings: no profiles\<stem>.ini; using <alias>.ini`); the probe still
  writes under the exe's own stem; games renamed per store (Epic's `IndianaEpicGameStore-Win64-Shipping`) need their own profile. 505 checks; not tested in game.
- 2026-10-19 **TNO with the packet-number fix: works, user-verified "acceptable"** (DualSense as XInput, `StickFallbackTest=1`, default model): learnt within 3 s; over two forced minutes it settled
  on `axial, dead zone 0.00, curve 2.75-3.00, yaw ~160-255, pitch ~95-110 deg/s, 0 frames late`, explaining 77-95% of the camera's motion (yaw creeps up: id Tech's acceleration while held). No drift.
- 2026-10-21 **Battlefield 4 (EA app build 179547, game 1.8.2.48475): first loading test.** Frostbite 3, DX11 (or Mantle), `bf4.exe` encrypted on disk (EA/Origin OOA: entropy 8.00, `.ooa` section; only
  static import `Core/Activation64.dll`), no Denuvo. **PunkBuster** installed: campaign only, remove the proxy before multiplayer. Loads as `winmm.dll` even with RivaTuner running (unlike Dead Space):
  `engine: Frostbite (detected)`, all inline hooks `MH_OK`. Input: the game opens the DualSense (054C:0CE6) over HID through dinput8 and reads it with DirectInput8 `GetDeviceState` (DIJOYSTATE2); the
  first read comes from **`IGO64.dll+0x42E6A`** (EA app in-game overlay). **Freeze with GyroLib's panel** (and later with the XInput watcher polling real XInput from its own thread): ~8-10 threads spin on
  one lock at `IGO64.dll+0x64054` (Present thread +0x1F5E4, IGO's own thread +0x18EB2), including Gyro4All's frame thread (through SDL's message pump) and the watcher (through `xinput1_4`). With the panel
  off in `gyrolib.ini` the game runs; **with the overlay turned off in the EA app the game and the panel run.**
  - **Frostbite 2013 type layout** (`fb_types.cpp`; verified: `DataContainer TypeInfo at bf4.exe+0x2BFDFA0`, 10210 types in ~50 ms): TypeInfo +0 info data, +8 next TypeInfo (one single-linked list), +0x10 u16 runtime
    id + u16 flags; classes +0x18 parent, +0x20 default instance, +0x28 class id, +0x30 first derived, +0x38 next sibling. Info data +0 name, +8 u16 flags (kind = flags>>4 & 0x1F), +0xA u16 size, +0x10 module
    record, +0x18 alignment, +0x1A field count; classes +0x20 parent, +0x28 create function, +0x30 fields; structs +0x28 fields; enums +0x20 values; arrays +0x20 element. Fields 0x18 bytes: name, u16 flags,
    u16 offset, u32 pad, type. The old reader failed because array types have an **empty name** (shared "\0") and the list's head (`WebBrowserSettings` exe+0x2C92D20) is newer than DataContainer (only 3765 of
    10210 types follow it). Reader: names may be empty; the layout is picked on DataContainer (2013 first by shape, then 2021); newer types are found backwards in one pass (every image qword pointing into the
    image, sorted; a TypeInfo whose +8 is known is added). Arrays named `<element>-Array`. Only data classes carry fields; runtime classes (`Soldier::ClientSoldierEntity`, 0x750) only size and parent.
    Camera-related types: `SoldierAimingSimulationData`, `SoldierAimAssistData`, `AimingComponentData`, `ClientAimingConstraintsEntity`. Dead Space not retested.
  - **XInput on protected exes** (`xinput.cpp`): translation used to be off for every inline-hook exe. Now `xinput9_1_0.dll` (loaded first) and `xinput1_3.dll` exports are hooked inline; `xinput1_4.dll` was left
    to GyroLib's SDL (changed 2026-10-22). BF4 imports `XInputGetState/GetCapabilities` from `XINPUT9_1_0.dll` (slots exe+0x1B413E0/+0x1B413D8). `WM_DEVICECHANGE` posted to 0 windows on Frostbite (the frame runs on
    Gyro4All's own thread): now this thread's windows, else every visible top-level window of the process. `profiles/bf4.ini`: `XInput=1`.
  - **Why the game never polled the translated pad:** BF4 creates its XInput devices from **DirectInput enumeration**: the enum callback exe+0x946690 calls exe+0x94A090(&guidProduct) = Microsoft's WMI
    `IsXInputDevice` sample (`Win32_PNPEntity`, "IG_" + VID/PID vs Data1); true -> an XInput device object (ctor exe+0x943BD0, vtable exe+0x1D413E0; update exe+0x94C2B0: `XInputGetCapabilities` while `[this+0x14]`
    is 0, then `XInputGetState`); false -> a DirectInput joystick. **Fix, user-verified** (`fb_xinput.cpp`, `dinputpad::on_create`, `xinput::listed_as_xinput`): from the game's first `DirectInput8Create`,
    the XInputGetCapabilities import slot -> its `jmp` thunk -> the 3 functions calling it -> their direct callers -> in the enum callback `call <check>` followed within 16 bytes by `test al,al; je` before the
    constructor's call: `IsXInputDevice at bf4.exe+0x94A090 hooked` in ~150 ms, answering true for Sony and Nintendo controllers (Data1 = MAKELONG(VID,PID)). The constructor asks `XInputGetCapabilities` once and
    never retries, so `listed_as_xinput` waits up to 1 s for the frame thread to show the controller and a listed controller skips auto mode's native signs. Moving, looking and buttons work in menus and game
    (Xbox prompts in the main menu, keyboard prompts in game: the game's own PC behaviour).
  - **Looking for the camera:** external read-only scans (`tools/frostbite/fbmem.py` takes `FB_EXE=`): the game keeps (yaw, pitch) pairs in radians copied into ~20 object kinds; every copy was rewritten within a
    frame except the yaw at +0x130 of an object with vtable exe+0x1E60780 (not reflected), which turned the camera 20 deg once but is **not stored state** (an outside write only counts when it lands in the
    frame's window, 1 in ~50). Pitch +0x134 isn't a source. **WriteWatch** on the per-frame yaw found the **soldier's aim update `exe+0xFBA340(aim, out_delta, input)`**: input `[r8+0xC]`/`[r8+0x10]` = look
    input (clamped to a unit circle) times a speed and frame time; current angles **`aim+0x14` (yaw) / `aim+0x18` (pitch)** radians (yaw wrapped by `exe+0xFAFFD0`, pitch clamped by `exe+0xFAFF40`); writes the
    target `aim+0x60/+0x64` (time +0x68) and **returns the frame's turn as a delta** at `[rdx]`/`[rdx+4]`. Called directly from `exe+0xFA6BFF` in `exe+0xFA69C0` with `aim = [rbx+0x10]`. Outside writes to aim+0x14
    turned the camera ~1 in 6 (race with the update); the gyro must go in from inside the update.
  - **Real gyro, user-verified "now it is good"** (`bf4_camera.cpp`, `sync_gyro_frame` in `fb_engine.cpp`, `xinput::right_stick_pushed`): inline hook on the aim update, found by its first 29 bytes and the target
    stores at +0x1E9; the player's record is the one whose look input moves while the XInput right stick is pushed (the gyro starts after one stick move). Where the turn goes (three tries): (1) into stored angles
    before the update: a quarter of the turn, judder (the 30 Hz tick `exe+0xFB9610` copies the target over the stored angles at exe+0xFB9943 when the +0x188 flag is set); (2) into both pairs: full turn but unstable
    (the update returns new - stored angles as the view offset, both moving cancelled in it); (3) **after the update, into the returned delta and the target**, stored angles left to the tick (flag off: into the
    stored angles before): smooth. Signs: the gyro's own go straight in (the opposite was inverted on both axes, although the camera transform had suggested otherwise; not resolved). Timing: the frame ran after
    each Present on its own thread but the aim update on a job thread; `sync_gyro_frame`: the player's aim update wakes the frame thread and waits (at most 4 ms) for a frame started after the request (0 misses in
    play, ~290 frames/s). Panel back on with the EA overlay off. Vehicles not tested.
- 2026-10-21 **Titanfall 2: Source module** (EA app v2.0.11.0, binaries 2017-12-05, last PC patch; plan in `games/Titanfall2/`; user-verified). `Titanfall2.exe` is an EA/Origin OOA stub loading
  `bin\x64_retail\launcher.dll`; the game DLLs are plain (`engine.dll` imports `PeekMessageW`, `WINMM.dll`; `inputsystem.dll` loads `XInput1_3.dll` at run time); no anti-cheat files; multiplayer out of scope.
  `src/engines/source/`: detection `r2\gameinfo.txt` + `bin\x64_retail\engine.dll`, inline hooks, `sees_menus` false. **The proxy must go in `bin\x64_retail\`, not next to the exe** (`launcher.dll` loads the engine
  DLLs by full path with `LoadLibraryExA(path, 0, LOAD_WITH_ALTERED_SEARCH_PATH)`, so their imports are searched there then System32, never in the exe's folder); Gyro4All's folder is `bin\x64_retail\Gyro4All\`;
  `deploy-gyro4all.sh` takes `EXE=` (`EXE=Titanfall2.exe bash tools/deploy-gyro4all.sh "<game>/bin/x64_retail"`). Core: inline mode preloads `xinput1_3.dll`.
  - `CreateInterface("VEngineClient013")` -> `engine.dll+0x763B78`, vtable engine+0x5C9DB8: slot 63 = **GetViewAngles** (engine+0x510F0), slot 64 = **SetViewAngles** (engine+0x51150: rejects NaN/inf, normalizes);
    local client via engine+0x78210(slot) (-1 = active; clients at engine+0x7A64C0, stride 0x1B638); angles floats in degrees, Source senses, pitch -50..+75, roll 0. **Pause**: client+0x160 (byte) 0 in play, 1 in
    the pause menu (the only flag that followed 10+ user pauses). `engine.dll`'s `.data` is 0x145279C0 bytes in memory (stream, don't dump).
  - **SetViewAngles from the frame doesn't stay** (world angles are rebuilt every frame from the player's local angles; only the mouse step feeds a change back): diagnostic hook callers per frame: client.dll
    +0x250224, +0x2553AC (CreateMove), +0x256205, +0x256F13 and **+0x24F90C** (client+0x24F7A6: GetViewAngles, world-to-local client+0x2CBBC0, + the mouse's delta, local-to-world 0x2CB9A0, then SetViewAngles).
    Fix: SetViewAngles hooked (MinHook); `apply` accumulates the turn and the hook adds it to the angles the mouse step's call (return address client+0x24F90C, checked by `FF 90 00 02 00 00`) sets; dropped after 100 ms
    without a step call (the core's frame runs several times per game frame); `view_angles` includes the pending turn; gameplay view requires a mouse step in the last 100 ms. **User-verified: "gira entero y las
    direcciones son correctas"** (DualSense shown as XInput; mouse step took the gyro on 1438 of 1439 calls in 10 s at ~144 fps, frame cost ~45 us). Not checked: titan cockpit, wallrunning, cutscenes.
  - **Core: auto XInput no longer hides a DualSense the game closed unread, whatever opened it:** TF2's dinput8.dll enumeration opens the pad 8 times and never reads; the last of `xinput::frame`'s three hiding
    branches (the game opening the HID device) didn't skip `dualsense_ignored()`/`rejected`; now it does (shown ~5 s after start). `profiles/Titanfall2.ini` no longer sets `XInput=2`; RE7/RE8 keep theirs. User-tested
    with `XInput=1`: shown 4.7 s later, the game reads its sticks, the gyro turns the view.
- 2026-10-21 **Build: Gyro4All 1.6.0** (user's version), `Gyro4All-v1.6.0.zip`. Since 1.5.0: the Source module (Titanfall 2), `profiles/Titanfall2.ini`, inline mode preloads `xinput1_3.dll`, auto XInput fix for a
  DualSense closed unread after a DirectInput enumeration, `deploy-gyro4all.sh` `EXE=`.
- 2026-10-21 **Battlefield Hardline (EA app, Game Pass; build 612926): the BF4 route, real gyro on foot** (user-verified, DualSense). Origin OOA protection like BF4 (inline hooks); settings in `Documents\BFH`. Type
  reader 2013 layout unchanged (DataContainer `bfh.exe+0x2C38760`, 12326 types). The same soldier aim update at `bfh.exe+0x4388620`, same offsets; BF4's pattern missed it twice (`mov r11,rsp` is `49 89 E3`, target
  stores use other registers and store pitch first at +0x265): `bf4_camera.cpp` (log name "Battlefield") takes either and checks the stores by shape (+0x60/+0x64 in either order, then +0x68, one base register, first 0x300
  bytes). In a car cutscene the update doesn't run and the gyro is off; after a cutscene the soldier gets a new aim record (the right stick has to move once). **Race:** the camera model's pattern scan and the XInput
  `"IG_"` scan (`scan_image` shared one static buffer) ran together and found 0 functions: scans now serialised by a mutex. **No XInput import at all** (resolved at run time): new fallback route in `fb_xinput.cpp`: wide
  `"IG_"` string -> `find_lea_refs` (fb_types) -> its function = the check (`bfh.exe+0x3CB9140`), hooked 250 ms after the types; the game lists 054C:0CE6 as XInput and polls. Buttons and gyro work in the campaign.
- 2026-10-22 **Ghostrunner** (UE 4.26.2) and **Ghostwire: Tokyo** (UE 4.27.2): user reports both work with the generic view. **Kena: Bridge of Spirits** (UE4, also ReShade + RenoDX and `KenaCore.dll`): no panel, no
  gyro: the first process exits ~70 ms after start while a second `Kena-Win64-Shipping.exe` (the real game) starts, found the mutex taken and stayed a plain proxy; the relaunch comes from `CODEX64.dll`'s own
  `CreateProcessW` import and the hooks were import-table hooks on game modules only. Fix: `dllmain.cpp` hooks `KERNELBASE!CreateProcessA/W` inline (MinHook), so a relaunch from any DLL hands the session over.
  Gyro works (DX12, generic view). **Ghostrunner 2** (UE 4.25+ FField, D3D11, Epic): generic view works; **false "camera ignores the gyro" notice at start** because the main menu possesses `BP_MenuPawn_C` (not a
  DefaultPawn) whose camera is fixed, and AutoProbe started in the menu. Fix (`ue_engine.cpp base_view`, `ue::is_a_like`): a pawn whose class chain has a name containing "MenuPawn" is "no gameplay view" (also Valor
  Mortis). GAMES.md updated.
- 2026-10-22 **Builds:** Gyro4All 1.6.1 (user's version): CreateProcessA/W hooked inline in KERNELBASE (Kena). Gyro4All 1.6.2 (user's version): "MenuPawn" menus count as no gameplay view (Ghostrunner 2, Valor Mortis).
- 2026-10-22 **Mass Effect Legendary Edition (ME1): crash loop at start, `.ooa` = protected exe, UE3 detection** (Steam, `MassEffect1.exe` 2.0.0.48602; plan in `games/MassEffectLE/`). The user also has LEBinkProxy
  (`bink2w64.dll`), `ASI\` with AutoTOCLE, ReShade (`dxgi.dll`) with the Luma addon. The exe is BioWare's UE3 fork packed by EA's activation wrapper (`.ooa`; imports only `Core/Activation64.dll`, `PhysXLoader64.dll`,
  `d3d11.dll`, `dxgi.dll`, with name tables); cooked packages in `BioGame\CookedPCConsole`; `um scan` says "Unknown native engine".
  - **The game hung at start** (`Gyro4All.log` stops after `engine: none detected`, a WER loop `ntdll.dll+0x1a12d`, 0xc0000005, keeping the session mutex): the `.ooa` stub's unpacked code calls `LoadLibraryExW` ->
    our `DllMain` -> `hooks::init` -> `patch_slots` -> **`strcmp` access violation**: import tables walked while the stub is still filling them, a name RVA outside the image; the fault inside DllMain then recurses
    (`__CxxFrameHandler4` -> `__vcrt_getptd` fails -> `abort`). Why import-table mode: the stub's small import table has name tables so `scan_imports` didn't see a protected exe (BF4/Hardline/TF2 only worked because
    their modules force `inline_hooks()`). Fix (`hooks.cpp`): an exe with an `.ooa` section is a protected exe (inline hooks, import tables untouched; log `imports: exe has an .ooa section`); every import walk checks
    each RVA against `SizeOfImage` (`in_image`).
  - New engine module **`Unreal3`** (`src/engines/unrealEngine3/`): detection only at first: a `<root>\<Game>\CookedPC*` folder two levels above the exe's folder, after Unreal in the detection order. The fix
    works: the game starts, `engine: Unreal3 (detected)`, PeekMessageW frame on the main thread (first call from `gameoverlayrenderer64.dll+0xB1E26`), D3D11 panel via `gyro4all.dll`, motion ~460 samples/s.
  - **XInput translation didn't reach the game:** the DualSense appears in DirectInput (054C:0CE6, 6 axes, 15 buttons), XInput auto showed it after 4 s, but the game never polled. The exe imports `XINPUT1_4.dll`
    (resolved table by the protector, not in the PE headers): `xinput1_4!XInputGetState` at **`MassEffect1.exe+0xF9DE58`**, `XInputSetState` `+0xF9DE60`, thunks `+0xDAE85A`/`+0xDAE860`; no `XInputGetCapabilities`. First
    fix: in inline mode xinput1_4's `GetState/SetState/GetCapabilities/Enable` hooked too (`hk14_*`, own originals; calls from gyrolib.dll/SDL, Gyro4All, gyro4all.dll or xinput9_1_0 pass through; nativepad's
    diagnostic hook on the same export removed since MinHook can't hook a function twice; also benefits BF4/Hardline/TF2). Still no poll: UE3's controller list (globals `+0x1B9B250` array of 0x1F4-byte entries,
    `+0x1B9B258` count; entry +0 IDirectInputDevice8, +8 type (3 = XInput), +0xC slot, +0x1E0 instance GUID, **+0x1F0 "connected"**; start-up `+0x98CF60` adds 4 XInput entries, the DirectInput enum callback
    `+0x989F40` adds an XInput entry for devices `+0x98E280` (WMI "IG_") calls XInput, other pads only with whitelisted caps, which the DualSense isn't) is polled by `FWindowsViewport` (vtable `+0x120E7B8`) slot 23
    `+0x9943D0` ProcessInput, gated on `GetFocus() == [this+0xC4]`, then `XInputGetState(slot)`; a failure clears the flag for good. After playing all four flags were 0: XInputGetState was called and failed for every
    slot, yet Gyro4All's hook never ran: the export's first `jmp` goes to a relay page whose target is **`gameoverlayrenderer64.dll`** (Steam hooked the export after Gyro4All and answers itself without calling the
    original). Import-table mode never has this problem. **Fix: `hooks::redirect_slots`** (one sweep of the exe's non-executable sections, readable pages only, for pointer slots holding given exports, repointed to Gyro4All
    and kept in `g_patched`/verify()); `xinput.cpp` in inline mode points the protector's xinput1_4 slots at `hk_imp14_*` (up to 5 passes; log `hooks: xinput1_4.dll!XInputGetState slot at MassEffect1.exe+0x... (the
    protector's import table) now points to Gyro4All`); real function = the export itself; a `thread_local` guard (`Inside`) lets nested XInput calls pass straight on. 661 checks; not tested at this point.
- 2026-10-22 **Mass Effect LE (ME1): XInput translation works** (user; DualSense; Steam overlay on): `hooks: xinput1_4.dll!XInputGetState slot at MassEffect1.exe+0xf9de58 (the protector's import
  table) now points to Gyro4All` (and SetState `+0xf9de60`), `the game polls XInputGetState` 7 s later; sticks and buttons work. The Steam overlay's hook answers XInputGetState without calling
  through even with Steam Input off for the game.
- 2026-10-22 **ME1: UE3 reflection and the camera** (read-only external reads, level BIOA_STA00, on foot). **GObjects** `MassEffect1.exe+0x1770670` (TArray<UObject*>, 183762 objects), by shape; matches
  ME3Tweaks' LE1-SDK, which also gives **GBioNamePools** `+0x16A2090` (array of chunk bases; chunk 0 `+0x1338FA0` static, chunk 1 heap; a copy of chunk 0's base at `+0x169A080` is a decoy). **FName** (LE1-SDK):
  `Offset:29` (bytes into the chunk), `Chunk:3`, then int32 Number; name entry `u32 FlagsAndMeta`, packed 8-byte `HashNext`, text at +12. Dead ends: a flat pool base, a GNames-style TArray<FNameEntry*>.
  **UObject** +0x08 index, +0x40 Outer, +0x48 Name, +0x50 Class, +0x58 ObjectArchetype. **UProperty** +0x70 ArrayDim, +0x74 ElementSize, **+0x94 Offset** (found from FMatrix's planes at 0/0x10/0x20/0x30);
  UBoolProperty bitmask at **+0xD0**; UStruct.SuperField **+0x60**. By reflection: `Engine.Engine.GamePlayers` +0x498, `Player.Actor` +0x68, `Actor.Rotation` +0x114, `Actor.Location` +0x108,
  `Controller.Pawn` +0x3DC, `Actor.WorldInfo` +0x1AC, `WorldInfo.Pauser` +0x644, `PlayerController.PlayerCamera` +0x6B0, `Camera.CameraCache` +0x45C (POV rotation +0xC), `Camera.ViewTarget` +0x3EC; no
  `bShowMouseCursor`. Scene: `Transient.GameEngine_0` -> `LocalPlayer_0` -> `...PersistentLevel.BioPlayerController_1` (pawn `SFXPawn_Player_1`, camera `SFXPlayerCamera_1`). The controller Rotation
  (65536 units/turn; pitch stored 0..65535, unwrapped yaw) is followed by the pawn and the camera cache. **Live write test:** yaw +45 deg stayed and the camera followed 1:1; pitch writes stayed and
  the camera followed; -80 was clamped to -60 by the game. Other pitch copies are effects (`BioPawn.m_vAimDirection` +0x760, ViewTarget POV +0x3F8, CameraCache POV +0x468,
  `SFXPlayerCamera.CameraDesiredPosition` +0x5A4).
  - `Unreal3` module rewritten: all found at run time (GObjects by shape with the index check, the chunk array by the class Class's name plus sample names from every chunk in use, the property offset from
    FMatrix, members and GameEngine by name; retried every 2 s, the stick fallback after 60 s). Gameplay view = controller has a pawn and `Pauser` empty; apply adds the gyro to Rotation (fractions kept);
    `view_angles` reads it. **User: the direct gyro works "perfectly"**, but it kept turning behind the pause menu (`WorldInfo.Pauser` stays empty there; game time doesn't stop). Snapshot diff menu closed vs
    open: new `BioSFPanel`/`GFxMovie` objects under `SFXGameViewportClient_0.MassEffectGuiManager_0` and **`WorldInfo.bPlayersOnly`** (+0x790, mask 0x80). Paused = `Pauser` set or `bPlayersOnly`; no gameplay view
    while `WorldInfo.bIsMenuLevel` (the main menu `entrymenu`; its controller also has a pawn). Both bools by reflection (offset + mask checked as a power of two). **Verified in game** ("funciona"):
    `ue3: GObjects at MassEffect1.exe+0x1770670 (122796 objects), names at +0x16A2090, property offset field +0x94, 21 ms`; menu reads `world is a menu level`, save `a game level`, pauses log `frozen
    (bPlayersOnly: a menu)`. Open: dialogue/cutscenes (the gyro still turns the controller), the Mako, other full-screen menus, ME3.
- 2026-10-22 **`tools/unrealEngine3/ue3tool.py`** (new, README): `find` (GObjects by shape; Outer/Name/Class as three consecutive pointers, Class = the field where the class Class points to itself; names as
  BioWare SFXName chunks or UE3 GNames; UProperty offsets from FMatrix; UBoolProperty mask; SuperField), `objects`, `props`, `scene` (WorldInfo bPlayersOnly/bIsMenuLevel/Pauser), `snap`/`diff`, `write-test`
  (the only writer); layout cached in %TEMP%. Tested on ME1 (`find` 2.7 s).
- 2026-10-22 **ME1: ReShade stopped loading with Gyro4All (our fault).** On protected exes (inline mode) the overlay's `hook_system_factory` loaded `System32\dxgi.dll` by full path right after DllMain, before
  the game's own dxgi import; the loader then gives every "dxgi.dll" request that module, so the wrapper in the game folder never loads. Fix (`overlay.cpp`): if no dxgi.dll is loaded and one sits next to
  the exe, load it first (`overlay: the game's own dxgi.dll (a wrapper, e.g. ReShade) loaded first`). Possibly the same with BF4/Hardline/TF2 with a dxgi wrapper (not checked).
- 2026-10-22 **Build: Gyro4All 1.6.3** (user's version), `Gyro4All-v1.6.3.zip`: Mass Effect LE (ME1) with the new `Unreal3` module (direct gyro through the controller's Rotation, off in pause/main menus);
  `.ooa` exes treated as protected and bounds-checked import walks; XInput on protected exes through xinput1_4 and the protector's own import slots (ahead of the Steam overlay's hook); a dxgi.dll wrapper loaded
  before System32's on protected exes; `ue3tool.py`.
- 2026-10-23 **ME2: no camera, two causes** (Steam; `Game\ME2\Binaries\Win64`; log `ue3: property Engine.GamePlayers not found`). **Decoy name array:** `MassEffect2.exe+0x16609F8` has chunk 0's base right and
  junk after it; the real chunk array is **`+0x1668A10`**. Both module and tool sampled names only from the first objects (all chunk 0), so the decoy passed; fix: samples spread over all of GObjects (module ~20000,
  tool ~4000, 24 per chunk; the class Class still searched in every one of the first 20000 objects). **The engine is `Transient.SFXEngine_0`** (a GameEngine subclass): the first non-default object whose class
  chain (SuperField) reaches `GameEngine`. ME2 layout: GObjects `+0x173CC48` (153373 objects), Offset +0x94, mask +0xD0; `GamePlayers` +0x498, `Player.Actor` +0x68, `Actor.Rotation` **+0x124**, `Controller.Pawn`
  **+0x294**, `Actor.WorldInfo` +0x1B0, `WorldInfo.Pauser` +0x684, bPlayersOnly +0x7D8/0x80, bIsMenuLevel +0x7D8/0x4000. Scene `SFXPlayerController_3`, pawn `SFXPawn_PlayerSoldier_1`, camera `SFXPlayerCamera_3`.
  **Verified in game** ("fixed", DualSense). **Build: Gyro4All 1.6.4** (user's version): ME2 support; GAMES.md ME2 row.
- 2026-10-23 **Metro 2033 Redux (4A Engine) recon and slices** (plan in `games/Metro2033Redux/`; Steam 286690 buildid 26162904 "Next-Gen Update", `metro.exe` 1.0.0.4, **SteamStub** `.bind`, `.text` entropy 8.0).
  Imports `USER32!PeekMessageA`, `WINMM.dll`, `XINPUT1_3.dll` by ordinal (#2, #3), `DINPUT8!DirectInput8Create`, `HID.DLL` + `SETUPAPI.dll` (own DualSense path, adaptive triggers), `amd_fidelityfx_dx12.dll`;
  window class `_uengine_`; no anti-cheat; pad cvars `joy_sens_x`, `joy_sens_y_scale`, `joy_sens_aiming_x`, `aim_assist`, `invert_y_axis`, renderer `r_api`. Slice 0: the proxy loads under SteamStub, `PeekMessageA`
  hooked via the import table (frame on the main thread from `metro.exe+0x656273`), the game opens the DualSense over HID itself (64-byte USB reports 0x01, overlapped reads): XInput translation off, `nativepad` follows
  its reports; the Unreal fallback's heap scans (~3 GB, ~0.5 s each, every 30 s) found nothing and wasted work.
  - **4A module** (`src/engines/4aEngine/`, namespace `foura`, `Engine=4A`): detection `content.vfx` + `content*.vfs0` next to the exe; window class `_uengine_`; first `no_camera` (blind stick fallback; user confirmed
    it turns the view); menus = mouse cursor shown (`GetCursorInfo`); cursor gate works (Steam overlay focus stops the gyro). **No panel:** `metro.exe` imports no dxgi/d3d11/d3d12 (loads them itself), so the
    import-table `CreateDXGIFactory*` hooks never fire; `OverlayFactory=system` brought the panel up, then a crash before the main menu (below). Later made automatic: `overlay.cpp loads_graphics_api_itself` +
    `hooks::modular()`: when no game module imports dxgi/d3d9/d3d10/d3d10_1/d3d11/d3d12/opengl32/vulkan-1, the build isn't modular, the exe isn't protected and no `OverlayFactory=` is set, the System32 factory's vtable
    is hooked (`the game imports no graphics API (it loads DXGI itself)`); `profiles/metro.ini` removed (only metro.exe matches among the installed exes).
  - **Crash with the system factory: stack overflow `0xC00000FD`** ~12 s in, when the game makes a second swapchain (same window): ~19,900 cycles of `hk_present` -> `gameoverlayrenderer64.dll+0x9b72d` (Steam's
    Present hook at `+0x9b700`; for `DXGI_PRESENT_TEST` it calls its saved original, which is our hook). Steam overlay off in the game's properties changes nothing (the DLL is still injected). Offline test
    (plain D3D11 + flip swapchain): the swapchain vtable is in `dxgi.dll` and file values of slots 8/13/22/39 equal the live ones. **Conclusion: Steam inline-detours the function the swapchain's Present slot points to,
    each time the game creates a swapchain, keeping one saved original.** At swapchain 1 that was dxgi's Present; at swapchain 2 the slot points to our `hk_present`, so Steam detours our hook and its original becomes our
    trampoline also for its dxgi detour: a loop. Other games make one swapchain per session (ME LE runs the same path and works); any D3D10/11/12 game recreating its swapchain under Steam can hit it (a latent core bug).
    Dead ends (reverted): loop check switching the slot's original to its file value (dxgi's real Present was the very function in flight); same with the first saved original as fallback. **Fix
    (`overlay.cpp`, `com::unhook_slot/rehook_slot`):** every patched swapchain slot is tracked (`patch_swapchain_slot`); around the game's CreateSwapChain, CreateSwapChainForHwnd,
    D3D10/D3D11CreateDeviceAndSwapChain (nested count once) they hold their saved originals, so a hooker at creation sees the same functions; afterwards our hooks go back (a value written meanwhile becomes our
    original). Log `overlay: N swapchain hook(s) set aside while the game creates a swapchain`. **Verified in game** (no crash, panel works, 5 hooks set aside at the second swapchain).
  - **ReShade's open overlay blocks our panel's mouse and keyboard:** ReShade (`source/input_windows.cpp`) blocks input process-wide while its overlay is open (message hooks turn mouse/keyboard messages into WM_NULL,
    GetCursorPos returns the last position, GetAsyncKeyState/GetKeyState return 0, raw input and Windows hooks filtered). Not fixed (user's call); TROUBLESHOOTING: use the controller or close ReShade's overlay. Possible fix:
    GetCursorInfo for the cursor and `win32u!NtUserGetAsyncKeyState` for buttons while the panel is open.
  - **Camera angles found.** Dead ends: Cheat Engine scans found only copies (the yaw in the NVIDIA driver's constant buffers written by `nvwgf2umx.dll+0x5ddc62`, direction-vector components, a static renderer object
    `metro.exe+0xF4C430` whose view x projection matrices include an element following the yaw: writing any of them reverts). Method that worked: snapshot all writable memory (4.4 GB, 64 MB batches), turn with
    SendInput relative mouse (+D, -2D, +D, idle), keep values whose change is proportional and returns; then turn ~99 deg and keep only values whose rate per count is unchanged (an angle). 6465 -> 26 candidates.
    **Master view angles** (heap): `float pitch, yaw, roll(0)`, radians, 0.000823 per mouse count; yaw grows turning right, doesn't wrap; pitch grows looking down. Writing it plus a mouse nudge moves every copy; copies alone
    revert. A 2-level pointer scan gave 291 chains; after a checkpoint reload only **`[[metro.exe+0xFBD820]+0x30]+0x650`** survived (the global's object vtable `metro.exe+0xB22D20`, its `+0x30` object with vtable
    `metro.exe+0xA81F08`; yaw repeated at +0x654, +0x660, +0x66C; no RTTI).
  - **4A module: direct camera** (`foura_engine.cpp`): reads `[[global]+0x30]+0x650` (finite, |pitch| <= 1.6, roll 0) and turns it (yaw += gyro yaw, pitch -= gyro pitch, radians); view 1 while readable and no cursor.
    The global from the code signature `48 8B 1D ?? ?? ?? ?? 48 8B 5B 30 48 85 DB 74` (`metro.exe+0x1F4A4B`, unique; the global is used all over), else this build's fixed offset when both objects carry this build's vtables.
    **Verified in game** ("yaw and pitch ok"; 120-165 updates/s, 98-99% turned; the view follows writes without any mouse input). Issues and fixes: pushing the pitch to the limit started the stick fallback for a
    second (the module's 85 deg clamp stopped the turn, judged "the game undid the writes"; the game's own limit is 90 deg) and its learning saved nonsense models into the installed ini -> new
    `Engine::limit_turn(pitch, yaw)` (host trims the turn before `apply`; the fallback judges the gyro's share of the trimmed turn; 4A: +-pi/2). Pause: scan with Esc sent as a DirectInput scan code found game clocks
    (float seconds) that stop while paused: `metro.exe+0xF58420` (real rate) and `+0xF58428` (half rate) inside the static renderer object `metro.exe+0xF4C430` (+0xBFF0, +0xBFF8); object found by `48 8D 0D ?? ?? ?? ?? 48 FF A0 90 02`
    (`metro.exe+0xEE1A7`, unique), else the fixed offset when its vtable is `metro.exe+0xE53C88`; paused = the clock stood still 200 ms while frames go on. Verified in game.
- 2026-10-23 **Build: Gyro4All 1.7.0** (user's version), `Gyro4All-v1.7.0.zip`: Metro 2033 Redux with the new `4A` module (direct gyro, code signatures, pitch limit, pause by the game clock, cursor gate);
  `Engine::limit_turn`; automatic system DXGI factory; swapchain hooks set aside during creation; GAMES.md and TROUBLESHOOTING (the panel and ReShade's open overlay).
- 2026-10-24 **Metro: Last Light Redux (Epic) with 1.7.0.** User report "no panel, no gyro, no stick fallback": the 4A module works unchanged (same code signatures, same offsets as 2033's exe: global `+0xFBD820`,
  clock `+0xF58420`; Epic's `EOSOVH-Win64-Shipping.dll` rewrites some imports, harmless). **Cause:** the game window never had the foreground (`focus: lost to brave.exe` for ~5 min until the user clicked it; Windows'
  foreground lock behind the fullscreen game; the game reads the pad over HID, which works without focus), and our focus gate keeps the gyro, fallback and panel key off. Workaround: click the game once; not fixed in code.
  - **Crashes at start (not Gyro4All):** 4 runs, `0xC0000005` at `metro.exe+0x9420F8` on a game worker thread ~0.3 s after the second swapchain: a file lookup returns null and the code reads the fd for `_lseek`;
    cause: the intro videos renamed to skip them (`intro.ogv-off`, `legal.ogv-off`); the build doesn't tolerate missing startup videos (names restored). GAMES.md: don't rename the intro videos.
  - **The gyro turned the main menu's camera** (a live scene with readable global/angles, running clock, no cursor; same classes as a level). Snapshot diff (main menu -> level -> level alt-tabbed -> main menu):
    **`metro.exe+0xF4B838` dword, 1 in the main menu, 0 in a level** (also `+0xF49424..0xF49434` -1/0; the global's `+0x2E4` and `.data +0xF44FCC` did not survive a second menu). Set to 1 at `metro.exe+0x73C1AA`
    (`mov dword ptr [rip+flag],1; mov word ptr [rip+..],di; test rsi,rsi`, unique), to 0 at `+0x73C0EB`; read at `+0x591538`, `+0x5930C5`, ... `kMenuCode` finds it on the first frame (`4a: main-menu flag at ...`);
    while 1 the module reports no gameplay view (`4a: main menu` / `left the main menu`). **Verified in game** ("todo cuadra"). **Build: Gyro4All 1.7.1** (user's version): Last Light Redux support, main-menu flag.
- 2026-10-24 **Metro Exodus Enhanced Edition (Steam), 4A module: stick fallback first, then the camera found.** `MetroExodus.exe` (`.bind`, `.text` plain on disk, entropy 6.5), DX12 (system DXGI factory path, panel
  works). None of the three Redux signatures match, and the module took 2033's fixed offset (wrong objects in Exodus): no view, and since a global "existed" the blind stick fallback never ran. Fix (`exe_is_metro()`): fixed
  offsets only for `metro.exe`; otherwise `no camera hook (gyro as right stick)`: **stick fallback verified in game** (DualSense USB).
  - Camera search, rounds 1-2 (dead ends): the "4x4 camera ring" in 4 MB blocks is the player's **body**; the 4 MB "frame blocks" are **worker-thread stacks** (a hardware write breakpoint hit inside `__chkstk`): every
    matrix copy found there was a local variable, why whole-memory searches kept landing on copies. No float/double holds the view yaw as an angle (whole-memory deltas over two turns, 76 and 137 deg, left random
    matches; pitch limit ~60 deg down); the only full rotation was the NVIDIA driver's copy. A cdb hardware write breakpoint attach without `-pd` killed the game when cdb was killed (with `-pd` attach/detach is harmless).
  - **Offline disassembly (`.text` plain), with a ref-scanner bug fixed first** (`insn_rva = i + text_rva`, not the file offset; earlier ref addresses were off by 0x400 and unreliable): the debug print `"Camera. Position: {%f;%f;%f},
    Angles: {%f;%f;0}"` is in `exe+0x585050`; the camera state is a 4x4 float matrix in `.data` at `0x17033d0..0x170340f` (position `0x17033d0`, orientation `0x17033e0`), written by 5 `movaps` in `0x62ccxx..0x62e7xx`;
    update function `0x62cac0` (camera object in rcx, spins a lock, calls `0x62ce30` which builds an orthonormal matrix from position + two basis vectors as doubles) writes the result to the `.data` matrix and
    `[camera_obj+0x18..0x58]` (double matrix, what the renderer uses). Its only caller `0x81f790` derives them from `[actor+0x9d0]` (a 3x4 float matrix at +0x50), so the `.data` matrix is recomputed every frame.
  - **View angles found and write-tested in game (2026-10-25):** breakpoint chain (cdb `-pd`, `ba w4`, one hit then `.detach`) from the static view matrix `exe+0x30021e0` (built at `exe+0xE66369` by `cross(fwd,up)`) via
    `exe+0x30049b0` and the camera globals `exe+0x17033d0` to `0x62cac0`/`0x81f790` and the camera object `[player+0x9d0]` (+0x50 pos, +0x60 fwd, +0x70 up; also `pitch, yaw, roll` at +0x14/+0x18/+0x1c, undone within 30 ms).
    **The player (`[[exe+0x1696ce0]+0x30]`) holds `float pitch, yaw, roll` at `+0x9e0`** (radians; pitch grows looking down, yaw = heading, roll 0), same layout as Redux's `+0x650`; copies of the yaw at +0x9f0, +0xa08,
    +0x3d6c follow. Write test (yaw +0.35, pitch +0.2) stuck; every copy followed within a frame. Global signature (Exodus only, no match in Redux): `48 8B 05 ?? ?? ?? ?? 48 8B DA 48 8B 48 30 48 85 C9` (3 matches, all
    `exe+0x1696ce0`). Module: Redux signature first, then Exodus's with angles at +0x9e0; the rest is the 2033 path. In game: `gyro on (target view angles)`; the player object moves on loads (handled per frame);
    Exodus's yaw wraps at +-180. The gyro stayed suspended by GyroLib's activation until the user changed settings. **User verdict: works** (directions right, smooth, no trouble at the limits). Still open: its own
    pitch limits (~60 deg down measured vs the code's +-90), pause (no clock signature; the game pauses when not in front), the main menu and pause screens without a mouse cursor.
  - The method is now a tool, `tools/camtrace/` (README with the steps), and AGENTS.md makes it the next step when an engine's own route doesn't find the camera. Checked live on Exodus: `dump` with the pointer path,
    `snap` + `vectors` (after a 68 deg turn the view's group ranks first: 32 copies incl. `exe+0x17033e0`), `write-test` on the yaw (kept), `find-vec` only matches stack copies while the game runs (meant for the paused game),
    offline `refs` and `sig` reproduce the findings, `bp exe+0x3002200` hit the same writer (`exe+0xe66369`) and detached cleanly. **Build: Gyro4All 1.7.2** (user's version): Metro Exodus EE, the camtrace tool,
    README "Main Features", GAMES.md fixes.
- 2026-10-26 **Mass Effect: Andromeda (EA app, Frostbite, 1.7.2, DualSense, Steam Input not running): first run.** Detected as Frostbite; `.ooa` (inline hooks); xinput1_4 slot found in the protector's table (`exe+0x431e510`),
  `IsXInputDevice` found from its `IG_` string and hooked, the game polls XInputGetState. **Bug: the XInput translation flipped every second** ("shown" / "not shown: a real XInput controller is connected"): this system's
  `xinput1_3.dll` is GameInput's `xinputforwarder` (imports no driver calls, loads `xinput1_4.dll`); the watcher's "real" XInputGetState is xinput1_3's trampoline, which then calls the hooked xinput1_4 export from
  inside xinput1_3, not passed through, so it got the translated controller and counted it as real. Fix: `passes_through` also lets xinput1_3's calls through (674 checks; not run in game). Types: `DataContainer TypeInfo at
  exe+0x48492B0`, "info data layout unknown", only 312 types (Dead Space ~23,885): the reader doesn't understand this Frostbite's TypeInfo yet; no camera model fits; the blind stick fallback runs. `TypeDump` was `*` by
  default (every Frostbite game wrote `Gyro4All-types.txt` on every start): now unset (dump only when no camera model fits; `TypeDump=<filter>`/`*` always, `0` never; INIs created by 1.7.x keep `*`).
- 2026-10-26 **Build: Gyro4All 1.7.3** (user's version), `Gyro4All-v1.7.3.zip`. Since 1.7.2: the XInput translation no longer flips every second where `xinput1_3.dll` is GameInput's
  forwarder to xinput1_4 (protected exes: Mass Effect: Andromeda); Frostbite's `Gyro4All-types.txt` only written when no camera model fits (or `TypeDump=`).
  - **Andromeda (cont.): the exe is encrypted on disk** (`.ooa`/`.ooadk`; `typeinfo`/`fieldinf` random bytes), TypeInfos readable only in the running game. **2017 info data layout** (from the 312 raw info
    data): the 2013 one with the array type's TypeInfo inserted at +0x18: name +0x00, flags/size +0x08 (kind = flags>>4 & 0x1F: class 0x35, array 0x41, enum 0xC089, struct 0x29), module +0x10, array type
    +0x18, alignment/field count +0x20, then classes: parent +0x28, fields +0x30, then functions; arrays: element +0x28 (info data 0x38 bytes); enums: values +0x28; structs: fields from the first of +0x40,
    +0x38, +0x30, +0x28 whose records read. Field record = 2013's (0x18 bytes). `fb_types.cpp` layout 2017 checked on DataContainer after 2013 (`shaped_2017`). **In game: 23,345 types in ~0.1 s with fields.**
  - Camera system: `ContactCamera::` (Cinebot controllers: `InputController` with `InputControllerAxesStrategy`, `SplineAxesController`, `RotationController`, `FreeController`, `RecenterController`,
    `CollisionController`; `GameClient::ClientPlayerCameraEntity`); runtime classes have no reflected fields, only their `*Data`. Input goes through **InputTree** (`Intent_LookPitch = 4`, `Intent_LookYaw = 5`,
    `Input_LookYaw = 35`, `Input_LookPitch = 36`): the counterpart of Dead Space's EIAYaw/EIAPitch. **Dead ends:** a value search for the look levels (812k -> 485 floats; none persistent; the levels don't persist between
    ticks or aren't floats in [-1,1]); `snap --heap` + `vectors` after an ~80 deg turn: 957k turned vectors dominated by bones; a live search for world transforms (`camxform.py`, scratch: every 16-byte aligned
    LinearTransform in writable memory, turn ~100 deg then tilt ~30 deg) found dozens of copies, two in the exe's static data (`exe+0x4315820`, `exe+0x42ea630`), all rewritten every frame (`write-test` undone in 30 ms);
    angle search for a plain yaw float: none.
  - **Breakpoints chain (cdb `-pd`, one hit each, game kept running):** `exe+0x4315840` written by the function at `exe+0x16e7890` (copies 4 rows from a heap source with FOV 1.0472 and aspect 1.7778); the source's
    forward row written by `exe+0x35f7d0` (render view `setTransform`, builds frustum planes) called by `exe+0x15173aa`; `view+0x40`'s real writer `exe+0x1516944` (in `exe+0x15168c0`), called from `exe+0x14fb552`; ends on
    render job threads' stacks (view requests copied per frame). Vtables/live instances (`vtables.py`, scratch: getType = `lea rax,[rip+type]; ret`; vtable = the `.rdata` qword pointing to it; instances = heap
    qwords equal to the vtable): `InputControllerAxesStrategy` getType `exe+0xbc3cf0`, vtables `exe+0x2e19b50`/`exe+0x2e514d0`, 4 hits; `InputController` `exe+0xbaa340`/`exe+0x2e4b7d8`, 2; no instance of
    `SplineAxesController`/`RotationController`/`FreeController`/`ClientPlayerCameraEntity`. Live controllers come in pairs (`InputController`, `TrackableController`, `SpringController`, `CollisionController`, `ShakeController`, ...).
  - **The camera's angles: `InputControllerAxesStrategy` `+0xC0` (yaw) / `+0xC4` (pitch), float degrees** (`objdiff.py`): the camera's absolute yaw relative to the character, wrapping 360 -> 0 (constant offset plus a spring lag
    ~6 deg), pitch the same (up positive; idle a few seconds and the camera recenters behind Ryder, pair back to 0). A direct write is rewritten every frame (output). Written by `exe+0xbc458b` (`mov [r12],rax`, 8 bytes)
    in the strategy's per-frame input read `exe+0xbc44e0` (input wrapper `[strategy+0xa0]`, `call [rax+30h]`), and **a second time per frame by the odometer update `exe+0x5e7f60`** (vtable `exe+0x2d73a18` slot 3 at
    `exe+0x2d73a30`; object `[strategy+0xb8]`; args: odometer, Vec2 axes in rdx, Vec2 speeds in r8, dt in xmm3, `float* pair` 5th): `pair.yaw += rate.x * [odo+0x10] * scale * dt`, `pair.pitch += rate.y * [odo+0x14] * scale * dt`.
    Each frame: `exe+0xbc44e0` loads the camera's current angles into the pair, the odometer adds the stick's turn, the camera follows the pair.
  - **Camera model `mea_camera.cpp`**: the odometer update found by its prologue (`4C 89 44 24 18 48 89 54 24 10 57 48 83 EC 50 48 8B 05`, once in `.text`) checked against its accumulation at +0xF9/+0x120; the vtable
    slots holding it swapped for a hook that calls the game's and then adds the gyro's turn since the pair's last call (yaw subtracted, pitch added), after `sync_gyro_frame`; gate: an odometer update in the last
    100 ms. **User: works on foot** (`camera model Andromeda resolved (32 ms)`, slot `exe+0x2D73A30` hooked, one odometer/pair per camera mode, ~95 updates/s, off in menus). **Except the scanner (d-pad down): the gyro's
    pitch is inverted there** (the stick isn't; the scanner is a camera mode of its own with its own strategy/odometer/pair sharing the same data and wrappers; FOV 60 -> 45).
  - **Fix: the pitch sign learned from the view.** First learning from the stick failed a gyro-only player and depended on order; replaced by `find_view()`: the static render view copy found by the code that fills it
    (`0F 10 01 0F 29 05 rel32` / +10 `0F 10 49 10 0F 29 0D rel32` / +21 `0F 10 41 20 0F 29 05 rel32`, also required: the 10 bytes before `48 8B 0A 48 8D 97` because the pattern matched 4 times; `exe+0x4315820`), whose
    third row is the view's back axis (view pitch up = -asin(y)). Each pair's pitch input per update (smoothed x0.8) is correlated with the view's tilt since the pair's last update (score x0.98, tilts over 10 deg ignored as
    cuts); at +-2 deg^2 the pair's relation is set (logged) and a pair that tilts the view down gets the gyro's pitch inverted. Absolute, so camera order and the invert-Y option don't matter. **User, gyro only: works**, the
    scanner's pitch is right (1293 of 4564 updates inverted). Pair addresses can come back as another camera (strategies freed per mode) and a blend can briefly read wrong; it settled each time.
  - **Incident (tooling):** a conditional execution breakpoint that never hit in 120 s; the script's subprocess timeout killed cdb while attached with the hardware breakpoint set, and the game was gone. Never kill an
    attached cdb: let the script `.detach` on its own.

- 2026-10-27 **Warhammer 40,000: Space Marine 2 (Steam, "Swarm" engine; 1.7.3; DualSense, the game's own HID reads; started without EAC): recon, a new `swarm` module, native gyro works.**
  - Install: `client_pc\root\bin\pc\Warhammer 40000 Space Marine 2 - Retail.exe` plus `... - Retail.dll` (same code as an in-process server for solo/hosted games). Window title `... CLIENT 15.2.PATCH...`,
    **window class `Magnus`**. Data in zip `.pak`s under `client_pc\root\paks\client\default\` (`default_ssl.pak`: compiled SSL scripts; `default_other.pak`: `.cls`/`.sso`). The "Swarm" strings are the zombie-swarm ECS
    (`EcsComponentSwarm*`), not the engine's name. The game reads the DualSense itself (Sony pad library via HID.DLL, 64-byte reports), DirectInput mouse/keyboard, D3D12 through Streamline; Epic's overlay
    (`EOSOVH-Win64-Shipping.dll`) rewrites `LoadLibrary*`, `DirectInput8Create`, `GetCursorPos` imports after us. Ships `msvcp140.dll` 14.34 (the user renamed it).
  - **Why F10 did nothing:** the DllMain thread pumps only the splash screen's window, runs frames ~10 s, then stops for good while the `Magnus` window is pumped by another thread. Fix (core): `Engine::pump_window_class()`:
    the game thread is 0 until the first message for a top-level window of that class, then that thread (`dllmain.cpp adopt_game_thread`). Module `src/engines/swarm/`: detection by `..\..\paks\client\default\default_ssl.pak`,
    window class `Magnus`. The blind stick fallback turned nothing (the deflection goes into the game's HID reports but the camera didn't move).
  - **Camera (camtrace)**, from the editor's type descriptions (`client_pc\root\tools\meta_descs\meta_desc_ssl.ps`, shipped with the game: `GameCameraSystem.gameCamera` -> `GameCameraPackage`: `tpsController`
    (`TpsCameraController`), `cameraInputController`, `inputSenseFov*`, `rotationSpeed`; designer data, not runtime offsets). Every step of the first run was a copy (write-test undone): the render view block `exe+0x4e8ec40`
    (camera-to-world rows at `exe+0x4e8ec7c`, ~22 copies) written by `memcpy` from `exe+0x1d76e90` via the render-view setup `exe+0x1803710`; the render camera via `exe+0x1350ee0`
    (`world = exe+0x1dd4fe0(byte)`; `bp exe+0x18037a6 --exec`); set by `exe+0x22220a0` called by the camera component update `exe+0x1373d50` (`[rbx+0x70]` = the render camera); the event from the scene node's
    transform-changed dispatch `exe+0x1726170` (world matrix at node+0x98; node world computed in `exe+0x1726480`). A write breakpoint on the node's world matrix ended with the game gone. Second run: rig = camera node <- attachment
    link (vtable exe+0x3643390) <- **arm node** (local +0x58) <- link <- **root node** (character yaw only); write-tests on the root's world undone. A value search on the camera's heading, user turning between scans, left the
    **third-person camera controller** (vtable exe+0x362B450, one instance, +0x08 = the arm node, a `main_camera` string at +0x1C8): **`float pitch` at +0x130 (degrees, grows looking down) and `float yaw` at +0x134 (degrees,
    the view's heading atan2(x, z), Y up, (-180,180]; shrinks turning right)**. Write-tests kept and the view followed (yaw +20 twice, pitch +5). Findable every run by the constructor's signature (`C7 41 18 01 00 00 00 48 8D 05 ??
    ?? ?? ?? 33 DB 48 89 01 48 89 59 08 48 8B F9 C7 41 10 03 00 00 00`, disp at +10; unique) -> exe+0x362B450, and a heap scan for the vtable qword (3 s from Python; in-module: background scan, again 5 s after it goes
    away). `camtrace` gained `bp --exec` (`ba e1`) and `--cond`; execution breakpoints never took the game down.
  - Module writes `pitch -= gyro pitch`, `yaw = wrap180(yaw - gyro yaw)`. **User: the gyro turns the camera, both axes right.** Log: `camera controller at ... (1 found; 6.75 GB scanned in 469 ms)` 4 min after start; `gone` and found
    again 45 s later. **Bug (user): pitch limits not respected:** the game clamps the controller's pitch to the camera mode's limits and the core took the clamped writes for a camera it can't write (stick fallback, which
    turns nothing here). Limits are per camera mode in the presets (`CamBase.angleSettings`: `maxConstrainRotationY` = down, `minConstrainRotationY` = up; `ssl/camera/cam_modes/mgs/*.sso` in `default_other.pak`): idle 75 down /
    70 up, aim_minizoom 89/70, sprint 50/50, melee 75/70, last_stand 30/30, target_lock up 89. Fix: no `view_angles` for this engine (no stick fallback); `limit_turn`/`apply` clamp the pitch to -70..75 (cam_idle), widened to
    wherever the game's stick takes it (aiming to 89). **Bug (user): with GyroLib's panel open the d-pad also reached the game**: the exe imports `CreateFileA` as well as `CreateFileW` and nativepad only hooked W, so a DualSense
    handle opened through A was never followed; added `hk_create_file_a` (`nativepad: the game opens HID devices through CreateFileA too; followed`). **Both fixed in game** (user): the panel idles the reports, no stick fallback lines,
    the gyro stops at the pitch limits.
- 2026-10-27 **Build: Gyro4All 1.8.0** (user's version), `Gyro4All-v1.8.0.zip`. Since 1.7.3: the Swarm module (Space Marine 2), `Engine::pump_window_class`, nativepad follows `CreateFileA` HID opens, camtrace `bp --exec`/`--cond`;
  GAMES.md and ADVANCED.md (Space Marine 2).

## Status summary (2026-10-08)
Early status (superseded by the entries above and `docs/GAMES.md`): Pacific Drive done (on foot + car profile), Returnal generic view, Cronos: The New Dawn with a profile (raw double rotators in the pawn's `View`
component), Life is Strange Remastered with the probe-found profile (+OnGyro for the walking camera; first DX11 game and first pre-4.25 property system), Gears of War: E-Day with the generic view (needs inline hooks,
the System32 DXGI factory vtable and the heap scan for GUObjectArray; `PROXY=version.dll`).

## Ideas for later
- XInput translation extras (alpha with the default mapping): split touchpad (left half View, right half Menu, via `SDL_GetGamepadTouchpadFinger`), extra buttons (Edge paddles, mic, Capture) copying a standard button
  from the ini. Not keyboard keys: UE would switch to keyboard/mouse prompts.
- **Auto-probe with closed-loop check** (parked 2026-10-09): find the camera's rotation state without a manual probe by writing a small delta to each candidate and keeping the one that turns the camera (largely done since,
  as the live test in the UE probe).
- Heap scan as the universal GUObjectArray finder: works for any build, but the data-section scan stays first (instant in normal games); the heap scan remains the fallback.

- 2026-10-11 **GyroLib 1.3.1: upstream burst delivery replaces GyroUE's pacer.** GyroLib commit 9addfd9 answers our report (issue #1; also fixes issue #2: INI `gyro.acceleration=0` with stale fast sensitivities stays Off).
  SHA256SUMS verified; ABI 1, INI schema 0.2.0 unchanged. `MotionDelivery` (`src/detail/delivery.hpp`, per endpoint, inside `gl_update` after camera/cursor angles, before trackball/flick): a batch is a burst when
  consecutive samples are >= 2 ms apart in sensor time but arrive < 1 ms apart; three consecutive bursts separated by updates with no samples latch pacing until the source restarts. Each update's integrated angle is spread
  linearly over a window (peak-hold of the gap between batches, x0.98 per batch, 15-60 ms), starting at the next update; pending angle dropped on gates, calibration, view/target/profile/modifier changes and stalls > 100 ms.
  SDL source only (not Steam), no INI setting, flick stick and trackball not buffered. Synthetic replay of a Switch Pro BT stream (Luto trace): both pacers cut empty frames from 42-75% to 0.3-2.6% and speed CV from 1.0-1.9 to
  0.31-0.36 (GyroUE) / 0.38-0.44 (GyroLib), both adding ~25 ms. Risks: the latch never releases (a DualSense over BT whose reports bunch could get a permanent >= 15 ms window), Steam-provider motion isn't paced. GyroUE's
  Pacer, `Pacing`, `PacingMaxMs` removed (old keys ignored); `MotionTrace` stays; new status line `motion N samples/s in M arrivals/s | camera updates U/s, T% turned, P% of those without a new sample (GyroLib burst
  delivery)` (P must stay ~0 for a DualSense). **Luto test (user), Switch Pro over Bluetooth: works well.** Still to test: Switch Pro USB, DualSense USB and BT (P%), Steam Input on, a `MotionTrace=1` capture.

- 2026-10-13 **Jedi: Fallen Order (Steam, UE 4.21, `SwGame-Win64-Shipping.exe`, UE4SS also installed), GyroUE 0.8.1: engine not readable, then solved.** GUObjectArray found (exe+0x3875CE0, stride 0x18, ~26.8k objects) but no
  `FNamePool` (it exists from UE 4.23; 4.21/4.22 keep names in **`TNameEntryArray` (GNames)**: `Chunks[128]` of `FNameEntry*[16384]`, then `NumElements`, `NumChunks`; `FNameEntry` = `Index` (name index << 1 | wide), `HashNext`,
  characters at +0x10). Fix (`ue.cpp find_legacy_names`/`legacy_entry_string`): when the pool isn't found but the object array is, look in the exe's writable sections for GNames (pointer to the table, or the table);
  entries 0/1 must read `None` and `ByteProperty` at the same text offset (tried 0x10, 0x0C, 0x08, 0x14, 0x18), NumElements/NumChunks consistent (`ue: no FNamePool; GNames ...`). Layout: `UProperty objects, UE <= 4.24`
  SuperStruct=0x30 ChildProperties=0x38 Field.Class=0x10 Next=0x28 Name=0x18 ElementSize=0x34 Offset_Internal=0x44 sizeof(Property)=0x70; PC `BP_SwPlayerController_C` (ControlRotation +0x3C8), pawn `BP_Hero_C`, camera manager
  **`RsCameraManager`**. The gyro wrote ControlRotation and the camera didn't move. **Reflection of `RsCameraManager`:** `ActiveCameraMode` +0x2600, `ModeInputs` +0x2610 (ControllerInput +0x2704, ...), **`ModeOutputs`
  +0x2740** (Location, **Rotation +0x274C**, LocationOffsetCS (arm, ~-450 X), RotationOffsetWS +0x278C; POV = ModeOutputs.Rotation + this). A memory hunt of PC/pawn/camera manager (0x2000 bytes of the manager, which missed
  ModeOutputs) found only exact copies of the POV. **Write proof (`WriteProcessMemory`):** +30 yaw at ModeOutputs.Rotation: camera +30.00 and stayed, position moved 227 units (expected chord for a 450 arm: 233, so it orbits);
  +10 pitch +10.00. The PC+0x6D0 native struct: no effect.
  - **Dotted `Property=` and nested probe candidates:** `find_prop` resolves `Struct.Member` (any depth) through StructProperty types, offset = sum, so views, live test, `read_view_rotation` and `apply` take nested rotators and a profile can
    name one by reflection (user's choice over raw `Offsets=`, safer for other games). The live test no longer rejects nested properties; reflected candidates on the camera manager are a passive "camera output" only inside the engine's
    `PlayerCameraManager` part (`CameraCachePrivate.POV.Rotation` stays an output, `ModeOutputs.Rotation` doesn't). Profile `profiles/SwGame-Win64-Shipping.ini`: `Object=Camera`, `Property=ModeOutputs.Rotation` (keeps
    `DualSenseAsDualShock4=1`). **Probe test (user, DualSense BT, profile set aside, Probe=1, 3 captures): the probe verified `Camera.ModeOutputs.Rotation` live and wrote it as the game's profile** (POV.Rotation and ControlRotation
    rejected as overwritten, TransformComponent0 no effect). **Gyro test: works** (`camera: confirmed ... (ModeOutputs.Rotation, view 'Camera')`; off in menus/loads). Not checked: combat, cutscenes, spline camera modes.
  - **Probe UX:** a restart with Probe=1 still set silently kept the gyro paused (`applied yaw=0.0` all session). Now after a verified live result (`finish_tests`) `disable_probe()` writes `Probe=0` to GyroUE.ini (and to the game's
    profile if it sets Probe itself), logs `probe: Probe=0 written ...`, and the notice says the camera was found, to RESTART THE GAME, and that the probe is off.
- 2026-10-14 **Valor Mortis (Xbox/Game Pass GDK build, UE 5.7, `ValorMortisMSG-Win64-Shipping.exe`), GyroUE 0.8.1: engine not readable, then solved.** FNamePool found (exe+0xADF4ED0) but no GUObjectArray (data
  sections, XOR globals and three heap scans of 7.4 GB found nothing; one candidate at exe+0xAEC2F90 whose items read null). The exe can't be read from disk. Read-only look: the candidate is the real `ObjObjects` (Max
  0x210000, Num 70868, MaxChunks 0x21, NumChunks 2); **each 0x18-byte `FUObjectItem` holds the Object pointer at +0x8** (UE 5.7 puts a 64-bit field before it). Fix (`ue.cpp`): `object_array_stride` also tries the Object
  pointer at +8 (`g_item_object`; log `object at +0x8`). **Tested (user, DualSense, Probe=1): works**; layout unchanged (SuperStruct=0x40 ChildProperties=0x50 Next=0x18 Name=0x20 Offset_Internal=0x44); PC
  `BP_PlayerController_C`, pawn `BP_PlayerCharacter_C` (first person; menu pawn `BP_MenuPawn_C`); the probe verified `PC.ControlRotation` (generic view, no profile needed). Probe=0 written by itself. PlayStation prompts: the game's
  own "Controller platform" option, absent from the Game Pass build; not pursued.
  - **Valor Mortis crashes in the main menu (2 sessions, not resolved).** The game reports through Sentry (crashpad): envelopes in `%LOCALAPPDATA%\ValorMortisMSG\.sentry-native\external\` hold the minidump and are deleted once sent
    (copy them before restarting). Dump (UE 5.7.3, GyroUE 0.8.2): AV reading 0xFFFFFFFFFFFFFFFF at `exe+0x2EED0C0` on `RenderThread 0` (no GyroUE/GyroLib in that stack); DLSS frame generation on, RTSS hooks loaded, our DX12 panel hooks
    active. Both crashes <0.5 s after `gyro off: mouse cursor shown` in the main menu, both with NativeFlickStick=1. Not isolated (the proposed A/B tests were declined).
- 2026-10-14 **Build: GyroUE 0.8.2** (user's version), `GyroUE-v0.8.2.zip`. Since 0.8.1: UE 4.22-and-older GNames, UE 5.7 object array items, `Property=Struct.Member` by reflection and nested rotators tested live by the probe, the probe
  sets `Probe=0` after a verified camera, Jedi profile. Tested: Jedi (probe + gyro, DualSense BT), Valor Mortis (probe + gyro).
- 2026-10-14 **Bug (user): GyroLib's panel navigated with the d-pad also drove the game behind it.** Only the controller shown as XInput was neutral while the panel was open. Valor Mortis and Jedi read the DualSense themselves
  (Sony's library via `nativepad.cpp`), which passed through untouched; a real XInput pad did too. Fix: `host.cpp panel_has_pad` (true while the panel is open and, after it closes, until every SDL button is released and both
  triggers are up) passed to `xinput::set_neutral` (our slot neutral; real slots connected with zeroed `Gamepad`) and `nativepad::set_neutral`: every Sony report with a known layout and verified CRC is made idle (`idle_report`:
  sticks 0x80, triggers 0, buttons cleared with the hat at 8, touch "no finger"; motion, counters and battery kept; BT CRC rewritten; DualSense USB 0x01/BT 0x31, DualShock 4 0x01/0x11, basic BT 0x01, DualSense shown as DS4). DualSense
  handles are always followed (real DualShock 4 only with `NativeFlickStick=1`). Log `nativepad: the game's controller reports made idle (GyroLib's panel has the controller)` / `passed through again`. Not covered: Raw Input/DirectInput
  games (later `dinputpad`) and the press that opens the panel with the pad shortcut.
- 2026-10-15 **Ported from the GyroUE repository (commit 5bc258b): GyroLib long-press blocking and the camera recenter button** (builds; not tested in game then).
  - **Long-press blocking** (GyroLib 1.3.1 `ADVANCED_MOTION.md`): with `context.N.gyro.activation` Hold (3) or Hold to disable (5), a single `context.N.activation.button` and `activation.block_long_press=1`, `gl_filter_event` defers
    that button's press: release < 200 ms -> `GL_EMIT_TAP` (the host gives the game a short press), hold >= 200 ms -> blocked. Needs `GL_HOST_LONG_PRESS_BLOCKING`. `core/longpress.cpp` (game thread, after `gl_update`): every SDL
    button of the selected pad through `gl_filter_event`; result per button `hide` (the activation button is held back from its first report while blocking is on, because the game reads the pad on its own threads) and `tap` (80 ms
    press after `GL_EMIT_TAP`). Focus loss, the panel taking the pad or a controller change finish held buttons with `native_hold=1`. Applied in `xinput.cpp read_pad` (our slot; SDL ordinals before the Nintendo swap), in real XInput
    slots when the selected pad is itself an XInput pad (packet number offset by a change counter), and in `nativepad.cpp` reports of the selected Sony controller (button bytes from b+7 DualSense / b+4 DualShock 4; hat re-encoded;
    BT CRC rewritten) only after those bytes agree with SDL (>= 10 compared reads with a button down and >= 4x the misses). Log `long-press blocking available (...)` / `unavailable: ...`, `longpress: button N tapped/held`. Not
    covered: Raw Input/DirectInput games, Steam Input keyboard bindings.
  - **Camera recenter** (GyroLib `gl_set_recenter_step_callback`; `context.N.camera.recenter_button`, `recenter_duration_ms` 0..1000): the callback gets the fraction of the remaining pitch to remove; GyroLib drops requests
    unfocused/paused/cursor/menus. Core (`host.cpp`): registered in `start_gyro`, fractions combined `1-(1-a)(1-b)` and applied after the gyro delta, not counted by the follow check; support asked from the engine when the view changes
    (`Engine::recenter_support` Yes/NotYet/No; NotYet retried each frame; No withdraws it); applied through `Engine::recenter(fraction)`. Unreal: supported while the view's rotation can be read; applied as `apply(view, delta, 0)`
    with `delta = wrap180(RecenterPitch - pitch) * fraction`; per-view profile keys `RecenterPitch=` (default 0), `Recenter=0`. Unverified per profile: Pacific Drive car, Cronos, Jedi, Hogwarts, Life is Strange.
- 2026-10-15 **Ported from GyroUE (e75bd96, 84ab27b): sensitivity profiles ADS / ALT_ADS / OTHER, default view labelled "Exploration"** (not tested in game then). GyroLib's panel can't bind a button to a view, so the buttons live in
  `Gyro4All.ini` (profile overrides; legacy `[GyroUE]` read too): `<Key>ProfileButton=` and `<Key>ProfileMode=Hold|Toggle` for Key = Ads, AltAds, Other; all off by default (a profile needs both keys). Button names: Xbox or
  PlayStation (face buttons by position), d-pad, Back/Start, Touchpad, Misc, paddles, LT/RT (trigger > 8000). Engine-neutral in `core/host.cpp`: GyroLib views 1001 (ADS), 1002 (ALT_ADS), 1003 (OTHER) registered after the engine's views
  (`register_sensitivity_profiles`); disabled ones get the label "<label> - disabled"; parents: ADS and OTHER inherit view 1, ALT_ADS inherits ADS; an engine view with one of these Ids turns that profile off. Only in the default
  view (id 1): `frame()` passes the profile's id to `g_input->update`; other views (vehicles) keep their tab. Latest activated profile wins; Toggle turns off when gameplay is interrupted. No in-game notice for disabled profiles
  (GyroLib 1.3.1 has no API for the panel's selected tab). Unreal: the default view's label is "Exploration" (was "Camera"); a user profile with `Label=Camera` keeps that name.
- 2026-10-16 **Ported from GyroUE (b3dac74): case-preserving FName pools (`WITH_CASE_PRESERVING_NAME` builds)** (found on PAYDAY 3, Steam, UE 5.x: GUObjectArray found but no FNamePool). Each pool entry is `ComparisonId` (uint32), then a
  header with bIsWide in bit 0 and Len in bits 1..15, then the characters, 4-byte aligned (offset in block = (index & 0xFFFF) * 4; block 0: `None` header at +4, chars at +6; `ByteProperty` chars at +0x12). FName is 12 bytes, so
  UObject::Outer is at +0x28 (Name 0x18; Class 0x10, InternalIndex 0x0C unchanged). Reflection: SuperStruct 0x48, ChildProperties 0x58, FField Name 0x20, ElementSize 0x34, Offset_Internal 0x44. `ue.cpp find_name_pool` accepts that block 0 (header
  0x0008), sets `g_name_case_preserving` and `g_obj_outer = 0x28`; every Outer read uses it; log `ue: FNamePool.Blocks at ... (header len case-preserving entries, Outer +0x28)`. Tested in GyroUE 0.9.1 (PAYDAY 3, DualSense, generic
  view). PAYDAY 3 is always-online co-op, outside the offline-only ground rule (user's request in GyroUE); README/GAMES rows carry the online warning. Not tested with Gyro4All.
- 2026-10-16 **Ported from GyroUE (589c1b1): `Match=Camera` switching fixes and in-game camera learning** (378 checks; not tested in game with Gyro4All). The case (PAYDAY 3): the gyro stopped after some in-game actions; the follow check
  caught it (`camera: stopped following the gyro (ControlRotation, view 'Exploration'; ...) - target CH_Star_C, camera manager BP_PlayerCameraManager_C`); the probe found **`Camera.@SBZClampCameraRotationModifier` raw +0x68 (double rotator)**:
  during those actions this modifier turns the camera and `ControlRotation` becomes an output. The view target doesn't change, so `ViewTargetClass` can't tell the cameras apart. Tested in GyroUE (switching both ways, AutoProbe end to
  end, fast switching with carry-over, no freeze at pitch limits). Dead end there: "stopped following" after 2 windows gave a false AutoProbe start; back to 3.
  - Mapping: `core/camera_match.hpp` (header-only, engine-neutral): the choice between the base view and its `Match=Camera` views: fast path (3 writes in a row put back by the game, judged on yaw, ~30-50 ms), slow path (camera ignores
    >= 2 deg of yaw over >= 0.2 s), missing object (at once), carry-over of the lost gyro (max 45 yaw / 10 pitch), all ignored -> the view followed last, 2 s rest. `ue_profile.cpp` (new): `View`, `match_camera`, `load_views(path)`,
    `has_views`, `add_view` (appends `[View.Auto<id>]` with `Match=Camera`, `Parent=1`; writes `[Gyro4All] Views=`; ids skip the sensitivity ids), `same_rotation`. `ue_engine.cpp`: `base_view` + `active_view`; rotation read before and after
    the gyro write for the fast path; `after_frame` runs `camera_match_frame` and the follow check; profile hot reload (`check_profile_file`, every 1 s; views only). Follow check keeps running after its verdict, judges yaw only, logs
    `stopped following the gyro` after 3 ignored 2 s windows and `follows the gyro again`; a first "ignores it" verdict or a "stopped following" starts AutoProbe. `ue_probe.cpp`: `ProbeKey=` (default `Ctrl+F7`, an empty value = no key) starts
    the probe during play or cancels any probe; `AutoProbe=1` (max 3 per session, 30 s apart; keeps the gyro on until its live test, gives up after 45 s without a capture or when the camera follows again); a verified camera of a probe
    started during play, or of any probe in a game with a profile, is added with `add_view` and read again at once; only `Probe=1` in a game without a profile writes `[View.Default]`. Pitch wraps (UE5 0..360). Core: mouse look counts like
    the right stick (`host::mouse_moving`); `Engine::views_changed`; `EngineFrame::base_view_id`; transition lines (`focus: ...`, `gyro: GyroLib enables/suspends the gyro`, `motion data available/lost`, `motion source N`, ...);
    `util.hpp split` trims tabs. Tests: `tests/profile_tests.cpp`, target `gyro4all_tests`, run by `tools/test-gyro4all.sh`. `profiles/PAYDAY3-Win64-Shipping.ini`: default view + `[View.Clamp]` Id=2, `Match=Camera`,
    `Camera.@SBZClampCameraRotationModifier` +0x68, RotatorSize=24. The RE Engine module gets none of this.

## Dead ends

(none yet; dead ends are recorded in each entry)

## 2026-10-25 Dead Island 2: camera splits yaw and pitch

- Dead Island 2 (UE4, `DeadIsland-Win64-Shipping`, Epic), first person: with the default view the gyro turns pitch only; the game rewrites `PC.ControlRotation`'s yaw ("overwritten (output)"). The probe's Match=Camera view
  `Pawn.CollisionCylinder` raw `0x200,0x220` turned yaw only. New profile key `PitchView=<id>` (yaw-only view, its pitch goes into that view's rotation; the probe prefers rotations that turned both axes). In game the capsule view
  is NOT the stick's camera: it turns the body past the game's limits and shows the character model.
- camtrace (cdb hardware breakpoint on `PC.ControlRotation` yaw, PC+0x2C4; new `bp --skip base:size` ignores Gyro4All's own writes; the hit check now needs the marker on its own line): the game's write is
  `AController::SetControlRotation` (exe+0x369F370) called from the game's `APlayerController::UpdateRotation` override at exe+0x17C78F0, which reads `RotationInput` (PC+0x458) and `GetControlRotation()`, stores RotationInput at
  pawn+0x12EC/+0x12F8, then **sets the view's yaw to the pawn's RootComponent (capsule) world yaw**; the pawn's vtable +0xB88 (exe+0x1775040, FaceRotation(new, old)) turns the whole actor with `SetActorRotation(RootComponent quat * delta)`.
  The capsule's +0x200/+0x220 are USceneComponent's rotation caches, not its transform (ComponentToWorld quat at +0x230): a write to the cache turns the view's yaw but not the actor.
- **Dead ends (memory-only routes):** `CollisionCylinder.RelativeRotation` with `WorldRotation=1` turns the view but the camera sits at the edge of the character model (children are only moved by `UpdateComponentToWorld`) and
  CharacterMovement rewrites the transform while walking; ControlRotation rewritten from the capsule; `Property=RotationInput` written from the PeekMessageW pump is wiped (the player tick at exe+0x3A42620 sets `RotationInput =
  ZeroRotator` at its start (exe+0x3A426E4), the stick adds, `UpdateRotation` reads it, zeroed again at the end (exe+0x3A42DD5)). The yaw has to go through engine code.
- **Solution: `Property=RotationInput` views** (`ue_update_rotation.cpp`): the gyro is queued and added to `PC.RotationInput` inside the controller's `UpdateRotation`, hooked with MinHook; found by shape (the one PC vtable entry whose
  function reads two different components of `[rcx + RotationInput offset]` before any call/jump/return or change of rcx, using MinHook's hde64 length decoder; `ue_update_rotation_match.hpp`, unit-tested with hand-assembled bytes). No fixed
  addresses. Queued turns not taken within 250 ms are dropped. `RotationInput` isn't reflected in UE4: `update_rotation::rotation_input` = a reflected one, else `InputYawScale` (or UE5's `_DEPRECATED`) minus ControlRotation's rotator
  size (+0x458; InputYawScale +0x464 = 2.5, InputPitchScale +0x468 = 1.75). First shape matched 4 vtable entries (UpdateRotation [344] and DI2's AddPitch/Yaw/RollInput overrides [369]-[371] at exe+0x17A4D90/0x17A52C0/0x17A4DE0): hence
  the two-component rule. **Works in game** (user, DualSense): yaw and pitch like the stick, the body follows, walking keeps yaw.
- **Cinematics:** the gyro still turned the camera in a cinematic. An `IsLookInputIgnored()` gate (vtable[231], exe+0x3687CD0, via the reflected UFunction's native thunk, `first_virtual_call`) never fired there: reverted. Dumps scene vs
  gameplay: the only difference is `Pawn.CharacterMovement.MovementMode` (ByteProperty @0x1A4): 5 (MOVE_Flying) in the scene, 1 in play; `BP_Base_Player_C.IsInActiveCutscene` (@0x1A08) false in both. Built in (Unreal module `read_scene`):
  the scene counts as paused while the pawn's `IsInActiveCutscene` is true or `CharacterMovement.MovementMode` is 5 (logged `scene:`); risk: a game whose normal play flies the character loses the gyro there. **VERIFIED in game**
  (user, Epic version): the gyro stops in the scripted scene and works after it (since 2026-11-14 the MOVE_Flying rule lives in the profile as `PauseConditions=`, see Findings). Profile `profiles/DeadIsland-Win64-Shipping.ini` (`[View.Default] Property=RotationInput`). GAMES.md row.
- 2026-10-25 **Bug (user): Dead Island 2, with GyroLib's panel open the mouse pointer moved behind it and the d-pad drove the game.** No `nativepad:` lines; Epic's overlay (`EOSOVH-Win64-Shipping.dll`) owns the exe's LoadLibrary imports,
  so `hk_load_*` never saw the delay-load of `libScePad.dll` and its imports were never patched. Mouse: Slate polls `GetCursorPos` every frame in menus. Fix: `hooks.cpp` watches `libScePad.dll` loads (`watch_dll`, loader
  notification) and runs `patch_all` from a new thread; `overlay.cpp` hooks `GetCursorPos` in the game modules (import-table mode): while the panel captures the mouse it returns the position from when it took it. 674 checks; not
  tested then.
- 2026-10-26 **Dishonored: Definitive Edition (Epic, UE3; 1.7.3 dev build; DualSense): XInput translation and the gyro camera work (user, in game).**
  - **The game never polled the translated controller:** the exe imports `XINPUT1_3.dll` by ordinal 2/3 (`jmp [rip+slot]` thunk at exe+0xC7817C) and calls XInputGetState in two places: the joystick enumeration (exe+0x7891E0, XInputGetState on
    slots 0..3, each connected slot not yet listed gets an entry of type 3 in a 0x1F4-byte joystick array) and the per-frame poll (only listed entries). The enumeration runs at viewport creation (ctor exe+0x78BF40), from a DirectInput setup
    function (exe+0x78FE40) and from the deferred message handler's WM_DEVICECHANGE case (switch at exe+0x78F0D8). The game's first check came 1.5 s before Gyro4All showed the pad (2 s grace), and neither our WM_DEVICECHANGE nor one posted
    by hand re-ran it (**dead end: WM_DEVICECHANGE for this build**). Fix: `Engine::controllers_changed()` (core, game thread, right after the WM_DEVICECHANGE when the controller is shown or withdrawn); `Unreal3` implements it in
    `ue3_xinput.cpp`: the exe's XInputGetState import slot (by name, or ordinal 2) -> `FF 25` thunks / `FF 15` calls -> `E8` calls to the thunks -> the call followed within 0x30 bytes by `cmp r32,4` and a backward `jl`, in a function
    starting at most 0x100 bytes before it; called with a null `this` under SEH. Log `ue3: controller list: enumeration at Dishonored.exe+0x7891E0 (found from 2 calls of XInputGetState, 16 ms)`; slot 0 polled ~1300 times per 10 s.
  - **Reflection** (`ue3tool.py find` after letting it try 4-aligned UObject fields): GObjects exe+0x17F4630 (Index +0x8), UObject packed to 4 bytes: **Outer +0x3C, Name +0x44, Class +0x4C**; names are UE3's **GNames** (exe+0x17F4270,
    TArray<FNameEntry*>, text at entry +0x14, entries at any byte); UProperty Offset +0x88, ElementSize +0x68, ArrayDim +0x64; UBoolProperty mask +0xA4; SuperField +0x74. `Engine.GamePlayers` +0x67C, `Player.Actor` +0x64, `Actor.Rotation`
    +0x100, `Controller.Pawn` +0x2BC, `Actor.WorldInfo` +0x1A0. Scene: DishonoredEngine -> DisLocalPlayer -> DishonoredPlayerController, DishonoredPlayerPawn, DishonoredPlayerCamera. **No `WorldInfo.Pauser`**; the pause menu sets
    `WorldInfo.Paused` (+0x36C mask 0x100); `bIsMenuLevel` (+0x36C mask 0x20000) stays on in gameplay, so profile key `[Unreal3] MenuLevel=0` ignores it (`profiles/Dishonored.ini`). **The camera follows `DishonoredPlayerController.Rotation`**
    (write test with screenshots: pitch +20 up, yaw +30 right; in the scripted intro scene it is rewritten every frame). `Unreal3` generalised (no per-game offsets): the Class field found in 4-byte steps, Name/Outer the two 8-byte fields
    before it, names through BioWare chunks or GNames (text at +0x10/0x14/0x18/0x0C, entry pointers at any byte), SuperField and bool mask found, Pauser optional, paused also while `WorldInfo.Paused`. **User verdict: works**, gyro off in
    the pause menu. Open: the main menu has a controller and pawn, so the gyro is "on" there (writes undone, stick fallback "turns nothing"); a few moments in play had writes undone (stick fallback learnt axial, curve 2.25-2.5, yaw ~100-150).
    GAMES.md: Dishonored supported.
- 2026-10-26 **Bug (user): ME1 lost its camera hook after the Unreal3 generalisation.** `ue3: name table not found (... 16 sample names)`: 3 of 16 samples were named `<uninitialized>` and every sample had to be an identifier (which
  objects exist depends on when the search runs). Fix: the name table counts when at least 3/4 of the samples are identifiers (module and tool); the bool-mask search only needs distinct bits among bools sharing an offset (at least two
  must share one). **User: ME1 and Dishonored work** (ME1: `name chunks at MassEffect1.exe+0x16A2090 (text +0xc), property offset field +0x94, SuperField +0x60, bool mask +0xd0`, `WorldInfo.Pauser +0x644`, no `Paused`). ME2/ME3 not retested.
- 2026-10-27 **Crysis (2007, EA app, 1.2.1 build 6156, CryEngine 2, 64-bit): new `CryEngine2` module (`src/engines/cryEngine2/`); the gyro works (user: "funciona perfecto"; DualSense shown as XInput).** Install: `Bin64\Crysis64.exe`
  (x64 launcher, loads `CrySystem.dll`; the EA app starts `Bin64\Crysis.exe`, a 32-bit wrapper that runs `crysis64.exe`). PunkBuster (`Pb\`) multiplayer only. No ASLR (CryGame 0x39000000, CryAction 0x30500000, CrySystem 0x36500000,
  CryInput 0x33500000). `Crysis64.exe` imports neither winmm nor version, but `CrySystem.dll` imports both, so `Bin64\winmm.dll` loads with it on the main thread. Pump `PeekMessageA` (module prefix `cry`). `CryInput.dll` imports
  `xinput1_3` by ordinal 2/3/4 and `dinput8`. `Editor.exe` and `CrysisDedicatedServer.exe` are `is_launcher`.
  - **MSVC 2005 RTTI** (Complete Object Locator signature 0). Vtables in CryGame.dll: `CPlayer` +0x360A98 (186 slots), `CPlayerInput` +0x3614A8 (13: 1 PreUpdate +0x66530, 4 OnAction, 7 Reset, 8 DisableXI),
    `CPlayerMovementController` +0x3620E8 (slot 0 RequestMovement +0x793B0), `CGame` +0x3668C8; CryInput.dll `CXInputDevice` +0xEF78, `CMouse` +0xE838. `CPlayerInput`: +0x28 CPlayer*, +0x40 deltaMovement, **+0x64 mouse
    deltaRotation** (Ang3; PreUpdate multiplies by sensitivity, `CPlayer+0x978` and zoom), **+0x70 XInput deltaRotation**, +0x84 DisableXI. PreUpdate sums both into a `CMovementRequest` on its stack (flags, bit 0x40 = delta rotation
    at +0x60, Ang3 radians) and calls `[CPlayer+0x490]->RequestMovement(request)` (return address CryGame+0x66F29); the bit stays clear when `CPlayer+0x82D` is set.
  - Module: RequestMovement hooked inline (MinHook); calls from PreUpdate's return address get the gyro's pending turn added to the request's delta rotation (radians; **pitch +x up, yaw -z right**, confirmed in game), after the game's
    sensitivity and zoom. Gameplay view while PreUpdate requested within 100 ms (menus, pause, loading otherwise). Vtable slot, first bytes and the call before the return address are checked; another build falls to the blind stick
    fallback. Log `cryengine2: RequestMovement at CryGame.dll+0x793B0 (hooked)`, ~1400-1600 requests per 10 s with >98% carrying the gyro. No `view_angles`/recenter yet.
  - **Bug: the F10 panel never opened.** Crysis's renderers get their device entry points at run time (`CryRenderD3D10.dll` and CrySystem look up `D3D10CreateDevice`/`CreateDXGIFactory` with GetProcAddress; `CryRenderD3D9.dll`
    `Direct3DCreate9`); `loads_graphics_api_itself` doesn't apply (modular build, an API DLL is imported). Fix (core `overlay.cpp`): on the import-hook path the game modules' `GetProcAddress` is hooked; a lookup of one of the
    device/factory creation exports (dxgi, d3d11, d3d10, d3d10_1, d3d9 via `panel_host::runtime_export`) in the loaded DLL of that name returns the same hook the import tables get (`overlay: d3d10.dll!D3D10CreateDevice looked up at
    run time by ...: hooked`). 674 checks; not tested then.
- 2026-10-27 **Releases 1.8.1-1.8.3.** 1.8.1: new CryEngine 2 module (Crysis 2007, 64-bit, EA app 1.2.1 build 6156) and the panel's GetProcAddress hook for games that look up their D3D/DXGI creation functions at run time.
  1.8.2: Crysis Remastered and Kingdom Come: Deliverance in the CryEngine module (renamed from cryEngine2), vtable function pointers read without 8-byte alignment, the static panel follows the swapchain the game presents to (panel ABI 4
  `set_window`). 1.8.3 (2026-10-28): Crysis 2 Remastered (user: rename `MSVCP140.dll` in Bin64).
- 2026-10-27 **Crysis Remastered (`Bin64\CrysisRemastered.exe`, 2022-02-03): CryEngine module renamed `CryEngine2` -> `CryEngine` (`src/engines/cryEngine/`); the gyro works (user; DualSense shown as XInput).** Monolithic exe (no
  CrySystem/CryGame DLLs), base 0x140000000, no ASLR, not encrypted, **no RTTI**. Imports PeekMessageA, xinput9_1_0, dinput8, winmm, version, d3d10 (`D3D10CreateBlob` only), steam_api64. **CPlayerInput** found from the string "CPlayerInput::SetState
  called: should never happen" (exe+0x1C284F0) -> slot 5 of vtable **exe+0x1A56200** (1 **PreUpdate exe+0x39E4E0**, size 0xD8, same code as Crysis's). `exe+0x39F150` is AddDeltaRotation(request, Ang3): bit **0x40** of the request's 64-bit
  flags, delta rotation at **request+0x88**; the request goes to `[CPlayer+0x2A0]->vtable[1]` (RequestMovement), return address **exe+0x39EBA7**. Module: one `Build` per game; Remastered hooks PreUpdate (slot and first bytes checked), whose first calls
  read `CPlayerInput+0x28 -> CPlayer+0x2A0 -> vtable[1]` and hook it (`RequestMovement at CrysisRemastered.exe+0x162980`; ~1200 requests/10 s, >99% with the gyro). Detection: exe `crysisremastered.exe` and `..\Game\gamedata.pak`; prefix "". Senses as Crysis. **In
  vehicles the gyro is off** (PreUpdate stops requesting; the user is fine with it). The F10 panel works through the new GetProcAddress hook (`dxgi.dll!CreateDXGIFactory1` and `d3d11.dll!D3D11CreateDevice` looked up at run time).
- 2026-10-27 **Kingdom Come: Deliverance 1.9.7 (Epic): works (user; `version.dll`, DualSense shown as XInput).** `bin\Win64MasterMasterEpicPGO\KingdomCome.exe` (small launcher) loads `bin\Win64Shared\*` and **WHGame.dll** (engine and game in one,
  ASLR, MSVC RTTI ~5170 type descriptors); imports winmm, version, PeekMessageA/W, DINPUT8, xinput9_1_0; DX11; no anti-cheat. RTTI: `IMovementController` vtable WHGame+0x21C42E0; **`wh::entitymodule::C_ActorMovementController` vtable WHGame+0x21C4330,
  slot 1 RequestMovement WHGame+0x36CED4**; its request copy tests bit 0x40 and passes request+0x88 to **WHGame+0x21D158 = CMovementRequest::AddDeltaRotation**. The player's input update (WHGame+0x21D7A8, from C_Player's vtable slot 193 -> +0xA7C580) builds
  the request at rsp+0x70 (skipped when `[game+0xC8]->[+0xC0]->[+0x788]->vtable[2]` returns true) and sends it via the actor's movement controller, return address **WHGame+0x21DD6A**; a cold path (+0xB8D0A2 AddDeltaRotation) returns to WHGame+0xB8D0D9. Action
  names: `rotateyaw`/`rotatepitch`, `xi_rotateyaw`/`xi_rotatepitch`, the horse's `horse_xi_*`; C_PlayerInput OnAction WHGame+0x1FF950; combat lock-on cvars `wh_cs_PlayerInput*` may fight the gyro. Module: `kKcd` build, static RequestMovement (vtable slot
  and first bytes checked), both return addresses checked; detection exe `kingdomcome.exe` next to `WHGame.dll`; prefix "whgame". Bugs found: `mem::rdp` rejects pointers not aligned to 8 and RequestMovement is only 4-aligned (vtable reads now align 1);
  the first D3D11 swapchain is the launcher's splash window ("One time render"), the game's on the real window came 1 s later, and F10 requires the panel's window to be the foreground root: panel ABI 4 `set_window` (`panel_host::follow_window`, window subclass
  moved with `unsubclass`); then the panel still never got a Present because the game presents to the **first** swapchain it creates and the second (another window) never presents: when the static panel's target hasn't presented for 500 ms and the game
  presents to another D3D10/D3D11 swapchain with a window, the panel moves to it (`the game presents to ... not the panel's (... idle 4172 ms): the panel moves to it`). EOS overlay rewrites WHGame's imports after start.
- 2026-10-27 **Crysis 2 Remastered (`Bin64\Crysis2Remastered.exe`, 2022-08-04; data `GameCrysis2\`): works (release 1.8.3).** Detection by a Remastered table (exe, data pak relative to Bin64, Build; Crysis 2's `..\GameCrysis2\gamedata_chk0.pak`); a detected game
  without a Build falls to the stick fallback. Monolithic exe, no ASLR, no RTTI; ships `libScePad.dll` (not imported statically). CPlayerInput from the same SetState message (exe+0x1C30AB0, slot 5 of vtable **exe+0x1C30DD0**): 1 **PreUpdate exe+0x12F0D70**,
  size 0x420; **CPlayer* at +0x310** (per-build `input_player`; 0x28 elsewhere); PreUpdate builds the request at rbp-0x70, adds the delta rotation inline at **request+0x78** after testing bit 0x40, calls `[CPlayer+0xBB0]->vtable[1](request)`, return address
  **exe+0x12F1737**.
- 2026-10-28 **Release 1.9.0** (`Gyro4All-v1.9.0.zip`, 674 checks): new Glacier 2 module for HITMAN 3 (below); core `MotionTrace=<seconds>` (values over 1 = trace length). No profile for the game.
- 2026-10-28 **Hitman 3 (Glacier 2): new module `src/engines/glacier/`, camera turned directly, working.** Epic build, `HITMAN3.exe` 3.280.0.0 (Build ID 10545744); DualSense USB, Steam Input off; the F10 DX12 panel (through Streamline's `sl.interposer.dll`) works. `Retail\winmm.dll`
  loads (the exe imports `timeBeginPeriod`/`timeGetTime`); frame from `PeekMessageA` on the main thread; no anti-cheat (EOS SDK only; game has online modes: offline use only; ZHMModSDK uses `dinput8.dll`, no clash). The game reads the DualSense over HID
  through Sony's `libScePad.dll` (report 0x01; no motion on PC). Detection: `thumbs.dat` next to the exe and `..\Runtime\packagedefinition.txt`.
  - Globals (signatures from ZHMModSDK, https://github.com/OrfeasZ/ZHMModSDK, unique here): player registry exe+0x3130720, ZGameTimeManager exe+0x315D5C0 (`m_bPaused` +0x70, works: pause menu), CameraManager exe+0x3946CE0, InputManager exe+0x312B6E0,
    GetCurrentCamera's global exe+0x3194BA0. The registry's `TArray<SNetPlayerData>` +0x390 has end = 0: read the inline `m_aPlayerData[4]` at +0x50 (0xD0 each; Hitman ZEntityRef +0xA8); interfaces by name through the entity type (+0x20 list of {STypeID*,
    offset}): `ZHitman5` at ref+0x3A8; `m_rMainCamera` at ZHitman5+0x1348/+0x1350 (`ZHM5MainCamera`). Dead end: snapshots of ZHM5MainCamera and ZHitman5 turning a full circle: only matrices and quaternions.
  - camtrace (3 breakpoints): the camera's world matrix (ZHM5MainCamera+0x20) written by a generic set-transform (exe+0x3F182) from local quat (+0x50) and position (+0x60) at exe+0xF26D90; the local quaternion is written at exe+0xF26748 from the
    **third-person camera controller's update exe+0x724240**. The controller: vtable **exe+0x1E1BA10** (constructor exe+0x722945, unique), +0x10 the ZHM5MainCamera interface, +0x18/+0x20 the Hitman ref/ZHitman5, **yaw +0x2C, pitch +0x30** (float radians; copies
    +0x3E4/+0x3E0). Yaw grows turning right (kept in [0, 2pi)), pitch grows looking down; the game's pitch limits are live: +0x8B4/+0x8B8 (= the update's struct +0x5C4/+0x5C8): 1.222/-0.785 (70 down/45 up) on foot, +-1.396 aimed, interpolated during raise/lower.
    The controller is found with a heap scan for the vtable (+0x20 = the local ZHitman5) on its own thread (a pointer search missed it). The gyro stops at the live limits (widened by the game's own stick, at most 1.5).
  - **Aiming:** the same controller and angles; only the FOV changes (+0x200: 40 on foot, 25 aiming). Stick fallback switched off for Glacier (the module reports no `view_angles` while the controller is found; the blind fallback stays when it isn't).
  - **The aim freeze was the look-at blend, after chasing the message pump and the input delta.** (1) At every weapon raise/lower the game thread pumps no messages for 0.14-0.2 s while it keeps rendering, so the PeekMessageA frame didn't run
    (`MotionTrace=300`, new); a Present-driven frame thread was tried (and later removed). (2) The update's input delta `[ZHitman5+0xBD0]+0x50` (float yaw, pitch in degrees, scaled at exe+0x1F92698) was tried as the injection (`GlacierInputDelta`): on foot
    consumed, aimed cleared every frame without applying; judging consumed/dropped flapped 30-40 times a second: **dead end**. The right stick never goes through it (only the mouse's path); on foot the stick's turn rate is the controller's +0x2F4. (3) **The look-at blend**
    (exe+0x727E05..727EEC): while the byte at the update's struct +0x6C4 (controller +0x9B4) is set, each update pulls the pending angles toward a fixed world point (+0x6A0, controller +0x990) by the progress +0x6C8 over +0x570 (0.54 s) then clears it;
    started at a gyro aim-in, never at stick aim-ins. Fix: angles written directly (`GlacierInputDelta` default 0) and, while the gyro turns, the blend byte cleared (`look-at blend stopped for the gyro`). Aim in/out with the gyro works. A conditional
    hardware breakpoint on a value written every frame hung the GPU (`D3D12: Removing Device`) and killed the game: **don't repeat**. A build with the Present frame crashed twice (~1 min in, the game's own `int 3` at exe+0x11DFCEF, Gyro4All's frame
    thread idle in both dumps); with pending writes off no crash but the freeze remained. After the look-at fix the game behaves the same with `GlacierPresentFrame` 0 and 1, so the Present frame thread, its setting and the D3D12-wait were **removed**: the gyro frame
    runs on the PeekMessageA hook on the game thread. The F10 panel had been lost with the Present frame (the first D3D11 startup-window swapchain attached the static panel first; fixed by waiting for the D3D12 swapchain, then removed with the thread).
  - The stick fallback started now and then (9 times in minutes) and saved `StickFallbackLearned=radial,0.000,1.75,76.2,35.7,3` to `profiles\hitman3.ini` (later switched off for Glacier). No per-game profile (decided with the user).
- 2026-10-28 **Bug (user): ME LE 3 fell to the blind stick fallback (1.8.3, 1.9.0).** `ue3: engine not found (GObjects found, names found, property offset field missing)`. The accepted name table was a **decoy array** whose chunk 0 and chunk 1 slots hold the same
  pointer (an address inside the exe; the real chunk 1 is on the heap); chunk 1 names read from inside other entries come out as tails ("nlineEventSet"), which are still identifiers and passed the 3/4 rule of 2026-10-26, and `Matrix`/`Vector`/`Rotator` (class
  `ScriptStruct`, chunk 1) never matched. Real table `exe+0x17B33D0` (text at entry +0xC); ME3: GObjects `exe+0x1887E40` (153259 objects), Offset +0x94, mask +0xD0, SuperField +0x60, `GamePlayers` +0x498, `Player.Actor` +0x68, `Actor.Rotation` +0x114,
  `Controller.Pawn` +0x3BC, `Actor.WorldInfo` +0x198, `WorldInfo.Pauser` +0x670. Fix: reject a chunk-array candidate when two chunks the sampled names use are the same pointer or null (module `find_names` and `ue3tool.py`). Not verified in game then.
- 2026-10-29 **Hitman 3: small hitches turning with the gyro (stick smooth) at a 100 FPS cap: uneven sensor time per frame.** `MotionTrace=120` (1.9.0, DualSense USB, gyro sweeps at a wall): Gyro4All's frames regular (3795/4394 at 10.0 ms); ~485 samples/s, sensor intervals
  1.3-3.8 ms; SDL reads at `gl_update`, so every sample's arrival is the frame time and GyroLib's burst delivery never engages. The sensor time inside each 10 ms frame varies 8-12 ms and the turn per frame follows it (sd 0.19, correlation 0.93 with the
  frame's sensor span); the stick turns by frame time, so it stays smooth. **Implemented: sensor-time pacing in the core** (`src/core/sensor_pacer.hpp/.cpp`, `host.cpp`): `SensorPacing=1` (default) / `SensorPacingDelayUs=-1` (automatic), re-read on save. GyroLib's samples
  (observer) give sensor and arrival times; host time = sensor + the lowest arrival-minus-sensor offset of the last 2 s. Each update's GyroLib turn becomes a segment of a timeline; each frame gets the turn up to (frame - delay), the last rate carried forward past the
  last report (at most 20 ms after the fix below). Automatic delay = median lag of the last report behind the frame. Per axis the frame's turn is clamped to 0.5-1.5x of (rate at the target x frame time) with the sensor motion's sign (never a step back; the 0.5 floor
  stays: allowing zero left 10-16 frames stalled mid-sweep). A GyroLib turn in an update without new reports (its burst delivery, BT pads) flushes what is owed and leaves GyroLib's turn unpaced for 1 s. Gate closing, a 100 ms stall or a sensor clock restart drop what
  wasn't played back. Status line `sensor pacing: delay, frames paced, % extrapolated, frames left to GyroLib's burst delivery, S stalls`. Replay of the trace: jitter 0.238 -> 0.090 (automatic delay) / 0.094 (delay 0). **In game (DualSense USB, ~160 FPS, sweeps):** raw
  0.308-0.321 -> paced 0.082 (automatic) / 0.117 (delay 0); totals kept; no frame against GyroLib's sign; the automatic delay is ~7% smoother than 0 and follows the motion more closely, 0 is ~2 ms earlier. **Hard-stop test (~30 fast wrist turns of 300-1800 deg/s, each stopped and
  held):** two faults fixed: a 143 ms game stall (62 reports in a frame; the 1.5x clamp trickled 7.2 deg out and left a ~0.25 deg offset) -> a stall (frame or report gap over 100 ms) now sends what is owed plus the update's turn at once and restarts the timeline; and reports
  stopping for 12.6 ms mid-turn at ~950 deg/s -> extrapolation cap 10 -> 20 ms. After: paced minus GyroLib cumulative p50 0.25 -> 0.008 deg, 300 ms after a stop mean 0.14 -> 0.03 deg. Game stalls of 144-189 ms were the game's (Gyro4All's frame max 0.61 ms).
- 2026-10-29 **007 First Light (Steam, Glacier, `Retail\007FirstLight.exe`): the frame hook found, then the camera.**
  - **Frame hook.** 1.9.0: `engine: Glacier (detected)`, then no gyro frame, so GyroLib never starts. The exe imports `GetMessageW`/`DispatchMessageW` only (a pump thread of its own blocked in `GetMessageW`; the game loop runs on the main thread, as RE7). Unpacked, MSVC RTTI
    (`ZGameLoopManager` vtable exe+0x2D0B628, ctor exe+0x7AC3A0, static object exe+0x5CF8280). In this build it is a registry of named **game-loop events** (`Start`, `Stop`, `Paused`, `Resumed`, `GameplayStart`, `GameplayStop`, `IntroCutStart`, `LoadScreenGone`, `SavegameRestored`, ...; exe+0x7AD0C0
    register, +0x7AD320 unregister, +0x7ACFA0 raise). Main loop from the CRT entry: exe+0x2A8E3B0 -> WinMain 0x46430 -> ... -> 0x3E150 (the loop) -> **0x49C10 (one frame; false = quit)** -> 0x4A300 (the frame's work: frame limiter, `ZGameLoopManager` +0x18/+0x20 times, +0x98 loop state 3 = running).
    **Hook point, data only:** 0x49C10 (at exe+0x4A218) loads a 32-byte delegate from **`ZGameLoopManager` +0xB0** (q0 member fn, q1 low dword this adjustment, q2 static fn, q3 object) and calls the frame through it when set; live all zero. The module (`frame_source`, when the exe imports neither
    `PeekMessageA` nor `W`) finds the wrapper by its code (`kWrapperCode`, exe+0x4A218 -> exe+0x5CF8330), waits for `ZGameLoopManager`'s vtable at wrapper-0xB0 (up to 5 min), and sets only the delegate's static fn (+0x10, one locked 8-byte exchange from 0) to `loop_frame`, which runs the gyro frame and then the
    frame's own delegate; checked every second (put back if cleared, left alone if something else fills it). Log `glacier: the exe never calls PeekMessage: the gyro frame runs in the game loop`. **Tested:** wrapper set 187 ms after start, GyroLib starts on the first loop frame, F10 panel works (DX12), ~79 gyro frames/s vs ~157
    presents/s (frame generation on), frame avg ~110-130 us.
  - **Camera search (read-only searches, write tests, two one-hit cdb breakpoints, in-mod WriteWatch).** Nothing of HITMAN 3's camera carries over: RTTI shows "Knt" kinetic cameras and game camera entities (`ZSphericalOrbitGameCameraEntity` (69 live), `ZKntHumanoidCamera`, `ZCylindricalOrbitGameCameraEntity`,
    `ZStateDrivenGameCameraEntity`, `ZPlayerCameraOrientationLimiter`); the first sampled are configuration, not the live view. Glacier is **Z up** (camtrace `vectors` assumes Y up: heading atan2(y, x), pitch asin(z) in the scratch variant). The view has 48 copies (10 in static data, e.g. exe+0x5E7B240); yaw copies
    (-(heading) - 90 deg) in `ZAudioManagerWwise` (exe+0x4A234C0) are written each frame from a `ZKntAudioListener`'s transform: copies. `ZCameraManagerMain` static at exe+0x5D1B200 (vtable exe+0x2D897E0; vfunc +0x38 returns the active camera entity). The camera and player live in the **Gameplay World ("Gpw")**, a
    data-oriented simulation fed through input queues (`Gameplay::TInputPool<SGpwInput_...>`: `PlayerCameraSetSphericalCoordinates`, `SetPlayerCameraWorldHeading`, `AddPlayerCameraOffsetInput`, `BlockPlayerCameraInput`) in a **2.7 GB private region** (camtrace skips regions over 2 GB; two 7.4 GB snapshots ran it out of memory). A yaw/pitch pair in
    radians at `<component> + 0x10C/+0x110` is written every frame from the camera entity's quaternion: a copy.
  - **The right stick followed from the pad to the camera:** `scePadReadState` in `ZDeviceGamepad_DualSense` vfunc 9 (exe+0x993C60; right stick at device+0x144/+0x148, device in the 2.7 GB region); in the Gpw (`[exe+0x64528E0]+8` is a table of component arrays {base, stride}; the player is entity 0) a per-frame input record is copied
    into the **player input component** (+0x558/+0x560; +0/+4 right stick, +0x20/+0x24 left). **Dead end that took the character, not the camera:** the "look input pipeline" exe+0x17CBE20 reads +0x20/+0x24, so it is the **move** pipeline; the first injection (a rate added to the control component +0x1210 +0/+4/+8) hooked the character's locomotion (the gyro jittered
    the movement). The "derived view" yaw (W1 +0x88 +0x10C/+0x110) is atan2 of a target position minus the character's position (a look-at/aim heading), not the camera's state. **Dead end that crashed the game:** killing an attached cdb leaves a hardware breakpoint in the game threads' debug registers (007 pauses when it loses focus, so runs started in
    this app's window never hit); camtrace `bp` got `--timeout` (breaks in with DebugBreakProcess, `bc *`, detach). Never wrap `bp` in `timeout`. In-process traces replaced cdb (core `WriteWatch`; `glacier_look.cpp` provides the name `input`): `r:input` (+0) was only written by the copier exe+0x1914931 and read by the idle check exe+0x1A39681 (the camera doesn't read the stick from this
    component); the queued record only by exe+0x14FD4D8; the stick reaches the camera by another path. Steam updated the game at 13:28 on 2026-10-29: code moved ~+0xFE0 (Gameplay World global to exe+0x6452CA0); code patterns found everything again.
  - **The camera's orientation is a quaternion** (paused-view comparisons: every unit float4/float3 and double in the big RW regions kept when it rotated by the view's angle; no persistent float angle exists). Write tests while paused are not conclusive (pausing may re-sync the camera); live spin tests (a few degrees every 30 ms for 3 s) on the copies had no effect (rewritten every frame).
    **Following the writers back with in-mod `WriteWatch=<addr>`:** derived view (exe+0x17CDE80) <- per-entity record table `[exe+0x6452BE8]`+0xB30 (the Gpw's input queue) <- a queued record (exe+0xC23507, pushed by exe+0x18A6B90 from `[[exe+0x3E9AE20]+0x10]`) <- the **active camera**'s transform (exe+0x540539; handle at `[exe+0x3E9ADE8]+4`) <- the camera entity's transform
    {quat, pos, prev quat, prev pos} in `[[exe+0x3E9ADA0]+8]` +0x30/+0x38 (exe+0x4FE5B8, dirty entities only; quaternion from exe+0x538560 (a look-at when bitset +0x720 is set) else exe+0x564DD0 from component +0x1E8 = {pivot, offset, shoulder offsets, up}) <- the offset (exe+0x545687 clears it, exe+0x52E0A5 fills it) <- **the orbit update** (loop at exe+0x52DEB0).
  - **The orbit camera's state (persistent, integrated by the game):** camera world `[exe+0x3E9ADA0]` (+8 component table), per camera entity: **+0x500 (stride +0x508): radius, yaw, pitch (radians), radius/yaw/pitch rates (+0xC/+0x10/+0x14, set by the right stick), yaw/pitch offsets (+0x18/+0x1C)**; each frame `angle += dt * rate`, clamped by **+0x558 (stride +0x560): radius, yaw min/max,
    pitch min/max** (exe+0x51D0F0), wrapped to +-pi, then turned into the offset around the pivot (exe+0x5640A0). Live: radius 2.0, yaw 141.35, pitch -4.15 (up negative), limits yaw +-180, pitch -60..75. Spin test on the yaw (+0x504): 62 writes of 2 deg turned the view +122 deg and the game kept it.
  - **Implemented, tested in game (DualSense): works.** `glacier_look.cpp`: code patterns find the camera world (the orbit update loop, which also pins the +0x500/+0x508/+0x558/+0x560 offsets), the active camera global, the Gameplay World and the player update (its hook only tells when gameplay runs). Each gyro frame (game thread, before the frame's update) adds the turn to the active orbit camera's yaw
    (`kYawSense +1`) and pitch (`kPitchSense -1`), pitch clamped to the camera's limits, yaw wrapped; no turn when the active camera has no orbit state. Log `glacier: orbit camera <handle> (state ..., limits pitch ..)` once per camera (16 kept). In 7 minutes it followed four orbit cameras (13020057 limits -60..75, 13020086, 1302006F, 13020067 limits -75..75). No recenter.
  - **Indoors and the pause menu:** the player's locomotion update stops indoors, so the gate is an inline hook on the orbit update (exe+0x52DDE0, the function around the loop, found from the unwind table with `RtlLookupFunctionEntry`, chained fragments followed); the orbit update keeps running behind the pause menu, so also `ZGameLoopManager` (wrapper - 0xB0) +0x98: 3 = running, 2 = pause menu (ZGameTimeManager +0x90 = 1 when paused would also do).
  - **Look-at cameras (L2).** Some orbit cameras look at a point (bitset `[[world]+0x38]+0x720`, point at component +0x1A50 stride +0x1A58, exe+0x538560): the **aim camera (1302006B, limits -80..80) ignores its orbit angles and follows the point**; the normal look-at cameras (13020067 with a weapon out) keep the point but follow their angles. The gyro turns both: the point about the camera's position
    (heading -= yaw, elevation += pitch within limits) and the angles. **Aim freezes, three causes:** (1) when the aim ray hits nothing the point is ~1e8 m along the view: the 1e4 m sanity limit skipped it (limit now 1e12 m); (2) ruled out: the game moving the written values after the switch, or a different rendered camera; (3) **L2's zoom (0.4-0.5 s, shorter with a weapon) runs on a transition camera without an orbit state**
    (entity 0x11E with a new generation each time, e.g. 1302011E, 1303011E, between 13020067 and 1302006B both ways); the orbit update integrates every orbit camera in its list (argument +8/+0x10: begin/end of 16-bit entities), active or not. Fix: **while the active camera has no orbit state, the gyro turns every orbit camera in that list** (points included); the game re-aligns 13020067 to the aim camera's view when it switches
    back. Tested (user): the gyro turns the view during the zoom with and without a weapon (with L2 activation and always-on; transition entity 0x105 in that game, so it is told by having no orbit state, not by its index). Not checked: cover cameras (13020061, 1302008E, 1302009E) after a cut that turned them, cutscenes.
  - **Log cleanup:** removed the 2 s calibration line (~1800 lines/hour); the camera line once per camera; the transition line (`glacier: transition camera <handle> for N ms: N gyro frames (N turned cameras), asked yaw .. pitch ..`) stays for the first 12; the core's status block (4 lines) now every 30 s instead of 10 s (`kStatusMs` in `host.cpp`).
- 2026-10-29 **007 First Light: a Switch Pro controller (DirectInput, no Steam Input) shown as XInput but never read; fixed with an engine-neutral WMI answer, user-verified.** Log: `shown as XInput controller 0`, then `game polls per slot 0/0/0/0`.
  The input manager's DirectInput device callback exe+0x994820 (guidProduct at +0x14) first matches the Sony product GUIDs, then calls exe+0x994F40 (rcx ?, rdx = &guidProduct, BOOL): Microsoft's WMI `IsXInputDevice` sample; true -> an XInput device (0x1B0 bytes,
  `ZDeviceGamepad_XInput_Windows`) whose slot is the first from the manager's next-slot counter (+0x48) up to 3 where `XInputGetCapabilities(slot, 0)` succeeds with SubType 1, asked once (none: slot -1, never polled); update exe+0x99BF90 calls XInputGetState([this+0x188]).
  Same scheme as Battlefield 4.
  - Engine hook first (`glacier_xinput.cpp`): from the game's first DirectInput8Create, functions that `lea` the wide "IG_" string whose callers test the result (exactly one: exe+0x994F40), hooked with MinHook, answers 1 for Nintendo controllers when the translation is on; core `xinput.cpp
    listed_as_xinput(vendor, product, wait)`: Glacier doesn't wait, so a listed controller not shown yet reads as a connected gamepad in the first free slot until the frame decides (`g_listed_pending`); BF4 keeps its 1 s wait.
  - **Engine-neutral fix on top** (`src/core/xinput_wmi.cpp`): the check's WMI query is answered differently. `CoCreateInstance` (game modules' imports; combase.dll's export inline on protected exes): when the game creates CLSID_WbemLocator, an in-process class object of our own (CLSID_WbemClassObject) gives
    fastprox.dll's `CWbemObject::Get` (IWbemClassObject slot 4), hooked inline with MinHook (all 235 Win32_PNPEntity instances share that Get). A `DeviceID` starting `HID\` without `IG_`, whose VID/PID (USB `VID_xxxx`, Bluetooth `_VID&0002xxxx`) is a present HID game controller (SetupAPI + hid.dll: usage page 1, usage 4/5/8; Sony skipped
    with XInput=1 when the game has Sony's pad library) reads as `HID\VID_xxxx&PID_xxxx&IG_00\<instance>` and `listed_as_xinput(.., false)` is called; calls from Gyro4All, gyrolib.dll and SDL3.dll pass untouched; the controller list is re-read when older than 2 s. Covers any DirectInput pad (8BitDo in DInput mode, generic).
    `VtableHook` moved to `src/core/vtable_hook.hpp`. **Dead end (crashed 007 at start, stack overflow):** the first version patched WMI vtable slots (IWbemLocator::ConnectServer 3, IWbemServices::CreateInstanceEnum 18 / ExecQuery 20, IEnumWbemClassObject::Next 4) in place, and the Steam overlay hooks the same ConnectServer and
    CreateInstanceEnum, so the two hooks called each other. **Verified in game** (inline `Get` version; Steam Input off): `the game creates a WbemLocator` at 10 s, `IWbemClassObject::Get hooked` 70 ms later, `057E:2009's DeviceID: shown as an XInput one` 5 s before the game's first DirectInput8Create, `the game polls XInputGetState`,
    300-1500 polls/10 s on slot 0; no crash with the Steam overlay; the DualSense also works (game's own support, 64-byte USB reports). Not covered: other forms of the check (IG_ in Raw Input/SetupAPI names) and controllers DirectInput doesn't list. Not tested: BF4 with this build, 8BitDo/generic pad, BT Pro controller.
- 2026-10-29 **Control (Steam 870780, Ultimate Edition, March 2025 build): Northlight engine module (`src/engines/northlight/`, plan in `games/Control/`); the gyro works (user: "feels right").**
  - **Recon.** Northlight (Remedy), native x64, no packer, no anti-cheat. `Control.exe` (90 KB, .NET) is the launcher for `Control_DX12.exe` (timestamp 0x67e06bf2) or `Control_DX11.exe` (0x67e06e49). Modular: engine in `<module>_rmdwin10_f.dll` (DX12) / `_rmdwin7_f.dll` (DX11): `rl_`, `app_`, `input_`, `coregame_`, ... with **decorated C++ exports** and RTTI. Camera
    classes: `CameraComponentState@coregame` (exports `getRotation`, `getMatrix`, `getInterpolatedTransform`, `getView` (`PerspectiveView`), `getInterpolatedFOVInRad`), `PlayerCameraComponent(State)`, `TailCameraComponent`, `GamePlayerCameraMovementComponent(State)`, `FPSCameraComponent`, `FreeCameraComponent`, `PhotoModeCameraComponent`,
    `CameraManComponent`. `PeekMessageW/GetMessageW/GetRawInputData` imported by `app_rmdwin10_f.dll`; `rl_rmdwin10_f.dll` wraps XInput (`rmdXInputGetState`) and loads it at run time. No libScePad, no HID. `winmm.dll` imported by `bink2w64.dll`, `navigation_rmdwin10_f.dll`, `wtf.dll`. Module: `detect` = `coregame_rmdwin10_f.dll`/`_rmdwin7_f.dll` next to the exe; `is_launcher` =
    `Control.exe`; window class `AppWindowClass`.
  - **Frame:** the DllMain thread never pumps; the game window belongs to another thread (PeekMessageW on it ~580 calls/s from `app_rmdwin10_f.dll+0x548F`): `pump_window_class()` = `AppWindowClass`.
  - **XInput:** inline hooks on all XInput exports were MH_OK but 0 game polls: **the Steam overlay hooks `xinput1_4` in front of ours** (`xinput1_4!XInputGetState/SetState` jump to `gameoverlayrenderer64.dll+0xd9c00/+0xd9d90`, no call-through even with Steam Input off), and `rl_rmdwin10_f.dll` tries xinput1_4 first (GetProcAddress results at `rl_rmdwin10_f.dll+0x3a28a0/+0x3a2898`;
    `snd_rmdwin10_f.dll` has xinput9_1_0 GetCapabilities/SetState). Fix: `hooks::redirect_slots` searches the non-executable sections of every game module, not only the exe; Northlight's Control prefix `rl_rmdwin` (the inline PeekMessageW hook catches app_'s pump). Log `hooks: xinput1_4.dll!XInputGetState slot at rl_rmdwin10_f.dll+0x3A28A0 (an import table of the game's
    own) now points to Gyro4All`. **User-verified:** 650-740 polls/s answered with the translated controller; sticks and buttons work. Cursor gate: arrow cursor in menus (`flags 1, cursor 0x10003`), `flags 0, cursor 0` in gameplay.
  - **Camera from exports and RTTI (read-only):** `CameraComponentState::getView` = `this+0xC0`; vtables (2025 DX12 build): `CameraComponentState` coregame+0x5d6988; in the exe `PlayerCameraComponentState` +0xe45100, `TailCameraComponentState` +0xe56ad0, **`GamePlayerCameraMovementComponentState` +0xe2b068**, `FPSCameraComponentState` +0xe1db50, `FreeCameraComponentState` +0xe1e158,
    `PhotoModeCameraComponentState` +0xde54b8, `CameraManComponentState` +0xdfe7c8. In game: 59 `CameraComponentState`, one of each special camera, two `GamePlayerCameraMovementComponentState`. World +Y up; camera looks along local +Z, no roll; every camera state's `+0x40` is the view quaternion, `+0x50` the position. `GPCMovement+0x40` (copies +0x60, +0xB8) is the unit look direction;
    `+0x2E0/+0x540/+0x820` a world point ~120 units along it. No yaw/pitch angles. `write-test +0x40`: undone (copy). `camtrace bp` (one-hit, cdb `-pd`, user saved first): `+0x40` written at `exe+0x3e4165` in the component's per-frame update: `+0x40` = normalize(`+0xB8`), stored only if changed; the stick input scaled by `[r10+1E0h]` goes to `exe+0x3e4630(this, &input, xmm2, xmm3, dt)` then
    `exe+0x3e4aa0`, `exe+0x3e4d20` (the turn of `+0xB8`). **`write-test +0xB8 --yaw 20`: kept** (+0x40 and the player camera's quaternion followed; the user saw the view jump 20 deg). **The source: rotate `+0xB8` every frame** (yaw about +Y, pitch about the camera's right axis).
  - **Module:** heap scan for the vtable (4 objects: two on a thread stack, the live one, and an unused second heap instance whose `+0x40` isn't its `+0xB8`); the live one is picked once gameplay begins (~45 s in). The per-frame check only verifies the vtable and the look vector's length (the scan's full test fails for a frame after a gyro write or while turning fast and dropped the component 8 times in 30 s); rescan every 1 s (was 5 s) while there is
    no component (a respawn replaces the camera entity; the new one picked ~1 s after it is filled).
  - **Smoothness (job system):** the camera update (`exe+0x3e3be0`, via `r::experimental::JobSystem::executeNextJob` -> `r::FlowUpdateGraph::update` -> exe+0x383d96 -> exe+0x517853) runs on a **worker thread**, not the pump thread that writes the gyro (~2 per frame; 248 camera updates/s at ~123 presents/s). Direct writes: 0-3 gyro steps per update and writes between the update's read and write lost (step jitter
    0.436 deg median with 274/1079 steps under half; stick 0.124-0.152 even). Fix in stages: (1) hook the update (found by its unique `+0xB8` -> `+0x40` copy code `48 8D 57 40 0F 28 C4 0F C2 02 00 0F 50 C0 83 F8 0F 74 ?? 0F 11 22` at exe+0x3e4152, and its unwind entry; one argument rcx = the component; `apply` queues the turn, the hook applies it right before the game's own update; a turn untaken for 100 ms is dropped): "much smoother, similar to the stick" but
    uneven; (2) running totals with QueryPerformanceCounter times, the hook reads the totals at its own time; (3) the hook reads at a frame clock of its own (advanced by the average update interval EMA 0.1, pulled 10% per update toward real time minus 6 ms, never backwards, reset after 100 ms without updates or 50 ms off), totals interpolated between the gyro frames: step variation 0.038 (stick 0.024; previous 0.204). Costs ~6 ms latency.
    **Bug: the "uncontrolled" gyro after the hook was the core stick fallback:** with the hook `apply` only queues the turn so `view_angles` right after showed the camera unmoved, taken as undone writes (fallback every 1-3 s, saved wrong `StickFallbackLearned=` lines into `profiles\Control_DX12.ini`, removed with the user's OK). Fix: `view_angles` returns false while the update is hooked (the hook's writes are part of the game's own update). **User: gyro aiming "feels right"** (DualSense Bluetooth, Steam Input off, activation on L2/L1 press). Not covered: photo mode, free camera, cutscenes (only the mouse cursor gates), DX11 exe, USB.
- 2026-10-29 **CONTROL Resonant (Steam 3669870, Northlight): recon, detected by the Northlight module** (not run with Gyro4All). One exe `CONTROLResonant.exe` (99 MB, timestamp 0x6ac4318a), DX12 only, unpacked, no Denuvo/anti-cheat, single player (`nakama-sdk.dll`, `steam_api64.dll`). Data `data_pack2\generic|pc\*.rmdtoc/*.rmdblob`. Imports `PeekMessageW/GetMessageW` (prefix ""), `WINMM.dll`, `VERSION.dll`,
  `XINPUT1_4.dll` (XInputGetState), `HID.DLL`, `SETUPAPI.dll`; strings `libScePad_static` (Sony's pad library linked in), `GameInput`, Wwise 2024.1. Camera classes RTTI: `PlayerCameraComponent`, `TailCameraComponent`, `FPSCameraComponent`, `FreeCameraComponent`, `PhotoModeCameraComponent`, `CameraManComponent`, `CameraInputComponent`, `CameraLockOnComponent`, `CameraSetComponent`, ... (ECS, `heron::*`).
  **The game has a gyro system:** `coregame::gyro_input::gravity_vector::system(...)`, global `sg_gyroInput` (only a gravity vector named); check the options menu: if it offers gyro aiming, Gyro4All must stay off or replace it. The user's folder has ReShade (RenoDX addons) and SCSKiller (`d3d12.dll`). Detection `data_pack2\pc\*.rmdtoc`; `is_launcher` only `Control.exe` in a Control folder.
- 2026-10-29 **Ghostrunner: a player's DualSense buttons didn't reach the game; not reproduced.** Retest on Epic (UE 4.26, 1.9.0, DualSense Bluetooth, no Steam Input): no Sony library and no HID native sign; the game polls `XINPUT1_3!XInputGetState` (re-hooked after `EOSOVH` rewrote it); Gyro4All shows the DualSense as XInput 2.2 s after it starts polling; buttons and sticks work. Open: a build with a Sony library that never opens, reads or closes the DualSense would keep auto mode on "native support" forever
  (`sony_sign_holds` always true with a Sony library; `dualsense_closed_unread` needs an open and a close).
- 2026-10-29 **Bug (user): DOOM (2016) Vulkan on AMD, the F10 / pad-shortcut panel invisible in game but capturing input; in the front end shown with its top cut off** (1.8.3, `DOOMx64vk.exe`, 3200x1800 on a 3840x2160 desktop, AMD GPU; not reproduced on NVIDIA 3840x2160). One swapchain/window all session, no Vulkan error. Suspected cause (unconfirmed): gyro4all.dll's Vulkan renderer took the queue/family of the first present and submitted every later draw there; a later present from another queue (DOOM's async compute on
  AMD) means another thread's queue used without external synchronisation and drawing into an image owned by another family with no ownership transfer, undefined on AMD. Fix (`src/panel/panel_vk.cpp present`): the panel submits on the queue being presented; a new family rebuilds the frames (pools per family) and re-uploads ImGui's textures; a family without graphics skips the panel and, with no present seen, the panel closes after 250 ms instead of capturing input
  unseen. Logs `Vulkan: the game presents from queue ... (family N) now, not ...`, `the panel's last submissions not done after 100 ms`. Resolved in the AMD entries below. Also seen: `motion source 0 ... the controller was reopened` every few seconds.

## 2026-10-30 Alan Wake 2 (Epic): no gyro frame, panel never attached; camera found; steps fixed

- Detected as Northlight by `data_pack2\pc\*.rmdtoc`. One PeekMessageW only, on the window's thread (AppWindowClass), from `AlanWake2.exe+0x1859487`; the pump at `+0x1859481` is one PeekMessageW followed by a blocking GetMessageW/TranslateMessage/DispatchMessageW loop (CONTROL Resonant's exe has the same shape). Fix: the Northlight module runs the gyro frame on its own thread, woken by each Present (`overlay::on_present`, 8 ms timer without one), for every
  Northlight game but Control (`frame_source`, as Frostbite); `window_class()` is `AppWindowClass` for all. Core: the game makes a D3D11 swapchain (`dxgi.dll`) ~2.4 s before its D3D12 one and never presents to it; `overlay::attach` now waits while the D3D10/D3D11 target hasn't presented since its capture (`panel_host::target_has_presented`) or has been idle 500 ms.
  The game reads the DualSense itself through HID (Sony's library, report 0x01). Verified (Epic, DualSense): `northlight: gyro frame thread`, `DX12 panel ready`; gyro as right stick (blind fallback) on in play, off with the cursor. The user had to rename the game's own `msvcp140.dll`/`msvcp140_2.dll` (14.34.31938).
- **Recon (static):** no `GamePlayerCameraMovementComponentState` and no match for Control's update pattern; `content::GamePlayerCameraMovementComponent` is only content (tuning), reached through `bigfish::component::CameraMovementContentWrapper`. The gameplay camera is a real ECS (`ecs::World`, `DefinitionComponentEntry<T, access, ...>`, access 2 = read, 3 = write), components plain structs (no RTTI). `bigfish::tailcamera::update` reads PlayerInput etc. and writes
  `bigfish::component::TailCameraState` and `coregame::component::CameraView` (the over-the-shoulder camera's own state); `bigfish::cameramixer::*` write mixer outputs (writes likely undone); `FreeCameraState*` for photo mode/free camera. Exe plain sections, no Themida/Denuvo/anti-cheat strings.
- **Source (camtrace, Epic build):** `snap`/`vectors` (90 deg stick turn): 49 turned copies (view matrices near `exe+0x3c15d80`, forward row `exe+0x3c0d248`; undone). `find-vec` before/after a second turn: 1493/1167 copies; write tests (`--yaw 20`): one heap copy kept the write **and every copy read after it was 20 deg further: the source** (a sparse region with entity-id-like ints: an ECS component column). `bp`: written every frame by `exe+0x191a958` in
  **`exe+0x191a4b0`** (`.pdata` 0x191a4b0-0x191a99e), called from `exe+0x1919499`: with rsi = the 6th argument, a float 5th argument (dt) and 7th/8th pointers, it reads the unit direction at `rsi+0x00` (y up), converts to two angles (`exe+0x1f32980`), adds the stick's rates times dt (`rsi+0x90` yaw, `rsi+0x98` pitch) plus a timed turn driven by `rsi+0xdc` (quick turn), wraps yaw into `rsi+0x8c`, clamps pitch (two scaled globals)
  into `rsi+0x94`, rebuilds the direction (`exe+0x3a7230`) and stores it at `rsi+0x00`. So the direction is the state the game turns from each frame (a turn written before this function runs is kept, with the game's own pitch clamp), same convention as Control's `+0xB8`.
- **Implemented:** `aw2_camera.cpp` hooks the update (signature `48 8B D9 48 8B 75 6F C5 F8 10 06 C5 FB 11 44 24 40`, once in the exe, + unwind-table function) for every Northlight game but Control; the first camera state it runs on is turned; another takes over once that one hasn't run for 100 ms; gameplay while the update ran in the last 100 ms (and no cursor). Control's queue, frame clock, look-vector turn and code search moved to `look_queue.cpp` (`LookQueue`), shared.
  **Alan Wake 2's update runs on a fixed 30 Hz step** (dt 33.3 ms at p10/p50/p90) while rendering ~68 fps (updates on every 2nd or 3rd frame); occasional steps (3-5 over 1.8x the neighbours per 5 s) because LookQueue read the totals 6 ms behind real time (Control's frames ~4 ms apart) but here Gyro4All's frames come once per Present (~15 ms), so the read was often past the newest frame. Fix: the delay is at least 1.5x the average spacing of `add()` calls
  and the hook passes the game's dt to `take()`, which advances the clock by it. **Verified (user, Epic, DualSense): "Steps gone"** (0-2 doubled steps per window, was up to 5). Not covered: aiming, character switches, photo mode, cutscenes. The 5 s `camera steps` measurement was removed after the test.
- 2026-10-30 **DOOM (2016) on AMD: cause confirmed, panel ABI 5, mouse fixed.** Second AMD log (queue fix build): panel fine in startup screens (queue family 0), but from the Campaign/Multiplayer/SnapMap screen every present comes from **queue family 1** (AMD's compute family, DOOM's async
  compute; queue families `0:15 1:14 2:12 3:0 4:32`), which can't draw, so the earlier fix skipped the panel (`renderer not ready`). Fix: the panel draws on the game's graphics queue when the present's queue can't draw. winmm.dll (`src/core/panel_vk.cpp`): `vkCreateDevice` reads the queue families' flags
  (`queue families, index:flags`); the first queue the game gets from a graphics family is the draw queue, passed in `g4a_vk_present` (ABI 5: `draw_queue`, `draw_queue_family`, `concurrent`, `lock_queue`); once presents come from another queue, the game's `vkQueueSubmit`, `vkQueueSubmit2(KHR)`, `vkQueueBindSparse`,
  `vkQueueWaitIdle` on the draw queue and `vkDeviceWaitIdle` take a recursive lock (hooks on the import table and the interposer's exports) that gyro4all.dll also takes around its submission. gyro4all.dll (`panel_vk.cpp`): `pick_queue`; exclusive images get three submissions per frame (release on the present queue waiting on the game's semaphores,
  draw on the graphics queue, acquire back), concurrent images the draw alone; layout stays PRESENT_SRC_KHR; frames rebuilt when the present's family changes. Known gaps: a game submitting on the draw queue at the moment the lock is switched on; a game alternating present queues every frame. **User-confirmed on the integrated AMD GPU of their own PC:** panel opened in the front end and in game, used
  with mouse and pad; presents move family 0 -> 1 a second after the renderer starts and back/forth at screen changes (4 in 4 min); swapchain recreated at mode changes (1024x768 -> 3840x2160 -> 1920x1080).
  - **Mouse dead in game on AMD (no cursor):** DOOM's DirectInput mouse is **exclusive: cooperative level 0x5 (`DISCL_EXCLUSIVE | DISCL_FOREGROUND`)**, keyboard 0x16. Windows then neither moves the cursor nor sends mouse messages. `dinputpad.cpp` now also hooks `SetCooperativeLevel` (logged) and `Acquire`: while the panel captures an exclusive mouse, the game's first read unacquires it (`let go while the settings panel captures it`), its reads return idle and its `Acquire`
    reports success without acquiring; the first read after the panel lets go acquires again (`acquired again`). With the mouse let go the window got `WM_MOUSEMOVE` and ImGui followed. A second (likelier on NVIDIA, where the mouse had worked) cause in the panel code: ImGui's Win32 backend polls `GetCursorPos` only while it tracks no mouse area; a `WM_MOUSEMOVE` starts tracking and only `WM_MOUSELEAVE` ends it;
    gyro4all.dll passes messages only while open and clears ImGui's mouse at each opening (position -FLT_MAX), so after the mouse was used in the front end the leave arrived with the panel closed and in game ImGui never had a position again. Fix (`panel_main.cpp api_frame`): each opening passes `WM_MOUSELEAVE` and `WM_NCMOUSELEAVE` after clearing the input. Diagnostics: a second `input +..ms:` line with the window's mouse messages,
    OS cursor moves and the foreground state; the capture line lists the cooperative levels.
  - Test build for the AMD user (DOOM 2016, 6900 XT): `Gyro4All-v1.9.0.zip` repackaged at 1.9.0 (version kept by the user, so indistinguishable from the first 1.9.0 zip) with the uncommitted DOOM work (graphics-queue path, ABI 5, exclusive mouse let go, ImGui mouse tracking reset, diagnostics).
- Switch Pro Controller (shown as XInput, auto mode) in a game whose entry did not name it: works in menus and play, but the game shows a one-time "controller disconnected" alert when a save loads (data-driven `ActionPrimaryUserLoggedOutOrDisconnectedInputDevice`, trigger not found); the exe imports `XInputGetState` ordinal 2 (4-slot scan in `exe+0x20a2cf0`) and its IsXInputDevice (WMI sample with the Steam
  `28DE:11FF` exception, `exe+0x151ad29`) reads the Pro Controller as XInput; Gyro4All never hid it. Left as is (user's call).

## 2026-10-30 Alan Wake Remastered (Epic): Northlight detection and camera

- One exe `Game_f_x64_EOS.exe` (DX12 only), no `*_rmdwin*_f.dll` modules and no `data_pack2\`. Imports `XINPUT1_4.dll`, `d3d12.dll`, `dxgi.dll`, `xaudio2_9.dll`, `EOSSDK`, `fmod.dll`, `bink2w64.dll`; the pump is **PeekMessageA**; window class `AppWindowClass`. Data in the older layout `data\ep999-000.rmdp` + `.bin`. Detection (`northlight_engine.cpp is_aw_remastered`): `data\ep*.rmdp` without Control's coregame modules (Control is checked first). Frame on `frame_thread` like AW2's. **User-verified in game: "todo bien"**
  (DualSense shown as XInput controller 0).
- **Camera (camtrace, Epic build).** Plain sections, no Denuvo/Themida/anti-cheat strings; MSVC RTTI and classic camera classes (vtables exe-relative): `PlayerCamera` 0x769280, `TailCamera` 0x76e560, `AttachedCamera` 0x752928, `RailCamera` 0x76a360, `RevealCamera` 0x76b8a8, `PathCamera` 0x767ab8, `FreeCamera` 0x75c320, `CinematicCamera` 0x756b30, `DeathCamera` 0x758270, `Character` 0x754780. Statics: `exe+0xb05df0` -> PlayerCamera,
  `+0xb05e00` FreeCamera, `+0xb05e08` CinematicCamera, `+0xb05e18` DeathCamera. TailCamera: `+0x08` 3x3 rotation (rows right/up/forward, y up), position `+0x2c`; a write is kept ~0.3 s then eased back (smoothed output); copied from a stack matrix at `exe+0x2f008b` in TailCamera's update `exe+0x2ef3a0`, which builds it from a look direction (`exe+0x2f3d10` returns the global `[exe+0xb20980]`, `exe+0x15f4d0` turns it into yaw/pitch, the pitch gets
  `TailCamera+0x14c` added, `exe+0x14c4c0` builds the matrix plus a ~7 deg shoulder offset in yaw). Dead ends: `Character+0xbc` and a float yaw at `0x6f1f650+0xfc` (consumers).
- **The source: `[exe+0xb20980]`** (heap struct, no vtable): `+0x00` eye and `+0x0c` target, **`+0x18` the unit look direction** (y up, heading atan2(x, z)), `+0x24` yaw and `+0x28` pitch radians (derived by `exe+0x29b8a0`; undone). Write test `--yaw 20` on `+0x18`: kept and TailCamera followed. Written by **`exe+0x29f1b0`** (rcx = an object holding the look struct at `+0x50`, rdx = a 3x3 rotation; dir = M x dir, then `exe+0x2f5390` stores it and recomputes `+0x24/+0x28`);
  signature `48 8B DA 0F 29 74 24 30 48 8B F9 48 8D 54 24 20 48 8B 49 50 E8` (at +0xa, once); the method runs with the stick idle too (`PlayerInputReader`, vtable `exe+0x7694b8`, method at vtable+0xc8, called from `exe+0x180535`). `awr_camera.cpp` hooks the look turn at configure and turns the direction at `[reader+0x50]+0x18` before the game's own turn (LookQueue, no dt); AW2 and AWR share one `HookedCamera` table. **User-verified: "perfecto"**
  (`look turn hooked at Game_f_x64_EOS.exe+0x29F1B0`). Not checked: pitch clamp, aiming, Attached/Rail/Path cameras, cutscenes.

## 2026-10-30 Silent Hill 2 (remake, UE 5, `SHProto-Win64-Shipping`): camera probe (user, 1.9.0, DualSense)

- Same Bloober framework as Cronos (PC `SHPlayerControllerPlay_BP_C`, pawn `SHCharacterPlay_BP_C`, PCM `SHPlayerCameraManager_BP_C`) but Cronos' offsets don't carry over (`Pawn.View` +0x2A0/+0x420 read garbage). Probe run 1 (orbit radius 72-122): live test **`Pawn.SpringArm` raw +0x1E0,+0x348** and **`Pawn.View` raw +0x470,+0x4F8** both MOVE THE CAMERA; `Pawn.View` also turns the character; `Pawn.Camera` +0x1E0 turns the view in place; others outputs. Run 2 verified nothing. With the run-1 profile
  (default ControlRotation + `Match=Camera` SpringArm) the camera turned standing still but not walking and aiming moved the crosshair without turning James. **Profile with `Pawn.View` +0x470,+0x4F8 as the default view works "100%"** (standing, walking, aiming); the SpringArm view isn't needed (shipped profile is the single `Pawn.View` view; GAMES.md row).
- Why the probe learned the wrong one: `finish_tests` learned the first verified group in candidate order (SpringArm before View) and only one. **Probe fix (unreleased):** among several that pass, pick one that turns pitch too, then one that also turns the character (`ProbeGroup` carries `pitch_followed`, `turns_pawn`; `probe_groups()` sorts verified ones by that rank so `finish_tests` and `probe_suggestion` agree; `Gyro4All-probe.log` says which was picked and why). 695 checks; not re-run in game.

## 2026-10-30 Days Gone (Steam, UE 4.11 by Bend, `DaysGone.exe` in `BendGame\Binaries\Win64`): object array not found, then solved

- 1.9.0: `GUObjectArray not found yet`, 0 XOR-encoded loads, heap scans nothing; monolithic exe with SteamStub `.bind`. Read-only: **ObjObjects is the pre-4.20 flat `FFixedUObjectArray`** (`Objects*`, `MaxElements` 2097152, `NumElements` ~470k, in `.data` exe+0x4C122A0), FUObjectItem stride **0x10**, Object at +0; **GNames** global pointer (exe+0x4AA22F8) to a heap `TNameEntryArray`, FNameEntry characters at **+0x12**.
  UObject stock; SuperStruct +0x30, Children +0x38, UField::Next +0x28. Fix: `ue.cpp` accepts a flat object array (`flat_object_array_stride`, `g_obj_flat`) and name text at +0x12. In game (DualSense, no Steam Input): `layout (UProperty objects) SuperStruct=0x30 ChildProperties=0x38 Field.Class=0x10 Next=0x28 Name=0x18 ElementSize=0x34 Offset_Internal=0x50 sizeof(Property)=0x78`; PC `BendDefaultPlayerController_C`, pawn `BendDefaultPlayerPawn_C`,
  PCM `BendCamManagerBP_C`; **`ControlRotation` is ignored by the camera**. Probe captures "could not be compared" because UE 4.11's PCM property is `CameraCache` (not `CameraCachePrivate`): `probe_diff()` now accepts `.CameraCache.POV.Rotation`. Probe then found only outputs.
- Reflection walk: `BendCamManagerBP_C` (native `BendCamManager`): `m_camInstances` (+0x3600, TArray) one instance per mode (`BendPlayerCamFollow_C_0` exploration, Combat, Sprint, ManualAim, Crouch, vehicle ones, ~37). `BendPlayerCamFollow_C_0` (size 0x380): **+0x80 and +0x120 are FMatrix (forward, right, up, location)**, +0x160 a yaw-only frame (orbit pivot), no float yaw angle anywhere: the view is kept as matrices, which the probe's angle diff can't match.
  Write tests (user saved; `um backup create` `daysgone-saves`): **+0x120 forward and right turned 20 degrees about Z: KEPT, the POV yaw followed at once and stayed: the source**; +0x160 undone (output); +0x230 = -(pitch radians) undone. Pitch: forward and up of +0x120 turned about the right axis kept and applied the same frame (an earlier "delay" was the game not in front). The user saw the yaw and pitch writes on screen.
- **New view option `Matrix=1`** (with `Offsets=`): each offset is a float rotation matrix (FMatrix rows X forward, Y right, Z up, 16 bytes apart) instead of an FRotator (`ue::read_matrix_rotation`: pitch = asin(X.z), yaw = atan2(X.y, X.x), roll = atan2(-Y.z, Z.z); `add_matrix_rotation` rebuilds the rows as FRotationMatrix, roll kept, pitch clamped +-89). Documented in ADVANCED.md. First profile `Object=Camera.@BendPlayerCamFollow_C`, `Offsets=0x120`, `Matrix=1`: on foot the gyro turns the camera; aiming and the bike do nothing (other camera modes are separate objects, all `BendCamBase` with
  output matrix at +0x80 and source at +0x120; aim cameras derive from `BendCamManualAim`, per weapon; the bike's `BendVehicleCamFixedAim_C` too). `BendCamManager` +0x35C8 points at `BendPlayerCamFollow_C` even while other modes run (not the active camera). Pitch: the gyro wound the follow camera's source to -75 while the output stayed at -20.9 (the game's pitch limits are `m_fMinPitch`/`m_fMaxPitch` -0.95/1.34 on foot, -1.5/1.5 aiming).
- **Dead end: `ActiveMatrix=<offset>`** (select the camera whose matrix matches the POV): aiming added sway so the match flapped (`view: Aim`/`view: none` every ~1.9 s); dropped. **Solution: `BendCamManager` +0x35D0 is the camera stack** (native TArray<BendCamBase*>, newest first): walking `[Follow]`, aiming `[AssaultRifleAim, Follow]`, bike `[VehicleCamFollow, Follow]`; while blending entry 0 is a `BendCamTransition`. New view options **`ActiveList=<offset>`** (+ `ActiveListSkip=` classes): the view is active while the list's first entry past the skipped classes is of its classes (`Object=...@A|B|C`), views in profile order (Vehicle before Aim, because the bike's FixedAim is a BendCamManualAim);
  **`OutputMatrix=0x80`** brings back a source pitch beyond the output's (|source| > |output| + 1). Profile (all three views `Offsets=0x120 Matrix=1 ActiveList=0x35D0 ActiveListSkip=BendCamTransition OutputMatrix=0x80`; Vehicle's Activation can be set Off to keep the gyro off the bike). **In game (user): views switch cleanly On foot / Aim / Vehicle with no gaps**, `camera: confirmed ... view 'Aim'`. Saved to `profiles/DaysGone.ini`, GAMES.md row. Regression: Cronos works as before.
- 2026-10-30 **Mass Effect 3 LE: camera drift from the stick fallback (GitHub issue #2); `StickFallback=0` and an ME3 profile.** Report: drift while the gyro is active, direction set by where the right stick came to rest, none with the gyro off; DualSense wired/wireless, Steam Input on/off; the game reads the DualSense as Gyro4All's XInput controller. 1.8.3 never found the camera (decoy name table), so the blind stick fallback ran (also the cause of stutter turning with the stick); 1.9.0 (pre-release) found it and wrote
  `Actor.Rotation` directly but the fallback still started three times in 25 minutes (two ended at the first probe write; one lasted 61 s with the pad lying still, probe writes under `kMinStep` 0.11 deg give no verdict). **Cause:** `StickFallback::stick` sizes the deflection for a centred stick and `xinput.cpp`/`dinputpad.cpp`/`nativepad.cpp` add it to the raw right stick including its resting offset (RX +1156..1413, RY +1928..2185); slow turns and noise go out as pulses only `kPulse` (0.04) past the model's dead zone, less than the offset,
  so pulses toward the offset pass amplified and the rest fall inside the dead zone: zero-mean noise becomes a steady turn toward the resting offset (0.08 deg/s measured; a port of `stick()` reproduces it). Also: Unreal3 has no `limit_turn`; `nativepad.cpp` truncates the added byte (`uint8_t(...)`), a one-step bias toward left/up. Change: `StickFallback=0` (`Gyro4All.ini` or profile, read at start) keeps the fallback off (no detection, no blind mode; with no camera hook the gyro then turns nothing, logged once; also overrides `StickFallbackTest`); `profiles/MassEffect3.ini` sets it.
  Not a fix for the fallback itself.
- 2026-10-30 **ME3: `ue3tool.py` and `Unreal3::find_names` read a decoy name table.** `ue3tool.py find` stopped at `UProperty offset field not found`: it took `MassEffect3.exe+0x17AB058` (chunk 0 right, chunk 1 junk where a third of the names still read as identifiers), letting the 3/4-of-all-samples rule through; the real table is `+0x17B33D0`. Fix: 3/4 identifiers in every chunk in use (tool and module), plus upstream's repeated-chunk check. ME3 layout: GObjects `+0x1887E40`, Offset +0x94, ElementSize +0x74, ArrayDim +0x70, mask +0xD0, SuperField +0x60;
  scene `SFXEngine` -> `SFXLocalPlayer` -> `SFXPlayerController` (< `BioPlayerController`), camera `SFXPlayerCamera`, input `BioPlayerInput`. **First in-game run still no camera** (ME3Tweaks Mod Manager launch, Steam Input on): `find_names` ran 3 s after start when no sampled object used chunk 1 yet, so the per-chunk rule had nothing to reject the decoy with. Fix: when the Matrix planes don't read back (`find_members`) the table is a decoy: logged (`the name table at ... doesn't read Core.Object.Matrix's planes: a decoy`), remembered and skipped by the next `find_names`
  (cleared when nothing else fits). 698 checks.
- 2026-10-30/31 **Steam Input mouse in the gyro4all.dll panel: an experiment reverted, then our own Block/Convert (`src/core/steammouse.cpp`), user-verified.** User: the per-view `input.steam_mouse` row (Pass through / Block / Convert) shows in a DX12 game's panel but not in the static panel (GyroLib offers it only while a Windows mouse bridge is attached: `gl_overlay_win32_message` or `gl_sdl_attach_window`).
  - **Experiment (reverted by user decision):** a second `gl_overlay` as the window bridge (`WM_INPUT`/`WM_MOUSEMOVE` forwarded) plus the PeekMessage loop feed: the row appeared but did nothing. DOOM reads the mouse through exclusive DirectInput and registers no Raw Input, so the bridge never got the 3 device-less relative raw packets GyroLib needs to confirm a Steam stream (its low-level hook intercepts only after confirmation). Days Gone: `WM_INPUT 0` in gameplay with L2 held; low-level hook counts (injected 0, hardware 0) show Steam's gyro "mouse" never reaches Windows as mouse input there: the game uses the Steam Input API itself (GyroLib's Steam reader reports ok), so no mouse
    filter can help (turn the gyro off in the Steam layout). DOOM (no Steam Input API in its old steam_api64.dll): Steam's mouse *is* OS-injected (54-2833 injected motions per 10 s).
  - **Our own Block (`steammouse.cpp`)**, from GyroLib 1.3.1's source (MIT; `mouse_bridge.cpp`, `mouse_hook.hpp`, `mouse_route.hpp`: Steam's mouse detected as selected controller under Steam Input + >= 3 device-less relative `WM_INPUT` packets within 100 ms of injected motion; then its low-level hook returns 1 for injected motion while the game is in front, lease 100 ms; Convert uses the raw packets' deltas at 0.05 deg/count): a `WH_MOUSE_LL` hook on its own thread drops injected `WM_MOUSEMOVE` while the game owns the foreground and a 150 ms lease (renewed each frame) is fresh. Looser than GyroLib: any injected motion counts while Steam Input has the controller (AutoHotkey/DS4Windows would be blocked too).
    DOOM tests: (1) gameplay still turned: dinput8.dll reads motion with its own `WH_MOUSE_LL` installed on Acquire (newest hook first); re-installing after each Acquire (`dinputpad::mouse_acquires()`, `kReinstall`) changed nothing; (2) dinput8.dll resolves `RegisterRawInputDevices`/`GetRawInputData` at run time: Raw Input still carries injected motion after a low-level hook drops it; fix: inline hooks (`hooks::hook_function`) on `GetRawInputData`/`GetRawInputBuffer` that zero `lLastX/lLastY` of device-less relative packets while blocking (buttons and wheel kept):
    **Block works**. Parity with GyroLib: the setting is GyroLib's own per-view `context.<view>.input.steam_mouse` (`gl_setting_get`), so the row, texts, per-view values, inheritance and saving are GyroLib's; GyroLib shows the row only while one of its mouse bridges exists (`c->virtual_mouse && steam_input_available()`), so `overlay.cpp` again creates a `gl_overlay` next to the static panel (`attach_bridge`, `gl_overlay_process` before `gl_update`) that is never fed window messages (it only shows the row).
    Block and Convert take Steam's mouse everywhere while the game is focused, menus and the open panel included. Convert: the emptied Raw Input packets' counts are summed (atomics) and turned into the camera at 0.05 deg/count (yaw += x, pitch -= y), added only while the camera may turn; needs Raw Input packets. Double count fixed: `host_raw_input` reads each `WM_INPUT` through the same inline hook, so `hk_get_data` counts a handle once. **Mass Effect 3 LE (inline hook mode):** user32's raw input exports were already hooked by xinput.cpp/nativepad.cpp and MinHook hooks a target once: steammouse hooks win32u's `NtUserGetRawInputData`/`NtUserGetRawInputBuffer`
    (falling back to user32's). **User-verified (2026-10-31): Block and Convert work in DOOM 2016 (Vulkan, exclusive DirectInput mouse) and ME3 LE (DX11, protected exe, non-exclusive DirectInput mouse)**, with the row in the gyro4all.dll panel. Not verified: a game reading `WM_INPUT` itself (UE), DX10/DX9/OpenGL.
  - **DOOM pitch limit (found in the A/B):** the stick fallback fired only with Block when looking all the way up/down, because the id Tech module had no `limit_turn` (its `apply` clamps +-89 but DOOM's view stops short; with Pass through Steam's own mouse masked it). Fix (`idtech_engine.cpp`, deltaViewAngles paths): a view beyond 45 degrees that stays put for 40 ms (`kStuckMs`) while each turn asks for more pitch is taken as the limit (`idtech: the view stops at N degrees up/down`), per session; the first push may trip the fallback once. The `StickFallbackLearned=` line saved in DOOM's profile by those episodes (axial,0.300,1.00,1025.9,197.4,1) is still there.
- 2026-10-31 **ME3: XInput translation toggling every second (user log; not every run).** The watcher thread found "a real XInput controller" on every other pass: on that system's XInput DLLs (`xinput1_4.dll!XInputGetState` at +0x1750 and `xinput9_1_0.dll` at +0x1160, vs +0x9a60/+0x1b40 in the good run) the watcher's own call reached a Gyro4All hook through a chain `passes_through` doesn't know and was answered with the translated controller. Fix (`xinput.cpp`): the watcher thread is marked (`t_watcher`); `our_state` never answers it and the xinput1_4 inline hooks pass its calls straight on. New log line when the watcher's slot mask changes (`xinput: real XInput controllers in slots 0x..`). 700 checks; not tested.
- 2026-10-31 **`Unreal3::limit_turn`: the pitch limit learnt, so a push against it doesn't start the stick fallback** (PR 12 review: ME3 LE's fallback started while the gyro pushed against the game's pitch limit, which Unreal3 didn't trim: the game clamps `Actor.Rotation`'s pitch each frame and the core read that as undone writes). As in id Tech, the limit isn't read from the game (`Camera.ViewPitchMin/Max` aren't what every UE3 game clamps to,
  e.g. BioWare's `SFXPlayerCamera`): a pitch past 30 deg up or down (`kMinLimit`) that stays put for `kStuckMs` (40 ms) while every turn asks for more is the limit (`ue3: the view stops at N degrees up/down`), raised if the pitch goes past it, learnt again for each player controller (level loads). First ME3 run (165 FPS): limits learnt at 60.0 deg up and down but the fallback still started 5 times in 18 min, 0-7 ms before the `view stops` line (8 undone frames at 165 FPS is ~48 ms, shorter than
  `kStuckMs`). Fix: while the limit is being learnt the turn already stops wherever the pitch is stuck (from the second frame of a push), a push is judged on the untrimmed request, push threshold 0.03 deg/frame (was 0.25). Second run (~2 min): no fallback at the limits; one mid-scene start ended in 0.35 s (`the stick turns nothing`): the other cause (a scene holding the camera). PR 12 review fixes: with `StickFallback=0` and no camera hook an on-screen notice (10 s) joins the log; the decoy-table line is logged once per table.
- 2026-10-31 **Multi-engine GyroLib zoom compensation** (709 checks; user-tested in Days Gone): `ViewInfo.zoom_available` per view; `EngineFrame.zoom_fov` carries the current and unzoomed reference vertical FOV; the core reports valid values to the active GyroLib view before every update (ADS/ALT_ADS/OTHER included). Unreal reads `PlayerCameraManager CameraCachePrivate.POV.FOV` (`CameraCache` in older UE4), horizontal per `FMinimalViewInfo`, plus `POV.AspectRatio` and `ProjectionMode`;
  perspective FOV converted with `2*atan(tan(horizontal/2)/aspect)`; the reference is `DefaultFOV` or the horizontal `ZoomReferenceFOV=` of the view profile. Missing/invalid data and orthographic views bypass scaling; no extra scale in camera writes. **Unreal3** (tested): optional `PlayerController.PlayerCamera`, `Camera.CameraCache`, `TPOV.FOV`, `PlayerController.DefaultFOV`; reports `Camera.CameraCache.FOV` as the current horizontal FOV and the reference (`[Unreal3] ZoomReferenceFOV=` else `DefaultFOV`),
  converted with the game window's client aspect (largest visible top-level window). **`ZoomReferenceFOV=` generic fallback:** the most specific place wins — a `[View.*]` section (Unreal) / `[Unreal3]` — then a generic `[Gyro4All] ZoomReferenceFOV=` (profile or Gyro4All.ini), then the engine's own default property (`DefaultFOV`); `load_view_extras` reads the `[Gyro4All]` value when the view section has none; `Unreal3::configure()` falls back to `settings::get_string`. **Glacier (HITMAN 3)** (tested): the camera controller holds the game's FOV as a float at **+0x200**
  (**40 on foot -> 25 aiming**, copies at +0x2D0, treated as horizontal, to verify); `zoom_fov()` reads it; the reference is the generic setting, else the widest FOV seen with the current controller; `views()` declares `zoom_available` only for the PeekMessage path (HITMAN 3). **007 First Light has no FOV source** (its L2 zoom is a short-lived transition camera without orbit state; hypothesis: the Gameplay World's derived view (+0x88) has the FOV as a neighbouring float, +0x114).

## 2026-11-02 Zombie Army 4: Dead War (Epic, Rebellion Asura, Denuvo)

- **Recon** (plan in `games/ZombieArmy4/`): `bin\ZA4_dx12.exe` / `bin\ZA4_vulkan.exe`, Asura engine, Denuvo Anti-Tamper (no debugger, so no camtrace `bp`), no anti-cheat, EOS for co-op. Imports WINMM and VERSION; the proxy loads. No engine detected, so the Unreal module ran as the fallback.
- **Stalls (fixed):** the Unreal fallback's search of writable+executable sections (every 10 s until GUObjectArray is found) ran on the game thread; ZA4's 358 MB RWX `.xtls` made each search freeze the game ~1 s (`perf: idle max=1058536us`) and closed the Vulkan panel ("no frame presented for 1078 ms"). Fix (`ue.cpp start_section_scan`): that search runs on its own thread like the heap scan; verified (idle max 200-350 ms). Then a hitch every 1-2 s: the per-second data-section search (GUObjectArray 47 ms in a 25 MB `.xcode` RW section, plus the name pool) on the game thread:
  `start_data_scan` moves it to its own thread for good once a try takes over 8 ms ("the data-section search took N ms on the game thread: ..."); verified (first try 187 ms; `perf: idle max` under 1 ms).
- **Vulkan panel:** HDR handling added (scRGB and HDR10, as the DX11 panel): ImGui draws in SDR into the panel's own RGBA8 attachment (subpass 0); subpass 1 composes it over the swapchain image in linear light, UI white 203 nits, reading it as an input attachment (`panel_vk.cpp`: `Mode`, `make_render_pass`, `make_composite`); HDR10 also reads the game's pixel as an input attachment (GENERAL layout): winmm.dll adds `VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT` to HDR10 swapchains in `hk_create_swapchain` (retried without; then `Hdr10Pq` blends in PQ). ABI 8: `g4a_vk_present` gets `color_space` and
  `input_attachment`. Shaders `src/panel/shaders/panel_vk_hdr.hlsl` compiled to SPIR-V by `tools/compile-vk-shaders.sh` into the checked-in `panel_vk_shaders.h` (needs DXC with SPIR-V output; DXC v1.9.2609 in `third_party/dxc-1.9.2609/`). Verified HDR on: format 97 colour space 1000104002 (scRGB), no Vulkan errors; HDR10 untested (no Vulkan test game). **Mouse behind the panel on Vulkan:** ZA4 reads Raw Input mouse itself (`GetRawInputData`, later `GetRawInputBuffer`): `overlay::filter_raw_input` (called from xinput's hooks) empties mouse blocks while the
  panel has the mouse; verified (clicks no longer reach the game). Hover still does: the game follows `GetCursorPos`, whose import EOS's overlay rewrote; accepted. Later (below) the cursor-centering fix.
- **Camera search without a debugger (read-only, write tests; DX12 exe, mouse, Denuvo):** camtrace `snap`/`vectors`/`dump`/`write-test` plus guided scripts (sound cues: high beep = turn, two low beeps = still; three full snapshots of static data + heap, ~3 GB, ~1 s each, 6 poses, turns up to 170 deg, pitch +-60). Bug in camtrace `vectors` (and any two-snapshot compare that zips the region lists): snapshots of one run don't have the same regions (1642 vs 1644), so pair by start address (fixed). The view exists only as rewritten copies: a forward vector follows it in 26 places (static `exe+0x1a0ebd4`, `+0x1a20bd0`, `+0x1a88a30`,
  `+0x1a92428`, `+0x20c7ee0`, `+0x26f4810` (eye after it), `+0x2730980`; heap copies in the render camera blocks; a quaternion at `exe+0x1a0ebec`); write tests of 7 static and 4 heap copies all undone within a frame. No source value (angle in any unit, fraction, binary angle, accumulated mouse counts, quaternion, aim point). Camera object (heap): matrix, eye, near 0.1, far 2000, aspect 1.7778, vertical FOV 0.8727 rad (50 deg, twice) next to 0.3491.
  - **`tools/camtrace/guided.py`** (README "Guided search"; now the first step for a new game's camera): finds the view's copies by itself and keeps every angle, any-unit value, direction, quaternion or aim point that follows the view. First run picked a group of vertical up vectors as the reference (heading noise): fixed (near-vertical rejected, groups whose pitch changes preferred). Second run on the Vulkan exe: reference `exe+0x19302c0` (30 copies); found what the DX12 searches hadn't: `float pitch, yaw` radians at `exe+0x18ab450` (pitch opposite sign, yaw = heading) with the camera
    quaternion at `exe+0x18ab45c`, the same pair at `exe+0x18bc160`, yaw as turn fraction at `exe+0x18a66f0`: all undone (copies).
  - Offline look at `ZA4_dx12.exe` (code readable: the first section, named `.data`, is the executable one; Denuvo's VM is the 350 MB `.didata`): `camtrace refs` works; no usable MSVC RTTI; the camera kinds are named strings ("3rd Person Camera", "ADS Camera", "Photo Mode Camera", ~25 more) copied by static initializers (`exe+0x44a10`) into heap string objects (`exe+0x20b89e0`); camera console commands. Not followed.
  - **The in-process write watcher (core `WriteWatch`, used on Dead Space with Denuvo) is the Denuvo-safe replacement for camtrace `bp`.** Extended: `exe+<hex offset>` addresses, and two input buffers to follow the input forward: `xi` = the game's last `XInputGetState(Ex)` buffer (`r:xi+c` = sThumbRX), `ri` = its last `GetRawInputBuffer`/`GetRawInputData` buffer (`r:ri+24` = first mouse report's lLastX). **WriteWatch in ZA4 (Vulkan exe, mouse, 10 s traces): works with Denuvo, no reaction**, followed the copies back to a source in five traces:
    `exe+0x18AB450` is written by a block copy (`exe+0x356F90`, from the camera manager's view) and `exe+0xFD110` (matrix-to-angles). The camera manager (heap; update `exe+0x6522B0`) blends its current and previous camera (`+0x190`, `+0x198`; a camera's type at `+8`, eye `+0x28`, look direction `+0x34`, blend time `+0x18/+0x1C`), builds a matrix from the blended direction (`exe+0x143DC0`) and angles from it into its own view at `+0x40`; the active camera (vtable `exe+0xC189C8`) is embedded at manager+0x1A0. The look direction (`+0x34`) is set by a plain setter
    from `player+0x5A0` (caller `exe+0x652CB0`; setter later corrected to `exe+0x62B780`). **`player+0x5A0` (float x, y, z, unit, the player's look direction) is written by `exe+0x7A44E0` (normalises it), called from the player's look update `exe+0xA00EA0`**: `yaw = in[0]*k0 + in[2]*k2`, `pitch = in[1]*k1 + in[3]*k3` (two input sources times sensitivities, invert flags), aim assist (`exe+0x5C02F0`), then pitch/yaw rebuilt relative to the body, deltas added, pitch clamped, yaw wrapped, back to a direction. **Write-test of `player+0x5A0` (`--yaw 20`): kept**, the camera followed, the user saw the jump: the place to turn the view.
  - Path to the player: camtrace `ptrs` found `[[exe+0x18A7C50]+0x60]` but it died after a checkpoint reload; the game's own route from the look setter's callers: **controllers** = the list at `exe+0x17495D8` (`items` at +0, count at +0x10), a controller (vtable `exe+0xC8F608`) holds its entity handle at +0x30 and its input object at +0x9450; **entities** = the handle table at `exe+0x17451A0` (`objs` +0, `keys` u32 +8, capacity (power of two) +0x10; slot = handle & (capacity-1), probed onward; lookup `exe+0x16DBC0`).
  - **Asura module** (`src/engines/asura/`): detected by `misc\common.asr` above the exe's folder; finds the controllers' list and the entity table by code (`40 53 48 83 EC 40 48 8D 15 rel32 48 8D 4C 24 20 E8` and `41 B0 01 8B 51 30 48 8D 0D rel32`, one target each in both exes: DX12 `exe+0x18AC8A8`/`exe+0x18A8470`) and turns `player+0x5A0` (same offset in DX12). **User tests (DualSense, native, Vulkan then DX12): the gyro turns the view**; pitch first inverted (**y grows looking down**), fixed. Pitch limit is smaller while aiming (80 down vs 85 both ways): learnt from the game's clamp and dropped 10 degrees inside it.
    - Pause flag: new `tools/camtrace/states.py` (sound-cued state switches, static data; `--out`/`--also` intersect two states): `exe+0x18A88F4` (Vulkan; 38 code refs), 0 in gameplay and 1 in the pause menu; found by `38 1D rel32 F3 44 0F 10 05 rel32 4C 89 AC 24 90 00 00 00 0F 29 74 24 70` (DX12 `exe+0x1A0BA98`). Weapon wheel (held triangle): the game blocks only the stick and keeps most gyro writes; **dead end:** inferring a frozen look from 3 undone writes + probe writes every 15 frames (it fired in gameplay too). New core setting **`GyroOffButtons=`** (profile button names; held over 200 ms the gyro's camera gate closes until released, `gyro off: a GyroOffButtons button held`); ZA4: `GyroOffButtons=Triangle`. **Verified (DX12, 2026-11-04):** pause flag and the Triangle gate work.
  - **Cursor fix:** with the F10 panel open in gameplay the cursor kept going back to the middle (the game centres it with `SetCursorPos` and clips with `ClipCursor`). The first fix (import hooks on `user32!SetCursorPos`/`ClipCursor`) was followed by **the game closing right after Gyro4All loaded** — **correction: not a Gyro4All bug, a Denuvo activation error.** The closes followed new builds, not code (even a known-good build + a 30 ms `Sleep` in DllMain closed, the vanilla exe started); the user then saw the window behind it: Denuvo's `88500006` ("can't revalidate your purchase now, try again in 24 hours": too many activations). Likely, not proven: the Denuvo token
    covers something that changes with every new `winmm.dll` build, each new build reactivates, and after a day's quota only configurations activated before still start (each exe, Vulkan and DX12, has its own). **So: deploy few builds to a Denuvo game, test changes in bulk, and on a close at start ask for the error window before bisecting.** DX12 test: still recentred because Epic's overlay wrote its hooks over the exe's cursor imports after ours; now inline hooks on user32's `SetCursorPos`/`ClipCursor`, installed the first time the panel takes the mouse (log `panel: while it had the mouse, the game's N cursor moves and M clips were held back`).
- **Fallback starts while scoped (2026-11-04) — long chase, solved:**
  - Symptom: the stick fallback started at times, mostly scoped; no `look copy` line (the `[player+0x588]+0x20` copy never held the look's direction; it is something else); two came after a false pitch limit (an undone write went back to where it was and `learn_limits` took it for a clamp). Changes: each write gets a verdict on yaw alone; a pitch limit learnt only from a write not undone with the yaw kept; diagnostics (`asura: the look copy ...`, `asura: the game undid the gyro's writes 3 frames in a row: ...`). Core WriteWatch: `writewatch::request(setting, seconds, why)` (engine-armed watch taken within 500 ms when `WriteWatch=on`; Asura provides the name `player`).
  - Offline reading of the look update: the controller's update (`exe+0x9B90A0`) calls the camera manager's update and then, unless the controller's state `+0x38` is 4, **sets the player's look from the manager's view matrix** (`exe+0x9B922B`, runs every frame in play, ~165/s, and in the pause menu); the manager first pushes the look to its current and previous cameras (`exe+0x652CB0`: `+0x190`, `+0x198` while blending, each only if its virtual +0x38 says so; setter `exe+0x62B780`, camera +0x34..+0x3C). In the look update (`exe+0xA00EA0`): start direction `player+0x5A0` (or `[player+0x588]+0x20`), deltas, aim assist, cone limit while the player's state (virtual +0x2E0) is 0x15 (axis `player+0x948`, cosine `+0x944`), then possibly **the look pulled toward an entity** (`rdi+0x18/+0x19`, entity id `rdi+0x1C`, 999 none; `exe+0xA01EA8`..`0xA02148`). Ruled out in game: the aim assist (options off), the **cone** (`player+0x944` stayed 1.0 in 13,644 samples), the copy and the camera objects (WriteWatch on `player+5a0` saw only Gyro4All and the look setter's store `exe+0x7A45F2`). The undone runs start 20-100 ms after `zoom: level 1`/`not aiming` (entering/leaving the scope).
  - **Cause: the manager's blend.** The scope's camera (vtable `exe+0xC17530`, type 3, vertical FOV 13.2 deg at +0x18) and the third-person one (embedded at manager +0x1A0, type 0, FOV 0.8727 rad) blend for ~0.25 s (byte +0x14 = 1; +0x16 = 1 in most transitions makes `exe+0x652CB0` push the look to no camera); the manager's view is rebuilt in its update `exe+0x64D720` (writer `ZA4_dx12.exe+0x64E041`): while blending it lerps the eye from the previous camera's +0x28 to the current one's, then with +0x16 set the direction is normalize(manager **+0x75A0** - eye), a world aim point set as the blend starts (writers `exe+0x650710`, `exe+0x64CB34`, `exe+0x64C677`; flags +0x75AC/+0x75AD), else normalize(lerp of the cameras' +0x34); the direction goes to the current camera (virtual +0x48), the eye to +0x40 and the 3x3 matrix to +0x4C..+0x6C, from which the controller resets the look (same offsets in the Vulkan exe). Turning the cameras' look directions (tried) doesn't reach the blend's view. **Fix: while blending with +0x16 set, the aim point is turned around the eye (+0x40, last frame's) by the gyro's delta, keeping its distance** (`asura: blending: the aim point N away turned with the gyro`). **Vulkan test: "worked perfectly"** (gyro keeps turning through the scope's zoom in and out, no fallback; one 3-frame undone run on another weapon's aim camera, type 4 at 33.8 deg).
  - **Zoom compensation from the game's FOV:** `zoom_fov()` = the current camera's +0x18 (linearly blended from the previous camera's while the manager blends; the game's curve unknown) against `ZoomReferenceFOV=` or the third-person camera's +0x18; log `asura: camera FOV N degrees vertical (unzoomed M)`. With `ZoomSource=Auto` it replaces the manual zoom button. **In game (DX12):** works (`the game's field of view 13.2, unzoomed 50.0 ... gyro x0.248`; variable-zoom scope 13.2 down to 9.8 followed; x0.651 at 33.8 deg on another weapon). The fallback learned bad models from those undone runs and saved them: core `kMaxSaveSpeed` (a model faster than 900 deg/s at full stick is never saved); the bad lines (`axial,0.350,3.00,1728.2,242.9,0`; `axial,0.350,3.00,288.8,86.8,10`) overwrote a good model once.
  - **WriteWatch crashed the game** (watch on manager +0x54): the second hit came with dr0 = the target, dr7 = 0xD0001 but **dr6 = 0**, so the handler passed it on and the single step was unhandled (WER 0x80000004). The handler now also takes a single step whose DR6 names no breakpoint while DR0 is enabled and the trap flag is clear. Execute addresses in WriteWatch no longer need 4-byte alignment. Bug in the camera build: `read_cameras` passed a size to `mem::plausible`, whose second argument is the alignment (0x40), so the third-person camera at an address ending in 0x60 was rejected.

## RE Engine TDB 82 game (Onimusha: Way of the Sword demo; 2026-11-04)

- **In game (DualSense, REFramework installed):** the TDB 82 build reads the TDB (`re: TDB 82 ready: 156902 types`), finds via.Application (365 entries), hooks `LateUpdateBehavior`; `re: no known player camera` -> gyro as right-stick input (works), F10 panel works (DX12 through Streamline). **Error report window at start** (the game keeps running behind it): Capcom's `CrashReport.exe`; its `CrashReport.txt` gives exception **0x406D1388** from SDL3.dll (GyroLib's): thread "DeviceHotplugThread": SDL's `SDL_SYS_SetupThread` names the thread with `SetThreadDescription`, then `AddVectoredExceptionHandler(1, ...)` + `RaiseException(0x406D1388)` (the old debugger thread-name
  exception) + `RemoveVectoredExceptionHandler`; SDL's handler should swallow it but here the dispatch went past every vectored handler to the game's `UnhandledExceptionFilter` (starts CrashReport.exe and waits, blocking SDL's hotplug thread; the game's protection likely disables vectored handlers). It never showed before because with TDB 82 unsupported GyroLib never started. SDL3 has no hint to turn it off. **Fix:** `deps::guard_sdl_thread_names` (in `start_gyro` right after `LoadLibraryW(gyrolib.dll)`): gyrolib.dll delay-loads SDL3.dll through its own `LoadLibraryExA/ExW/A` imports, patched (new `hooks::add_in_module`); once `SDL3.dll` is loaded its `RaiseException` import goes to a filter dropping 0x406D1388 (the thread is already named); if the game has its own SDL3 loaded that one is patched. Logs `deps: SDL3.dll's RaiseException patched ...`, `deps: SDL3 thread-name exception (0x406D1388) skipped`. Verified (no CrashReport window).
- **Camera model** (reuses `mhwilds_camera.cpp`, "Onimusha: Way of the Sword (app.GameCameraController)" when `app.CameraManager` has no `_MasterPlCamera`): `CameraManager._InGameCameraOperator` (+0x70) -> `cInGameCameraOperator._GameCamera` (+0x8, `app.GameCameraController`) -> `BaseCamParam` -> `<EyeAttachSetting>`/`<LookAtAttachSetting>` -> `<AttachParam>` -> `_AttachDeg`; singletons from the exe's slots (`app.CameraManager` `+0xBD70600`, `app.PauseManager` `+0xBD70658`); pause from `_ActivePause`; pause bits 0x1, 0x100, 0x400, 0x402. **BaseCamParam's `_AttachDeg` is rewritten every frame** (stick fallback; unlike MH Wilds the value is rebuilt elsewhere). The game has its own gyro code (`app.cCameraOperateCalculator._CameraGyroOperateCalculator`, options `GyroIsReverseX/Y`, `GyroSpeedYawLevel/PitchLevel`; not checked whether the PC demo offers it).
  - A once-per-session write test (+20 yaw into each candidate; started only after the camera turned by itself and held still 30 frames) found **`GameCameraController._BaseParamWorker` (+0x90) `._CurrentParam` (+0x0, ace.cCameraParam) -> eye/look-at `_AttachDeg` keeps the turn** and BaseCamParam is rebuilt from it; the gyro then turns the camera with no fallback (yaw -188.7 / pitch +13.4 applied). (The user's `gyrolib.ini` had `context.1.gyro.activation=6` = off and later 5/HOLD_DISABLE with `activation.trigger=2`, which explains gyro-off moments, not model bugs; Gyro4All's manual zoom aims with L2 while this game's bow aims with R2.) The write test, candidates and learnt limits were then removed: the route always turns `_BaseParamWorker._CurrentParam` (plus `turn_blend`).
  - **Pitch limit:** the game clamps tighter than the model's +-80 and the clamp read as "undid the writes" (stick fallback at the limit). `mcCam_DynamicDegLimit` (`GameCameraController._MiniComponent.DegLimit` +0x18): `_CurrentDegLimit` +0x78 / `_StartDegLimit` +0x68 / `_TargetDegLimit` +0x70 (`cDegLimit`: YawCenter 0x0, YawRange 0x4, PitchCenter 0x8, PitchRange 0xc, YawFollowRot 0x10), **`_StaticPitchLimit` +0x20 (vec2: -70..45 in the demo)**. A learnt-limit rule went wrong (the camera coming back toward level was taken as new limits); `Engine::limit_turn` was added to the RE module (`Camera::limit_turn`, forwarded by `ReEngine::limit_turn`; MH Wilds too, with its `_PitchDegreeRange`): range = `_StaticPitchLimit` when usable (finite, over 10 degrees wide, within +-90; `re: pitch limit -70.0..45.0 (...)`) else +-80. **User: pitch direction correct.**
  - **Lock-on:** fallbacks during lock-on (`app.mcCam_CameraLockOn`, `_MiniComponent.LockOn` +0x58: `_IsActive` +0xf8, `_TargetObject` +0xb8, `_CurrentLcokOnDeg` +0x60, `_AddDeg` +0x70, `_RotationDegree` +0xe8; player side `app.cPlayerLockOnSupporter`). Free look now needs `_CameraMode` 0 (NORMAL), `<IsActiveLayer>` set and lock-on `_IsActive` clear (else the view isn't gameplay: the gyro is off and the gyro as right stick can't switch lock-on targets; view line `, locked on`). **User: works, the gyro stops during lock-on.**
  - **Camera blends (R2 bow aim):** each aim in/out was followed by a fallback (`ace.cCameraParamWorker` rebuilds `_CurrentParam` from its work points while blending: `ace.cCameraParamWorkPointBase`: `<StartCameraParam>` +0x10, `<EndCameraParam>` +0x18, `<CurrentCameraParam>` +0x20, `<PreviousPointInfo>` +0x28, `_RequireTime` +0x3c, `_TotalElapsedTime` +0x40; worker `_WorkPointList` +0x8, `_PreviousWorkPoint` +0x10; `app.mcCam_BaseWorker` is an `mcCam_CameraParamSelector`: `_GoalParam` +0x38, `_Worker` +0x40). Fix `turn_blend`: each gyro write's pitch/yaw step is added to the eye and look-at `_AttachDeg` of every work point's Start/End/Current param (list up to 8, plus the previous point) and `_GoalParam`. **User: "perfect"**, no fallback. Cleanup: offset dumps folded into `re: scene types (Onimusha)`; status `mode= layer= locked_on=`; GAMES.md and ADVANCED.md rows, tools/reEngine/README.md TDB list (71, 82 added). Open: yaw direction not explicitly confirmed; a few fallbacks around `camera none`/`cCameraParamArgument_TPLookAtSet` in combat; Issen (mode 1) and action/motion/rail/dialogue cameras not looked at.
## 2026-11-03 Red Dead Redemption 2 (Rockstar launcher, RAGE, 1.0.1491.50): recon and the RAGE module

- **Recon** (`games/RedDeadRedemption2/`): RAGE, native x64, `.text` encrypted at rest (entropy 8.00; Arxan-style anti-tamper is a guess); not Denuvo; no anti-cheat in the folder; story mode only, never Online. Imports `XINPUT9_1_0`, `DINPUT8`, `WINMM`, `VERSION`. `dinput8.dll` is taken by the ASI loader (ScriptHookRDR2), so the proxy goes in as `winmm.dll` (or `version.dll`). The user's install also has `DualSense.asi` (adaptive triggers, own HID access). **GTA IV** is 32-bit (`GTAIV.exe` i386; only `PlayGTAIV.exe` is x64): Gyro4All is x64-only,
  do not deploy there. New module `src/engines/rage/` (`RAGE`, last in the registry): detected by `common_0.rpf` and `shaders_x64.rpf` (also loose `common\data` + `pc\data`); `PlayGTAIV.exe` is a launcher.
- **Input and frame:** the proxy loads under the Rockstar launcher; the game window (class `sgaWindow`, "Red Dead Redemption 2") is pumped by another thread **only now and then in the front end/menus** (`PeekMessageW calls ... 3996:22/51` in 10 s, then none for 20+ s), so the gyro frame (and the translated XInput state) barely ran and the game read a frozen all-zero pad. Fix: `RageEngine::frame_source`: the module's own thread runs the frame on a 4 ms high-resolution timer (no Present hook; `present: -`, the panel never hooks this game's swapchain). The game polls `XInputGetState` *and* reads the DualSense through DirectInput
  (`GetDeviceState`, DIJOYSTATE2, from `RDR2.exe+0x263B07C`; also `socialclub.dll`), no native DualSense support, and checks XInput devices through WMI. `dinputpad::refuse_pads` (XInput=2): the game's DirectInput `CreateDevice` of a 054C/057E controller is released and fails with `DIERR_DEVICENOTREG` (works). **Works (user, DualSense, `DualSense.asi` off) and later with the default `XInput=1`** (the `XInput=2` note was removed from GAMES.md).
- **Camera search (read-only):** `guided.py`: view reference `exe+0x3ec0a50` (a static camera block: rows right `+0x00`, forward `+0x10`, up `+0x20`, position `+0x30`, then a projection: `+0x40` x scale 1.2389, `+0x54` y scale 2.2024 = 1/tan(vfov/2): 48.9 deg, `+0x78` near -0.05; a view matrix whose columns are right, up and -forward; written only by a generic 0x630-byte struct copy at `exe+0x2F1640` from a heap viewport); 133-348 identical copies; no stored yaw/pitch angle in any unit follows the view (only copies); `guided.py` now re-reads the view
  right before each later move. A run killed the game (reads failed; write-test heap candidates right after the search, before the view mode changes). **FOV found:** `[exe+0x3ec0aa4]` float = the projection's y scale, updated every frame (2.2024 = 48.9 deg unaimed; aiming a rifle eases to 3.1716 = 35.0 deg over ~0.25 s and back over ~1.4 s); vertical FOV = 2*atan(1/value). WriteWatch (no debugger; the anti-tamper didn't react): pad objects `exe+0x5718890` (0x180 bytes per pad; pad 0's right stick floats X `+0xAC`, Y `+0xB0`); the camera reads mapped control values, not the pad.
- **ScriptHookRDR2 research route** (the user's install has ScriptHookRDR2 v1.0.1491.17; probe `games/RedDeadRedemption2/camprobe/camprobe.asi`, git-ignored, never shipped, calls natives by hash): GET/SET_GAMEPLAY_CAM_RELATIVE_HEADING `0xC4ABF536048998AA` / `0x5D1EB123EAC5D071`, PITCH `0x99AADEBBA803F827` / `0xFB760AF4F537B8BF`, GET_GAMEPLAY_CAM_FOV `0xF6A96E5ACEEC6E50`, GET_GAMEPLAY_CAM_ROT `0x0252D2B5582957A6`; the setters turn the camera (degrees, rate; 1.0 = at once). Handlers: GET heading `exe+0xF617F4`, GET pitch `+0xF61820`, SET heading `+0xF648C4` -> `+0xF75C50`, SET pitch `+0xF648D8` -> `+0xF75CB8`. **Gameplay camera director `[exe+0x3ea05e8]`**, active camera `director+0x7a0`; SET heading writes a request into the director (`+0xD90` heading, `+0xD94` rate, `+0xDA8 = 1`; pitch `+0xD98`, `+0xD9C`, `+0xDA9 = 1`), `exe+0x42055a` hands them to the camera (`+0x864` heading, `+0x868` pitch, flags `+0x8a8`), and `exe+0x421584(cam, float* heading, float* pitch)` blends. **Natives-based turning is unusable:** rate 1.0 makes the camera delete its helper every set (a jump every ~200 ms); rate 0.99 drifts (pitch sinks to the -70 limit) and re-set ~260 times a second blocked both gyro and stick.
- **The camera's orientation state: its stored front `cam+0x7b0`** (unit world vector; heading = atan2(-x, y) grows left; pitch = asin(z)). The orientation update is the camera vtable's `+0x248` slot (`exe+0x421584`; vtable `exe+0x339a6c0` on foot) called from `exe+0x45bae5`: reads `cam+0x7b0` (through the parent matrix `cam+0x6c0` when `exe+0x452bc8` says so), turns it into heading/pitch (`exe+0x1707e4`), blends the director's request; the caller adds the modifiers' sum (vtable `+0x230`, `cam+0x4c8`, `+0x100` each), `cam+0x860` (heading) and `cam+0x8a4` (pitch), clamps pitch to `cam+0x828..0x82c`, rebuilds the front (`exe+0x173618`) and stores it back (`exe+0x45bcae`). **Turning `cam+0x7b0` works:** first via a ScriptHook script between camera updates, then **memory only** (mode 3: the module's frame thread turns `[[exe+0x3ea05e8]+0x7a0]+0x7b0`), **user-verified**: on foot, aiming (L2), horseback, right stick alongside, no drift. The ScriptHook script, natives and `RageCamMode/RageCamRate` settings were removed. The game creates a new camera object on each switch, so the module reads the pointer every frame; `view_angles` adds the queued turn (a first try fell back to the stick after 6 s). Camera classes by vtable: `exe+0x339a6c0` on foot, `exe+0x3399308` aiming, `exe+0x3399c08` binoculars (first person, FOV 22.6); update slot `+0xc8` (`exe+0x45abe0`/`exe+0x45c3a0`/`exe+0x45a278`). **Aim release damping:** after a switch the director keeps the previous camera at `director+0x7a8` for ~1.5 s and blends from it; it no longer updates, so the module also turns that camera's front and frame rows (right `+0x20`, forward `+0x30`, up `+0x40`). Without a readable unit front (loading), the gyro goes to the stick.
- **Binoculars: no turnable state found.** Their `+0x7b0` is not a unit vector; the frame (`+0x20`, copy `+0xf0`) follows the view but writes don't stick (rebuilt every frame); no field of the first 0x1000 bytes tracks the view as an angle; `guided.py` (6 moves) left only HUD compass integers and stale copies. The module reads the view from the frame and writes there (undone), so the stick fallback learns the binoculars' stick speeds from the view. Next if needed: WriteWatch forward from the right stick (`r:xi+c`) or the binocular update `exe+0x45a278` offline.
- **Smoothness (user: "smooth now"):** a sampler of the active camera's frame forward row (`+0x30`, written once per camera update; the render view only changes 30 times/s) in slow pans: stick steps even (~2%), gyro steps uneven (~20%, updates with no step) because the frame thread wrote the front every 4 ms out of step with the game's updates (a write between the update's read and store is lost). The frame thread now polls that row every 1 ms and runs the gyro frame right after it changes (a change within 6 ms is the same update); with no change for 20 ms (still view, menus, loading) the frame runs anyway (50 Hz). Result: step variation median 0.036 (stick 0.018), 0 updates without a step.
- **Zoom compensation:** FOV from `[exe+0x3ec0aa4]` reported as the current FOV. First: the widest-seen reference captured a default 90-degree projection when the camera appeared after a load (`gyro x0.454` on the normal camera; the game also has several unzoomed cameras: first person and three third-person distances, on foot and horse). Now the reference is the FOV of the active camera whenever it isn't a zoom camera (vtable `exe+0x3399308` aiming, `exe+0x3399c08` binoculars), held while a zoom camera is active (`rage: zoom camera (aim or binoculars): unzoomed FOV ...`); `ZoomReferenceFOV=` still overrides. Measured over 17 aims: narrowest FOV 45.0 against 45.0-50.0 unzoomed (gyro x0.89-0.91; one 37.4 of 48.8; re-aiming during the ease back takes the eased FOV as unzoomed). Unknown: whether first-person aiming, scopes or horseback aiming use the same aim class.
- **Stick fallback against the pitch limit (core, all engines):** four fallback switches in 7 s looking up/down, and a stick model learnt from that mix saved to `profiles\RDR2.ini` (`axial,0.075,1.50,508.8,151.1,0`, implausible). The core's check summed both axes, so the pitch limit stopping the pitch part of a write read as undone. Fix (`stick_fallback.cpp`): writes are judged on yaw alone (no yaw limit); a pitch-only write gets no verdict. Test `test_stick_fallback_not_at_pitch_limit`. User: "todo correcto"; two short fallback runs remained (cause unknown).

## 2026-11-03 Resident Evil Village: DX12 panel too bright in HDR (ReShade + RenoDX)

- Backbuffer RGB10A2, HDR10 through RenoDX, but `SetColorSpace1` was never seen on the captured swapchain (ReShade's proxy is probably the captured one while RenoDX sets it on the real one): the Gyro4All window was drawn as SDR into a PQ buffer (excessive brightness and contrast), while GyroLib's panel looked right (its AUTO rule: RGB10A2 on an HDR output = HDR10). First added `PanelHdr=` (Auto/SDR/HDR10/scRGB), then removed: the DX12 window uses the same rule when no SetColorSpace1 was seen (`guess_color_space`, IDXGIOutput6 ColorSpace); D3D11 keeps its no-auto rule (Mortal Shell); scRGB value fixed to 1. Verified (HDR10, ReShade + RenoDX): the window matches GyroLib's panel.

- 2026-11-04 **Remnant: From the Ashes (Steam, UE 4.2x, `Remnant-Win64-Shipping.exe`): engine data unreadable, solved.** GUObjectArray found (exe+0x34B2C18, chunked, stride 0x18) but no name table: GNames is a global pointer (exe+0x34AE908) to a heap `TNameEntryArray` with **`Chunks[256]`** (not 128): NumElements (~389k) and NumChunks (24) at table+0x800; text at entry +0x0C. Fix (`ue.cpp legacy_names_at`): tries 128 and 256 chunk slots (`g_name_max_chunks`) and requires the last used chunk pointer to be set. Works (user); `profiles/Remnant-Win64-Shipping.ini`.
- 2026-11-04 **Metro 2033 Redux (Next-Gen Update, 1.10.0): the gyro stopped after ~2 min of play** (DualSense USB). `4a: main menu` / `gyro off: no gameplay view (target main menu)` mid-play: the main-menu flag (`metro.exe+0xF4B838`, found by `kMenuCode`) went back to 1 at a level change (the view owner changed with no "view angles gone") and stayed 1, also after Continue from a menu reached by quitting. The setters (`+0x73C1AA` (1), `+0x73C0EB` (0), `+0x73AAAD`) are wrapped in `inc/dec` of a counter around a call: a load-state guard rather than a menu flag (same code in 2033 and Last Light). In 2033 only the first scene after launch (~15 s before the menu) has a readable view; the main menu itself has none, so the gyro is off there anyway. No replacement signal found in `.data` snapshots. Fix (`foura_engine.cpp`): the flag counts only in the first scene after start (`first_scene_`), stopping once it reads 0 or that scene's view is gone (`4a: the first scene is over: the main-menu flag no longer counts`). Cost: in Last Light Redux the menu reached by quitting a level (a live scene) turns with the gyro again. Verified in 2033 (menus, pause, gameplay, level change). Metro Exodus EE doesn't match `kMenuCode` (`main-menu flag not found`), unaffected.

## 2026-11-04 Cyberpunk 2077 (GOG, patch 2.50, REDengine 4): recon, the REDengine module, native gyro works

- **Recon** (`games/Cyberpunk2077/`): `Cyberpunk2077.exe` 2.50 (file version 3.0.88.46235), no Denuvo, `.text` not encrypted, no anti-cheat. Imports `XINPUT9_1_0.dll` and `HID.DLL` (reads PlayStation pads itself). Window class `W2ViewportClass`. The user's install has RED4ext (as `winmm.dll`; 1.29.1/CET 1.37.1 predate 2.50, first 2.50 releases RED4ext 1.31.0, CET 1.38.0), Ultimate ASI Loader (`dinput8.dll`) with CET, and ReShade (`dxgi.dll`), so Gyro4All runs as `version.dll`. **CD Projekt's address file** `bin\x64\cyberpunk2077_addresses.json` (~150 MB, 1.1 M entries, 84 named; "Linker map timestamp" equals the PE timestamp) keyed by RED4ext.SDK's stable hashes: `CGameEngine` 0x97F209D6 = `0003:002bcb38` (global `CGameEngine*`, RVA 0x3BBFB38), `CRTTISystem_Get` 0x4A610F64, `CNamePool_Get` 0x68DF07DC.
- **gameCameraSystem keeps the active camera's data** (static, from the exe's native registrations): `GetActiveCameraData` (handler exe+0x2b44364) copies 0x80 bytes from `this+0x500`; `+0x500` int32[3] fixed-point position, `+0x510` float[4] quaternion (i, j, k, r), `+0x520` FOV (copies +0x80). Scene path (RED4ext.SDK layouts): CGameEngine `+0x348` framework, `+0x10` GameInstance, `+0x38` `DynArray<Handle<IScriptable>>` of the game systems; IScriptable `+0x30` CClass*; CClass parent `+0x10`, name (CName FNV-1a 64) `+0x18`. Camera classes: `gameFPPCameraComponent` (on foot; `pitchMin/Max` +0x3E0/+0x3E4, `yawMaxLeft/Right` +0x3E8/+0x3EC, `headingLocked` +0x3F6, `sensitivityMultX/Y` +0x498/+0x49C), `vehicleTPPCameraComponent` (size 0x680), `vehicleCinematicCameraComponent`, `gameWorldSpaceBlendCamera`, `gameFreeCameraComponent`, `entVirtualCameraComponent`; base `entBaseCameraComponent` (`fov` +0x128, `zoom` +0x15C), `entIPlacedComponent.localTransform` +0xC0. Camera system `+0x48` is a DynArray of handles holding the active camera component (on foot `gameFPPCameraComponent`, owner `PlayerPuppet`); the FPP component keeps the active orientation at `+0xF0`.
- **Module `src/engines/redEngine/red_engine.cpp`** (`REDengine`): detection `<root>\archive\pc\content` + `<root>\engine\config`; `REDEngineErrorReporter.exe` is a launcher; a thread in configure() resolves CGameEngine from the address file; RTTI without calling game code (the vtable's GetNativeType getter `lea/mov rax,[rip+x]; ret` when `+0x30` is empty); learns per class which offset holds the orientation matching the active camera (kinds: on foot view 1, car 2, motorcycle 3, cinematic view 0).
- **First runs (no RED4ext/CET, ReShade on):** (1) **session lost to the crash reporter:** the game starts `REDEngineErrorReporter.exe` at launch; the CreateProcess hook handed it the session before the first frame, closing the game's log (and truncating `Gyro4All.log` again), probably why 1.10.0 left no trace and no F10 panel. Fix (`dllmain.cpp`): a helper exe of a detected engine (`Engine::is_launcher`) returns before the mutex and the log, and `hand_session_to` keeps the session when the child is such a helper (`session: kept (... is a helper)`). (2) **Crash at the first scan:** Cyberpunk imports `AddVectoredExceptionHandler`; its handler sees an access violation before our `__except`, so a faulting guarded read ended the game. Fix: the module checks every read with VirtualQuery first (then QueryWorkingSetEx, below). **Other engines' guarded reads would crash this game too.**
- **Gyro "like jelly" on foot (the blind stick fallback: dead zone, curve, pulses, calibration drift) -> direct write.** Search with `guided.py --up z` (pass `--ref` = the forward vector checked against the camera system's `+0x510` quaternion; it first chose the largest group of unit vectors, heading only +-90). Copies with writers (one-hit cdb breakpoints): `{roll, pitch, yaw}` in a render-frame struct (`+0x31210`) from a quaternion; `gameFPPCameraComponent +0x42C/+0x430` (pitch degrees), pulled every frame (`exe+0x5fd7cc`) from the named float variables of the player's `entAnimatedComponent` (FPP `+0x380`; the table rebuilt each frame); the player root `entPlaceholderComponent` (`PlayerPuppet +0xB0`) orientation `+0xD0` (rewritten by `exe+0x404389`) and world `+0xF0`; `moveComponent +0x1D0` (written by `exe+0x20d83d`).
  - **Pitch source:** a float in degrees in an animation graph node's state (buffer of the anim graph instance, no RTTI header): a +20 write kept and the view followed. The native integrator `exe+0xa93d7c`: `state+0x1B0 += in[+0x8]` clamped to `in[+0x14..+0x18]`, `state+0x1C0 = state+0x1B0 + state+0x1B8`; its yaw twin `state+0x1AC += in[+0x0]` (0 on foot); FOV at `state+0x1A8`. Stable path: `FPP +0x380` (the player's entAnimatedComponent) `+0x240` (second entAnimatedComponent) `+0x270` (graph instance) `+0x28` -> pointer -> `+0xDA0`. **Yaw source on foot:** the mover update reads the body orientation every frame from `moveComponent +0x160` (native object, vtable `exe+0x3098390`) `+0x30` (quaternion; getter `exe+0x1945270`, reached from `exe+0x20c984` when `moveComponent +0x154 != 0` and `+0x140 != 0`); a 30 deg write there kept and turned the view (`+0x240` is identity when idle: no). The `moveComponent` is one of the PlayerPuppet's components (entEntity `+0xA0`). Live write test: yaw +20 and pitch +15 held and the view followed. FPP pitch limits +-80.
  - **Module:** on foot `apply` rotates the body quaternion about Z (right = negative) and adds the pitch to the look node; `limit_turn` keeps the pitch within the FPP limits; sources re-resolved and checked every frame, falling back to the stick on mismatch. First run alternated every frame between direct write and stick (the value checks ran after our own write while the copies still held last frame's view): the value checks now run once per object the path finds (`trusted_body_`, `trusted_look_`); after that only the structure. `view_angles` returns false (no write check). A closing GyroLib panel made one frame look undone and the camera id never changed so the core never came back: now no write check at all.
  - **Zoom FOV:** the camera system's `+0x520` (also `+0x80`) narrows while aiming (69 -> 56.85 with a pistol); the unzoomed one is the camera component's `entBaseCameraComponent.fov` `+0x128` (stays 69). The FOV setting (70-100) is not either value (80 gave ~60, 90 gives 69: tan(v/2) = 0.6875 tan(s/2)). Scopes: the camera system has a zoom factor at `+0x53C` (copies `+0x8C`, FPP `+0x27C`) 1 -> 5.25 with a sniper rifle's scope while `+0x520` stays; the module reports `2*atan(tan(fov/2)/zoom)` (first build reported twice the angle), declares zoom on all views.
  - **Vehicles:** in first person the FPP camera stays active and the body follows the vehicle, so the on-foot check failed. The look node's yaw (`+0x1AC`, 0 on foot) turns the head (`+0x1BC = +0x1AC + +0x1B4` copied to FPP `+0x42C`; recenters to 0 in ~2 s; pitch limits -20/60 seated). Seated vs on foot: moveComponent `+0x158` 0 vs 1, FPP `+0x400`/`+0x418` 1 vs 0; `mountedVehicle` (`PlayerPuppet +0x450`) null. Third person in car and bike: `vehicleTPPCameraComponent` matched once then not (stored orientation lags), so it counts as cinematic (gyro off). User asked for no gyro and no stick fallback while driving: seated reports no gameplay view. Weapon drawn while seated: sound-cued sampling found FPP `+0x454` 10 and `+0x460` 50 while driving and 0 with a weapon drawn in the seat (the first build had it reversed; also unreflected `+0x3CC`, `+0x444`, `+0x450`); the seated gyro is on only while both are 0. The game recentres the look yaw past some angle; one touch of the right stick frees the aim until the weapon is holstered (no flag found, only pose floats). Core `EngineFrame::stick_nudge_x`: a small right-stick deflection shown to the game (XInput, native pad, DirectInput) on frames where the player's stick and fallback are idle; the module sends 6 frames of +-0.2 alternating sides when a weapon is drawn in the seat and whenever the look yaw goes back toward 0 on its own (>0.15 per frame from beyond 3 deg, 20-frame cooldown; `seated aim recentring`). **Tested (user, DualSense wired, Steam Input off): the gyro aims from the car seat with a weapon drawn, is off while driving, works well** (a nudge every ~1.6 s while aiming).
- 2026-11-05 **Poor frame rate with Gyro4All on (new game).** `perf:` showed Gyro4All's own frame on the game thread ~1.8 ms growing to 9-12 ms average (p99 23 ms) after a few minutes. Cause: the module's safe-read check called `VirtualQuery` for every new region each frame; `VirtualQuery` walks the whole region (standalone test: 11 us at 16 MB, 255 us at 256 MB, 1.3 ms at 1 GB, 16.5 ms at 4 GB; `QueryWorkingSetEx` 0.32-0.38 us and `ReadProcessMemory` 0.34-0.36 us at every size). **Any per-frame `VirtualQuery` on game heap memory is suspect in other engines too.** Fix (`red_engine.cpp`): each 4 KB page checked with `QueryWorkingSetEx` (resident, readable or writable, no guard page), cached per frame in a 1024-entry direct-mapped table (a paged-out committed page reads as not readable); the camera system kept between frames while the game instance and its class stay. Tested: `perf:` idle 111-213 us, active 95-127 us, stable. Also 303 one-frame "on foot -> cinematic -> on foot" flips in 3.5 min (the classification matches the FPP component's stored orientation against the active camera within 0.9995 ~3.6 deg and the copy lags a frame): the component that matched last frame keeps matching within a dot of 0.985 (~20 deg, 2000 deg/s at 100 fps); other components still need 0.9995. Result: 8 flips in 6 min; scenes and the car camera still detected; released as 1.10.1.
## 2026-11-09 S.T.A.L.K.E.R. 2 (Steam, Unreal): false "DualSense ignored" at start

- DualSense USB, no Steam Input, `XInput=1` (the game supports the DualSense natively and it works). Gyro: generic `ControlRotation`, `camera: confirmed` in the view `Exploration`, ~9 min in game. The game imports `HID.DLL` but no `libScePad`; it opens and closes the DualSense during startup (partly through `dinput8.dll`), registers Raw Input usage 4/5 at ~+6 s, keeps a handle and reads report 0x01 at +7 to +11 s from the first open, then opens and closes another handle every 0.5 s.
- Bug: `dualsense_closed_unread()` gave up after 5 s, so auto mode showed the DualSense as XInput for 2-6 s (`not shown` -> `shown as XInput controller 0` -> `not shown: it registers Raw Input`), with two `WM_DEVICECHANGE` and notices, and with no profile value `learn_dualsense` wrote `DualSenseAsDualShock4=1`, `Learned=1` (an existing `=0` stops that write). Fix: the wait is 30 s when `hid.dll` among the imports is the only Sony sign (`xinput::sony_hid_import_only()`), still 5 s with `libScePad` or with no Sony sign (Titanfall 2). Requiring `libScePad` for learning would not work (Mortal Shell and others link Sony's library into the exe and only show as `hid.dll`). Cost: those games get the translated controller or the learned DS4 identity up to 25 s later. The HID sign's text says "maybe Sony's pad library"; only the first 60 controller open/close lines are logged (85% of this game's log). 1034 checks; not tested in game; no version bump.
- 2026-11-10 **RDR2: first-person gyro judders, third-person doesn't (user, ~95 FPS), measured and fixed.** Motion trace (18 s, mostly first person): sensor stream and pacing clean (applied speed varies 1.4%), but 162 of 1646 gyro frames last 20.0-21.6 ms (the frame thread's 20 ms timeout) with 2.07x the neighbours' step. Read-only sampler of the active camera's forward row (`cam+0x30`) and position (`cam+0x50`): first person is its own camera (vtable `exe+0x3396310`; third person `exe+0x339a6c0`). First person with the stick: one row change per update (10.4 ms), step variation 0.018 (smooth by itself). First person with the gyro: the game's update changes the row by no yaw/pitch (position moves, median 0.16 cm); the turn appears 0-1 ms later, so the row holds Gyro4All's turn and the game keeps it, and when the update leaves the row's bytes as they were the frame thread sees no update and waits for the timeout (45 steps at 20-21 ms in 7 s). Third person: the turn is in the game's own row change every 10 ms. Dead end: a chain of second writes under 6 ms apart (the measured second writes are Gyro4All's own). Fix: the frame thread also watches the frame's position (`cam+0x50`) to see an update (it moved over the missed updates, 0.37 cm median). Deployed: first-person turning steps at 20-21 ms gone (45 -> 0 in 7 s); third person unchanged. **User: first-person gyro smooth now** (controller not under Steam Input).
- 2026-11-11 **Routine (Steam, Unreal, `Routine-Win64-Shipping.exe`): "A D3D11-compatible GPU (Feature Level 11.0, Shader Model 5.0) is required to run the engine" at start.** The exe delay-loads `d3d11.dll`; Gyro4All patched its delay-load slot in DllMain (`hooks: d3d11.dll!D3D11CreateDevice patched in the delay-load table ... (not called yet)`), so the game's delay-load helper never ran and `d3d11.dll` was not loaded when the game called the hook. `hk_d3d11_create` resolved the original with `GetModuleHandleA` only, got nothing and returned `E_FAIL`, which UE reports as that GPU error. The same pattern was in other hooks: DXGI `CreateDXGIFactory*` (no fallback at all: a call through null), D3D9 `Direct3DCreate9*`, OpenGL `SwapBuffers`/`wglSwapBuffers`, the Vulkan loader path (`vkCreateInstance` -> `VK_ERROR_INITIALIZATION_FAILED`). Fix: one call-time resolver, `hooks::resolve_original(original, function, fallback_dll[, ordinal])`: the cached original, else the export from `source_dll(function)` (else the fallback), `GetModuleHandleA` then `LoadLibraryA`, cached with an interlocked compare-exchange. Used by overlay (D3D10/11, DXGI), panel_host (D3D9), panel_gl, panel_vk, xinput and nativepad (their own copies removed). Game profile `profiles/Routine-Win64-Shipping.ini`. 1034 checks; no version bump.
- 2026-11-11 **RE Requiem: gyro while aiming (scope, laser sight) and zoom compensation** (`requiem_camera.cpp`, `re_engine.cpp`; not released).
  Before, aiming (`ADSCameraController`) left the gyro off ("no gameplay view"); a user reported the same with a laser-sight pistol.
  - **Aiming camera:** `camera_finder.lua` through a scope kept 20 rotations that follow the camera, but a write to any of them moved it 0
    (copies: the blender's `_CameraRotation`/`Old`/`JointOld`/`_RequestRotation`, `PrevCameraController._FPSActionInterpolation...`,
    `AimAssistController._CameraRotation`, the player's foot/IK rotations). A second test script wrote 8 more candidates in 3 phases
    (`UpdateBehavior`, `LateUpdateBehavior`, `PrepareRendering`): only **the `ADSCameraController`'s own GameObject transform** turned the
    camera (10 of 10 degrees, it stays); camera transform, player transform, `_MouseVec2` input: 0. A raw memory write at **`via.Transform`
    +0x40** (local rotation; parent `MainCameraControllers`, world == local) works the same; world yaw pre-multiplied, local X post-multiplied,
    **pitch sign -1** like the free-look camera (on screen: up). Pitch limits from `_OperateController` (+0x58, `app.CameraOperateController`)
    `<PitchRangeDeg>` (+0x40, via.Range; -50..50 seen through the scope, -60..60 others). `IsScope` (+0x9d) is true through a scope.
  - **FOV:** `via.Camera` +0x38, vertical (`get_VerticalEnable` true), read from the main blender's `_Camera` (+0xC8). Seen: 51 first person,
    40 third person, ~43 aiming without a scope (still `PlayerFPSCameraController`), 32 third-person aim, 25 / 11 through the scope (zoom steps).
    The blender's `_RequestFOV` (+0x1AC) holds the base FOV while aiming in first person, but follows the zoom at times (25 for frames after
    leaving the scope, 30/32/43 seen as "unzoomed"): the reference is the widest `_RequestFOV` each player camera (TPS, FPS) has settled at
    (|request - FOV| < 0.5), forgotten on loading (pause bit 0x1); aiming uses the player camera it came from. `ZoomReferenceFOV=` overrides.
    Every RE game's view now says zoom is available (models without FOV report none: compensation stays off).
  - **User-verified** (DualSense, REFramework installed; first build, reference = last `_RequestFOV`): gyro turns the view through the scope
    and with the laser-sight pistol and a normal gun, directions right, zoom compensation feels right (`gyro x0.202` at FOV 11/51,
    `x0.826` at 43/51, `x0.788` at 32/40). **Widest-settled reference user-verified** the same way (third person aim
    and scope, first person, laser pistol): unzoomed stays 40 (TPS) / 51 (FPS), 0 during loads, no more 25/43 references.
  - Tools: `methoddump.py` read TDB 81+/83 tables with old offsets (`TYPEDEF_SIZE` missing): it now takes the type's methods from the file;
    its base search uses the largest section when `.text` is a stub (Requiem: `.xtls`), but scored only 42 of 1673 there and the code is
    obfuscated: not usable on Requiem.

## 2026-11-11 RivaTuner's OSD vanishes in D3D11 games with the settings panel

User report: RivaTuner Statistics Server's OSD shows briefly at launch, then disappears, in every game with Gyro4All
installed (also seen in Metro: Last Light Redux). Tested in MOUSE: P.I. For Hire (Unity 6, D3D11), RTSS and MSI
Afterburner running.
- Not the known load-order problem (RTSS's `RTSSHooks64.dll` pulling System32's WINMM first, MODLOG 2026-10-08):
  Gyro4All loaded, and `RTSSHooks64.dll` was in the game (its WINMM import resolved to our proxy, which forwards).
- With the panel's graphics hooks off (`gyrolib.ini`: `ui.menu_key=` and `ui.gamepad_menu_shortcut=0`, log `overlay:
  disabled ... no graphics hooks installed`) the OSD stayed and the gyro worked: the D3D10/11 panel path is the cause.
- Present chain (new diagnostic, logged three times per session): the game (`UnityPlayer.dll+0x925C6C`) calls our hook
  in the swapchain's vtable slot 8; our original is `dxgi.dll+0x19000`, which starts with a jump to a trampoline (RTSS's
  inline hook). So RTSS stays in the chain and draws right after the panel, every frame; the slot is never rewritten.
- The OSD vanished right after `D3D11 renderer ready`. Deferring the panel's `CreateDeviceContextState` to the first
  panel frame kept the OSD until F10; as soon as the panel drew (`SwapDeviceContextState` around its drawing), the OSD
  was gone for the rest of the session, also after closing the panel and releasing the state object. (A first attempt
  also deferred `ImGui_ImplDX11_Init`: crash on F10, `ImGui user error: Backend does not support
  ImGuiBackendFlags_RendererHasTextures, and font atlas is not built!`; ImGui 1.92 needs the renderer backend before
  the panel's first ImGui frame.)
- Fix (`panel_dx11.cpp`): no device context state any more. The panel saves what its drawing changes on the game's
  immediate context through ordinary Get calls (render targets and depth view, viewports, scissors, rasterizer, blend,
  depth-stencil, input layout, topology, vertex/index buffers, all six shader stages with class instances, VS/PS
  constant buffer 0, PS views 0-1 and sampler 0) and sets it back after (`SavedState`). ImGui's backend also restores
  most of its own state, but not render targets, and it leaves the hull/domain/compute shaders null. The panel no
  longer needs a D3D 11.1 device (`ID3D11Device1`). D3D10 already used a state block; DX12 (`panel_dx12.cpp`) records into its own command list, with no immediate context to share.
  Built (all unit checks pass). Tested in game by the contributor of PR 33 (MOUSE, D3D11, RTSS running): the OSD stays after the game
  loads, while the panel is open and after closing it; the panel opens with F10 and the game's image is unchanged.
  Also tested by them in Metro: Last Light Redux: works as expected.
  Merged 2026-11-12 (1.11.0, no version bump). Validated by the user with RTSS running, works as expected: Firewatch
  (Unity, D3D11, SDR) and Days Gone (UE4, D3D11 through ReShade `d3d11.dll`/`dxgi.dll` with RenoDX, OptiScaler as
  `version.dll`; panel drawn as HDR10, 3840x2160, colour space 12). With ReShade the Present chain line reads `called
  from d3d11.dll+0x72908; slot 8 d3d11.dll+0x59B20`: the slot holds ReShade's swapchain proxy, not our hook.
- 2026-11-15 **NieR:Automata (PlatinumGames engine, Steam 524220, July 2021 exe `NieRAutomata.exe`, x64, D3D11, SteamStub `.bind`, `.text` plain on disk): recon and camera source found** (plan in `games/NieRAutomata/`; no engine module yet, falls back to Unreal).
  Slice 0 (DualSense, USB, Steam Input not checked): `winmm.dll` loads under SteamStub, frame on `PeekMessageW` at 60/s, the game reads the pad through Gyro4All's XInput (it also opens the DualSense through DirectInput/HID and lists it via WMI as XInput, "IG_"). Both exes carried a `RUNASADMIN` compatibility flag (installer's), so the game ran elevated and camtrace got error 5; removed with the user's OK.
  `guided.py`: its own reference picked a heap vector that stopped turning after two moves; `--ref exe+0x114bad0` (static view matrices at `exe+0x114ba80`, 0x60-byte entries, rows right/up/back + translation, Y up) found yaw in radians only as copies (`exe+0x1773b90` = +-pi - [`exe+0x176dbf8`], written by `exe+0x13d7e0`; heap copies); all undone within a frame.
  Camera object: static `exe+0x1020870` (vtable `exe+0xca7988`; `exe+0x1020868` points to a heap object with pitch copies at +0x228/+0x22c/+0x3a8). Fields from the object: +0x10 eye, +0x20 look-at, +0x30 up, +0x40 pitch, +0x44 yaw, +0x48 roll (radians), +0x50 distance: all copies. `exe+0x1841b0` sets eye/look-at/up and jumps to `exe+0x184350`, which derives the angles by atan2 from look-at - eye. Caller `exe+0x73e354` adds an offset (`+0x1a0`/`+0x1b0`, shake) to the smoothed eye `+0xf0` / look-at `+0x100`; `exe+0x73de89..` lerps them every frame toward the goal eye `+0x140` / look-at `+0x150` (up `+0x160`/`+0x170`, `+0x130` -> `+0x180`), so goals reach the view over ~1 s. Goal eye written (`exe+0x263e80` copy) by the orbit controller `exe+0x727260` (this = the camera object): `+0x3f0 += +0x4ac`, `+0x3f4 += +0x4b0` (angles plus angular velocity, damped), rotation from them (`exe+0x263d50`, order 5) plus `+0x590..0x5a4` offsets, eye = look-at + rotation * distance.
  **Source (write-tested, stick released, kept, view followed): pitch `exe+0x1020c60` (+0x3f0), yaw `exe+0x1020c64` (+0x3f4), float radians, absolute.** Not yet in game with the gyro: sign conventions, pitch limits, and the ~1 s smoothing (goal -> view) still to handle. FOV candidate: `exe+0x10209a8` (+0x138) = 0.8727 rad (50.0 deg), lerped toward +0x188 (set from the controller's 4th argument); not verified.
  Debugger: one-hit write breakpoints through cdb, no anti-debug reaction. camtrace `bp` now also sets `sxi av`: Gyro4All's guarded reads (Unreal fallback) raise first-chance access violations that stopped cdb before the breakpoint (`sxi *` doesn't cover av).
- 2026-11-15 **NieR:Automata: Platinum engine module (`src/engines/platinum/`) and zoom-compensation FOV** (no version bump).
  Module: the two orbit updates (`exe+0x727260` A, `exe+0x727910` B, found by their `+0x3f0 += +0x4ac` code and the unwind
  table, prologues checked) are MinHook-hooked; the hook adds the gyro's turn (radians, yaw sense -1, pitch clamped to
  1.3 rad) to the camera's pitch/yaw right before the game's update. Gate: no gameplay view while neither update ran for
  100 ms. First play (DualSense, Steam Input not controlling the pad, ~30 min): both hooked, 99-100% of orbit updates
  turned, ~0.12 ms per frame, no errors; the user: "va bien". Open: the orbit updates did not run for a 6-minute stretch of
  normal play and run at only 3-7/s in some fights, flickering on and off (another camera function handles those modes,
  not hooked yet); the summed applied pitch drifts up (+290 deg against yaw -290), so the game may recentre pitch or the
  clamp cuts it.
  FOV (found statically, checked live): camera `+0x138` is the view's vertical FOV in float radians (50 deg in the open
  world), eased toward the goal `+0x188` with the eye/look-at (`exe+0x73e235`); the goal is written by the orbit updates
  and blended with a scripted FOV `+0x358` at `exe+0x73dd80`. `exe+0x73e261` passes `+0x138` to the render camera's
  setter `exe+0x27ace0` (`[cam+0x60]` -> `+0x274`, dirty flag `+0x284`); its projection (`exe+0x27aaaf`): y scale =
  cot(fov/2) (`+0x54`, 2.1445), x scale = y / aspect `+0x270` (1.778), near/far `+0x268`/`+0x26c` (0.1/10000): vertical.
  The module reports it as the zoom FOV against 50 deg vertical, or `ZoomReferenceFOV=` (horizontal) when set. Not yet
  seen changing in game (NieR has no aim zoom; scripted camera zones may).
  FOV in game (same day, DualSense, Steam Input not controlling the pad): reported at 50.0 vertical in the open world,
  "Adapt to Zoom" on, gyro x1.000. Seen changing: 45 and 52 deg (camera zones, compensated), 12.8 and 10 deg only for a
  frame or two right before the orbit camera goes idle (cutscene or another camera: the gyro is off there). Fix: the
  reference line (`platinum: zoom reference FOV 50.0 degrees vertical`) was not logged with no setting.
- 2026-11-15 **Deus Ex: Mankind Divided (Dawn engine, Eidos Montréal's Glacier 2 fork; GOG build , `retail\DXMD.exe` 1.19.0.0, x64, D3D11/D3D12): recon and camera source found** (plan in `games/DeusExMankindDivided/`; no engine module yet).
  - Static triage: no packer or Denuvo (GOG), MSVC RTTI present (~17k classes, `Z*` Glacier names), imports `WINMM.dll`
    directly (winmm proxy should load), 4 `XInput` strings but no XInput import (input layer `ZInputDeviceManager`,
    `ZGamepadSteam`, Tobii EyeX). World Z up. IGCS (Frans Bouma, DXMD camera for 1.19) signatures all match once.
  - Render camera: the player's `ZGenericCamera` (vtable exe+0x1b79208, ~20 live, the player's one has FOV 54.536):
    rotation rows +0x50/+0x5C/+0x68 (3x3 floats), position +0x74, **FOV +0x13C (float degrees, vertical; IGCS default
    54.54)**. Rebuilt every frame by the generic entity world-transform compose at exe+0x22d69b (writes +0x50/+0x60/+0x70,
    clears +0x18), so a copy. Found by a heap scan for the RTTI vtables, not by guided.py.
  - Dead ends: guided.py with its own reference picked the body's yaw-only matrix at exe+0x2e21190 (up row = world Z)
    and, on the second run, a wrong group (yaw only ever ±90); `vectors` assumes Y up, so a Z-up pitch shows as a turn
    (the "pitched" groups it listed were skinning matrices).
  - **Source: `ZPlayerCharacter` (primary vtable exe+0x1c8de08, COL offset 0) +0xB28 yaw, +0xB2C pitch, float radians.**
    guided.py with `--ref <ZGenericCamera>+0x68 --eye +0x74 --up z` listed the yaw (radians, sign -1). Write tests (game
    in front, no input): yaw +0.5 kept and the camera's +0x68 row turned 28.6 deg (heading decreased); pitch +0.3 kept,
    row Z 0.0215 -> 0.3159 (sin of the new pitch: + = up). Pitch limits, cover/third-person cameras, aiming/scope and
    cutscenes not checked yet; yaw direction on screen (left/right) not confirmed by the user.
- 2026-11-15 **Deus Ex: Mankind Divided: Dawn engine module (`src/engines/dawn/`), gyro working in game** (no version bump).
  - Detection: `DXMD.exe` with `..\runtime\`. Vtables from the RTTI names at start (`ZPlayerCharacter` exe+0x1C8DE08,
    `ZGenericCamera` exe+0x1B79208 in 1.19); heap scan on a thread of its own (2 s rescans, ~0.2 s each). Bug found: the
    scan thread's own stack holds the vtables it compares against and counted as an object (1 "player" with a new address
    every scan in the menu, 2 in game, so none turned): its stack is skipped.
  - Frame: the exe's only `PeekMessageW` call (exe+0x14936C6) is the launcher's loop; the game window is pumped by
    `GetMessageW` (exe+0x14855FF) on a thread of its own, so the core saw no frame after the launcher (no gyro, XInput or
    F10 panel). Now Present-driven, like Northlight: a frame thread woken by each Present (overlay::on_present), 8 ms timer
    without it. Removing the launcher would not help. Open: writes come from that thread, not the game thread (Control/RDR2
    needed pacing for that); next is a hook on the game's yaw update (WriteWatch on player+0xB28 got 0 hits twice,
    the game wasn't in front).
  - XInput: the exe loads `xinput1_4.dll` itself and takes `XInputGetState` by `GetProcAddress` (no import, polls 0):
    `managed_input()` turns on the export hooks; then ~1500 polls per 10 s answered with controller 0.
  - Gyro on only while the camera's third row matches the angles (cos >= 0.99); off in cutscenes, cover, takedowns.
    Pitch sense: the game's +0xB2C grows looking **down** (the third camera row is the camera's back): `kPitchSense -1`.
    Yaw +1 right. FOV seen: 54.5 unzoomed (learnt as the widest), 44.0 aiming.
  - **Tested (user, DualSense, GOG, no Steam Input):** gyro yaw and pitch correct, XInput works, F10 panel opens.
- 2026-11-15 **DXMD (Dawn): frame paced on the player camera's updates and a 150 ms mismatch filter** (no version bump).
  - The frame thread polls the player `ZGenericCamera`'s third row and position (+0x68..+0x80) every 1 ms and runs one
    gyro frame per change (as RAGE's, RDR2), 20 ms timer without one. RDR2's 6 ms merge window merged a third of this
    game's ~6.1 ms frames at ~163 FPS (107-119 turns/s); 2.5 ms (the game writes the whole matrix at once, Gyro4All never
    writes it): 157-163 camera updates/s, 99-100% turned, in pure gameplay stretches.
  - Gyro off only after the camera and the angles disagree (> ~8 deg) for 150 ms. Before: 22 of 33 off stretches under
    1 s (14 under 0.25 s), fast turns with the camera a frame behind. After: short mismatches logged at 8.1-14.0 deg
    (and a 42 deg pair) were kept; off stretches 0.02-49 s (two under 0.2 s left).
  - Not yet: the turn still comes from Gyro4All's thread, not the game thread (a hook on the yaw update would need a
    WriteWatch with the game in front).

## 2026-11-15 Marvel's Guardians of the Galaxy (Epic, Dawn, Denuvo): recon and the Dawn module's GOTG path (untested)
- `retail\gotg.exe` (changelist 2984448), Dawn like DXMD (`<root>\retail` + `<root>\runtime`), **Denuvo Anti-Tamper**
  (no debugger). Ships its private PDB (`gotg.pdb`): types, fields and functions read offline with `cdbX64 -z`.
  Plan: `games/MarvelGOTG/MODDING_PLAN.md`.
- First run with 1.12.0: no engine detected (Dawn only knew DXMD.exe), so Unreal with no camera, and only one host frame:
  `PeekMessage` runs about once a second after the splash. That is why the F10 panel never opened.
- Camera (PDB): `ZCameraBehavior_AimRotation` (+ `_Offset`) `m_degYaw` +0xF0 / `m_degPitch` +0xF4 float degrees,
  `m_bIsActive` +0x20, `m_pPlayerController` +0x180; `ZCameraBehavior_Rotation::UpdateInternal` clamps and stores them
  each update. `ZPlayerCameraSystem` +0x48 the `ZRenderCameraEntity*` (world matrix +0x60, `m_fFovYDeg` +0x140),
  `m_bIsInFreeCam` +0x90.
- Dawn module: detected by its layout, not the exe name (`<root>\runtime\*.pc_headerlib`, Glacier 2's resource
  format; HITMAN 3 has `.rpkg`); the route by the exe's RTTI classes (`ZPlayerCharacter` + `ZGenericCamera`: DXMD's
  character angles; else `ZCameraBehavior_AimRotation`: GOTG's camera behaviours). The frame thread (paced on the render camera's world matrix) as in DXMD; the gyro
  adds degrees to every active player AimRotation; zoom from `m_fFovYDeg`; XInput export hooks on for every Dawn game
  (they also see imported calls). Not tested: whether a write sticks (the next update may rebuild from the shot), and the yaw
  and pitch senses (DXMD's guessed).
- First test (DualSense, the game's native PlayStation support): the gyro turns the view out of the box (senses right).
  Pacing: the behaviours live only as long as their camera mode, and the heap scan (0.4 s every 2 s, over ~4000
  `ZPlayerCameraSystem` hits) found each new one 0.5-4 s late, so the gyro kept stopping; turns 57-109/s at ~120 FPS.
  Fix: the active behaviours read every frame from the camera's mode tree (`ZCameraEntity` +0x510 `m_modeStack`,
  24-byte entries, +0x520 `m_modeOverrides`; `ZCameraMode` +0x40 `m_apBehaviors`), the scan only to find the camera;
  frames paced on the active behaviour's `m_backupShot` (+0x40, copied in the update that stores the angles) and the
  camera's world matrix; `m_bIsPaused` +0x59B as the pause.
- Second test: the camera from `ZPlayerCameraSystem` +0x48 was found, but walking its mode tree never reached an active
  aim behaviour (0 turns). Now the camera is the one hosting the active behaviour's mode (`ZCameraBehavior::m_mode`
  +0x28 -> `ZCameraMode::m_pCamera` +0x28); when the tree walk still misses it, the scanned behaviours are turned
  directly and the log prints the tree (`tree walk missed active behaviour`) to fix the layout.
- Third test: the player's camera is not the `ZPlayerCameraSystem`'s (that one never hosts the aim modes); taken from
  the active behaviour's mode (heap `ZCameraEntity` found 12 s after the first scan hit), the tree walk then follows new
  behaviours with no gap (a blend of two `_Offset` behaviours, then a switch, gyro on throughout 74 s). Turns 86-101/s
  at 120 FPS (3594 presents in 30 s), 99% turned, 0 stalls, ~138 us a frame. No aiming in this run (FOV stayed 55).
- Pacing diagnostics (gyro only, 120 FPS): turns 119-120/s (the "merged" ones are the camera matrix ~1 ms after the
  shot), but 5-7% of the writes lost (139-170 of ~2500 a 30 s: the game's update overwrote the turn written from
  Gyro4All's thread) and the update spacing seen from the 1 ms poll spread 5-12 ms around the real 8.3 ms (each turn
  covered an uneven time): the visible jitter. Fix: `ZCameraBehavior_Rotation::UpdateInternal` hooked through vtable
  slot 8 of `ZCameraBehavior_AimRotation` and `_Offset` (a data pointer, no code patched under Denuvo); its first call
  each frame runs Gyro4All's frame on the game thread before the update reads the angles. The frame thread only stands
  in when no update ran for 50 ms (menus, panel); an SRW lock keeps the two from overlapping.
- Game-thread frame test: the vtable hook works under Denuvo (no close), but `UpdateInternal` runs on the game's job
  workers (8 different threads in 0.5 s), and Gyro4All's frame stalled for good on the first of them (no status line
  from then on; most likely a core call that needs a pumping thread). So the frame stays on Gyro4All's thread: the
  first behaviour update of each frame takes the pending turn and wakes that thread with an event (exact update times),
  and each update adds the frame's turn to its own player behaviour's angles before the game reads them (no lost
  writes). The 1 ms poll stays only for DXMD and for a failed hook.
- Event-paced test (gyro only): no closes, update intervals 5-10 ms when the hook runs, but at 84-131 FPS the hook ran
  only 44-72 frames/s: for up to 19 s of 30 the aim behaviours got no update (20 ms timeouts) while their angles still
  followed the view (aiming, FOV 41-55; recoil-like pitch swings), so another behaviour class drives the camera then.
  The turn left pending in those stretches landed all at once when they updated again: the involuntary turns. Now
  those stretches count as "gyro waits" (pending dropped), and the log lists the camera modes' behaviour classes.
- Freeze (image stuck, process alive) 2.5 min into a session with the pending-drop build: camera updates and presents
  stopped at once, Gyro4All's thread kept running. No dump of the hung process (WER's gotg.exe.<pid>.dmp files are a
  startup exception in a thread's init, present in every session, before GyroLib loads). Unknown: hook, Denuvo or the
  game. (A `DawnUpdateHook=0` A/B switch was added, then removed unused.)
- 22 min session with the hook (pending-drop build): no freeze. In gameplay one turn per frame exactly (hook frames =
  presents in 30 s windows, e.g. 4161/4160, 3766/3766, 4882/4882 at 125-160 FPS); several behaviour updates per frame
  in blends (up to 8978 in 30 s); stretches with presents but no aim update were dialogues/cutscenes (modes with
  `ZCameraBehavior_GuardianLookAt`), gyro waiting (15 times), no view jumps logged.
- Diagnostics removed after that session: the pacing histograms and hook counters in the status line, the "game
  turned behaviour" / "view moved" lines, the mode-tree and missed-tree dumps, the active-behaviour list and the
  `DawnUpdateHook` switch. Kept: hook installed, frame thread, player camera found, gyro on/waits changes, FOV.
  Not re-tested in game after the removal.
- Quieter log: the heap scan line only when its counts change (cutscenes and menus rescan every 2 s with the same
  result), gyro on/waits lines capped at 100, FOV lines at 50 (was 200). Builds, not tested in game.

## 2026-11-15 Death Stranding Director's Cut (Epic, Decima): recon and first load
- Exe `DeathStranding.exe` (build "dsq 179/4027081", 2024-01-28), x64, no Denuvo/Themida section or strings, no
  anti-cheat. Every import is delay-loaded; `winmm.dll` isn't imported directly, yet the `winmm.dll` proxy loads
  (log written, GyroLib panel works on F10, DX12 HDR10 swapchain). Plan: `games/DeathStrandingDC/MODDING_PLAN.md`.
- No engine detected: falls back to Unreal. `ue::init` -> `find_object_array` -> `item_stride` -> `mem::guarded_store`
  faults (memcpy, caught by our `__try`), but the game's own crash reporter (vectored handler) sees the first-chance
  access violation first: it writes `error.txt` in the game folder and shows an "Access Violation" window, then the
  game keeps running. Guarded reads that fault are not silent in games with a VEH crash reporter.
- Pad: the game opens the DualSense (054C:0CE6) over HID itself (raw reports 0x01, USB); XInput through
  `XINPUTUAP.dll` (delay-load). Gyro4All doesn't show the pad as XInput (HID library import). Tested with a DualSense
  over USB, Steam Input not involved (Epic).
- Next: a Decima engine module (detection by exe/RTTI strings) so the Unreal scan never runs here; then the camera
  (static triage, `guided.py`).
- Decima module (`src/engines/decima/`, detection only: exe stem `DeathStranding`/`HorizonZeroDawn` plus `data\*.bin`)
  verified in game: `engine: Decima (detected)`, no Unreal scan, no `error.txt`, no error window. Gyro off
  (`view=none`) until the camera is found. DualSense, USB, no Steam Input.
- **Camera found (write-tested in game, DualSense USB, no Steam Input).** Static route, no debugger:
  - The exe's script exports `DSCameraInterface_sExportedSetCameraRotationHeading` / `...Pitch` /
    `...GetCameraRotation` (names registered by code at `exe+0x266df40`, each with its function pointer in `rax`):
    SetHeading `exe+0x26e8e40`, SetPitch `exe+0x26e8e70`, GetRotation `exe+0x26e8d30` (-> `exe+0x26ebd90`, reads the
    camera entity's matrix). Set* store `value * 0.0174533` into a request object `[exe+0x7be9788]` (+0x200/+0x204
    heading, +0x1f8/+0x1fc pitch, flags +0x29d bits 0x40/0x20); its consumer at `exe+0x26c4cb3`.
  - The consumer calls `exe+0x2841830`, the active camera mode: `[[[[[exe+0x7bc92f8]+0x40][i]]+0x70]+0x330]` (minus 0x20
    if non-null) `+0x54d0` (minus 0x20); entry `i` is the player whose `+0x88` is 0 (`exe+0x23c5140`). Chain used:
    `[[[[[[exe+7bc92f8]+40]]+70]+330]+54b0]-20`.
  - **mode+0xc10 = pitch, mode+0xc14 = heading, float radians.** Write tests: heading +0.5 kept, view turned (+ heading = left, from the gyro in game);
    pitch +0.2 kept, view tilted up. Pitch adds GyroLib's degrees as radians; heading subtracts them.
  - Next: the Decima module's apply (call `exe+0x2841830` on the game thread or follow the chain guarded), menus and
    cutscenes (the getter returns null / flags), pitch limits, other camera modes (vehicles, first person), FOV
    (`CameraFov`, `CameraFOVResource` types) for zoom compensation. Offsets are for build dsq 179/4027081 only:
    signatures needed.
- **Gyro works on foot** (Decima module apply, DualSense USB, no Steam Input; tested by the user): pitch and yaw follow
  the controller after flipping heading's sign. The getter signature matches two identical copies (`exe+0x28417C0`,
  `exe+0x2841830`); accepted when they agree. Not tested yet: vehicles, menus/map/pause (`sees_menus` false: no menu
  gate), cutscenes, first-person/ADS, pitch limits, FOV.
- **FOV / zoom compensation works** (user test: first person, binoculars' R3 zoom slows the gyro in proportion; DualSense
  USB, no Steam Input). Zoom diff over all writable memory (A unzoomed, B R3 zoom, C unzoomed; floats with A == C and
  B/A in a zoom-like ratio): the projection `1/tan(vFOV/2)` (2.39396 -> 4.85044), `tan(vFOV/2)` (0.41772 -> 0.20617)
  and `tan(hFOV/2)` (0.74261). Third person 45.7 vertical (tan 0.4219 = 0.75 x 9/16, the 73.74 horizontal seen
  in many copies), first person 45.3, R3 zoom 23.3.
  - Dead ends: `mode+0x7ec` (73.74 / 61.9) is a copy (write test: kept, no visible change); `mode+0x694/0x698`
    (1.0 -> 0.55 with R3) rewritten by the game within seconds, no effect; `mode+0xd20..0xd2c` are pitch limits
    (±60 third person, ±80 first person). Decima RTTI member tables (stride 0x38: type, u16 offset, u16 flags, name)
    give `Camera.FieldOfView` +0x74 / `Zoom` +0x80 / `NearPlane` +0x6c, but no live object of that layout followed
    the zoom.
  - The pointer path from the camera mode to the view objects changes per run (`mode+0xa50>+0x40>+0x110` once,
    `mode+0x1430>+0x48>+0x5d0` the next). The module finds them by pattern: a breadth-first walk of the mode's
    pointers (3 levels, `ReadProcessMemory` on itself so a stale pointer can't trip the game's crash reporter) for
    t = tan(vFOV/2) < 0.95 with 1/t at -0x40 and tan(hFOV/2) at -0x28 matching the window aspect within 3%; the first
    loose pattern (no aspect check) latched onto a 90-degree square view during loading. Re-validated every frame,
    searched again (at most every 2 s) when it breaks. Reference = widest seen (or `ZoomReferenceFOV=`).

## 2026-11-16 Horizon Zero Dawn (Steam, Decima, 2020 PC port): detection, controller, Steam Input reader

- **Detection fixed**: HZD keeps its `.bin` archives in `Packed_DX12\`, not `data\` (Death Stranding); the Decima module
  now accepts either (`has_hashed_data`). The game loads with `engine: Decima (detected)`.
- **Camera not found yet**: the Death Stranding signatures match 0 times (`mode getter 0 match(es), angle reads 0`), so
  the gyro stays off. Next: `tools/camtrace/` (guided.py).
- **The game reads controllers only through Steam Input** (this build). Live RTTI: the pad manager it creates is
  `SteamController` (global `exe+0x2d592a0`, getter `exe+0x2b23a0`, opened by the slot opener `exe+0x2aef30`: slots 0-7
  Steam, slot 8 keyboard), next to `KeyBoardController` (`exe+0x2d59298`). The DS4 manager (Sony's pad library
  statically linked: device check `exe+0x168a470`, enumeration thread `exe+0x168f130` gated by `exe+0x717B793`,
  `scePadInit` `exe+0x1688230`; manager getter `exe+0x2b2270`, singleton `exe+0x2d59280`) and the Xbox one
  (`exe+0x2b2490`) belong to the other slot opener `exe+0x2af0a0`, which the game never takes: the DS4 singleton stays
  null. Neither opener has a static reference: the vtables that hold them are filled at runtime (zero in the file).
  - With Steam Input off no controller works in the game, with or without Gyro4All (DualSense disguised as DS4,
    `XInput=2`, another DS4 emulator): all dead ends. Hiding every non-Sony HID device from the game (temporary test)
    changed nothing either.
  - With Steam Input on, the game worked only after switching Steam's layout from a 2020 community one (its own gyro,
    action set `GamepadSetting`) to the official one (user test, DualSense).
  - The Steam overlay wraps only the game's `CloseHandle`; not the cause.
- **GyroLib's Steam Input reader rejected HZD's `steam_api64.dll`** ("no compatible public Input exports"): an SDK
  older than 1.48, with no `SteamAPI_SteamInput_v00N` accessor (strings: `SteamClient017/019`, `SteamInput001`). Steam
  Input hides the physical pad from SDL, so the panel showed no controller. Gyro4All now has a fallback reader for such
  DLLs (`host.cpp`, `legacy_steam`): `SteamInternal_FindOrCreateUserInterface(SteamAPI_GetHSteamUser(),
  "SteamInput001")` plus the DLL's flat `SteamAPI_ISteamInput_GetConnectedControllers` / `GetMotionData`, passed to
  GyroLib's provider adapter (`gl_steam_create`), guarded by SEH. Result (user test, DualSense, Steam Input on, official
  layout): the panel shows a Steam Input controller, `motion source 2`, about 142 samples/s.
  - Dead end: the legacy `SteamClient()` export plus `SteamAPI_ISteamClient_GetISteamInput` closed the game at once
    (not an SEH-catchable fault); that export's interface version doesn't match the flat functions'.
  - Not done: navigating the panel with the pad (the provider's optional `controls` callback would need the game's
    actions; judged not worth it). Axis order of Steam's `rotVelX/Y/Z` (passed as pitch/roll/yaw) not verified yet.

## 2026-11-19 NieR Replicant ver.1.22474487139 (Toylogic engine): recon and camera source found

- Exe `NieR Replicant ver.1.22474487139.exe` (x64, build timestamp 2021-06-02, D3D11). No relation to NieR:Automata's
  engine: Toylogic's own (namespaces `tp::`, `snow::`, `LOGO_TOYLOGIC`); the only "Automata" strings are the crossover's
  loading animation (`LoadingAutomataAnim`) and BGM mode. The `platinum` module does not apply.
- Static triage: `.text` plain (entropy 6.51), no Denuvo/Themida, no SteamStub section; imports `WINMM.dll` directly
  (timeBeginPeriod/timeEndPeriod: the winmm proxy should load), `XINPUT9_1_0.dll`, `DINPUT8.dll`, SetupAPI. MSVC RTTI
  (5353 classes). Camera classes and vtables: `CBehindCamera` exe+0xb7cfc8 (update in slot 7, exe+0x33b070),
  `CCamera` exe+0xb7d7f8, `CFreeCamera` exe+0xb7daa0, `CLookAtEnemyCamera` exe+0xb7f0c8, `CPathCamera` exe+0xb7d330,
  `CRailCamera` exe+0xb7d180, `CScriptCamera` exe+0xb7ce18, `SubCameraManger` exe+0xb7f320. The camera objects are
  static (`CBehindCamera` at exe+0x32c5450), but none of their fields changed while turning: dead end.
- Render camera (static, copies): view matrix exe+0x32e7c40 (copy +0x40), **axes in its columns** (row 1 has x = 0):
  passing a row as `guided.py --ref` gave garbage. Block exe+0x17b9900: projection exe+0x17b9930 (x 1.0806, y 1.921),
  forward with w = 0 at exe+0x17b9ae0 (good `--ref`), vertical FOV candidate exe+0x17b9a34 = 0.9599 rad (55.0 deg,
  cot(27.5) = 1.921), aspect +0x38 (1.778), near +0x3c (0.05), far exe+0x17b9a40 (2500). FOV not checked changing.
- `guided.py` failed three times: its own reference (heap copies, the view "drifted" between poses), a matrix row, and
  moves with too little pitch (the user's camera pitch stays near 5 deg). What worked: a yaw-only correlation of the
  exe's `.data` (36 samples over 15 s of stick turning) against the forward at exe+0x17b9ae0: slope 1.000 in radians.
- Value type: `lerp_parameter_rad<float>` (vtable exe+0xc23078) holding a `tp::mot::CDampRad<float>` (exe+0xae7d48);
  value at +0x20 of the lerp_parameter, damped goal at +0x28 (other nodes: `CDampNo` exe+0xae1bf8, `CAtanRadNoSec`
  exe+0xb7d7e8).
- **Source (write-tested, stick released, kept, view followed): yaw exe+0x51274d0 (float radians, view yaw =
  atan2(fwd.x, fwd.z) of exe+0x17b9ae0, +0.3 -> view +0.3 rad), pitch exe+0x5127570 (float radians, + = down;
  +0.2 -> forward y 0.084 -> -0.115).** Read together at exe+0x34a50b. Copies that don't stick: exe+0x511da48/50
  (another lerp pair, follows the source). Not yet: on-screen direction of +yaw, pitch limits, lock-on / script / rail
  cameras, and whether the writer clamps pitch.

## 2026-11-19 NieR Replicant ver.1.22474487139: Toylogic engine module, XInput pending slot for XInputGetState

- New engine module `src/engines/toylogic/` (`ToylogicEngine`, "Toylogic"): detected by the exe name `NieR Replicant*`
  plus `data\info.arc`. The yaw/pitch addresses come from the copy code's signature (`F3 0F 10 05 ?? ?? ?? ?? 48 8B CB
  F3 0F 11 83 10 04 00 00 F3 0F 10 0D ?? ?? ?? ?? F3 0F 11 8B 38 04 00 00`, disp at +4 / +23), so other builds may work;
  the gate's render forward (exe+0x17b9ae0) only for the known build (TimeDateStamp 1622621184, SizeOfImage 0x5339000),
  otherwise no gate.
- **The view follows each lerp parameter's output at value+8**, not the value (+0x20): the output is the value plus the
  game's adjustments (terrain pitch) and the game clamps pitch there. The gate compares the outputs with the forward
  (within 4 deg, also against the previous frame's outputs). Writing the value works; a write to the output is undone.
- Directions checked in game: kYawSense -1 (the yaw grows turning left), kPitchSense -1 (+ = down).
- **Gyro4All's frame here runs about 2000 times/s**: the game spins `PeekMessageW` between its frames (60 fps), so
  per-frame logic is time-based: the gate closes after 150 ms without a match (the first version flickered every frame).
- Pitch limit: the game clamps the output, not the value, so the value ran away (0.74 rad while the view stayed near
  -0.02). `limit_turn` checks over 50 ms windows how much of the gyro's pitch push the output followed (< 25%: blocked
  that way) and drops pushes toward the limit until the gyro turns back. Verified in game by the user.
- **Controller: no PlayStation support in the exe** (no DualShock/DualSense strings; RTTI `tp::hid::DeviceUnitXinput`,
  `DeviceUnitDirectInput`, `PadRawDeviceWin32`): a DualSense reads as a generic DirectInput pad with generic prompts, so
  `DualSenseAsDualShock4` can't help. The DirectInput enumeration callback exe+0x7c0410 calls Microsoft's WMI
  `IsXInputDevice` sample (exe+0x7c0870, `Win32_PNPEntity` / `IG_`) on guidProduct; true -> `DeviceUnitXinput`
  (vtable exe+0xcdfeb0, slot at +8 = -1), else a DirectInput unit. exe+0x7c0260 then gives each unit with slot -1
  the first slot 0-3 whose `XInputGetState` succeeds and isn't taken (bitmask exe+0x5146e80); the unit polls only that
  slot (exe+0x7c0e80), and the scan doesn't run again on our posted WM_DEVICECHANGE.
  - XInput=2: refusing the game's HID access hides the DualSense from DirectInput: no WMI check, no XInput unit, 0 polls.
  - XInput=1 (auto): the WMI answer lists 054C:0CE6 as XInput at 35.101, the game scans the slots right away, but the
    controller was shown at 35.551: no slot, slot -1 polled forever (0 polls on 0-3), DirectInput side muted: dead pad.
  - **Fix (core, `xinput.cpp`): `pending_slot`, the pending answer `XInputGetCapabilities` already gave (Battlefield 4),
    now also answers `XInputGetState`** (connected, at rest) in the first free slot while a listed controller isn't
    shown yet. **Verified in game** (DualSense, Steam Input off; connection not stated): slot 0 polled ~1165/10 s, all
    answered; controller works with Xbox prompts. Profile `XInput=1` (the user's Gyro4All.ini had 0).
- Gyro in gameplay (same run): gate held the whole stretch (one transition), 476-482 samples/s, no stalls, 60 fps,
  host 49 us avg per frame. Not tested yet: cutscenes, lock-on and the other cameras, the FOV (exe+0x17b9a34) for zoom.

## 2026-11-19 Shadow of the Tomb Raider (Epic, Foundation engine): recon, crashpad session fix
- Plan: `games/ShadowoftheTombRaider/MODDING_PLAN.md`. `SOTTR.exe` x64, PE timestamp 1689017788, Foundation engine
  (`cdc::` RTTI), DX11/DX12 loaded at runtime (no graphics import). No Denuvo/Themida (`.text` entropy 6.48), no
  anti-cheat; EOS SDK only for the old online modes. Input: Raw Input, `HID.DLL`, `libscepad` string, XInput by name.
- Otis_Inf's IGCS SOTTR camera (v1.0.6) AOBs still match once in this build: camera-address hook `89 59 28 45 33 C0 0F
  28 82 80 00 00 00 4C 8B F9 41 0F B6 D1` at RVA 0x495B4F (+0x10, struct in rdx); shared camera copy `66 0F 7F 81 80
  00 00 00 0F 28 8A A0 00 00 00 0F 29 89 A0 00 00 00 8B 82` at RVA 0x161AFD (rcx = destination). Render camera
  struct: position +0x80, quaternion +0xA0 (x,y,z,w), FOV +0xB0 (float, likely radians). It is rewritten each frame
  (a copy); the source should be in the camera controllers (`ExplorationCameraController`, `AimCameraController`,
  `StealthCameraController`, ...). Aspect-ratio AOB of IGCS: no match (not needed).
- Gyro4All 1.12.0 first start: no engine detected (Unreal fallback), and `session: handed to ...\crashpad_handler.exe
  (started by this process)`: the game starts its crash reporter from the install folder at launch, so no gyro frames
  ran in the game.
- **Fix (core, `dllmain.cpp`): `is_crash_reporter` (`crashpad_handler.exe`, engine-neutral)** keeps the session in
  the game when it starts one (`hand_session_to`) and leaves the reporter a plain proxy (`attach`). Builds, unit tests
  pass; not yet verified in game.
- Next: Foundation engine module (detection), confirm gyro frames run in `SOTTR.exe`, then `guided.py` for the
  controllers' yaw/pitch.
- Retest with the crashpad fix (same day): `session: kept (...crashpad_handler.exe, started by this process, is a
  helper)`. Fix verified. But **no gyro frame ran**: no `hook: PeekMessageW on thread` line and no `gyro: GyroLib ABI`
  line in about 30 s of play (D3D12 swapchain captured, colour space 12). Static reading of the exe shows why (likely,
  not yet proven at run time): the only `PeekMessageW` call (RVA 0xfb5dd5) is a loop that pumps only while a state at
  `[rbx+0x10]` is 1 (a startup or modal loop). The window's real pump is a thread procedure at RVA 0xfd2950, a
  blocking `GetMessageW` / `TranslateMessage` / `DispatchMessageW` loop on a window thread of its own, so the core's
  end-of-pump frame never fires. The Foundation module needs `Engine::frame_source` (like Dawn, Glacier's loop mode and
  RAGE). Also in the folder: ReShade 6.8.0 as `dxgi.dll` (hooks 21 user32 exports), OptiScaler as `version.dll`
  (subclasses the game window).
- **New engine module `src/engines/foundation/`** (`Foundation`; detection: `bigfile.000.tiger` next to the exe). Gyro
  frame through `frame_source`: the module's own thread, woken by each Present (`overlay::on_present`, 8 ms timer
  without it), the same scheme as Frostbite. No camera yet: `read_frame` reports no gameplay view, `apply` writes
  nothing, `sees_menus` false. Builds, unit tests pass; deployed, in-game check pending (expect `engine: Foundation`,
  `foundation: gyro frame thread ...`, `gyro: GyroLib ABI ...`).
- **Verified in game (Foundation module, DualSense over USB per its report 0x01, not under Steam Input):**
  `engine: Foundation (detected)`, `foundation: gyro frame thread ...`, `gyro: GyroLib ABI 1 (built against SDK
  1.3.1)`, SDL reader started, motion 483 samples/s, crashpad session kept. DX12 panel opens with F10 (3840x2160, HDR10
  colour space 12) next to ReShade 6.8 + OptiScaler. The game's own pad reports (Sony path through HID, opened from
  OptiScaler's `VERSION.dll` chain) match SDL's buttons, so long-press blocking works; XInput auto leaves the DualSense
  native. Frame thread ran about 84 frames/s (idle n=2508 in about 30 s, avg 0.96 ms, max 249 ms at start).
  `gyro off: no gameplay view (target no camera yet)` as intended. Next: the camera source (`guided.py`).
- **Bug (user): controller dead in game; GyroLib's panel opened with Create+Options but then took no navigation and
  didn't close with it.** Cause: OptiScaler's `version.dll` hooks `CreateFileW` and calls on for every module, so the
  direct caller of every HID open (including GyroLib's SDL ones on the frame thread, 00:03:49.627 right after GyroLib
  started) was `VERSION.dll`, which nativepad took for the game's. SDL's handles were followed: their reports were made
  idle while the panel was open (panel without pad input), and the DualSense the game closed unread looked taken (SDL's
  open handle), so `learn_dualsense` never fired and the game, which only knows the DualShock 4, had no controller
  (a real DS4, 054C:09CC, was read by the game in the same session).
  - **Fix (core, `nativepad.cpp`): `opened_by_us` also walks the next callers up the stack** (`CaptureStackBackTrace`,
    from the direct caller on): any frame in Gyro4All, gyrolib.dll, SDL3.dll or Gyro4All's folder makes the open ours.
    The "opens HID devices; its controllers are followed" line is logged only for opens that are followed.
  - Profile `profiles/SOTTR.ini`: `DualSenseAsDualShock4=1` (user: the game supports the DS4). Builds, unit tests
    pass, deployed; not yet verified in game.
- Camera search, `guided.py --up z` (DualSense as DS4, in gameplay):
  - Run 1 (6 poses): reference = 24 identical forward copies (0x20786f4f310...), views 38/4 -> -59/-9 -> 71/2; the view
    drifted while the user held still (71.3/1.7 -> 78.6/4.6, then 29.3/8.1 -> 29.4/9.2). About 120 yaw "any unit"
    and 20 pitch candidates were left after pose 3, none after pose 5.
  - Run 2 (3 poses): small moves (yaw +-20, pitch +-11) and pose 2 came back to exactly pose 0's view (-46.3/0.0):
    too weak, thousands of candidates. The view's copies are 4x4 rotation rows, Z up, row 0 forward, row 1 right
    (e.g. 0x20790bcc200: 0.3192 -0.9473 -0.0277 / 0.9477 0.3189 0.0153), many copies in one heap area.
    Radian yaw candidates near them: 0x20790d587c8 and 0x207574d0f14/0x207574d0fd4 (not tested).
- Write-test `0x20790d587c8` (radian yaw candidate, -0.42027) `--add 0.3`: -0.12027 at +0.03 s, -0.39553 at +0.30 s,
  -0.36578 at +1.00 s. Not kept: pulled back toward the old value within 0.3 s (a smoothed/eased value following a
  target, or a copy rebuilt from it), still changing at 1 s. `0x207574d0f14` held 18157.7 by then (memory reused).
- Write-test `0x207574d0fd4` (was -0.1551 at the search, 0.0 at the test) `--add 0.3`: 0.3 kept at +0.03 s and +0.30 s,
  back to 0.0 at +1.00 s; the user saw no camera movement with the first test (this one not reported). Not the source.
  Both guided candidates are out; next: follow a view copy back (static reading from the IGCS copy at RVA 0x161AFD, or
  one-hit write breakpoints with the user's OK, after a save).
- **Static route.** RTTI vtables (RVA): `ExplorationCameraController` 0x10f2410, `AimCameraController` 0x10f1390,
  `StealthCameraController` 0x10f2978, `FreeCameraController` 0x106bd90, `ICameraController` 0x106b0d0 (60 slots
  each). A read-only scan found 7 live `ExplorationCameraController` objects and no Aim/Stealth/Free ones (created on
  demand). The objects are larger than 0x1c00 (code writes up to +0x15f0); only one changed while the camera moved.
  In it (radians): yaw pair `+0x12d4`/`+0x12d8` (-0.5435 while turning right, 0 while looking up), pitch pair
  `+0x12ec`/`+0x12f0` (-0.3955 looking up, 0 while turning); `+0x1628` and `+0x190c` follow the yaw too.
  - Write-test `+0x12d4` +0.3: undone (6.26932 back within 0.3 s): a copy.
  - Write-test `+0x12d8` +0.3: **kept**, wrapped by the game into [0, 2pi) (6.56932 -> 0.28613): the yaw source
    candidate (screen movement to confirm).
  - User: the view turned with the `+0x12d8` write and stayed: **yaw source confirmed** (radians, wrapped to
    [0, 2pi), decreases turning right).
  - Write-test `+0x12f0` +0.2: kept (0.01288 -> 0.21288 through 1 s): pitch source candidate (decreases looking up in
    the recording); screen movement to confirm.
  - User: the view tilted with the `+0x12f0` write and stayed: **pitch source confirmed** (radians; the recording
    shows it decreasing while looking up, so + = down). Both sources are in the one `ExplorationCameraController`
    that changes; `+0x12d4`/`+0x12ec` are copies the game rebuilds from them.
  - Next: find the active controller every frame without a memory scan (a pointer path from the exe's static data, or
    the code that calls the controller's update), learn the pitch limits, then the Aim/Stealth controllers (same class
    family, likely the same layout) and the FOV for zoom compensation.
- **Foundation module, first camera build.** Slot 7 of `ExplorationCameraController` (RVA 0x8d0450) is not the
  per-frame update: it sets +0x12d8/+0x12f0 from another object's angles (`[rdx+0x2c]`, wrapped by 0x8a5970), so it runs
  when that controller takes over. The per-frame read-modify-writes of +0x12d8 are elsewhere (0x8b324e, 0x8b3beb,
  0x8b45da; pitch 0x8af9bc, 0x8aff3e, 0x8b08ed). The module hooks slot 7 of ten controller vtables (RTTI names) to learn
  the active controller and turns yaw/pitch of an active Exploration one from the gyro frame thread (guarded writes;
  pitch kept within +-1.40 rad). Status lines count slot 7 calls per class (per switch or per frame: to check). Shared
  RTTI helpers moved to core `rtti.hpp/.cpp` (Dawn uses them now). Builds, unit tests pass, deployed; in-game check
  pending (Dawn not retested).
- First in-game run of the camera build (DualSense shown as DS4, USB, no Steam Input; about 30 s of play):
  `foundation: camera controllers: ExplorationCameraController vtable SOTTR.exe+0x10F2410, slot 7 hooked`, `gyro on
  (target exploration camera)`, status `applied yaw=-3.0 pitch=-16.5`, camera updates 37/s, 99% turned. Slot 7 calls
  in 30 s: exploration 5, anchored 3, so slot 7 runs once per camera switch, not per frame. Not yet checked: how the
  turn feels, aiming/stealth/pause/cutscenes, and `nativepad: 054C:0CE6: the buttons in the game's reports don't
  match SDL (report 00000800, SDL 00000000; 30 of 51 samples off)` in DS4 mode (no long-press blocking).
- **Bug (user): gyro didn't move the view.** Gyro4All wrote to `0x1431a2b31d0`, the last Exploration controller slot 7
  ran on; a read-only check during stick turns showed the camera in use was another one (`0x14307a2ed00`: yaw changed
  4.83 rad; the hooked one only by the gyro's own writes, 0.02). Slot 7 runs on several controllers per switch.
  **Fix:** every Exploration controller slot 7 sees (as `this` or as an argument) is a candidate; each gyro frame the
  one whose copies +0x12d4/+0x12ec changed is the camera in use (only that one is updated by the game). Logged:
  `ExplorationCameraController ... seen` and `the camera in use is ...`. Builds, unit tests pass, deployed; in-game
  check pending.
- Retest: 5 Exploration controllers seen at the first switches after the load (01:00:09-13), the one in use picked
  4 s later when its copies changed (`0x28096FE7670`, the first seen); gyro on, applied yaw 60.4 / -67.4 / -104.2 over
  the 30 s status lines, camera updates 73-122/s, 99% turned. Slot 7 also ran for aim (2 per 30 s).
- **Aim (bow) camera:** `AimCameraController` (vtable RVA 0x10f1390) exists as a heap object only while aiming (a new
  one each time: 0x2809af39920, then 0x2809b3edf10). Recording while aiming: yaw pair `+0x904`/`+0x908` (radians,
  same change as the view's yaw), pitch pair `+0x91c`/`+0x920` (changed only while looking up); `+0x274` builds up
  the yaw change. Write-test `+0x908` +0.3 while aiming (written 4 s after a beep): kept through 1 s (0.31008 ->
  0.61008); screen movement to confirm. The test script also matched the vtable pointer inside a loaded DLL's data
  (0x7ffe046bced0) and wrote +0.3 at its +0x908 (was 0.0); restored to 0.0 right away. The script now skips image
  memory.
  - User: the view turned with the `+0x908` write while aiming (**aim yaw confirmed**). Write-test `+0x920` +0.2
    while aiming (object 0x2809af39920 again, so not always a new one): kept through 1 s (-0.25044 -> -0.05044);
    user: the view tilted and stayed (**aim pitch confirmed**). Pitch sense to check (exploration: + = down).
- **FOV (zoom compensation):** the Exploration controller holds a render camera block at +0x1850 in IGCS's layout
  (position +0x80 = +0x18d0, quaternion +0xA0 = +0x18f0, vertical FOV +0xB0 = **+0x1900**, radians). A three-phase
  read: 0.95993 (55.0 deg) on foot, 0.61087 (35.0) with the bow drawn, 0.26180 (15.0) with the bow's extra zoom: it is
  the view's FOV in every case (it also widens a few degrees looking up). A heap search for float32(radians(55)) finds
  many render camera copies at stride 0x1a0 with a unit quaternion 0x10 before. The AimCameraController keeps 35 deg in
  several fields (+0x624/+0x628, +0x714/+0x718, ...) but none of its first 0x2000 bytes follows the extra zoom.
  Frustum copies elsewhere hold tan(vfov/2) (0.5206 / 0.3153 / 0.1317) and its 16:9 width.
- **Module, aim + FOV build:** views 1 Exploration and 2 Aim (parent 1), both with zoom. Candidates per kind (ring of
  16, Aim objects are made per aim); the Aim controller is the camera while its copies changed in the last 250 ms, else
  the Exploration one whose copies changed last. Aim pitch sense assumed as Exploration's (+ = down; to check). FOV
  reported from Exploration +0x1900; the unzoomed reference is the FOV last seen in the Exploration view
  (ZoomReferenceFOV= overrides). Builds, unit tests pass, deployed; in-game check pending.
- In-game run of the aim + FOV build: the bow was drawn at 01:21:11 (Aim slot 7 ran, FOV 55 -> 35 in about 0.13 s), but
  the Aim camera was picked only at 01:21:22 when its copies first changed (a held bow changes none): until then the
  gyro turned the hidden Exploration camera. The unzoomed reference was learnt while the view still counted as
  Exploration, so it became 35 (status `field of view 35.0, unzoomed 35.0 ... x1.000`). The Exploration FOV also moves
  by itself (55 -> 60.7 looking up). **Fixes:** the kind is the one slot 7 ran for last (Aim when drawn, Exploration
  when lowered), the object the one whose copies changed since then, else the one slot 7 ran on; the reference is the
  Exploration controller's configured FOV +0x324 (radians, 55; unchanged in every recording), and the FOV reported is
  capped at it. Builds, unit tests pass, deployed with the next fix.
- **Bug (user): after a load the gyro doesn't turn until the camera moves once** (same cause as the late aim pick: no
  Exploration copy changes while the camera is still). **Fix:** until one is picked, the gyro's turn goes to every
  Exploration controller seen; only the one in use rebuilds its copies from the written angles, so it is picked on the
  next frame (the game resets the others' angles at their slot 7). Builds, unit tests pass, deployed (with the aim pick and FOV reference fixes); in-game check pending.
- **Bug (user): zoom compensation didn't follow the FOV.** No `foundation: FOV` line: the Exploration controller's
  +0x1900 read 0.0 in all five controllers that session (it held the FOV in the earlier one), and a three-phase read of
  all five (no aim / bow / zoom) found no field following the FOV. +0x324 = 55 in the one in use (45 in the other four).
  **Fix:** the FOV now comes from the render camera struct: IGCS's camera-address pattern is 0x1f bytes into
  SOTTR.exe+0x495b30 (start `48 89 4C 24 08 55 53`), whose rdx is the struct (FOV +0xB0, radians); hooked inline
  (`hooks::hook_function`), it records the struct. Builds, unit tests pass, deployed; in-game check pending.
- **Verified in game (DualSense as DS4, USB, no Steam Input):** `render camera function SOTTR.exe+0x495B30 hooked`;
  FOV 55.0 on foot, 55 -> 35.3 drawing the bow (Aim camera picked at once: `turning the aim camera` at 01:33:39.998, the
  FOV starting to narrow 9 ms later), 35 -> 16.0 with the bow's extra zoom and back. Status: `field of view 35.0,
  unzoomed 55.0 ... gyro x0.606 ... in view 2`; also 40.0 in view 1 (x0.699) at times, a narrower FOV the Exploration
  camera uses. The user reported the gyro turning at once after a load and in aim ("fixed"). Not checked: aim pitch
  sense, pause menu, cutscenes, stealth/climbing cameras.
- **Bug (user): with guns (rifle, shotgun) some shots swing the view quickly to the left and back.** The log shows no
  camera switch at those moments. Likely cause (not proven): `turn` wrapped the yaw it wrote into [0, 2pi); the
  Exploration controller wraps its own, but the Aim controller's yaw may run continuous, and a 2pi jump makes the game's
  easing toward a target on a shot (recoil recovery / aim help) go the long way round. **Fix:** no wrap; the turn is
  added and the game normalises (as the Exploration write test showed: 6.569 -> 0.2861). Builds, unit tests pass,
  deployed; in-game check pending.
  - User: the swing on gun shots is gone with the unwrapped yaw (rifle and shotgun, several directions). Verified in
    game.

## 2026-11-20 Rise of the Tomb Raider (Epic, Foundation engine): XInput=2 had no effect

- The Foundation module detects ROTTR (`bigfile.000.tiger`). ExplorationCameraController (vtable ROTTR.exe+0xD6EB18) and
  AimCameraController are found and slot 7 is hooked. The render-camera pattern from SOTTR has 0 matches, so there is no
  FOV for zoom compensation yet.
- With `XInput=2`, the HID opens of the DualSense were refused, but the game never polled the Xbox controller: "game polls
  per slot 0/0/0/0". ROTTR.exe has no XInput import. It carries the strings `xinput1_3.dll`, `xinput9_1_0.dll`,
  `XInputGetState`, `XInputSetState`, `XInputGetCapabilities` and "ERROR: Could not find Xinput library.", so it loads
  XInput and takes the functions with GetProcAddress (class `nx::Input::GamepadXInput`), like Dawn's DXMD.
- Fix, in the core instead of per engine: when no game module imports `XInputGetState` or `XInputGetStateEx`, the
  XInput watcher puts inline hooks on the exports of each XInput DLL as it loads (`resolves_xinput_itself`,
  `xinput.cpp`). Calls through a patched import still pass through those hooks once, because the import hook calls the
  export from Gyro4All (`passes_through`). Dawn's `managed_input()` override is gone: DXMD has no XInput import, so the
  rule covers it. `managed_input()` stays for Unity, whose P/Invoke calls can coexist with an XInput import. Builds and
  unit tests pass. Verified in ROTTR with a DualSense and `XInput=2`: the log shows "xinput1_4.dll exports hooked"
  and "xinput1_3.dll exports hooked", and the game takes the Xbox controller. Not retested in the Dawn games (DXMD, and GOTG, which imports xinput9_1_0.dll).

## 2026-11-20 Rise of the Tomb Raider: camera offsets from the exe, write tests, per-game layout

- SOTTR's offsets don't work in ROTTR: writes to ExplorationCameraController +0x12D8 were kept but the view didn't
  move, and one object rewrote it (a copy). The game frees and makes camera controllers every few seconds, so addresses
  from `guided.py` were gone before a second test (three runs: small moves, a freed reference, then freed candidates).
- Static comparison of the two exes, per vtable slot, by the field displacements each function uses (game closed):
  - SOTTR Exploration slot 4 (yaw/pitch update: 0x12D8, 0x12DC, 0x12E0 comiss/subss, 0x12F0, 0x12F8 subss/ucomiss,
    0x12FC mulss) matches ROTTR slot 3 instruction for instruction at 0x1020, 0x1024, 0x1028, 0x1038, 0x1040, 0x1044.
    The offsets are 0x2B8 lower.
  - SOTTR slot 7, the start function (copies 0x12D4/0x12EC), matches ROTTR slot 6 (0x101C/0x1034). SOTTR slot 38
    matches ROTTR slot 36.
  - AimCameraController: SOTTR slot 7 (0x904, 0x908, 0x91C, 0x920) matches ROTTR slot 6 (0x8E4, 0x8E8, 0x8FC, 0x900).
    The offsets are 0x20 lower.
- ROTTR (Epic build), ExplorationCameraController vtable ROTTR.exe+0xD6EB18: yaw +0x1020 and pitch +0x1038 (radians),
  copies +0x101C / +0x1034. AimCameraController vtable ROTTR.exe+0xD6DA98: yaw +0x8E8, pitch +0x900, copies +0x8E4 /
  +0x8FC. The start function is vtable slot 6.
- Write tests on every live Exploration controller, found again by vtable right before each write: yaw +0.5 rad twice,
  pitch +0.3 then -0.4 rad. All writes were kept, and the user saw the view turn and tilt. Aim offsets: not write-tested.
- Earlier, one write landed in memory the game had already reused (value 12858.8). It was undone with -0.5 at once.
- `foundation_engine.cpp`: a layout per game, picked by the exe name (`kLayouts`: the kinds' offsets, the start slot,
  the base FOV offset). ROTTR's base FOV offset isn't known (0). Its render-camera pattern isn't found either, so ROTTR
  has no zoom compensation. Builds and unit tests pass. Not yet tested with the gyro in game.

## 2026-11-20 Rise of the Tomb Raider: "shown as XInput" notice repeated during play (XInput=1)

- The log showed "not shown: it imports the HID library" then "shown as XInput controller 0" 6 ms later, twice, each with
  a WM_DEVICECHANGE and the notice. ROTTR opens and closes the DualSense HID device every half second. In auto mode the
  controller is shown once the game closed the DualSense unread (`nativepad::dualsense_closed_unread`). That check
  answered "the game took it" whenever a frame fell while one of those handles was open.
- Fix: the verdict stays once reached. Only a read of a DualSense by the game (`g_dualsense_read`) takes it back.
  Builds and unit tests pass. Not yet verified in game.
- Also seen: `XInput=2` set from the panel is only written to `Gyro4All.ini`. `xinput::install` reads the mode once at
  start, so it applies from the next start. The controller was shown at 20:28:46 by the auto-mode verdict, not by that
  change.

## 2026-11-20 Rise of the Tomb Raider: gyro jitter, two Exploration controllers in use

- The user reported jitter, not smooth like the stick. The log had 21506 "the exploration camera in use is" lines,
  switching between two controllers about every frame. In ROTTR both rebuild their angle copies each frame, unlike SOTTR
  where only the one in use does. The gyro turned only the one that changed last, so the turn alternated between them.
- Fix: in the Exploration camera, the turn goes to every Exploration controller whose copies changed in the last 200 ms
  (`turn_live_explorations`). The "in use" line is logged 40 times at most. A controller the game no longer uses doesn't
  rebuild its copies from the written angles, so it drops out. Builds and unit tests pass. Not yet verified in game.
- Gyro dead at start with Always On until the stick moved (SOTTR had it too). At 20:29:03 the game changed the copies
  of one controller (…AF0) once while loading. Probing ended, and the gyro turned that one, while the one in use
  (…BC0, still camera, copies unchanged) was picked only at 20:29:10, when the stick moved it. Fix in
  `turn_live_explorations`: when no Exploration controller changed in the last 200 ms, the turn goes to every known one,
  like the probing before the first pick. Builds and unit tests pass. Not yet verified in game.

### 2026-11-20 ROTTR: render camera FOV found (zoom compensation)

- The camera struct copy function (ROTTR.exe+0x13AF70) was hooked as a diagnostic, logging each heap destination's FOV
  (+0xB0, radians). Stack temporaries and non-camera data were filtered out (FOV outside 1-130 degrees).
- The render camera is the exe global ROTTR.exe+0x145CAB0, written from ROTTR.exe+0x43BC87 (a heap copy from
  ROTTR.exe+0x87CDC1 runs one frame ahead). Its FOV: 55 degrees exploring, about 35 aiming the pistol, down to about 22
  with extra zoom, back to 55 on release; 30 during an early scene.
- Exploration controller +0x330 holds the unzoomed FOV (55 degrees).
- Layout now has render_camera (ROTTR 0x145CAB0, base_fov 0x330); the diagnostic was removed. Zoom compensation not yet
  verified in game.
- First in-game test: zoom compensation works (pistol extra zoom: FOV 15 of 50 vertical, gyro x0.28). The user still saw
  more jitter while aiming and zoomed. Two Aim controllers were picked within 0.7 s while aiming, as with Exploration:
  the live-controller turn (all controllers of the kind whose copies changed in the last 200 ms) now also covers Aim.
  Not yet verified in game.
- After the Aim fix the user still finds the gyro a little less smooth than the stick at 165 FPS, more horizontally than
  vertically. Not float precision: the live Exploration yaw stays wrapped (about 2.1 rad). Likely cause, not verified:
  the gyro writes from the Present thread, out of step with the game's camera update. Possible fix (left for later):
  write from the controllers' per-frame update function.

2026-11-21 **RDR2: Adapt to Zoom did nothing in the first-person iron sight (user), measured.** Read-only sampler, first
person with an unscoped weapon: the active camera stays the first-person one (vtable exe+0x3396310) while aiming down the
iron sight; the rendered FOV eases 52.0 to 25.0 degrees vertical in about 0.4 s. Since only the aim and binocular vtables
counted as zoom cameras, the reference followed the rendered FOV down and the gyro stayed x1.0. In that camera object:
cam+0x80 and cam+0x150 = the current FOV, cam+0xddc = 51.988 constant hip and aiming (the camera's unzoomed FOV),
cam+0xde8 = 25.0 (the iron-sight target). Change: for the first-person camera the reference is cam+0xddc. Builds, 1469
checks pass. User: iron sight now slows the gyro (DualSense as XInput, no Steam Input).

## 2026-11-22 Stellar Blade (UE 4.26, Denuvo): aim (L2) camera not found yet; findings and dead ends

- Exploration works (profile `profiles/SB-Win64-Shipping.ini`: `Pawn.CameraBoom.RelativeRotation`, `WorldRotation=1`, `Match=Camera`). In aim (`SBCameraComponent.bCurrentCameraTPSMode` = true at +0xAF0, FOV ~45, `CurrentArmLength` falls 395 -> 140) the camera ignores the boom.
- Probe in aim (8 captures): every reflected rotation that follows the camera is an output the game rewrites (`PC.ControlRotation`, `FollowCamera.CurrentCameraRotation` +0xA0C, `CurrentDesiredViewRotation` +0xAE4, POV); no input candidate.
- Exe is Denuvo-style (sections `.xcode .xtext .xtls .arch .v38`): no debugger; `guided.py --exe-only` finds no view vector in static data; the heap run needs ~2x the game's working set (22 GB) and froze the game on a 31 GB machine (stopped).
- **Dead ends:** `Match=Camera` view `PC.RotationInput` (UpdateRotation hook): "ignored by the camera" within 0.2 s in aim. Raw rotators `FollowCamera+0x9FC` and `+0xAD4` from one probe capture are NOT rotators: +0xAD4 overlaps the pointer `PlayerSlopeControlAlphaBlendCurve` (+0xAD0); writing floats there corrupted it and crashed the game (access violation on a worker thread). Check raw candidates against the reflected layout (`Dump=1`) before writing them. `WriteWatch=r:ri+24`: the Raw Input buffer is reused heap memory; every hit was unrelated code.
- Read from the live game (read-only): `SBNetworkPlayerController::UpdateRotation` (vtable[366]) is stock UE: RotationInput -> `PlayerCameraManager::ProcessViewRotation` (vtable[249]: modifier list at camera+0x2970/+0x2978, then ViewRotation += DeltaRot) -> `SetControlRotation`. The modifier list holds only `CameraModifier_CameraShake` (not changed by aiming; tested once while aiming).
- `SBCameraComponent` writes `CurrentDesiredViewLocation/Rotation` (+0xAD8/+0xAE4) from a big function at exe+0x23A5760 (called from exe+0x23A56F0, guarded by `bSBPlayerCamera` +0xB5C). The rotation is built with look-at / vector-to-rotator math (exe+0x1428B2300 area) from positions, so no stored yaw/pitch exists there; it does not read `bCurrentCameraTPSMode`. The TPS aim branch (users of +0xAF0) is the next thing to read.
- Next: find the code that reads `bCurrentCameraTPSMode` (+0xAF0) and what direction/target it uses in aim; or follow the pad (libScePad reads) forward.

## 2026-11-22 Stellar Blade: aim (L2) camera found: the character's aim direction vector (`Direction=1` views)

- `SBCameraComponent+0xAF0` (`bCurrentCameraTPSMode`) is a cached copy of the character's byte `pawn+0x1528` (1 while
  aiming), compared at exe+0x23ACC53 to detect the camera-mode change (exe+0x23ACB20).
- WriteWatch (no debugger, no reaction from the protection) on `PC.ControlRotation.Yaw` (pc+0x334): one writer, the
  stock `SetControlRotation` (exe+0x4151D0E, writes only on change). Execute watch on its call at exe+0x206458B (the
  character's Tick, fn exe+0x205ED33): 0 calls in exploration, ~60/s in aim only. There the character sets
  ControlRotation (pitch 0) from the yaw of `pawn+0x5B8` (the `SBCameraComponent`) `+0xA0C` `CurrentCameraRotation`
  (getter exe+0x202C9D0), every frame: that is why ControlRotation is an output in aim.
- Read watch on pc+0x334 in aim: only `SetControlRotation` reads it; the camera never reads ControlRotation in aim.
- `CurrentCameraRotation` has one writer, exe+0x23A8395 (end of the camera function exe+0x23A5760): a copy of the
  final POV rotation it builds.
- Read-only sampling in aim (comp, pawn, PC, PCM and one level of their pointers) against the camera angles, with
  direction-vector and quaternion references too: `pawn+0x1534` (float x, y, z, unit) is the aim direction, equal to
  the camera's in aim; an identical copy at `pawn+0x154C`. Not reflected. (`pawn+0x1590/0x1594` correlated with yaw
  but are a world position.)
- **Write test (proof):** rotating `pawn+0x1534` and `+0x154C` by +-15 degrees of yaw while aiming moved the camera by
  exactly +-15 and it stayed, 6 of 6 (pad still).
- Gyro4All: new raw-offset format `Direction=1` (each offset a float forward vector; pitch/yaw from it, length kept,
  pitch clamped to +-89; `ue::read_direction_rotation`/`add_direction_rotation`), and the three matrix/rotator
  ternaries in `ue_engine.cpp` folded into `read_offset_rotation`/`add_offset_rotation`. Profile: `[View.Aim]`
  `Match=Camera`, `Object=Pawn`, `Offsets=0x1534,0x154C`, `Direction=1` (replaced by `ActiveWhen=` below).
- Follow-up: `Match=Camera` only switched to the aim view after ~2 degrees of ignored gyro, a delay at every L2. New
  view key `ActiveWhen=<condition>` (the `PauseConditions=` syntax; `PauseCondition` renamed `Condition`, its
  evaluation shared as `read_condition`): the view is used from the frame the condition holds, ahead of
  ViewTargetClass and Match=Camera views. Profile: `ActiveWhen=Pawn.@SBCameraComponent.bCurrentCameraTPSMode`
  (`Match=Camera` dropped from the aim view). **Works in game** (user-confirmed): the log switches `view: Aim` /
  `view: Exploration` on every L2 press and release with no delay, and gyro aim turns the camera. DualSense
  (054C:0CE6, 64-byte reports: USB); Steam Input state not recorded.
- Report from a user (gyro always on, exploration): "depending where you look around the character with gyro, the
  character's movement can get erratic". Not reproduced here (DualSense USB). Read-only sampling in exploration:
  `PC.ControlRotation` has pitch 0 and its yaw is set from the camera's in steps, so while the gyro turns the boom the
  two drift apart by up to ~28 degrees until the game catches up (movement likely follows ControlRotation). Tried
  live, both don't turn the exploration camera: `Property=RotationInput` and the aim vector `pawn+0x1534`
  (`Direction=1`). A test script copying the camera yaw into ControlRotation (gap > 0.5 degrees, 477 corrections, max
  gap 7) changed nothing the user could see either way. Open: needs the reporter's details (what "erratic" looks like,
  which version/profile, gyro settings) before a fix.
- Exploration candidates checked again (read-only sampling while turning with the stick, gyro off): every rotation
  that follows the camera moves in the same 50 ms sample (no leader): `SBCameraComponent` +0x1C0/+0xA0C/+0xAE4, the
  boom's +0x14C/+0x1C4/+0x2C4, PCM +0x1000/+0x1CF0/+0x2340 and `PC.ControlRotation`. With the stick, ControlRotation
  stays within 2.4 degrees of the camera; with the gyro on the boom it falls up to ~28 behind until it catches up.
  Live tests of the exploration view, none turns the camera: `PC.ControlRotation`, `PC.RotationInput`,
  `pawn+0x1534` (`Direction=1`). The boom (probe's choice) stays the only working input; the likely fix for the
  report is to bring ControlRotation's yaw to the camera's after gyro turns (not built yet).
- Built: view key `ControlYaw=1` (after each gyro turn, `PC.ControlRotation`'s yaw is set to the view's yaw).
  Profile: exploration view `ControlYaw=1`. Builds, unit tests pass; in game it needs the reporter's check, since
  the erratic movement was never reproduced here.

## 2026-11-22 Stellar Blade: the crash reporter `crs-handler.exe` took the session (no gyro, no F10 panel)

- Symptom: some launches ran no mod in the game (no gyro, F10 panel never opens). `Gyro4All.log` started with
  `Gyro4All 1.12.0 in ...\crs-handler.exe` (profile `crs-handler.ini` not found). The game starts its crash reporter
  `crs-handler.exe` (and `crs-uploader.exe`, same folder) in the same second as itself; whichever loads the proxy first
  wins the session mutex. The launcher takeover window couldn't save it: the game's `take_session_over` ran before
  the reporter had created the shared session, so it stayed a plain proxy. A race: other launches worked.
- Change: `is_crash_reporter` (`src/core/dllmain.cpp`) also matches `crs-handler.exe` and `crs-uploader.exe`, so they
  never take the session (as `crashpad_handler.exe`). Built and deployed; not yet verified in game.

## 2026-11-22 Stellar Blade: cover shooting minigame (2D crosshair) source found; no gyro there yet

- Minigame: under cover the camera stays fixed (view target an `SBCameraActor` instance, e.g.
  `NKGame_City_SBCameraActor_Center`) and the right stick moves a screen crosshair; L2 aims at it. No gyro today:
  `bCurrentCameraTPSMode` stays off (the Aim view never activates) and the exploration view's CameraBoom writes are
  ignored ("camera moved only 7 of 230 degrees").
- Probe F7/F8 diff (crosshair moved, no camera turn): `Pawn.NikkeTPSPinScreenPoint` X/Y (0..1 fraction of the screen),
  `Pawn.CameraVolumeBasedLastScreenPos` X/Y (pixels), AnimBP `AimXY` / ControlRig `TPSAimXY` (-1..1 aim pose).
- Source, write-tested in game (DualSense, L2 held): float pair at `pawn+0x159C` (X, 0 = left) and `pawn+0x15A0`
  (Y, 0 = top); writes are kept and the crosshair jumps (X 0.06 -> 0.75 moved right, Y 0.53 -> 0.25 moved up). Likely
  the reflected `NikkeTPSPinScreenPoint` (same values in the diff); offset not yet confirmed by reflection.
- Dead ends: `pawn+0xE78` (first guess from a value scan) is a list of timed entries at `pawn+0xE70` (48-byte
  records, count at `pawn+0xE98`; writers exe+0x2027692, exe+0x2084432 seen with WriteWatch), not the crosshair.
  The pixel copy (`pawn+0xE48` X) is rewritten every frame: a copy.
- Next: a view kind that adds the gyro to a 2D screen point (yaw to X, pitch to Y, scaled, clamped 0..1), active in
  this minigame (condition still to find).
- Reflection (pawn dump): the pair is `SBCharacter.NikkeTPSPinScreenPoint` @0x159C (Vector2D). In the minigame
  `TPSModeType` (@0x1531, byte) = 2 and `bTPSMode` (@0x1528) = 1 throughout; normal L2 aim's `TPSModeType` not yet
  read (must not be 2). The minigame camera's vertical FOV is 46.7 (about 77 horizontal at 16:9).
- Built: view key `ScreenPoint=<degrees across>,<degrees down>` (offsets are float screen points; yaw moves x, pitch
  moves y, kept in 0..1; no camera follow check for such views, so no AutoProbe there). Profile: `[View.Range]`
  `ActiveWhen=Pawn.TPSModeType==2`, `Offsets=0x159C`, `ScreenPoint=80,46`, listed before Aim. Unit tests pass.
- First in-game run: the view never turned on ("view condition 'Pawn.TPSModeType==2' can't be read"). Cause:
  `find_field` stopped after 400 properties per class and SBCharacter has more (`TPSModeType` was past them; the
  earlier `Watch=` of those names logged nothing for the same reason). Fix: limit 8000 for property lookups (400 kept
  for the layout guess). Works in game: L2 in the cover minigame moves the crosshair with the gyro (user report,
  DualSense). Spans `ScreenPoint=80,46` untuned; normal L2 aim's `TPSModeType` still not read.
- VirusTotal history of the 1.11.0 zip: first submission 2026-11-14 (two days after the release), last 2026-11-21; its
  second name is a GUID (`908fc099-...`), as is 1.10.1's (`20b8f529-...`): uploaded automatically by some security
  product on a user's PC, not by hand. Likely sequence: samples reach VT and vendors, Bitdefender's automatic
  clustering makes the generic `Gen:Variant.Yogi.129138`, its OEMs inherit it, Google Safe Browsing follows the
  consensus. (The order after the upload is inferred, not proven.)

## 2026-11-25 Death Stranding DC (Epic): Switch Pro controller never shown as XInput; activators hidden under Steam Input
- Symptom: Switch Pro controller (Bluetooth, no Steam, no other pad) gave gyro (SDL, `motion source 1`) but no buttons in
  game, with `XInput=1` and `XInput=2`: `xinput: real XInput controllers in slots 0x1` and `Nintendo Switch Pro
  Controller not shown: a real XInput controller is connected`.
- Cause 1 (`XInputTrace=1`): the watcher counted real controllers through the game's import DLL, `XINPUTUAP.dll`
  (Windows.Gaming.Input is loaded in the game), which reported slot 0 connected inside the game. `xinput1_4` and
  `XInputUap` queried from another process with the game running: all 4 slots `ERROR_DEVICE_NOT_CONNECTED`. Fix
  (`xinput.cpp`, `watch`): real controllers counted through `xinput1_4` always (fallback: the old resolution).
- Cause 2: the game never calls its delay-loaded `XINPUTUAP.dll!XInputGetState`; it reads `xinput1_4.dll!XInputGetState`
  resolved itself (`DeathStranding.exe+0x19b1d39`), which the import hook can't see. Fix (`resolves_xinput_itself`): an
  XInput import from `XINPUTUAP.dll` only counts as none, so the export hooks are installed on `xinput1_4`.
- Verified in game (1.13.0 build): `xinput1_4.dll exports hooked`, `Nintendo Switch Pro Controller shown as XInput
  controller 0`, buttons work (Switch Pro, Bluetooth, no Steam). Then a DualSense in the same session: read natively
  by the game (`054C:0CE6`, report 0x01), not shown as XInput (HID import), works.
- Horizon Forbidden West (user report, Steam Controller-family pad `28DE:1304` under Steam Input): GyroLib's panel
  hides the activators with Hold modes, only Always on works. Log: `motion source 2` (Steam), SDL sees no controller
  (`xinput: not shown: no controller`, panel navigation "no controller"). GyroLib's Steam runtime reader supplies
  motion only (its INPUT.md: buttons come from SDL or the host), so no selected controller has buttons. Open: feed
  Steam's buttons to GyroLib as host activators, or a GyroLib change. Workaround: Steam Input off for the game.

## 2026-11-26 BioShock Remastered (Steam): new `Unreal2` engine module (x86), works in game
- Static triage: `Build\Final\BioshockHD.exe`, 32-bit (machine 0x14C, ASLR, image base 0x10900000), no packer, no
  anti-cheat. Irrational's Vengeance (UE2.5), `Version.ini` changelist 127355 (2007-11-29), PE timestamp 2022-04-13.
  Script packages cooked in `BakedScripts\pc\` (`Core.U`, `Engine.U`, `ShockGame.U`, `VengeanceShared.U`, ...). Imports
  `WINMM.dll` (`timeBeginPeriod`, so the `winmm.dll` proxy loads), `XINPUT1_3.dll` by ordinal (2 `XInputGetState`, 3
  `XInputSetState`), d3d9 + d3d11, DINPUT8. Has RTTI (`.?AVUObject@@`, `.?AVUGameEngine@@`, `.?AVAPlayerController@@`)
  and wide (TCHAR) strings. Other mods in the folder: ReShade as `dxgi.dll` with the Luma and RenoDX addons.
- `tools/unrealEngine2/ue2tool.py` (new; 32-bit port of `ue3tool.py`, with the Name field, the name text offset and
  width, and Outer found rather than assumed). Running game, level `1-Medical`. Layout:
  - GObjects `BioshockHD.exe+0x139042C` (TArray of 4-byte pointers; 107727 objects in play, 39242 at the first frame).
  - UObject: Index +0x4, Outer +0x1C, Name +0x28 (4-byte FName index; a second dword before Class), Class +0x30.
  - `FName::Names` at `BioshockHD.exe+0x13904EC`, wide text at entry +0x10.
  - UProperty: Offset +0x74, ElementSize +0x50, ArrayDim +0x4C. UBoolProperty mask +0x9C. UStruct.SuperField +0x40.
- Scene, all reflected: `Transient.GameEngine`, `Transient.WindowsClient.WindowsViewport` (a Player). `Player.Actor` +0x48
  is a `ShockPlayerController`, `Controller.Pawn` +0x450 a `ShockPlayer`. `PlayerController.ViewTarget` +0x620 is the
  pawn in play. `Actor.Level` +0xF8 is the `LevelInfo`, with `LevelInfo.Pauser` +0x668 and `bPlayersOnly` +0x698 mask 0x8.
  `Player.Console` +0x4C, `bShowWindowsMouse` +0x50 mask 0x2, `PlayerInput` is a `GamepadPlayerInput`.
  `GameEngine` has no reflected viewport list (`Engine.Client` +0x4C only), so the module takes the live Viewport object.
- The view: `Actor.Rotation` +0x1E4 of the controller, an int32 rotator with 65536 units per turn. Pitch is stored
  0..65535 (raw 59407 = -33.7 deg). Yaw is unwrapped. The pawn's Rotation copies the yaw with pitch 0.
  Write test (`ue2tool.py write-test`): pitch held at +20 and -20, then yaw +30. The values were kept, and the view
  followed both (user, in game).
  Pitch limit: not measured. The game paused (Pauser set) when its window lost focus during the try, so the written 85
  deg stayed with no tick. The module learns it (`PitchStop`).
- Pause: `LevelInfo.Pauser` is set by the pause menu and while the game window is in the background (the game doesn't
  tick then). `bPlayersOnly` stayed 0. Holding the weapon/plasmid radial menu changed nothing reflected that was clearly
  the radial: `Player.bWindowsMouseAvailable` 0->1 and `PlayerController.bIgnoreRotationUpdate` 0->1 also changed with
  focus. Not used.
- FOV: `Controller.FovAngle` +0x45C (horizontal degrees; 75 by default, 50 while zoomed, eased back through 73.4).
  `ForegroundFovAngle` +0x460 is 60 (the weapon's). `PlayerController.DesiredFOV` +0x648 follows FovAngle,
  `DefaultFOV` +0x64C is 75, `ZoomLevel` +0x654 is 0. There is no `PlayerController.FovAngle` in this fork.
- Module `src/engines/unrealEngine2/` (`Unreal2`, x86 build only, `engine_registry_x86.cpp`, before Generic):
  - Detection: `Core.u` beside the exe, or in `BakedScripts\<platform>\`.
  - Reflection found as `ue2tool.py` finds it, every 2 s until found; the stick fallback after 60 s.
  - The local player: the live object whose class derives from `Viewport` and whose `Player.Actor` is set (re-found when
    its class pointer changes).
  - Gameplay view while the controller has a pawn and `ViewTarget` is the pawn, the controller or none. Paused while
    `Pauser` is set or `bPlayersOnly` is on.
  - `apply`: Rotation pitch/yaw in units, fractions carried, pitch wrapped to 0..65535. `view_angles` for the stick
    fallback.
  - Zoom compensation: FovAngle against `[Unreal2] ZoomReferenceFOV=`, else `[Gyro4All] ZoomReferenceFOV=`, else
    `DefaultFOV`. Both are converted to vertical with the window's aspect.
- Refactor: UE3's pitch-limit learner moved as is into `src/core/pitch_stop.hpp` (`PitchStop`), used by `Unreal3` and
  `Unreal2`. id Tech keeps its own variant (45-degree threshold, no once-a-second probe). x64 build and unit tests pass;
  UE3 not re-tested in game after the move.
- First run (1.13.0 dev build, x86): `engine: Unreal2 (detected)`. `ue2: GObjects at BioshockHD.exe+0x139042C (39242
  objects) ... 44 ms`, `zoom compensation available`. `player controller ShockPlayerController`, `the view is the
  player's`. The game's XInput imports were hooked by ordinal, and the DualSense was shown as XInput controller 0.
  Status: `applied yaw=-35.7 pitch=-8.6`, camera updates 432/s, pause seen (`gyro off: game paused`). The unzoomed FOV
  reads 46.7 vertical (75 horizontal at the window's aspect).
  User report: works with a DualSense over USB, Steam Input off and on (no doubled motion). Turning, the pitch limits,
  zoom and the pause menu behave.
- No profile needed. `docs/GAMES.md` has no supported row for it, as for the other x86 games.
- BioShock 2 Remastered (Steam, `Build\Final\Bioshock2HD.exe`, same engine): the same build works, no change and no
  profile. `engine: Unreal2 (detected)`, `BakedScripts\pc\Core.u`. Layout: GObjects `Bioshock2HD.exe+0x1A57400` (56068
  objects at the first frame), names `+0x1A614D0`, found in 108 ms. The UObject and UProperty fields are as in BioShock
  (Outer +0x1C, Name +0x28, Class +0x30, Offset +0x74, mask +0x9C, SuperField +0x40). The members are at other offsets:
  - `Actor.Rotation` +0x1F8, `Controller.Pawn` +0x478, `Actor.Level` +0x10C;
  - `LevelInfo.Pauser` +0x5D4, `bPlayersOnly` +0x614/0x8;
  - `PlayerController.ViewTarget` +0x668;
  - `Controller.FovAngle` +0x484, `PlayerController.DefaultFOV` +0x698.
  In game: `applied yaw=-57.0 pitch=42.1` in one status window and no stick fallback. Pauses were seen. A scripted
  view on `FakeBigSister` (`the view is FakeBigSister's (not the player's)`) turned the gyro off for 30 s, then the
  player's view came back. Zoom was not seen in the log (FOV 75 horizontal throughout).
  User report: works with a DualSense over USB, Steam Input off and on.

## 2026-11-28 BioShock Infinite (Steam, 32-bit UE3): `Unreal3` module ported to x86

- `Unreal3` now builds in the x86 build (`engine_registry_x86.cpp`, after `Unreal2`). Reflection layouts come from the
  pointer size: TArray Num at +P, GObjects/GNames entries P apart, UObject Outer at Class - 8 - P. On x86,
  `UObject.Index` is searched (+0x04..+0x40); x64 keeps +0x08. The `UProperty` offset field search starts at +0x20 on x86.
  The controller re-enumeration (`ue3_xinput.cpp`) reads x64 code: on x86 it is a no-op that logs once.
- Detected by `XGame\CookedPCConsole_FR`. Found in 0.9 s: GObjects `BioShockInfinite.exe+0xF8C15C` (54256 objects), UObject
  Index +0x4, Outer +0x14, Name +0x18, Class +0x20, GNames `+0xF9DFEC` (text +0x10), property offset field +0x48,
  SuperField +0x34, bool mask +0x58.
- Infinite has no `Actor.Rotation`: Irrational's floating sections renamed it `Actor.XPrivateLocalRotation` (+0x50;
  location `XPrivateLocalLocation` +0x44). It is now the fallback when `Actor.Rotation` is missing. When a needed property is
  missing, the log lists the owner's properties (name, type, offset).
- Offsets: GamePlayers +0x1b0, Player.Actor +0x2c, Controller.Pawn +0x1fc, Actor.WorldInfo +0xa4, WorldInfo.Pauser +0x3c0,
  bPlayersOnly +0x204/0x80, bIsMenuLevel +0x204/0x1000 (no WorldInfo.Paused). Controller `XPlayerController`, pawn
  `XHuman`. Zoom: PlayerCamera +0x240, CameraCache +0x3b4, TPOV.FOV +0x18, DefaultFOV +0x28c.
- Log in game: the main menu is seen as a menu level, gameplay as a game level, gyro writes applied, pitch stop learnt at
  89 degrees up and down.
- Cuts in the gyro while walking or sprinting (L3) were zoom compensation, not the writes: Infinite's
  `Camera.CameraCache` TPOV.FOV reads 0 at all times and `PlayerController.DefaultFOV` reads 50. The displayed FOV is
  `Camera.FrameDelayedFOV` (camera +0x214: 75, 82.5 while sprinting, 55 aiming) and the reference `Camera.DefaultFOV`
  (+0x208, 75); other FOV floats don't move (`XCamera.CurrentFOV` +0x528 stays 75, `PlayerController.FOVAngle`/`DesiredFOV`
  85). The module now uses those two while CameraCache's FOV isn't valid. With `ZoomStrength=0` the cuts were gone.
- Dead ends while looking for the cuts (the rotation diagnostics): the game does rewrite the controller's rotation now
  and then while moving. WriteWatch: `exe+0x10D9CD` (SetRotation's store), called from `MoveActor` (`exe+0x2206E0`), from
  `exe+0x2421C0` (SetRotation through MoveActor with zero delta), from the UnrealScript native thunk `exe+0x11E5B0`
  (Actor.SetRotation, native 299), every frame, from the stock `PlayerController.UpdateRotation` (ViewRotation = Rotation,
  ProcessViewRotation, SetRotation). A frame dump showed the local yaw sometimes swinging about 165 degrees in 0.35 s with
  nothing visible. Writing the turn also to CachedPlayerViewpointRotation, the pawn's rotation and DesiredRotation, or the
  camera cache changed nothing; none of it was the cut. All of these diagnostics were removed.
- WriteWatch's execute mode (`x:`) now logs each `this`'s callers (return addresses at the function's entry).
- Infinite's CameraCache FOV is not always exactly 0: now and then a tiny positive value passed the FOV check and, against
  PlayerController.DefaultFOV (50), reported "field of view 0.0, unzoomed 29.4, gyro x0.000" in play. The module now trusts
  CameraCache's FOV only from 5 degrees up; below that it uses the camera's FrameDelayedFOV/DefaultFOV.
- **Verified in game (user):** walking, sprinting and aiming with the gyro, no cuts, zoom compensation at its default
  (`ZoomStrength` 100). Pad, connection and Steam Input state not stated. Not tested: vehicles/skylines, cutscenes, other
  32-bit UE3 games.
- 2026-11-28 **Vanquish (PlatinumGames engine, 2017 PC port, `Vanquish.exe`, x86, D3D9, fixed image base 0x400000,
  `.text` plain, no anti-debugging seen): the view's source found and write-tested** (plan in `games/Vanquish/`; no
  engine module yet, the x86 build's generic module turns the gyro into right-stick input).
  - The exe carried a `RUNASADMIN` compatibility flag (HKCU AppCompatFlags Layers), as NieR's did: camtrace got error 5.
    Removed with the user's OK.
  - `guided.py` (DualSense, third-person gameplay): static view matrices only (`exe+0xa7e7e0`, `exe+0xbd9520`,
    `exe+0xdb2b00`, `exe+0xe47390`), no angle kept through every move (the view drifted during the comparison).
  - `camtrace refs` now handles 32-bit exes (absolute addresses instead of RIP-relative ones).
  - Chain (one-hit cdb write breakpoints, no reaction from the game): `exe+0xa7e7e0` <- `rep movsd` at `exe+0x6035` from
    the render camera's view matrix `exe+0xbd9520`. The render camera is a static object at `exe+0xbd93f0` (vtable
    `exe+0x98706c`, no RTTI): view matrix +0x130, eye +0x230, look-at +0x240, up +0x250, aspect +0x110, FOV +0x114 (0.7854
    rad, 45 deg, near +0x118, far +0x11c); `exe+0x1b14e0` builds the matrix (lookAt `exe+0x79bff0`). Its eye/look-at are
    set (`exe+0x7ac610` / `exe+0x7ac6e0`) by `exe+0x1bd66d`/`exe+0x1bd707` from cam+0x2ab0 (eye) / +0x2ac0 (look-at) plus
    a shake offset; those ease toward the goals +0x2b50 / +0x2b60 at `exe+0x1bb27d..` (rates +0x2dd8, +0x2de0); the goals
    come from the followed node `[cam+0x2c94]` (+0x40/+0x50) plus offsets (+0x2d10, smoothed) at `exe+0x1bda38..0x1be051`,
    rotated by the angles at +0x2be0 (`exe+0xb9b5d0`, with `[cam+0x270]`).
  - Angles (float radians, x pitch, y yaw, z 0): **+0x2bd0 = `exe+0xbdbfc0` (pitch) / `exe+0xbdbfc4` (yaw) is the source:
    write-tested, kept, the view followed** (yaw +0.35, pitch +0.15). +0x2be0 (`exe+0xbdbfd0`) eases toward it (a write
    there is undone in 0.3 s); +0x2bf0 is a third copy. +0x2bd0 is written by about ten code sites by absolute address
    (`exe+0x99536`, `exe+0xdae57`, `exe+0xe4dff`, ...: likely scripted camera sets). Signs seen on screen (user): yaw
    +0.35 turned the view left, pitch +0.15 turned it up. Not yet checked: pitch limits, whether the game recentres the
    angles, other cameras (cover, aim, Augmented Reaction Mode).
  - FOV candidates (not tested): render camera +0x114 `exe+0xbd9504` (written at `exe+0x5aae2b`), `exe+0xbdbee4`
    (cam+0x2af4, 0.7854, also 2.5 at +0x2af0) and cam+0x2b94 `exe+0xbdbf84` (0.7854; 1.8 at +0x2b90).
- 2026-11-28 **Vanquish: module `engines/platinum/vanquish_engine.cpp` (x86 build only; x64 keeps NieR's
  `platinum_engine.cpp`), tested in game by the user** (DualSense; connection and Steam Input state not stated).
  - Detection: `Vanquish*.exe` with `data\data000.cpk`; offsets only for the build with PE timestamp `0x591EF281`.
  - The gyro adds its turn to the angles (cam+0x2bd0) and to their eased copy (cam+0x2be0), so the easing adds no lag.
    Senses as seen on screen: yaw grows turning left, pitch grows looking up. User: works.
  - FOV (found live with the gun that zooms): cam+0x2af4 `exe+0xbdbee4`, float radians, vertical (the projection's y
    scale is cot(fov/2): 2.414 at 45 degrees), 45 degrees unzoomed, about 25 zoomed; the render camera's +0x114 copies
    it. Reported for zoom compensation against 45 degrees (or `ZoomReferenceFOV=`). It also rises to about 87 degrees
    for moments (boosting or sliding, probably): compensation makes the gyro faster then; not judged yet.
  - Aiming with L2: for under half a second the gyro's turn was lost. WriteWatch on the yaw (`exe+0xbdbfc4`) showed,
    besides the camera update's own writer `exe+0x1ba26e` and Gyro4All's, the player state method `exe+0x13c980`
    (thiscall, four stack arguments, `ret 0x10`; called from about 20 sites, e.g. `exe+0x156498`) writing the angles
    at `exe+0x13daea`/`0x13db12` and `exe+0x13dd75`/`0x13dd9d`: atan2 of an aim point minus an origin, the point at
    [this+0x110] in one branch and [this+0x15b0] in the other (logged in game: the first branch, the point easing toward
    a target that follows the camera; the player's position [[this+0x40]+0x50]). Tried and dropped: adding the gyro's
    accumulated turn after each of the method's writes (turned too far: the target already followed it) and adding
    each turn once (frozen: the easing point pulled it back). Fix: the method is hooked (prologue checked); while it
    sets the angles (a NaN sentinel in the yaw shows whether it wrote), the gyro's turn is turned into both points about
    the view's origin right before it runs; a turn the method didn't take goes into the angles. A transition that
    starts more than 100 ms after the last write starts with no leftover turn (Max Payne 3's jump, same day).
    **User-confirmed: aiming with L2 follows the gyro.**
  - Camera mode: cam+0x2c20 (`exe+0xbdc010`, int, copied to +0x2c24): 0 = the orbit camera (also aiming), 2 = the
    mounted machine-gun turret (the character turns the turret; the camera follows a node's world matrix,
    `[node+0x10]`, node from `exe+0x635270`, plus the offset cam+0x2d10 (0, 1, -1.5), at `exe+0x1b47e3..0x1b47fa`); the
    code also compares it with 4 (`exe+0x1ab950`). The gyro turns the angles in mode 0 only; in other modes it goes to
    the game as right-stick input (stick fallback) until the turret's angles are found. Turret dead ends: `guided.py`
    twice (yaw moves up to 136 degrees) found only view-matrix copies and heap bone matrices (write-tested: kept, the
    view didn't move); the bone matrix is written by a generic skeleton `memcpy` (from `exe+0x232edd`); the right
    stick (slot 0's XINPUT_STATE at `exe+0xe24428`, stride 0x30 per slot; WriteWatch's `xi` is the last slot polled,
    slot 3) is read only by the input layer's copy at `exe+0x7a1a59`. Next: follow that copy forward, or the turret
    bone's local rotation.
  - Turret found by following the right stick forward with WriteWatch read watches (`r:`), with the game focused (out
    of focus the game zeroes its pad object every frame, `exe+0x2709`, so nothing reads the stick): XInput slot 0 ->
    pad array `exe+0xd334b0` (0x30 per pad: +0x10/+0x14 left stick, +0x18/+0x1c right stick, floats scaled to +-1000 at
    `exe+0x7a1adc..0x7a1bac`; slot 8 `exe+0xd33630` is the max of pads 0/1 and nothing reads its sticks) -> frame copy
    slot 4 `exe+0xd33570` -> game-thread pad object `exe+0xbd8078` (copied at `exe+0x2670`; +0x60/+0x64 stick
    magnitudes, +0x68/+0x6c stick angles) -> copied into the render camera (cam+0x2c60, `exe+0x1be5fd`) and into the
    player's controller object (+0x10, `exe+0x14ef0d`) -> read by the player's turret input `exe+0x152f65` (RX/RY of the
    controller's copy, dead zone, divided by 1000, times a speed) -> two thiscall methods with one float, `ret 4`:
    `exe+0x4a1580` adds to the turret object's +0x6d84 (pitch) and `exe+0x4a1650` to +0x6d88 (yaw), each scaled by
    [obj+0x440] * [`exe+0xb0015c`], wrapped by `exe+0x7993f0` and clamped (yaw at 1.2217 rad = 70 degrees each side).
    Write tests on both: kept, the turret turned (yaw + = left, user). The turret object is on the heap with no static
    pointer (`ptrs`, depth 2: none).
  - Fix: both methods hooked (prologues checked); when called from the player's turret input (return addresses
    `exe+0x1530f9` pitch, `exe+0x15310c` yaw) the gyro's pending turn is added to the angle right before the method adds
    the stick and applies the game's limits. In mode 2 the gyro turns the turret while those calls ran in the last 100
    ms, else right-stick input. **User-confirmed: the gyro turns the turret.**
  - Cover (against a wall or behind objects): aiming with L2 and firing with R2 from cover slowed the gyro, like the
    first L2 fix. WriteWatch on the yaw showed a second player state method writing the angles: `exe+0x13ddc0` (the
    cover one; prologue as the free one's but `sub esp,84h`; `ret 0x10`; called from `exe+0x1569bf` and `exe+0x156b93`),
    with the same aim points and branches (writes at `exe+0x13e788`/`0x13e7b0` from [this+0x110],
    `exe+0x13ea13`/`0x13ea3b` from [this+0x15b0], and one more at `exe+0x13e407`/`0x13e466`). Its B branch runs on a
    timer [this+0x15c0] (set at the trigger, minus the frame time each frame), here 1 to 3 s. It got the same hook as
    the free method. **User-confirmed: fixed** (cover L2 and R2).

## 2026-11-29 Tomb Raider (2013) (GOG, 32-bit): Foundation module ported to x86, works in game

- **Loading:** neither the `winmm.dll` nor the `version.dll` proxy loads. Windows' built-in compatibility database
  (sysmain.sdb) has an entry for `TombRaider.exe`: `apphelp.dll` and `AcGenral.DLL` load before the game's imports, and
  AcGenral imports the system WINMM and VERSION, so the game's folder is never searched for them. **Dead ends:**
  removing the HIGHDPIAWARE layer (the user's compatibility setting) changed nothing; Ultimate ASI Loader as
  `dsound.dll` was never loaded by the game. **Works:** Ultimate ASI Loader renamed to `xinput9_1_0.dll` (the game loads
  it by bare name from its folder) and Gyro4All's `winmm.dll` renamed to `gyro4all.asi`. The game's launcher starts the
  exe again (the session hand-over covers it).
- **Late load (core):** loaded by `LoadLibrary` (DllMain's `lpReserved` is null), Gyro4All now uses inline hooks by
  itself (`dllmain.cpp`, `attach(..., late)`): the game's loop keeps `PeekMessageW` in a register (`mov esi,[IAT]`,
  `call esi`), so import hooks miss it. The swapchain already exists then: `overlay::install(..., late)` makes a
  throwaway 64x64 D3D11 swapchain through the hooked DXGI factory (`hook_existing_swapchain`), which hooks dxgi's shared
  swapchain vtable; the panel moves to the game's swapchain at its first Present. Verified: panel drawn, F10 works.
- **Gyro frame:** the window thread blocks in `GetMessageW`, as in SOTTR: the Foundation module's frame thread runs it.
- **Camera (static reading of the exe, then write tests in game):** the same `ExplorationCameraController` /
  `AimCameraController` classes (x86 RTTI, absolute COL pointers). Exploration vtable `TombRaider.exe+0x9F1F84`, start
  function slot 6 (`__thiscall`, two stack args, `ret 8`, hooked as `__fastcall(self, edx, a, b)`). Exploration yaw
  +0xD38 (radians, wrapped to [0, 2pi), decreasing to the right as in SOTTR), pitch +0xD50 (+ down), copies +0xD34 /
  +0xD4C; Aim yaw +0x7F8, pitch +0x810, copies +0x7F4 / +0x80C. The first yaw test was read as + turning right; in game
  the gyro yaw was inverted, so the sign is SOTTR's (`-yaw`). Two Exploration controllers alternate per frame
  (`turn_live` covers both), as in ROTTR.
- **FOV (zoom compensation):** render camera global `TombRaider.exe+0x112ED60`, FOV at +0xB0 (`exe+0x112EE10`, radians;
  quaternion at +0xA0). 55 degrees on foot, 35 with the bow drawn, 16 with its extra zoom. No controller field holds the
  unzoomed FOV: the reference is the fixed 55 degrees (`Layout::base_fov_degrees`; every on-foot FOV setting of the
  Exploration controller is 0.9599 rad). Verified: `gyro x0.606` at 35 degrees in the Aim view. **Dead ends:** uncued
  memory snapshots for the FOV (noise); the first scans missed the exe's own .data (MEM_IMAGE).
- **Jitter (user: "evident" in some scenes, almost fluid in others):**
  - The turn is now written from the controllers' per-frame update, vtable slot 4 (`__thiscall(float dt, ptr)`,
    `ret 8`; `Layout::update_slot`, Exploration and Aim): the frame thread queues each controller's turn and the update
    takes it just before it runs (`queue_turn` / `take_turn`), the fix left for later in ROTTR.
  - First version: the gyro frame was run by the first update after a new Present. Still jitter. A temporary trace
    (per update: the turn taken and the yaw before and after; per Present: the render camera's quaternion) showed 522
    of 2673 updates taking no turn: the game updates on its thread and presents on the render thread, their phase drifts,
    and two updates with no Present between them left one game frame without a step and the next with two.
  - Fix: a new gyro frame at the first controller update of each game frame (`sync_frame`: an update 1 ms or more after
    the previous one; one frame's controllers update within about 0.2 ms, frames are 3 ms or more apart). Four traces
    after it: 3 to 81 updates without a turn in 2405 to 3081 (the second controller of a frame). The render camera is
    still unchanged at some Presents (372 to 1148 of about 3000 in three of four traces): the game presents frames
    without a camera update. Smoothness after this fix not yet confirmed by the user.
- Tested with a DualSense (USB, 64-byte reports), shown to the game as XInput controller 0, no Steam Input.
  `docs/GAMES.md` row added (x86 release, the ASI Loader install). Builds (x86 and x64), 1491 + 32 checks pass.
- Next: an `xinput9_1_0.dll` proxy name in Gyro4All so this game needs no ASI Loader.
- 2026-12-01 **id Tech 6/7/8 (DOOM 2016, Eternal, The Dark Ages): no stick fallback** (no version bump). Bug report from a
  user (The Dark Ages, 1.13.0, DualSense and a Steam Controller, Steam Input off and on): the gyro steered the weapon wheel
  the first time, and on later starts for 1-2 s before stopping. Logs: each time the wheel opened the game dropped the
  gyro's `deltaViewAngles` writes, the core's stick fallback started (`the game undid the gyro's camera writes 8 frames in
  a row`) and fed the gyro to the game as right stick, which moves the wheel's selection. With `DualSenseAsDualShock4=1`
  Gyro4All writes the game's own pad reports, so the fallback stayed on for 3 to 10 s at a time (it even learnt a stick
  model); with the DualSense passed through it gave up after about 1 s (`the stick turns nothing`). Fix:
  `IdTech::view_angles` returns false for DOOM's three generations (only id Tech 5, Wolfenstein II and Indiana Jones keep
  it), so the core never judges their writes and never starts the fallback. Their writes always last in gameplay; the game
  drops them only while it holds the view itself (weapon wheel, some reloads, spawning), where the gyro now does nothing.
  Builds; not yet tested in game.
  - Other points of the report, from the same logs (no code change): "Steam Input mouse" was set to Convert movement in
    one session (`steam mouse: converted`): Steam's own gyro-to-mouse counts become camera turn at a fixed 0.05 degree per
    count, so its speed is Steam's, not GyroLib's sensitivity, and it has no sensor pacing (the "sensitivity ignored,
    smoothing gone" symptom); Block is the setting to compare the two. The slight smoothing against Steam's gyro-to-mouse
    is the automatic sensor pacing delay (2 to 3 ms with the DualSense, 8 ms with a Switch Pro Controller); `SensorPacing=0`
    removes it. Switching to the Steam Controller mid-session left it uncalibrated (`calibration still missing after the
    reopen`), 443 to 560 samples/s.
- 2026-12-01 **DOOM: The Dark Ages: the panel's mouse dead in gameplay (pause menu fine; keyboard and pad fine).**
  Tested on 1.13.0. The open input bug of 2026-10-19 above, now reproduced every time. Each gameplay opening logs
  `OS cursor moved in 0 frames`, with 0 `WM_MOUSEMOVE`, 0 `WM_INPUT` and 0 button messages; the cursor stays at the
  screen centre, the clip is the whole screen, and the game held back no `SetCursorPos`. Gameplay registers the Raw
  Input mouse with flags 0x230 (`RIDEV_NOLEGACY | RIDEV_CAPTUREMOUSE`). The menus remove that registration (flags 0x1,
  `RIDEV_REMOVE`), and with it Windows moves the cursor again. With `RIDEV_NOLEGACY`, Windows neither moves the cursor
  nor sends mouse messages. Fix (`overlay.cpp` `legacy_mouse`, game thread from `overlay::capture()`): while the panel
  has the mouse, a mouse registration with `RIDEV_NOLEGACY` (read with `GetRegisteredRawInputDevices`) is made again
  without that flag or `RIDEV_CAPTUREMOUSE`, with the same target window. This is checked every frame, in case the game
  registers again. The game's own registration is restored when the panel releases the mouse, unless the game
  registered the mouse differently in between. The game's Raw Input mouse packets are still emptied while the panel
  has the mouse. Builds; not yet tested in game.
- 2026-12-02 **DOOM: The Dark Ages under Steam Input: the gyro turned 5 times too far** (user, 1.13.0, DualSense, Steam's
  gyro layout off, Steam Input mouse Block). On a desk, one real turn of the pad gave about 12 turns in game, where 2.5
  were expected (sensitivity 2.5). Without Steam Input it was 1:1 at sensitivity 1. Steam's gyro-to-mouse was blocked,
  and Gyro4All's own `applied yaw` held the extra turn. `MotionTrace=40`, with Steam Input on: the turn GyroLib gave
  totalled -355.1 deg, while the turn applied after sensor pacing was -1775.3 deg, exactly 5.00 times more on every
  frame. Cause: under Steam Input the same controller reaches GyroLib twice, through SDL (sensor clock, about 545
  samples/s) and through GyroLib's Steam reader (stamped on arrival, the host clock, one sample per frame between
  SDL's). The sample observer fed both to the pacer: the window's least arrival-minus-sensor offset came from the
  other clock (-1077 s), the pacer's timeline broke, and its clamp (at least half of the rate times the frame time)
  kept turning. Replaying the trace through `sensor_pacer.cpp` gives the same -1775.4 deg; with only the SDL samples it
  gives -355.1 deg. Fix (`host.cpp`): only the samples of the endpoint GyroLib's output came from
  (`gl_output.endpoint_id`) go to the pacer, the burst-delivery counts and the trace. The pacer starts over when that
  endpoint changes, and isn't used for source Steam (no sensor timestamps), as with the old Steam DLLs' reader.
  - In an earlier session GyroLib turned with the Steam source (`motion source 2`) at about 1040 samples/s: one
    sample per poll of GyroLib's own Steam reader (`gl_steam_runtime`), polled more often than the game's Steam frames.
    GyroLib wants one poll per Steam frame, because `GetMotionData` has no timestamp. This is the Horizon Zero Dawn bug,
    fixed then only for the old DLLs' reader. Now the newer DLLs' `ISteamInput` is also taken through their accessor
    (`legacy_steam::bind_accessor`, retried once a second until the game has started Steam), and their reader is
    polled only when a connected controller's motion data changed. That check now covers every connected controller,
    for both readers. Before, it covered only the first, so a first controller without a gyro (an Xbox pad beside a
    Steam Controller) would have stopped the polls for good.
  User, same build without the all-controllers check: with Steam Input on, one turn of the pad on the desk is now one
  turn in game (DualSense, SDL source at about 450 samples/s, Steam samples left out). The all-controllers check
  builds; not yet tested with a Steam Controller.

- 2026-12-02 **Resident Evil 6: aiming on the ground (knocked down, or prone after a dodge or a slide while aiming)**
  (no version bump).
  - uCameraQFPS `+0x2dc`: 0 standing, 2 aiming, 3 on the ground. Knocked down it reads 3 out of the aim; a dodge or a
    slide while aiming drops the player prone and turns it from 2 to 3 during the aim. `+0x2cc` reads 4 (with
    `+0x2dc` = 1) during a slide.
  - On the ground the QFPS's yaw and pitch and the player's `+0x4e9c` (heading, degrees) and `+0x4ecc..+0x4edc` are
    copies rewritten every frame: writes to them are ignored. The copier is `BH6.exe+0x645da0`: from the player's
    uPlIntel (`[player+0x4e50]`) `+0x480+{0x834,0x838,0x84c,0x848}` to the player's `+0x4ecc..+0x4ed8`, and
    `+0xcbc` to `+0x4edc`. Found with WriteWatch on the player.
  - The aim's own values in the uPlIntel take writes: `+0xcc8` is the aim's yaw off the body in degrees (+ = left),
    -10..10 (beyond, the game turns the body); `+0xccc` is minus the pitch blend on the kAim curve (+ = down; +0.2856
    gives -12.6 degrees).
  - Fix (`re6_engine.cpp`): on the ground the turn is written there (yaw as an offset, pitch through kAim). The ground
    mode starts on `+0x2dc` = 3, during the aim too, and ends only out of the aim (a knocked-down aim reads 2, as
    standing); a scope keeps it (the scoped rifle used to force standing mode).
  - The slot search (another build's sBioCamera pointer) kept only the first 16 candidates: this exe has an array of
    stale copies at `+0x1417070` (no code references) that could fill them before the real slot (866 references). It
    now keeps them all, sorted, and counts code references by binary search. Run in game with the slot forced off by
    4 (test code, now removed): the search found the slot.
  - The other build's log (search on, 1.13.0 + the search; DualSense through the game's own HID reads): the first
    search took `BH6.exe+0x140d070`, the first of 16 copies 0x28 apart (all 0 code references), the singleton's real
    slot not among them; that copy went stale (a uChromaticAberrationFilter) after about 30 s, the next search found
    `BH6.exe+0x146423c` (866 references; ours `+0x146e23c`) and the gyro then aimed and ran the scope (uPl30Ellis,
    uCameraWep00) with this build's other offsets. Now a search whose best candidate has no code reference keeps
    searching instead of taking it. The ground aim's offsets are not yet checked on that build.
- 2026-11-29 **Cronos gravity boots: the camera turned the wrong way on walls and ceilings.** The view rotators (`Pawn.View`
  +0x2A0/+0x420) are full world-space rotators including roll (a ceiling reads roll about +-177, as does the pawn's
  `RootComponent.RelativeRotation`); `CharacterMovement.GravityDirection` stays (0,0,-1), the game doesn't use it. The gyro's
  yaw was added to the Euler yaw (a turn around the world's vertical), right only on the floor. New view key
  `SurfaceUp=<object path>` (`ue::add_rotator_about`): the yaw turns the rotator's axes around the up axis of that component's
  rotation, the pitch around their own right axis (kept within 85 degrees of the surface), roll follows. Cronos profile:
  `SurfaceUp=Pawn.RootComponent`. Stick untouched (the game's own).
  - Review fixes: the 85-degree limit only stops a turn further out (a view the game holds beyond it, up to its own 89.9,
    no longer snaps back to 85 on a yaw-only frame); the rotator is read back as `FMatrix::Rotator` does (pitch from
    `atan2`, roll measured against the right axis of (pitch, yaw, 0)), so looking straight up or down a wall (world
    pitch near +-90) keeps the roll consistent with the yaw instead of reading both from near-zero components.
  - The stick fallback started and stopped over and over on walls and ceilings ("the game undid the gyro's camera
    writes 8 frames in a row", ending in "the stick turns nothing"): `view_angles` gave it the view's world Euler
    angles, and a turn around a wall's up moves the world pitch and roll, not the world yaw, so every write looked
    undone. A `SurfaceUp=` view now reports angles relative to the surface (`ue_surface_turn.hpp`, `surface::Angles`):
    pitch = the forward's elevation above the surface, yaw = the turns around the surface's up added up frame to frame
    (as Unity's `yaw_between_about` does for Outer Wilds); the recenter levels against the surface the same way. The
    turn's math moved from `ue.cpp` into that header (no game access), with unit tests (floor, wall, the pitch limit,
    straight up a wall).
- 2026-12-05 **Steam Controller 2026: STICK TOUCH gyro activation, and grip sensors under Steam Input** (no version bump).
  GyroLib offers STICK TOUCH and GRIP SENSOR only for buttons marked `gyrolib.controls.button.N.stick_touch` /
  `.grip_touch`. SDL 3.4 reports them as plain buttons: Triton (`28DE:1302/1304`, 22 raw buttons) raw 18 = right stick
  touch, 19 = left, 20 = right grip, 21 = left; mapping `misc3:b19,misc4:b18,misc5:b21,misc6:b20,`. The Steam Deck has the
  same stick touches and no grips.
  - Steam Input off: `mark_grip_sensors` became `mark_touch_sensors` (`host.cpp`). It marks the stick touches as well as the
    grips, on the Steam Controller (2026) and Steam Deck IDs (`28DE:1302..1305`, `28DE:1205`), and checks every SDL gamepad
    GyroLib opened: the selected one can be Steam's virtual pad (`28DE:1302` too, 11 buttons).
  - Steam Input on: the game process sees only the virtual pad. GyroLib reads the real controller in its sensor worker
    (`%LOCALAPPDATA%\GyroLib\runtime\<hash>\gyrolib_sensor_worker.exe`, its own SDL3.dll), where our marking can't reach.
    GyroLib's SDL patches do the marking there, but the SDL3.dll of GyroLib 1.2.0 to 1.4.1 lacks the three Steam ones: no
    `R3 touch`, `Grip Sense` or `gyrolib.output.right_pad_pulse` strings. `git apply` run inside another repository's work
    tree skips `diff --git` patches silently and exits 0, and `build_sdl.ps1` unpacks SDL inside GyroLib's
    (https://github.com/lud-berthe/GyroLib/issues/4). Our x86 GyroLib build had the same fault.
  - Fix: GyroLib is now built from source, x64 too (`tools/build-gyrolib-x64.sh`), at a commit of our fork
    (`tools/gyrolib-sdk.sh`) that applies the patches and moves SDL from 3.4.16 to 3.4.22
    (https://github.com/lud-berthe/GyroLib/pull/5). The x86 script sets `GIT_CEILING_DIRECTORIES` and checks the DLL.
  - New log line when a controller has touch sensors: `gyro: touch sensors: sticks 3, grips 3`.
  - Tested: the earlier approach (a patched SDL 3.4.16 beside a copy of the worker) gave STICK TOUCH in Onimusha: Way of
    the Sword with a Steam Controller 2026 through its puck, Steam Input on. GyroLib with SDL 3.4.22: DualSense in Cronos,
    Steam Input on and off, no change. Not yet tested: this build with a Steam Controller, the Steam Deck.
- 2026-12-08 **`GyroOffHoldMs`** (`host.cpp`, `load_off_buttons`): the hold time of `GyroOffButtons`, 0 to 2000 ms,
  default 200 (the old fixed value); slider in the settings window, applies on save. `StickCameraPassButtons` keeps its
  fixed 200 ms. Not yet run in game.
- 2026-12-05 **Sensitivity profile trigger thresholds.** `load_sensitivity_profiles` reads
  `AdsProfileTriggerThreshold`, `AltAdsProfileTriggerThreshold`, and `OtherProfileTriggerThreshold` as percentages from
  1 to 100. The 24.4% default preserves the old SDL cutoff (> 8000). At 100%, `update_sensitivity_profiles` treats
  only SDL's full-scale trigger value (32767) as pressed. Use Hold with L2 for full-pull-only ADS. Other callers of
  `profile_button_down` keep the existing cutoff. The settings window shows a slider per profile while its button is a
  trigger (`profile_row`, translated). The profiles' buttons, modes and thresholds now apply on save, without a restart
  (`check_settings_file` calls `load_sensitivity_profiles(false)`): all three views are always registered with GyroLib,
  so a changed button or mode only resets the profile's state and rewrites its tab's texts.
- 2026-12-05 **Vanquish: addresses read from the game's code by signature** (`vanquish_engine.cpp`, `resolve()`), since
  another build of the game didn't match the PE-timestamp check (gyro as right stick there). Nothing is used as a fixed
  RVA any more; checked offline against the 0x591EF281 exe (each signature resolves to the addresses found before):
  - Camera angles: the aim methods' angle stores (`movss [pitch],xmm0 ... call wrap; fstp [yaw]`, four hits:
    `exe+0x13daea`, `0x13dd75`, `0x13e788`, `0x13ea13`), all naming `exe+0xbdbfc0`/`+0xbdbfc4`. The eased copy, the FOV and
    the camera mode stay offsets from the angles (+0x10, -0xdc, +0x50: cam+0x2be0, +0x2af4, +0x2c20 from +0x2bd0).
  - Aim methods: the function around each store (back to `CC 55 8B EC 83 E4 F0 81 EC ?? ?? 00 00 A1`, within 0x2000):
    `exe+0x13c980` and `exe+0x13ddc0`. Each one's aim points read from its copy of A to B (`fld [esi+A]; fstp [esi+B]`
    with the `lea edi,[esi+A]` after or between: +0x110/+0x15b0) and the player/position offsets from
    `mov eax,[esi+40h]; movss xmm0,[edi]; movss xmm1,[eax+50h]` (+0x40/+0x50). Up to four methods hooked.
  - Turret: the player's turret input found by its invert-axis check and the two calls after it (`exe+0x1530d7`, unique);
    the turret methods are its call targets, checked against their code, with their angle offsets read from it
    (+0x6d84/+0x6d88). The same method shapes also match two other turret classes (`exe+0x4a6370`/`0x4a6430`, angles
    +0x6f0c/+0x6f10, called from `exe+0x3d8169`; `exe+0x4b5490`/`0x4b5540`, from `exe+0x39ad71`/`0x39ad9d`): not hooked,
    not identified in game.
  - Not resolved by signature: the camera object's internal offsets above, and the turret mode number (2).
  - Pitfalls met: all aim methods are found before any is hooked (MinHook's jump replaces the start pattern, so the
    second store of a hooked method found no start); offsets read from code are believed only below 0x10000 (a wrong
    byte index gave +0xc95a0f00 and then +0x6d848e for the turret pitch; the check sent it to the stick instead).
- 2026-12-13 **Vanquish: zoom compensation in the sniper rifle's second zoom step.** The camera's own FOV (cam+0x2af4) stays
  at 10 degrees there while the render camera's (cam+0x114, `exe+0xbd9504`) eases from 10 to 2; everywhere else in the
  capture both were equal (45, 10 and the eases between). `zoom_fov()` reads the render camera's, at -0x2abc from the angles, and
  the camera's own only when that isn't a valid FOV.
- 2026-12-13 **Vanquish: no gyro in the last scene's first-person shooting (after the QTE): a scripted camera with a free
  look.** The mode (cam+0x2c20) stays 0 and the gyro reads as working, but the view comes from the scene's eye and look-at
  (cam+0x2900/+0x2910, up +0x2920, FOV +0x2934) and the angles at +0x2bd0 are recomputed from it, so writes there are lost.
  - The method is `exe+0x1b8400` (from `exe+0x1b9783`, when cam+0x2958 and the byte +0x296c are set). While +0x2968 is set it
    adds the right stick to a look offset, +0x2940 pitch / +0x2944 yaw (radians), clamped to +0x2950/+0x2954 (15 and 20
    degrees here; other code sets 45/45 and 45/80 for other scenes); otherwise the offset decays by 0.8 a frame.
  - Senses, from the recorded offset against the camera's angles: both grow opposite to the angles (slopes -1.03 and -0.96),
    so pitch grows looking down and yaw turning right.
  - Found with a read-only recording of the camera object at 30 Hz, comparing its fields in the scene with the scripted flight
    before it. +0x2958 can't be polled: the method clears it every frame.
  - Fix: `hk_look` hooks the method (by signature, fields read from its code) and adds the gyro's pending turn to the offset
    before the method clamps it. Builds; not tested in game yet.
  - Paused, the gyro still turns the angles (the module doesn't see the pause); the view is frozen then.

## 2026-11-29 Far Cry 3 (Steam 1.03, 32-bit, Dunia 2): new `dunia` module, game modules only
- First run on the generic module: the log showed `hooks: game modules prefix '', 1 loaded`, `PeekMessageW not imported
  by any loaded game module yet`, and no gyro start: no frame ran, so no panel and no XInput. The exe
  (`farcry3_d3d11.exe`) is a stub; the game is `FC3_d3d11.dll` (DX9: `FC3.dll`), loaded later. Its imports:
  `USER32 PeekMessageA`, `XINPUT1_3` by ordinal only, `DINPUT8 DirectInput8Create`, `d3d11 D3D11CreateDevice`,
  `dxgi CreateDXGIFactory1`, `LoadLibraryA/W`. No Denuvo/Themida/VMProtect sections; Uplay loader only.
- Fix: `src/engines/dunia/` (x86 registry): detects `FC3_d3d11.dll`/`FC3.dll` beside the exe, game modules prefix
  `fc3`, `FC3Editor*`/`FC3Updater*` treated as launchers. Camera not found yet: `no_camera` (gyro as right stick) until
  the view is found.
- First run with the module: detected, `fc3` prefix (2 modules), XInputGetState/SetState (ordinals 2/3) and PeekMessageA
  patched, the game lists the DualSense as XInput through WMI and polls XInputGetState. But the pump runs on another
  thread (FC3_d3d11.dll+0x51E7) than the DllMain thread taken as game thread: no gyro frame, no panel, the game's XInput
  got nothing ("Gamepad detected", then no response). Fix: `adopt_pump_thread`.
- Then: gyro on, panel ready, DualSense shown as XInput controller 0, but loading a save crashed in the game:
  0xc0000005 at `FC3_d3d11.dll+0xae084`, an LZO1X decompressor's copy loop writing to its output buffer (likely a
  failed allocation). `farcry3_d3d11.exe` is not large-address-aware (2 GB). Confirmed on
  2026-12-04: the address space runs out, and the large-address-aware flag fixes it.
- camtrace/guided.py first run: "farcry3_d3d11.exe is not running" while it ran. The exe had the
  "Run as administrator" compatibility flag (AppCompatFlags Layers `RUNASADMIN`): OpenProcess for VM read failed with
  error 5. `camtrace.py` now says so (access denied, elevated) instead of "not running".
- guided.py (`--module FC3_d3d11.dll --up z`, 6 poses): 408 view-direction copies (reference 0xb9f5904), Euler
  triplets in radians (pitch +0, yaw +8; two value sets: -0.0336/1.9261 and -0.0312/1.9268), a pitch next to a yaw-only
  quaternion. Write tests, all heap (addresses of that run): radians yaw 0x4aeb8a78, 0x70b5a76c, 0x1011bb34, pitch
  0x4aeb8a70, 0x47d2d444, degrees 0x4bcb7450, 0x7aeaa0e8, double 0x7cae1a20: undone within a frame (copies). Double
  0x7ca0bb78 (yaw degrees) kept +20 and +45 but the view didn't move (dead end). Next: write breakpoint on a copy.
- **View source found** (one-hit breakpoints, cdbX86 on WOW64, no anti-debug seen). A write breakpoint on a yaw copy
  hit a setter at `FC3_d3d11.dll+0x53AE64` (`this+0xA4 = 3 floats`). Its caller, an angle integrator at
  `+0x6C7590..0x6C77AA` (ebx = the camera input object), each frame: `call +0x575477` gives object A, angles copied
  from A+0xA4 (Euler radians: pitch +0xA4, roll +0xA8, yaw +0xAC); adds input `[ebx+0x28]` (yaw) and `[ebx+0x2C]`
  (pitch, negated) times dt times scale; wraps each with `+0x175078` (into +-pi); `call +0x57545C` gives object B and
  `+0x53AE64` writes B+0xA4. Writes to B are undone (rebuilt from A); a write of +0.35 to A's yaw (A+0xAC) held, B
  followed, and the view turned left. A and B: heap; both obtained from `[ebx+0xA4]`.
- The A/B getters: `+0x575477` = `[ecx+0x24]+0x4E0`, `+0x57545C` = `[ecx+0x24]+0x2D0`, ecx = `[ebx+0xA4]`. So with
  C = `[[input+0xA4]+0x24]`: yaw C+0x58C, pitch C+0x584 (radians, + = left). No static pointer path to C or to the
  input object from FC3_d3d11.dll's data, at one or two levels (`camtrace.py --module FC3_d3d11.dll ptrs`; the new
  `--module` option). The module must catch the object at run time (hook the integrator, function start `+0x6C758B`).
- Dunia module: the integrator found by its code (pattern of its first 0x24 bytes, one match required) and hooked
  inline (MinHook) once the game DLL is loaded; `apply` queues the turn (radians: yaw negated, pitch as is, + up),
  the hook adds it to A's pitch/yaw before calling the original. The on-foot camera counts as in
  use while the integrator ran in the last 250 ms (else no gyro: menus, loading, vehicles, cutscenes not covered).
- **Works in game** (DualSense, Steam Input not checked): `dunia: camera integrator
  FC3_d3d11.dll+0x6C758B hooked`, on foot `gyro on (target on-foot camera)`, applied yaw/pitch logged, gyro off in
  menus/loading. Pitch sign: + up. Not yet: vehicles, the DX9 `FC3.dll` (same pattern not checked).
- FOV (photo camera, cued float search over the heap): `0xb60b05c` (heap, that run) holds the horizontal FOV in degrees,
  77.06 unzoomed, 39.30 half, 20.55 max (copies: 1.3450 rad, tan(h/2) 0.7963, tan(v/2) 0.4479 on 16:9). No static
  path to it (one or two levels, wide ranges). A write breakpoint: `FC3_d3d11.dll+0x337698`, a render-view struct copy
  (`movaps` field by field, esi = edi; the FOV at struct+0x3AC). That source struct read 90.0 while the copy read 20.55
  (zoomed): several writers; the zoomed one not yet caught. `[[FC3_d3d11.dll+0x1EE7C00]+0xA07]` was a false path.
- FOV source found: conditional write breakpoint on the struct copy's source (value != 90) hit the render-view
  builder: `FC3_d3d11.dll+0x337FD0` loads `[edi+0x228]` (horizontal FOV, radians), `+0x338007` stores it times 57.2958
  (constant at +0x14D45F0) at struct+0x3AC. Execution breakpoint there (`[edi+0x228] != 90 deg`): edi = a camera
  object (heap 0x4296dc90 that run), +0x228 = 0.3587 rad = 20.55 deg at max photo zoom (1.3450 = 77.06 unzoomed),
  +0x220 = 0.6. No static path to it, not reachable from the on-foot camera's C or input objects. To use it: hook the
  render-view builder (catch edi), or find who owns it (done: 2026-11-30).

### 2026-11-30 Far Cry 3: cutscene gate
- In a cutscene the camera integrator (FC3_d3d11.dll+0x6C758B) still runs and keeps A's writes, so the gyro turned the
  view while the stick did nothing. Input object dumped in a cutscene and in gameplay (one-hit bp for its address,
  then read-only reads): +0x0C bytes are `01 00 00` in the cutscene, `01 01 01` in gameplay; +0x1F8 0 vs 1. The input
  object sits inside C (C+0xAF0 = input+0x0C). C+0x3FC is 1 in the cutscene, 0 in gameplay.
- Dead end: a gate on input+0x0D != 0. That byte is input state, not a cutscene flag; replaced on 2026-12-03 by
  input+0x1F8.

### 2026-11-30 Far Cry 3: zoom compensation
- Builder call log (120 hits of FC3_d3d11.dll+0x337883, unzoomed): FOV objects carry 1.3450 rad (77.06 deg, the main
  view) or exactly pi/2 (90 deg views). Callers (return addresses): +0x33536D (main view objects plus one 90 deg),
  +0x38F113 (stack objects, 1.345), +0x3578B9 / +0x32FFFB / +0x331BCF (90 deg only).
- Hook: a naked detour on the builder notes [esp+4]+0x228 when the return address is the +0x335368 call
  (pattern `8B 4D FC 50 FF 76 44 E8 ?? ?? ?? ?? F3 0F 10 05`); FOV objects on the calling thread's stack are skipped (the site's 90 deg view is one; the main view's are heap objects; the game's FOV setting can exceed 90), and the frame's smallest remaining value is the main view's FOV,
  converted to vertical with the window's aspect. Reference: ZoomReferenceFOV=, else the widest seen. Both patterns
  match once in Steam 1.03. In game: 2026-12-04.
- Fix: the call-site search reused the builder pattern's vectors (`mem::parse_pattern` appends), so it searched both
  patterns glued together and found nothing ("1 builders, 0 call sites"). The view now reports `zoom_available` once
  the builder is hooked, through `views_changed()` (views() is read before the game DLL loads), so GyroLib shows
  Adapt to Zoom.
- 2026-12-03 Far Cry 3: the cutscene gate on input+0x0D was wrong: in a later session that byte read 0 in gameplay
  (+0x0C..0x0E `01 00 00`, as in the cutscene sample), so the gyro never turned ("no on-foot camera"). The gate is now
  the byte at input+0x1F8 (0 in the cutscene sample, 1 in gameplay in both sessions). Two gameplay samples and one
  cutscene sample only.
- 2026-12-04 Far Cry 3 zoom: the builder hook follows the FOV (77.7 down to 45 horizontal while zooming; GyroLib reports
  Adapt to Zoom on in view 1), but the unzoomed reference was the widest FOV ever seen, and a 90-degree main-site view
  shows for under a second while a level loads: reference 90 instead of 77, gyro x0.81 unzoomed. The reference is now the
  widest FOV that held for 2 s (no compensation until one has). Also seen: GamerProfile.xml `FOVScaleFactor="1.0275"`
  with the menu at 75.35 and the view at 77.06 horizontal (not used).
- 2026-12-04 Far Cry 3 zoom: with the 2 s reference, unzoomed 77.7 horizontal (47.6 vertical, gyro x1.000); photo
  camera zoomed: 29.8 vertical, gyro x0.603. Input+0x1F8 stays 1 with the photo camera raised and zooming; input+0x0D..0x0E
  flip with the zoom input (01 01 01 / 01 01 00 / 01 00 00), so they are input state, not a cutscene flag.
- 2026-12-04 Far Cry 3 zoom, values held 0.5 s (new log line): walking 77.74 horizontal (47.60 vertical), photo camera
  raised 53.43 (30.79), max zoom 20.79 (11.47, gyro x0.228 = the tan ratio), a middle step 34.07 (19.04). The FOV object
  changes with the zoom (three heap objects). Compensation matches the tan ratio at every step.

### 2026-12-04 Far Cry 3, current Steam build (Ubisoft Connect, `upc_r1_loader.dll`)
- A new Steam install: FC3.dll and FC3_d3d11.dll are another build (`.text` about 28 MB); none of the 1.03 patterns
  (integrator, render-view builder, main call site) match, in the files or in memory. Tested with `farcry3.exe` (DX9,
  FC3.dll).
- Integrator found statically by its timer read (`movsd xmm0, [eax+60h]` after `mov eax, [timer]`): FC3.dll+0x12DA6D0,
  the same logic (`[[self+0xA4]+0x24]+0x584`, input +0x28/+0x2C), but the input object comes in edi (its one caller at
  +0x12DABE6 does `mov edi, esi`, pushes dt). Pattern `55 8B EC 83 E4 F8 A1 ?? ?? ?? ?? F2 0F 10 40 60 0F 57 E4 F3 0F 10
  55 08 83 EC 38 53 66 0F 5A C0 0F 2F C4 56`: one match in FC3.dll and one in FC3_d3d11.dll. Hooked with a naked detour
  (pushad, edi to the shared code, popad, jmp). Works in game (below).
- The render-view builder of 1.03 (`sub esp, 0F8h` ... `[edi+228h] * 57.2958` stored at +0x3AC) has no match: the FOV
  object's +0x228 is read in about 15 places (most `* 0.5`); another function is hooked on this build (below).
- Current Steam build, FOV: a cued search (photo camera, 3 zoom steps) finds the FOV in radians at three heap objects'
  +0x228 (1.3641 / 0.8200 / 0.3656, ratio 3.73) and a degrees copy (78.16 / 46.98 / 20.95). Read breakpoints: one is a
  struct copy's destination (assignment at FC3.dll+0x57480, field by field, +0x228 at +0x5791D); real readers
  FC3.dll+0x14F9E5C (ebx = the copy's source object) and FC3.dll+0x1ACE00 (ebx = another object), both
  `movss xmm0, [ebx+228h]; mulss xmm0, [0.5]` (tan of the half FOV).
- Zoom compensation for the current build: +0x14F9E5C lies in the camera projection function FC3.dll+0x14F9B90
  (cdecl, the camera object as its one stack argument; +0x20 ortho flag, +0x18 aspect, +0x220/+0x224 near/far, +0x228
  horizontal FOV radians; 34 callers). The breakpoint's object (the FOV copy's source) came from the call at
  +0x15B1100 (`lea eax, [esi+20h]; push eax; movss [esi+244h], xmm0; call`, behind flag checks, so not every frame;
  +0x15B1122 passes the same object). The 1.03 builder is tried first; else the projection function is hooked
  (pattern from its prologue, unique in FC3.dll at file offset 0x14F8F90 and in FC3_d3d11.dll at 0x1503360), the object
  passed from that site (call pattern unique in both DLLs) is kept, and its +0x228 is read every frame. Works in
  game (below).
- Current Steam build, frames: in a `farcry3.exe` (DX9) session the log ends after the hooks register: FC3.dll's
  PeekMessageA IAT slot (+0x1BCB724) points into our winmm.dll, its three users load it with `mov esi, [slot]` and
  `call esi` before each pump, yet no `hook: PeekMessageW on thread` line ever appears.
- Cause: the log was the wrong process's. Steam's `farcry3.exe` starts `UbisoftGameLauncher.exe`, which starts
  `farcry3.exe` again (the log's first line is 1 s older than the running process). The second process takes the session
  over (`take_session_over`; the first never acks, it runs no frames) while the first still holds `Gyro4All.log` open
  with `_SH_DENYWR`: the second's `log_open` failed and every later line was dropped. A one-hit exec breakpoint on
  `hooked_peek_a` in the second process hit (caller FC3.dll), and a non-invasive stack dump showed no thread blocked in
  Gyro4All: the hooks run there, only the log was lost. A first fix (keep the lines, retry the open) lost them all: the
  first process held the file for the whole session and the game then crashed. Fix (`log.cpp`): a `Gyro4All.log` that
  can't be opened falls back to `Gyro4All-2.log`.
- A crash about 55 s after launch (access violation at FC3.dll+0x176BD84): the game's LZO decompressor
  (`lzo1x_decompress`, `cmp dl, 11h` and a byte-copy loop) writing past its output: the 2 GB
  address space running out (below).
- Crashes when a loaded game's first scene starts, seconds after `gyro on`: access violation in MSVCR100's memcpy
  (`movdqa [edi+30h], xmm3`, destination 0x000C5000, near null) on a game worker thread (thread start FC3.dll+0x6F907C),
  called from FC3.dll+0x177CE86; the same stack in a dump from a build without the projection hook (both had the edi
  integrator hook). The LZO crash above is on the same kind of worker thread. Neither the integrator nor the projection
  function reads an XMM register before writing it, and the integrator's caller reloads what it uses after the call,
  so the cause is not shown. Saving xmm0-7 in the Steam build's naked detours was tried and removed again: the cause was
  the address space (below), not registers.
- Bisect of that crash: still there without the projection hook (and without the XMM saving). A build logging every
  turn write showed sane writes up to 2.5 s before the crash: one input object and one C, `+0x13` = 0, angles
  (pitch ~0, yaw 1.867 rad) changed by at most 0.0004 rad. The integrator reads C+0x584/+0x588/+0x58C and writes its
  result to C+0x2D0+0xA4 (twice, +0xA4 and +0xB0), in the same call: the C we write is the one the game uses.
  The crashing memcpy (called from FC3.dll+0x177CE86, a streaming reader) is `memcpy([esi] + [esi+0x34], [[esi+8]] +
  [esi+0x20], n)` with a null `[esi]`: the destination (0x000C4FD0, 0x000C6000) is an offset from a null buffer, an
  allocation that failed. farcry3.exe and farcry3_d3d11.exe are not large-address-aware (2 GB of address space); the
  crash dump has d3d11, NVIDIA's D3D11 driver (nvwgf2um, nvgpucomp32: ~150 MB) and D3DCOMPILER_47 loaded in this DX9
  game besides GyroLib, SDL3 and the panel. The address space runs out when a level's first scene
  streams in (confirmed by the next test).
- With the large-address-aware flag set on farcry3.exe (the community "4GB patch"; characteristics 0x102 -> 0x122) the
  same save loads past the scene start with no crash, full build (FOV hook): the memcpy/LZO crashes were the
  2 GB address space running out. Far Cry 3 with Gyro4All needs the exe large-address-aware. The projection hook then
  reads the player camera: `view FOV 77.74 degrees horizontal (unzoomed 77.74), vertical 47.60`, the same unzoomed
  FOV as 1.03. Zoom: the same object (one heap camera for the whole session) goes 77.74 -> 20.79 degrees horizontal
  (vertical 47.60 -> 11.47) at the photo camera's full zoom and back, with the turn applied in play (`applied yaw=-50.7
  pitch=59.2`): the camera hook and Adapt to Zoom work on the current Steam build. Aiming the pistol doesn't change
  the FOV (no `view FOV` line, status x1.000), as the game doesn't zoom on its iron sights. A scoped rifle zooms the
  same camera object: 77.74 -> 22.87 degrees horizontal (vertical 12.63, gyro x0.251) and back; a light zoom of
  75.67 also shows.
- A cdb run with 15 software breakpoints ended with the game closed: after `g` cdb stopped on a thread-start break and
  a shell timeout killed cdb with the game stopped. Use camtrace `bp` (it detaches on its own), never a killed cdb.

## 2026-12-05 Far Cry 4 (Steam, Ubisoft Connect, 64-bit, Dunia): `dunia` module in the x64 build
- Install: `FarCry4.exe` (stub, 100 KB) and the game in `FC64.dll` (44 MB). Like Far Cry 3's current Steam build,
  Steam's exe relaunches through Ubisoft Connect: the game process logs to `Gyro4All-2.log`. `IGE_WPF64.exe` (the
  editor) sits in the same folder.
- `FC64.dll` is packed: `.text` has no raw data on disk, the code is in `.UBX2` (entropy 8.0), decrypted at run time.
  `.pdata` stays encrypted in memory (no function table), there is no RTTI, and the import directory lists one function
  per DLL (the packer resolves the rest itself): import-table hooks never see its `PeekMessage`, so the generic run had no
  frames (`game modules prefix ''`, no `PeekMessageW on thread`). `tools/genome/pe.py dump --module <dll>` (new) dumps a
  loaded DLL's decrypted image for offline reading.
- Crash with the generic x64 build: the process ended about 10 s after the game recreated its swapchain, with no WER
  report or dump; vanilla runs fine; with GyroLib's panel off (`gyrolib.ini` `ui.menu_key=`,
  `ui.gamepad_menu_shortcut=0`: no graphics hooks) no crash. The panel's DXGI hooks (system factory vtable, the game
  loads DXGI itself) are the trigger; cause not found. The panel
  works in the other `FC64.dll` build (2026-12-07); not retested in this one.
- View (guided.py `--up z --module FC64.dll`, second run; the first lost every candidate after the view drifted
  during the long pose-2 wait): Euler radians (pitch, roll, yaw) in several heap copies. Write test (+0.35 rad to yaw):
  kept at one triplet (A), copies followed; undone elsewhere. B = A - 0x200 carries the vtable FC64.dll+0x27EAD10
  (heap objects of the same class with unwrapped angles are NPCs'). Getters FC64.dll+0xC02A20 = `[rcx+0x70]+0x400` (B)
  and +0xC02A30 = `[rcx+0x70]+0x600` (A), 457+ callers each; the angles at A/B+0x8C (pitch), +0x90 (roll), +0x94 (yaw).
- Static candidates that were not the integrator: FC64.dll+0xB50360 (a struct copy, called as A = B by four camera
  methods), the pawn camera's config reader at +0x88D640, `CCameraPawnComponent`'s constructor (+0x88DA20, vtable
  +0x2791CA0, creates its 0x20-byte `CCameraPawnInputListener`).
- WriteWatch (no debugger, `WriteWatch=on` at start, then B's yaw): two writers every frame, FC64.dll+0xC888AC and
  +0xB5D846 (176 hits each in 10 s). The first is in the integrator FC64.dll+0xC88410 (one caller, +0xC8B813 in
  +0xC8AA80): a plain thiscall (rcx = the camera input object, xmm1 = dt; the timer double at
  `[FC64.dll+0x2DD7A68]+0x60` as in Far Cry 3), input `[this+0x10C]`/`[this+0x110]` times dt, A from
  `[this+0x190]` through the getter, yaw and pitch wrapped into +-pi, written to B+0x8C.. and B+0x98... The same shape
  as Far Cry 3's (`[[input+0xA4]+0x24]+0x4E0`, angles +0xA4).
- Dunia module now also in the x64 build: `FC64.dll` detected, module prefix `fc64`, inline hooks on system DLL
  exports, `IGE_WPF*` treated as a launcher; the integrator found by its first 0x34 bytes (one match in the dump) and
  hooked with a plain C++ detour that adds the gyro's turn to A's pitch/yaw before the game integrates (same signs as
  Far Cry 3, confirmed below). No cutscene flag yet; FOV for zoom compensation: 2026-12-07.
- First run with the module: `fc64` prefix (2 modules), inline export hooks, the pump thread adopted after 26 s
  (`thread 29168 owns the game window`), then `fatal: Initialize settings failed (-1)`: the hand-written `gyrolib.ini`
  (only `ui.menu_key=` and `ui.gamepad_menu_shortcut=0`) lacked GyroLib's `schema=0.2.0` line, so the gyro (and the
  virtual XInput controller) stayed off. A `gyrolib.ini` written by hand needs `schema=` first.
- Hooking the integrator: MinHook failed with `MH_ERROR_MEMORY_PROTECT` (`hook_function` now logs MinHook's reason):
  VirtualProtect is refused on FC64.dll's code (pages `PAGE_EXECUTE_READ`, image), so nothing in it can be patched.
  New `hooks::breakpoint_hook`: a hardware execute breakpoint (DR3; DR0 stays WriteWatch's) on every thread (new ones
  armed within 2 s), caught by Gyro4All's own vectored handler, which runs a callback with the thread's registers and
  resumes with RF. Dunia x64 falls back to it when MinHook fails: `before_integrate(rcx)` at the integrator's entry. One
  exception per frame. Dead end (below).
- With the gyro on (stick fallback), the game didn't poll XInput (`game polls per slot 0/0/0/0`): it reads the
  DualSense through DirectInput (`GetDeviceState` from FC64.dll+0x9CC3D), so the right-stick fallback through XInput
  doesn't reach it.
- The breakpoint never fired (`last input heap 0x0` through a whole session; WriteWatch's DR0 also stopped after about
  3 s in the earlier run: something in the game clears debug registers), and that process ended without a fatal line
  or dump. `hooks::breakpoint_hook` removed (dead end). Instead: the integrator's one caller,
  FC64.dll+0xC8B750 (`push rbx; sub rsp,30h; mov rbx,rcx; test r8b,r8b; je; mov rax,[rcx+190h]`, unique in the dump,
  `E8` to the integrator at +0xC3), is a virtual method: its slot at FC64.dll+0x27F0F90 (the vtable seems to start at +0x27F0E60), followed in `.rdata` by the string `CPawnInputListener`. It reads only rcx (the input object) and r8b
  (set: a reset path that doesn't integrate; no float arguments), its dt from the timer. Dunia x64 now finds it by
  pattern, checks its call, finds its one pointer-aligned slot in FC64.dll's read-only sections (new
  `mem::readonly_sections`) and patches the slot (`rtti::patch_slot`); `before_integrate` runs on r8b = 0 with
  `[input+0x190]` set. Works in game (below).
- XInput: the game opens the DualSense (054C:0CE6) with DirectInput at start and reads it with `GetDeviceState`; it
  called `XInputGetState` once at start (before Gyro4All's virtual controller existed, 23 s later) and never after,
  `WM_DEVICECHANGE` included. It also imports HID.DLL, so Gyro4All wrote `DualSenseAsDualShock4=1` (learned) into the
  profile. The emulated XInput controller doesn't reach this game as configured (`XInput=1`).
- Vtable route in game: `dunia: camera integrator FC64.dll+0xC88410: its caller FC64.dll+0xC8B750 hooked in its
  vtable slot FC64.dll+0x27F0F90` (VirtualProtect is allowed on FC64.dll's `.rdata`). After loading a save:
  `Dunia: on-foot camera, input heap ...`, camera updates 146/s, 91% turned, applied yaw 79.4 / pitch 32.1 degrees in
  30 s; the process kept running through the load and after.
- Signs as in Far Cry 3: yaw + left, pitch + up (`apply` unchanged).
- Controllers in FC64.dll (dump): drivers `CInputDriverGamepad`, `XInputDriver` and `PCOrbisGamepadDriver` (a
  PlayStation 4 pad driver on PC), and a table of DirectInput product GUIDs (`{VIDPID-0000-0000-0000-504944564944}`,
  0x28 bytes each from FC64.dll+0x26C23A8): 054C:0268 (DualShock 3), 045E:028E (Xbox 360), Thrustmaster, Logitech,
  Saitek and other wheels/sticks, 054C:05C4 (DualShock 4, first model), 0925:8866, 8888:0308, 045E:02A1. No DualSense
  (0CE6). FC64.dll+0x9D920 returns the Xbox 360 GUID for a connected XInput slot (`[this+0x1F4]` the slot, connected
  flag at `this+0xF0+slot*0x54`). FC64.dll's import directory names only XINPUT9_1_0's `XInputSetState`; its other
  imports are called through the packer's thunks in `.UBX0` (E8 from the code); no pointer to (or past) the hooked
  XInput entries was found in its image.
- `XInput=2` in the profile: HID and DirectInput access to the DualSense refused, and the WMI check passed, but the
  game still never polled XInput. A test that answered the first XInput call with the slot "connected" (before GyroLib
  starts) changed nothing and was removed. `XInputTrace=1` now also logs the game's first 32 calls through Gyro4All's
  own XInput hooks (slot, result, caller; the trace's own hooks can't go on exports hooked inline): at start
  `XInputGetCapabilities(0..3)` from FC64.dll+0xA6293 (the XInput driver's constructor, FC64.dll+0xA6180, vtable
  FC64.dll+0x26C2C00) and `XInputGetState(0..3)` once from FC64.dll+0xE8DDF, nothing after.
- Why (live reads and the dump): the input manager `[FC64.dll+0x2DD5708]` (vtable FC64.dll+0x26C3108) keeps its drivers
  at `[mgr+0x68]`: 0 (vtable +0x26C33A0, keyboard/mouse and the device list), 1 the XInput driver, 2 vtable +0x26C2EB0.
  Its update (FC64.dll+0xA1640) runs driver 1 only if `driver0+0x89C != 0`, driver 2 only if `driver0+0x8A0 != 0`;
  both were 0. They are counted by the DirectInput enumeration callback FC64.dll+0xBB7F0: a game controller for which
  FC64.dll+0xBB370 says XInput (its check: see 2026-12-07) increments +0x89C, the other kind +0x8A0, the rest become DirectInput
  devices. The XInput driver's update (FC64.dll+0xA9A30) polls slots 0-3 with XInputGetState (from +0xA9B47) only while
  `[mgr+0x117]` is set (a copy of `+0x116` each frame, which the game set back to 0 after a write test). With
  `XInput=2` dinput8.dll's own HID opens were refused too, so the enumeration never listed the DualSense: count 0, no
  XInput driver. Now `XInput=2` lets dinput8.dll's HID opens through (`nativepad.cpp`); the game's own HID opens stay
  refused. Its DirectInput CreateDevice was refused too until 2026-12-07, which kept this from working.

## 2026-12-06 Death Stranding Director's Cut on Steam: detection (issue #114)
- The Steam build's exe is `ds.exe` (version 1.004, Steam build 13300582), not `DeathStranding.exe` (Epic): the Decima
  detector missed it, the Unreal fallback ran its data-section search and its faulting guarded reads tripped the game's
  crash reporter ("Access Violation", `error.txt` blaming WINMM.dll). `Engine=Decima` in `Gyro4All.ini` works around it.
- Fix: `ds` added to the Decima module's exe stems (still requires `data\*.bin` next to the exe). Not tested on the
  Steam build here.

## 2026-12-07 Far Cry 4: why it ignores the controller shown as XInput (DirectInput path check)
- Corrects 2026-12-05: FC64.dll+0xBB370, the check the DirectInput enumeration callback (+0xBB7F0) counts XInput
  controllers with, is not WMI (dump of the Steam build). It creates the DirectInput device from its product GUID (a failed
  CreateDevice means "not XInput"), reads `DIPROP_VIDPID` and `DIPROP_GUIDANDPATH`, and says XInput for 045E:02D1
  (Xbox One) or a path starting with `\\?\hid#vid_%04x&pid_%04x&ig_0` (wide string at FC64.dll+0x26C3680); 054C:05C4 (DualShock 4)
  goes to the PlayStation driver, the rest to plain DirectInput devices. So `XInput=2` alone could not work: it refused
  that CreateDevice.
- The other gate, `[mgr+0x116]` (copied to +0x117), is set to 0x101 or 0 by FC64.dll+0xA66C0 from two flags
  (FC64.dll+0x2DD56E1 and +0x2DD56E2, maybe the window being active): a write test made with the game in the background
  was undone, which fits.
- Fix: `dinputpad::show_paths_as_xinput()` (Dunia x64's `configure`): `IDirectInputDevice8::GetProperty` hooked; the game's
  `DIPROP_GUIDANDPATH` of a PlayStation or Nintendo controller reads `...vid_xxxx&pid_xxxx&ig_00#...` (`hid_path.hpp`,
  unit-tested; Bluetooth paths too), and `xinput::listed_as_xinput` makes auto mode show it. With it on, `XInput=2` no
  longer refuses the game's DirectInput devices. In game (`XInput=1`, DualSense over USB, no Steam Input; the other
  `FC64.dll` build below): the game polls all four slots (about 1640 `XInputGetState` calls per slot in 10 s) and slot 0 answers
  with the controller; sticks, triggers and buttons work.
- Another build of `FC64.dll` (time stamp 0x5521908B, packed sections `.vmp0`/`.vmp1`): the same signatures match
  (integrator FC64.dll+0xC867C0, its caller +0xC89B00, vtable slot +0x27EEDC0); gyro and panel (D3D11) work. Loaded as
  `winmm.dll` the process ends by itself right after Gyro4All's hooks go in (no exception seen by `CrashLog=1`, no WER
  report, no first frame; cause not found); loaded through an ASI loader (the DLL renamed `gyro4all.asi`) it runs. The game
  read the DualSense there with DirectInput's `GetDeviceState` (FC64.dll+0x9C45D) and polled no XInput slot before the fix.

## 2026-12-07 Far Cry 4: FOV for zoom compensation
- RVAs of the `FC64.dll` with time stamp 0x5521908B (the Steam build's in parentheses). Each frame FC64.dll+0x853900 fills a
  0x440-byte render camera per view from a source camera reached through static pointers: view list `[+0x2E21C58]`
  (Steam +0x2E24C58; +8 array, +0x10 count; one view seen), `view->vtable[+0x20]` (+0x817FB0; Steam +0x818B70) returns the
  viewport handle `[[view+8]+0xDC]`, viewports `[[+0x2D1CAC0]]` (Steam +0x2D1FAC0; byte +0x68 in use, +0x10 camera handle),
  cameras `[[+0x2D19BE0]]` (Steam +0x2D1CBE0). Handles: the low 24 bits are the index, 0xFFFFFF none.
- Source camera: +0x0C near, +0x10 far, **+0x14 FOV in radians**, +0x1C the second FOV (render camera +0x238, likely the
  weapon's), +0x24 1.309 in every sample, +0x54 position. Live: 75.0 degrees unzoomed, 50.0 and 35.0 aiming two
  weapons, animated in about 0.25 s (second FOV 65, 15 and 25). The render camera (function +0x2465A0) has the FOV at +0x234
  and its projection's x scale (+0xF0) is cot(FOV/2): horizontal. FC64.dll+0x233320 widens it from 16:9 to the window's
  aspect (tan * aspect * 0.5625), so the vertical FOV is the 16:9 one.
- `dunia_engine.cpp` (x64): the three static pointers come from one code signature (`kViewLoopPattern`, a single match at
  +0x853C71, Steam +0x853DA1), read with guarded reads every frame; no code hook (FC64.dll's code can't be patched).
  The unzoomed FOV is learned as in Far Cry 3 (the widest held for 2 s, or `ZoomReferenceFOV=`). In game
  (log): unzoomed 75.00 learned; 50.00, 35.00 and 20.00 while aiming (vertical 29.39, 20.11 and 11.33 of 46.69; gyro x0.230
  at 20). The camera object alternates between heap addresses, with the same values.
- Dead end: the registry at FC64.dll+0x2D19920 (views with a camera at +0x20) only holds five inactive 90-degree views.
- 2026-12-10 **Dead Space (Steam build): offline search for Isaac's own yaw** (goal: a native angle write without the stick level cap). Action
  hashes are djb2-xor (`h = h*33 ^ c`, seed 5381): EIAYaw 0x8D79A3E7, EIAPitch 0xD30E818E, EIACameraYaw 0xA6AD4A3E, EIACameraPitch 0x068C6817,
  EIAThrottle 0xE5A74AE0, EIAStrafe 0x403A2BDF. Level getter by hash exe+0x1CD67D0 (`[state+0x500+index*4]`, 99 call sites); the mapper clamps
  every level to [-1, 1] (`minss/maxss` with exe+0x3C09530 / +0x3C09548 = 1.0 / -1.0), so no level can exceed full stick. EIAYaw readers:
  exe+0xF58080 (yaw/pitch, or CameraYaw/Pitch, pushed as Chimera properties through exe+0xF75CA0: feeds the camera behaviour),
  exe+0xFD2B90 (`[obj+0x74]` heading in radians -= level * [state+0xA54] (dt) * 5, wrapped to 2*pi; also stores Throttle/Strafe at +0xE0..+0xEC of
  `[obj+0x118]`; 4 vtables), exe+0x17F3100 (linear angle with a deg-to-rad scaled property), exe+0x184AB50 (Throttle/Brake/Roll/Strafe: vehicle or
  zero-G), exe+0x18965A0 and exe+0xBDCD10 (copy the level into an entity property at +0xA44 / +0xA14). None applies the convex 180 deg/s curve
  measured on foot, so Isaac's on-foot turn comes from another path (the post-update state copy exe+0x119ACE0 or the Chimera graph). Next: confirm
  which object holds Isaac's heading in game (WriteWatch on a value that follows his facing). **Dead end:** the gyro as relative mouse motion
  (SendInput) turns linearly but is mouse emulation, not a native camera write; not kept.
- 2026-12-10 **Dead Space: native gyro through the camera behaviour's turn-speed pin** (replaces the stick-level route, which stays as the
  fallback). Findings, all Steam build:
  - The input state is copied each tick into the snapshot `[P+0x58]` (exe+0x1CDC5D0 / 0x1CD3400, memcpy of 0x570 bytes at +0x500) and to
    `[P+0x200]` (no reader). WriteWatch `r:` on the snapshot's EIAYaw: readers are exe+0xFED7D0 (from the behaviour's update, FF0154), the
    condition node exe+0xFFF5F0 (`level != 0`) and exe+0x17D8C20 (copies it for the entity's vf430: exe+0xBDF440 -> BD5B50 -> 17FCD30, which
    reads a null `[ent+0x500]`; dead end).
  - HybridRotationInputChimeraBehavior update (exe+0xFF00E0): exe+0xFED7D0 turns EIAYaw/EIAPitch into a speed (deadzone 1e-6, curve
    0x33FE00, ramp `[beh+0x1B8]`, top speeds `[data+0x40]` yaw -1.5 / `[data+0x50]` pitch -1.0, negative: the interface turns the other way
    from GyroLib's), sets it into the pin `[beh+0x1C0]` and the update turns with exe+0xFF0B80(beh, yaw*dt, pitch*dt, 0) (call at update+0xB8:
    `F3 0F 59 D0 F3 0F 59 C8 E8`). FF0B80, reference mode 0: interface `[beh+0xF8]` vf48 get, add, vf70 set (degrees, yaw 0..360).
    `[beh+0x1C8]+0x30` is a friction multiplier (always 0).
  - The pin is a double-buffered Chimera Vec2 pin: vf28 exe+0x1016A50 (this, &value, &target) stores +0x30 / +0x38 and sets +0x48 = |v - t|
    < 1e-6; exe+0x1016AF0 publishes +0x30 to +0x49 (graph, other thread) and exe+0x1016AA0 restores +0x49 to +0x30. Readers found with
    WriteWatch `r:` (stick turning, value 61.7): FF0B20 -> FE25B0 -> 0x1016AB2 (camera thread) and FED040 -> FE0609 -> 0x1016AFE (other
    thread), both reached from exe+0xFF81B0. The update's inactive branch (exe+0xFF01AB) sets the pin to the exe's zero vector exe+0x4BDB060.
  - The game's dt for the turn is `[[[beh+0x18]+0xA0]+0x124]` (getter exe+0xFF7BC0): 33.3 ms, the 30 Hz input tick, while the behaviour
    updates about 60 times a second in bursts (some 4 ms apart). The stick's tuning absorbs that; a raw speed turned twice the gyro's.
  - Route kept: the pin class's vtable slot 5 (vtable exe+0x3DE8118) swapped; on the newest behaviour's pin the gyro's current speed (degrees
    per second, each axis signed like its top speed) times (average update interval / game dt) is added to the stick's speed, or replaces
    the kept value without stick input; the zero-vector reset is left alone. 1:1 and uncapped in game, Isaac follows.
  - **Dead ends:** FF0B80 with the gyro's delta after the update, and the interface's get/set directly, turn only the camera (an orbit
    around a still Isaac). Forcing EIAYaw to 1e-7 (look "presence") changes nothing. Writing the speed into the pin's +0x30 from outside
    its set only made Isaac shake (the graph restores it). The speed over the time between pin sets (sets come about twice per update,
    from more than one place) or over single update intervals (bursts) scaled wrongly (25% and 2x); only the average interval is stable.
  - `tools/frostbite/keyhop.py`: waits for F6, sets `WriteWatch=` in Gyro4All.ini for a hop, ends after the given seconds or F8 and prints
    the new writewatch log lines.

## 2026-12-10 Postal 2 Complete (32-bit, UE2, modular build): recon and `Unreal2` reading Core.dll's exports

- Build: `Postal2.log` says `Version: 1413`, compiled 2014-06-16, script version `Steam-US-1415` (`ConfigVer=1415`). The
  current Steam build (5xxx, Workshop) is newer: layouts may differ there. No anti-cheat; single-player.
- Fingerprint: `System\Postal2.exe` x86 (machine 0x14C, 240 KB launcher), engine split in `Core.dll`, `Engine.dll`,
  `WinDrv.dll` (DirectInput 8: mouse, keyboard, joystick), `Window.dll`, `FPSGame.dll`, `D3DDrv.dll` (Direct3D 8),
  `OpenGLDrv.dll`; MSVC 2005 runtime. Script packages (`Core.u`, `Engine.u`, `FPSGame.u`, `AW*.u`) beside the exe, so
  `Unreal2`'s detection matches. `um scan` reports "Unknown native engine" (it misses UE2 here).
- Proxy: `Core.dll` imports `WINMM.dll` (`winmm.dll` in `System\`); nothing imports `version.dll`. `Postal2.exe` and
  `WinDrv.dll` import `PeekMessageW`/`PeekMessageA`.
- Reflection is exported by `Core.dll`: `?GObjObjects@UObject@@0V?$TArray@PAVUObject@@@@A` and
  `?Names@FName@@0V?$TArray@PAUFNameEntry@@@@A` (plus `?GLog@@3PAVFOutputDevice@@A`). `Unreal2` only searched the
  game modules' (the exe's) writable sections, which hold neither in a modular build.
- Pad: `User.ini` binds `JoyX`/`JoyY` (move), `JoyZ` = `aLookUp`, `JoyR` empty (no stick yaw by default).
- Change: `ue2_engine.cpp` `array_sites()` tries the array Core.dll exports first, then the writable sections, for both
  GObjects and FName::Names (same shape checks). `ue2tool.py` scans Core.dll's writable sections before the exe's
  (`Core.dll+0x...` in its output). x86 build and unit tests pass; not yet run in Postal 2 or rechecked on BioShock.

### 2026-12-10 Postal 2: first run, pad axes, settings panel through OpenGL

- First run: `ue2: GObjects at Core.dll+0x1CF644 (51604 objects), UObject Index +0x4 Outer +0x18 Name +0x20 Class +0x24,
  names at Core.dll+0x1C94C0 (wide text +0xc), property offset field +0x48, SuperField +0x28, bool mask +0x6c`, 10-14 ms.
  `Player.Actor +0x30, Actor.Rotation +0xcc, Controller.Pawn +0x228, Actor.Level +0x64, LevelInfo.Pauser +0x300,
  bPlayersOnly +0x320/0x8, PlayerController.ViewTarget +0x3cc`; `Controller.FovAngle +0x230`,
  `PlayerController.DefaultFOV +0x3e4`. Local player `WindowsViewport`, controller `AWDudePlayer`, pawn `AWPostalDude`.
  The gyro turns the view on foot (DualSense).
- Pad axes (DirectInput, DualSense 054C:0CE6, 6 axes): `JoyZ` = right stick X, `JoyV` = right stick Y, `JoyR` = a
  trigger (rests at -1). The stock `User.ini` (`JoyZ=aLookUp`, `JoyV=aBaseX`) turns the right stick into pitch and a
  spin. Working: `JoyZ=Axis aBaseX ...`, `JoyV=Axis aLookUp ... Invert=-1`, `JoyR=` empty. **Dead end:** `JoyR=aLookUp`
  pins the view up (the trigger's rest value).
- Settings panel: `D3DDrv.dll` is Direct3D 8: no panel. With `RenderDevice=OpenGLDrv.OpenGLRenderDevice` in
  `Postal2.ini` it works. `OpenGLDrv.dll` imports no GL or swap function (GDI32: only `SetDeviceGammaRamp`): it gets
  gdi32's `SwapBuffers` through `Core.dll`'s `GetProcAddress` (`Core.dll+0x6E124`). Change: `Unreal2::module_prefix`
  returns `Core.dll|OpenGLDrv.dll`, and `GetProcAddress` lookups of `gdi32!SwapBuffers` / `opengl32!wglSwapBuffers` get
  `panel_gl`'s hooks (`panel_gl::runtime_export`, through `panel_host::runtime_export`). Log: `overlay: gdi32.dll!SwapBuffers
  looked up at run time by Core.dll+0x6E124: hooked`, `panel: OpenGL context ... 4.6.0`. The panel opens in game.
  **Dead end:** `OpenGLDrv.dll` alone as a game module (no import to patch).

## 2026-12-10 Far Cry 5: detected as Dunia for its game thread

- Far Cry 5 (`FarCry5.exe`, the game in `FC_m64.dll`, about 250 MB; `ArcadeEditor64.exe` is the map editor) loads Gyro4All through an ASI loader (`dinput8.dll`); `dxgi.dll` as the loader did not load it. Before this change no engine was detected and Unreal was used: the DllMain thread pumped `PeekMessageW` only during start (then 0 calls every 10 s), while `FC_m64.dll+0x31719EF` pumped on another thread (about 1000 calls a second, almost all empty) and a third thread pumped from `DINPUT8.dll+0xE1D4`. Without adopting the pumping thread, no gyro frame ran, so GyroLib never updated and its settings panel (F10) never opened, although the DXGI Present hook was in place (`FC_m64.dll+0x64E38D9` calls it).
- The Dunia module now detects `FC_m64.dll` too (game-modules prefix `fc_m64`, the pumping thread adopted, `ArcadeEditor64.exe` treated as a launcher). The camera is not known: Far Cry 4's integrator pattern is not expected to match, and then the module reports no camera.
- The game opens the DualSense through DirectInput (054C:0CE6, 6 axes, 15 buttons) and also reads it as HID (IOCTLs 0xB01A8, 0xB0193, 0xB019C); `show_paths_as_xinput()` stays on as in Far Cry 4.
- Result in game: `engine: Dunia (detected)`, prefix `fc_m64` (2 modules), `hook: game thread ... never pumps; thread ... owns the game window and becomes the game thread` (the `FC_m64.dll+0x31719EF` pumper, 1800 empty calls every 10 s, one a frame). GyroLib starts, the D3D11 panel is ready on the game's swapchain (3840x2160) and opens with F10 and the controller shortcut. `dunia: camera integrator not found (0 pattern matches)` as expected. XInput: the DualSense is shown as XInput controller 0 (the DirectInput path check answered `IG_`), but the game polled no XInput slot in 10 s (`game polls per slot 0/0/0/0`).
- Controller: Far Cry 5 never calls XInput (`XInputTrace=1`: `XInputGetStateEx` hooked in xinput1_3 and xinput1_4, no call; `XInputGetState` 0 polls on every slot), although the DualSense is listed with an `IG_` path. Its own PlayStation support opens the DualSense as HID (`HidD_GetAttributes` IOCTL 0xB01A8, `HidD_GetPreparsedData` 0xB0193, later 0xB019C) and closes it unread: it knows only the DualShock 4. No XInput import is visible (packed), so `xinput::sony_library()` cannot see it and the DualShock 4 identity is not learned by itself.
- Fix: the DualShock 4 identity (`DualSenseAsDualShock4=1`) now works on protected exes too: inline hooks on hid.dll's exports (`HidD_GetAttributes`, `HidD_GetProductString`, `HidD_GetFeature`/`SetFeature`, `HidD_GetPreparsedData`/`FreePreparsedData`, `HidP_GetCaps`, `HidP_GetValueCaps`) and KernelBase's `WriteFile`. They act only on the game's followed DualSense handles and their preparsed data, so SDL's reads pass through. Before, the setting was ignored there (`no DualShock 4 identity`).
- XInput in the running game (read-only memory dump of `FC_m64.dll`): its import table, filled by the protector, takes `XInputGetState`, `XInputSetState` and `XInputGetCapabilities` from `XINPUT9_1_0.dll` (IAT slots at +0x410A010..+0x410A020 hold the real exports, which Gyro4All hooks inline), and strings name `XInput9_1_0.dll`, `XInput1_4.dll`, `XInput1_3.dll`. So the game polls XInput only for controllers it has classed as XInput, and it classed none, although the DirectInput path answered `vid_054c&pid_0ce6&ig_00`. Strings near +0x4146668: `vid_%04x&pid_%04x&ig_0` (UTF-16; built from a product ID to look for in a device name or path) and `05C4054C-0000-0000-0000-504944564944` (the DirectInput product GUID of the first DualShock 4, 054C:05C4; no `09CC054C` string). The Sony path may therefore want product 0x05C4 rather than 0x09CC.
- Tried for XInput (Dunia, `show_paths_as_xinput`; removed again, see the dead end below): the controller path was also shown as `vid_054c&pid_0ce6&ig_00` in Raw Input device names (`GetRawInputDeviceInfoW/A`, `RIDI_DEVICENAME`) and SetupAPI interface paths (`SetupDiGetDeviceInterfaceDetailW/A`), only for calls whose return address is in a game module (SDL and the system DINPUT8 enumerate the same way and keep the real paths: SDL seeing `ig_` would take the DualSense for an XInput device and lose its gyro). The rewritten paths were remembered and `CreateFile` on one opened the real device.
- Result of the DualShock 4 identity on the protected exe: `DualSense 054C:0CE6 (version 0176) shown to the game as a DualShock 4 (054C:09CC, version 0100)`; the game took it (product 0x09CC is accepted, the `05C4054C` string notwithstanding): value caps (27), feature reports 0x12 and 0xA3, output report 0x05 (to DualSense 0x02), then synchronous 2048-byte `ReadFile`s from `FC_m64.dll` (report 0x01, 64 bytes each), buttons matching SDL (10 of 10), and the panel idles the reports.
- **Dead end:** with `DualSenseAsDualShock4=0`, the Raw Input / SetupAPI rewrite took effect (`path through SetupDiGetDeviceInterfaceDetailW: shown as an XInput one`; the game then opened the rewritten path, mapped back by `CreateFile`, and closed it), but the game still polled no XInput slot and called no XInput function (`XInputTrace=1`: only SDL's `XInputGetCapabilities`); it asked for no Raw Input device name. Its SetupAPI enumeration is the PlayStation path's HID search, not an XInput check. What makes it call XInput is still unknown (no debugger: Denuvo). The controller works only through the DualShock 4 identity. The Raw Input / SetupAPI rewrite and the `CreateFile` mapping were removed (no use here); the DirectInput path rewrite stays for Far Cry 4.
- **Camera found** (`tools/camtrace/guided.py FarCry5.exe --module FC_m64.dll --up z`, then write tests; no debugger: Denuvo). The view's source is a heap object holding pitch and yaw in radians as floats, pitch at +0x0 and yaw at +0x8 (the float between them is probably roll, as in Far Cry 4's pitch, roll, yaw at A+0x8C). Yaw + left as in Far Cry 4: +0.35 rad kept and the view turned at once; pitch +0.3 rad kept and the view moved up/down. Copies that follow the yaw (and undo writes): the same object +0x1B0, and three floats in another heap object with the opposite sign. Eight bytes before the pitch is a pointer into FC_m64.dll (+0x43E6870 in this build; no MSVC RTTI behind it). `camtrace ptrs` (range and outer 0x400) finds no static pointer from FC_m64.dll to it and no static pointer to the six heap objects that point to it, the same as Far Cry 4 (heap only). FC4's integrator and update patterns don't match FC5. Followed with WriteWatch below.
- **WriteWatch on the yaw** (no debugger; 10 s of turning, 1664 hits each, once per frame, one game thread): the camera object (found again after a restart by its first qword, `FC_m64.dll+0x43E6870`, a vtable with 7 entries followed by the camera's setting strings: `PawnAimingPlayer`, `fCamSpringDelay`, "Angle to the look target") has pitch, roll, yaw at +0x10/+0x14/+0x18. Three writers: `FC_m64.dll+0xC0E4EE0` (adds deltas to +0x10/+0x18 and wraps with 2*pi and comparisons: the limits), `+0xC14EF61` (a setter copying a vec3 from [rdx]), and `+0x1A820D8` in the vtable's slot 5 (`FC_m64.dll+0x1A82050`): `Update(this, xmm1 = dt)`: rdi = a getter on [this+8], then the vec3 at rdi+0x5A4 (the look input) is added to the angles. The update's pattern is unique in the code; its one pointer is the vtable slot `FC_m64.dll+0x43E6898` in a read-only section.
- Camera hook (Dunia, x64): when Far Cry 4's integrator pattern has no match, the camera update is found by its pattern, its one vtable slot (read-only data) is patched, and the queued turn is added to the camera's pitch (+0x10) and yaw (+0x18, wrapped) before the update runs, on the game thread.
- **FOV** (cued search of floats changing on aim, then reads while aiming): the main view's camera data is `[[FC_m64.dll+0x4F715E8]+0x398]` (also through `+0x4F71768`): +0x3C near 0.1, +0x40 far 100000, +0x44 and +0x48 the horizontal FOV in radians at 16:9: 1.3090 (75 degrees) unzoomed, 0.5236 (30) aimed, 0.3491 (20) through a 2x rifle scope at its strongest zoom (keyed search); +0x48 stays at 30 degrees through the scope, so only +0x44 is the view's (requiring +0x44 == +0x48 lost the scope's zoom). The same block layout (0x440 apart, FOV at +0x244 from the block's base) repeats for other views; `[[camera+0x68]+0x3B0]+0x244` is one that stays at 75 when aiming (not the main view). The holder object has no vtable, and no code reads the static pointer with a plain rip-relative load (searched every rip-relative reference into +0x4F71400..+0x4F71800), so the address is this build's; Dunia checks the shape (near, far, FOV twice) on every read.
- **Weapon wheel** (`states.py --module FC_m64.dll`, self-paced keys added as `--keys`): no flag in FC_m64.dll's writable data (one byte found was the low byte of a changing heap pointer). Heap search (self-paced, samples taken 3 s after the key so the wheel can be opened on the controller; pressing a keyboard key closes the wheel): a float going 1 -> 0.1 (time scale; the wheel slows the game) and many UI booleans, none reachable from FC_m64.dll's data (`ptrs`, range 0x10000). **Dead end:** gating on the hooked camera update's frame time (xmm1) against the real time between updates (slow motion = under half for 3 frames): in game it fired once, on a loading hitch, and never with the wheel open; its frame time is not slowed by the wheel, and in normal play it is already about 0.6 of the real time. Removed. Still no wheel gate (a `GyroOffButtons` profile was not wanted: users have that setting).

## 2026-12-13 Far Cry 3 1.03: zoom compensation dropped between rendered frames

- Rifle scope, FC3_d3d11.dll 1.03: 69.26 degrees horizontal unzoomed, 27.12 at the first step (gyro x0.349), 3.60 at the second (x0.045). The builder hook read both, but `status: zoom` was missing from a status line logged at the second step.
- Cause: the game pumps messages more often than it renders (about 300 camera updates/s against 165 presents/s). `view_fov` took the builder's FOV with `exchange(0)`, so every update without a new view reported no FOV and GyroLib left the gyro unscaled (x1) for it. The stronger the zoom, the larger the error. The current Steam build is not affected (its FOV is read from the camera object every update).
- Fix: the last FOV holds until the main view has not been built for 250 ms.
- In game (FOV setting 102.94 horizontal): all 8 status lines logged with the on-foot camera carry `status: zoom` (x0.299 at the first step, 41.17 degrees horizontal). The second step is read as 5.49 horizontal / 3.00 vertical (x0.038 by calculation), but no status line fell on it, so its applied factor is not in the log.

## 2026-12-13 Far Cry 3 1.03: where vehicles, mounted weapons and ladders take the look input (static reading only)

- Situations without gyro: ladders, vehicles, mounted machine guns, the high sequence of Mushrooms in the Deep. Everything below is read from FC3_d3d11.dll 1.03 (RVAs); nothing was run or written yet. The current Steam build was not checked.
- The game has no RTTI for these classes, but each `C...InputListener` vtable (4 slots) is followed in read-only data by its class-name string, so the vtables can be found by name. Slot 1 is the input event handler, slot 3 the per-frame update (+0x1E6FD2 = none). 1.03: `CPawnInputListener` +0x1579564, `CMountedWeaponInputListener` +0x1579FA0, `CMortarInputListener` +0x1586344, `CVehicleInputListener` +0x156BB10, `CCameraThirdVehicleInputListener` +0x154CDD8, `CLadderInputListener` +0x155BB98, `CZiplineComponentInputListener` +0x15A9E14, `CTakedownInputListener` +0x15AF15C.
- Why the gyro stops there: the on-foot update (+0x6C978B) calls the hooked integrator (+0x6C758B) only if +0x6C5647 returns 0. That one checks +0x5A3B79 first (the pawn's mounted weapon, not confirmed) and then the pawn's vehicle state (+0x535449 / +0x531082).
- Mounted weapon: its update (+0x6D1853) reads B's angles (C+0x2D0+0xA4), adds the look rates self+0x0C (yaw) and self+0x10 (pitch) times the frame time in the weapon's frame, and writes B back through the setter +0x53AE64. So the turn should go into B before this update (A is not read).
- Vehicle: the event handler (+0x673682) stores the look rates at +0x11C (yaw, negated) and +0x120 (pitch) of an object reached from the driver (+0x571FC9, its +0x34, type check +0x673C85). The code that uses them is not found yet. The third-person vehicle camera keeps its look input at +0xD8/+0xDC of the component at listener+8.
- Ladder: its listener only handles the climbing axis (one float), no look input. What turns the view there is unknown.
- The setter +0x53AE64 has 109 call sites: logging its return addresses while the integrator is idle shows which code turns the view in each of these states.
- Current Steam build, FC3_d3d11.dll (from a log): integrator +0x12DFF20, camera projection +0x1503F60, its player camera call +0x15C1F60; both patterns hook there. The 1.03 RVAs above don't apply to it: its listeners have to be located again in that DLL, by their class-name strings.

### 2026-12-13 Far Cry 3: diagnostic build for what turns the view off foot

- `ARCH=x86 FC3_DIAG=1 bash tools/build-gyro4all.sh`, then the same variables with `tools/package-only-gyro4all.sh`: `build/release/Gyro4All-FC3-diagnostic-x86.zip` (`src/engines/dunia/dunia_diag.cpp`; not in the normal builds). Log lines: `fc3diag:` and `writewatch:`.
- It finds 17 input listeners by class name and counts their events and updates, finds the view's direction in the camera object on foot, then in each state searches the objects reachable from the player for values that follow the view, write-tests them by 5 degrees and watches who writes the source. Mounted weapon: the gyro's turn goes into B's angles before the weapon's update.
- Checked without the game: all 17 listeners found by name in four DLLs (Far Cry 3 1.03 and Blood Dragon, DX9 and DX11), every hooked function pops 8 bytes; in a simulated game it told the source from its copies on foot and in a second state. Not checked: the game itself, and the current Steam build's DLL (not available here).

### 2026-12-13 Far Cry 3 1.03: first in-game run of the diagnostic build, seats and free look

- In game (1.03): the view's direction is in the camera object at +0xC0, stride 1. On foot the search names C+0x58C (A's yaw) as the source; its writers are our `add_turn` and the setter (+0x53AE7A), called from +0x55EF7D (callers +0x55F99C, +0x57474C, +0x85ACBC). C+0x37C, +0x388 and +0xF08 are copies.
- Driving: `CPawnInputListener`, `CVehicleInputListener` and `CCameraPawnInputListener` run together and the integrator doesn't; the only value that follows the view is a copy ([[link+0x40]+4]+0xA8, written at +0x15B260). Ladder: the same without the vehicle listener, with `CLadderInputListener`; no value follows through all checks. Driving and ladders need no gyro: out of scope.
- Look stick event: hash 0x2B3AD402 (two values), also in those states.
- Free look (static reading): the pawn's update always runs +0x6C5FFD, which while bit 0 of C+0x184 is set adds the stick's rates (input+0x28 pitch, +0x2C yaw) to the angles at A+0x98 and stores them at B+0x98 (setter +0x67B016). The search didn't name it on the ladder.
- Seat types: 0 none, 1 driver, 2 gunner, 3 passenger (+0x10 of the seat, from +0x535449 and +0x531082). +0x6C5647 lets the on-foot integrator run for a passenger, so the existing hook should turn the view there; a gunner's view goes through `CMountedWeaponInputListener`. Not tested in game.
- The diagnostic build now reads the seat, logs free look and stick rates, doesn't search while driving, on ladders or in the map, searches as a passenger and while the look input is off (input+0x1F8 = 0) apart from on foot, and adds the gyro's turn to A+0x98 in free look (untested in game). The seat code is found once in 1.03 (both DLLs) and in Blood Dragon's DX11 DLL.

## 2026-12-14 Call of Juarez: Gunslinger (GOG): generic module, D3D9 panel

- Chrome Engine 5, x86, monolithic `CoJGunslinger.exe`, D3D9, RTTI kept (`CameraFPPDI`, `CBaseCamera`, `CameraManagerDI`, `PlayerDI`, `CMouseCtrl`). No anti-cheat. Plan in `games/CallOfJuarezGunslinger/`.
- In game, DualSense: `winmm.dll` loads, the generic module's gyro as right stick turns the camera. F10 showed no panel.
- Cause: the exe imports no graphics API, so only the system DXGI factory vtable was hooked; the game gets `d3d9.dll`'s `Direct3DCreate9` itself.
- Fix (`core/overlay.cpp`): that path also hooks `GetProcAddress`, for the D3D9 lookups only. In game: the panel opens.

## 2026-12-14 Call of Juarez: Gunslinger: the view angles are in `PlayerDI`

- `tools/camtrace/guided.py` then write tests on the 32-bit GOG exe (works on x86).
- Source: `PlayerDI` (primary vtable exe+0xF4BC44), yaw float at +0x83C, pitch float at +0x840, both in degrees. A write is kept and the view turns at once. Written +20 on yaw, the view's heading (atan2 of x, z) went -20; written +10 on pitch, the view's pitch went -10.
- Copies the game rewrites: +0x834, +0x838 (dead for writes) and the values in other objects.
- Tested standing still only. Not checked: during mouse/stick movement, pitch limits, duels, vehicles/mounted guns.

## 2026-12-14 Call of Juarez: Gunslinger: Chrome engine module

- `PlayerDI`'s per-frame update: slot 107 of the vtable of its subobject at +0x18 (exe+0xF4C084), function exe+0x5DA4A0 (thiscall, no stack arguments). It calls exe+0x5DD1E0(PlayerDI, float, int), which adds the look input to +0x834 and +0x83C (yaw).
- Other writers of the angles: exe+0x5DC490 (PlayerDI in edi), exe+0x5E4060 (sets them from a direction).
- `src/engines/chrome/` (x86 only) hooks the update and adds the gyro to +0x83C/+0x840 before it. `core/rtti` now finds secondary vtables (`rtti::vtable(im, name, offset)`).
- In game: both axes were inverted with `g -= turn`; the angles take the gyro's senses as they are (flipped). Not yet checked: pause/menus (gyro waits when the update stops), duels, mounted guns, zoom compensation (no FOV read yet).

## 2026-12-14 Call of Juarez: Gunslinger: stationary cannon (static reading only)

- Player-usable cannon: `StationaryCannon`, `StationaryCannonController`, `HUDGatling`, `gl_UseStationaryGun`. `coj4/Data/bridge_gatling_pres01_pc.rpack` suggests the bridge level (by name only).
- View-angle getter: exe+0x7DEC30 (slot 0 of the controller's vtable at +0x34). It returns `PlayerDI` +0x83C/+0x840, except when the subobject's +0x9C is 2: then the angles come from the cannon's object (matrix) or a vector at +0x244.
- Controller update candidates: exe+0x7DD550 (state at +0xD0) and exe+0x7DDBB0 (entering). Where the look input goes at the cannon was not found.
- Untested: in that state the gyro written to `PlayerDI` may not turn the view. To check in game: status line `chrome` yaw/pitch and whether the view follows.

## 2026-12-14 Call of Juarez: Gunslinger: view spinning by itself (open)

- Seen twice in game: the camera spins fast when the start of the game switches into a tutorial. Log of one run: yaw 19.5 at one status line, -33799 30 s later, while the gyro's applied total moved by -12 degrees. Cause unknown.
- `chrome_engine.cpp` now logs `chrome: yaw moved ... by itself` when the yaw changes more than 20 degrees between two updates without the hook (up to 200 lines), with +0x834, +0x8B0, +0x8B4. To be removed once found.

## 2026-12-14 Call of Juarez: Gunslinger: FOV

- Projection matrix of the view in the exe's static data: exe+0x2A7379C (16 floats; copies at +0x2A7FDD4, +0x2A8000C, +0x2A80244). [0][0] = 1.1259 and [1][1] = 2.1445 unaimed: vertical FOV = 2 atan(1 / [1][1]) = 50.0 degrees. Aiming: [1][1] = 4.5107, 25.0 degrees.
- Read only (key-marked diff, three samples each way). Not checked: other weapons, scopes, duels, sprint, other FOV settings. The offset is this GOG build's. `chrome_engine.cpp` reports it for zoom compensation (reference: ZoomReferenceFOV=, else the widest settled FOV per player); builds and tests pass. In game: the gyro slows when zoomed.

## 2026-12-14 Call of Juarez: Gunslinger: duel aim (static reading only, open)

- The gyro does nothing in duels (in game): the duel doesn't aim with `PlayerDI`'s angles.
- Input actions: `_ACTION_DUEL_AIM_LEFT` = 0xD3, `_ACTION_DUEL_AIM_LEFT_MOUSE` = 0xDB; sensitivity `I_MouseSensitivityDuel`, `DuelCrosshairInertiaFactor`.
- Candidate: exe+0xC8D1D0 (action handler, stores per-direction rates at subobject +0x394..+0x3A8) and exe+0xC8CD50 (per-frame update, same values at +8). Its class reads as an `Actor` derivative, not a duel class: not confirmed to be the duel.
- In a duel (memory read): `DuelController`, `DuelMinigameHand`, `DuelCameraDummyLookAt` are live and `PlayerDI`'s update stops. exe+0xC8D1D0's class has no live object (discarded). Action ids: `_ACTION_DUEL_AIM_UP/DOWN/LEFT/RIGHT` = 0xD1..0xD4, the `_MOUSE` ones 0xD9..0xDC.
- Dead ends: a key-marked left/right memory diff left no value owned by a duel object; searching the code for compares with the action ids found no duel handler.
- Duels now get the gyro as right-stick input (user's choice): `chrome_engine.cpp` hooks `DuelController` (+0x2C vtable slot 0, exe+0x6BFEE0) and `DuelMinigameHand` (slot 0, exe+0xB49FB0) and reports `no_camera` while either runs; needs `StickFallback=1` (the default). Build and tests pass; not yet run in game (which of the two runs during a duel is not known).

## 2026-12-14 Call of Juarez: Bound in Blood (Chrome Engine 4, x86), camera search

- Code in DLLs (`CoJ2_x86.dll` game, `engine_x86.dll` engine), RTTI, XInput in the engine; the game exe is a stub. The original 2006 game is Chrome Engine 3, no XInput.
- Guided search: view directions/matrices are copies (write test: none moves the view). Angle copies: `HUDDirectionIndicator`/`HUDDamageIndicator` +0x44, `HandStateMashine`.
- Player: `PlayerBeingCoJ2`; pitch in degrees at +0x1160 (vtable slot 824, CoJ2+0x47E060, clamps and stores it), written by the look update CoJ2+0x47CF00 (float dt, bool apply). A write at +0x1160 from outside is rewritten. Yaw is not stored as an angle: the body is rotated, call site not found yet (next: breakpoint on the engine's rotation exports with `this` = the player).
- Found (write tested, stays): the look's source is `PlayerBeingCoJ2`+0x5D4, a unit vector opposite to the view's forward (y up); yaw and pitch both follow it. +0x5F8 and the angles at +0x1160 are derived. The player update is CoJ2+0x504220 (vtable slot 819, `thiscall` float dt + 2 args). Debugger trace: none of the engine's rotation exports is called on the player.
- `chrome_engine.cpp` now also handles `CoJBiBGame_x86.exe` (hooks that slot, rotates the vector); `rtti::module_image` added for classes in DLLs. FOV: `engine_x86.dll`+0x4AA654 points to the active `CBaseCamera`, +0x45C vertical FOV in radians (46.8 unaimed, 32.2 aiming); used for zoom compensation.
- Axis signs flipped to match play. The panel needs the game DLLs hooked (module prefix `engine_x86|coj2_x86`): `engine_x86.dll` gets `Direct3DCreate9` with `GetProcAddress`.

### Bound in Blood: concentration mode (fixed)

- Symptom: no gyro in concentration. `PlayerBeingCoJ2`'s update runs (hook active), camera = `+0x5D4`, but a write to
  `+0x5D4` is gone within 5 ms.
- The look object is at player+0x578 (vtable CoJ2+0x843324): getter vtable+0x0 (CoJ2+0x4fbc90) returns `+0x5F8`
  (object+0x80) in most states, setter +0x20 (CoJ2+0x4b7240) writes `+0x5D4`, +0x28 (CoJ2+0x4b72f0) writes `+0x5F8`.
- Concentration (player vtable slot 409, CoJ2+0x49a460; sets at +0x49ab7e/+0x49ab8a) reads the getter, adds its own
  turn and writes both, so `+0x5F8` is the source there. A second setter call per frame is the pitch/yaw clamp
  (CoJ2+0x4c36e0, limits at player+0x9D8..0x9E4).
- Fix: the hook rotates `+0x5D4` and `+0x5F8`. Works in game in concentration and normal play (DualSense).
- Dead ends: searching memory for a 2D target position (there is none: the view itself turns); hardware write
  breakpoint stacks in CoJ2 are unreliable (no frame pointers), a breakpoint on the setter gives the callers.

### Gunslinger: the view spinning by itself (logged, cause open)

- At a tutorial transition `PlayerDI`+0x83C goes from 71 to over 1100 degrees in about 0.2 s (about 3 turns), 20 to 56
  degrees per update, easing in and out: a scripted turn, not input. In those updates the gyro adds at most 0.12 degrees
  and the sticks are centred. +0x834 follows the new yaw; +0x8B0/+0x8B4 stay between 69 and 82.
- Guess, unproven: the game interpolates to a target angle without wrapping it to the nearest turn. Unknown whether it
  happens without the mod. Next: find the other writers of +0x83C in the exe.
- Logged again with rates: the turn happens inside `PlayerDI`'s update, from the look rates +0x84C (yaw) / +0x850
  (pitch), in degrees per second: yaw rate near 7900, falling about 300 per update. What sets the rate is unknown.
- Tutorial sequences (time slowed, the game turns the view): `PlayerDI`+0x1A08 byte = 2, 0 in play (two captures of
  each). The hook drops the gyro while it is 2. Works in game (DualSense).

## 2026-12-14 Call of Juarez (2006, Chrome Engine 3, x86): the game is Java

- `CoJ_DX10.exe` / `CoJ.exe` + `ChromeEngine3[_DX10].dll`: the engine starts a JVM (`jvm.dll`, `JNI_CreateJavaVM`,
  `-Djava.class.path=`); all game logic is classes in `code.pak` (a zip), readable with `javap`. The engine DLLs' RTTI
  has no game classes. Messages pumped with `PeekMessageA`, input DirectInput8, no XInput.
- Look: `ArmedPlayerBeing.ExecuteInput` -> `PlayerBeing.RotateHorizontally/Vertically` (dropped during a look-at) ->
  `Creature.Rotate*`, which scales by sensitivity coefficients and clamps to a max angular velocity, then
  `Being.SetBeingWantedLookDir(Vector)` on `Being.m_vWantedLookDir` (unit vector, `fX/fY/fZ`).
- Player: static `LawmanGame.sm_cActiveGameModule` -> `LawmanModuleSingle.MainPlayer` (`PlayerBeing`).
- Built (`java_view.cpp`, JNI from the gyro frame): the wanted look direction rotated and set with the game's setter;
  waits on `m_aLookAtTargets` != null, `m_bZoomNeedsUpdate`, `IsDuelPrepared()`. To verify: JNI thread and classes
  found, axis signs, menus and pauses. No zoom compensation yet; duels not handled.
- First run: `IsDuelPrepared` is on `LawmanModuleSingle`, not on `PlayerBeing` (no gyro; fixed). F10 opened the panel but
  nothing showed: the D3D10 swapchain's device also answers for `ID3D11Device`, so the D3D11 renderer was picked. D3D10
  is now asked for first (`overlay.cpp`, `panel_main.cpp`). Both work in game (DX10): gyro turns the view, panel shows.
- Steam Input with a keyboard and mouse only layout (`controller_ps3_wasd.vdf`): no virtual pad, the mod sees no
  controller. One layout binding to any gamepad button creates it, and the gyro works (DualSense).

## 2026-12-14 Mullet Mad Jack (GOG): crash at start in the Steam Input reader

- GOG build: `steam_api64.dll` is "GOG Galaxy Steam Wrapper" 1.2.12.0. GyroLib's reader (`gl_steam_runtime_poll`) faulted inside
  it on its first call (Unity crash log), with both proxy names.
- Fix: `poll_runtime` (`core/host.cpp`) guards the call; on a fault the reader is dropped for the session and logged.
  Unit tests pass; verified in game on the GOG build (starts, and the shipped profile turns the camera).
- Steam build (IL2CPP; GOG is Mono): the probe listed no camera with `Camera.main` present. `find_objects_of_type` now
  falls back to `FindObjectsByType` / `Resources.FindObjectsOfTypeAll` when not even a `Transform` is listed, and logs
  which listed what. Cause: the Steam build has no `FindObjectsOfType(Type)` and no `FindObjectsByType` (stripped).
- First affected-build run (IL2CPP): `FindObjectsOfType(Type)` and `FindObjectsByType` are both missing;
  `Resources.FindObjectsOfTypeAll` lists. The MonoBehaviour listing came out empty (likely over `array_length`'s 65536 cap,
  raised to 1<<20), and prefabs are now skipped when picking the profile object (`Runtime::in_scene`). Confirmed in the
  affected build's log: `profile object PlayerCameraControl found (1 instance(s))`, `gyro on (target PlayerCameraControl (IL2CPP))`, the
  applied yaw and pitch grow over 10 minutes of play; no crash. The shipped profile works unchanged on Mono and IL2CPP.

## 2026-12-15 Trigger damping (GyroLib fork, not pinned yet)

- Steam Input's "Trigger Press Mouse Dampening" (left/right/both trigger, soft or soft/full pull, amount 0-1) slows
  mouse output while a trigger is held. GyroLib had only speed-based filters (`gyro.tightening_dps`,
  `gyro.speed_deadzone_dps`). JoyShockMapper does it with a full-pull chord on `GYRO_SENS` (`ZLF,GYRO_SENS`).
- Added in `../GyroLib`, branch `gyro4all` (on `14824a7`, uncommitted): per-view `gyro.trigger_damping` (0 off, 1 left,
  2 right, 3 either; `GL_SIDE_*`), `gyro.trigger_damping_mode` (`GL_TRIGGER_DAMPING_MOVING`=0 default, `_SOFT`=1,
  `_FULL`=2) and `gyro.trigger_damping_percent` (0-100, step 5, default 50). Public enum in `gyrolib.h`; ABI 1 and INI
  schema 0.2.0 unchanged (older GyroLib keeps the keys as unknown).
- `src/detail/trigger_damping.hpp` (`TriggerDamping`): "moving" restarts on each 3% of trigger travel from the last
  activation (noise below 3% ignored, frame-rate independent, digital triggers 0->1 count); soft > 10% and full > 95%
  through `AnalogActivation` (hysteresis). One envelope for all modes: full for 60 ms after the last activation, then a
  100 ms linear fade. Updated in `gl_update` from `trigger_inputs()` every frame; reset in `reset_temporal` and on input
  capability changes, NOT on view changes (a trigger often switches to the aim view mid-pull). The gain multiplies `vx/vy`
  in `Motion::process` after sensitivity and acceleration (before burst delivery); flick stick, fusion and calibration
  untouched. Rows hidden without trigger input; mode and amount only with a trigger chosen.
- Strings in the six languages; `tools/generate_localization.ps1` needs PowerShell 7 (not installed), so a Python port
  was used, checked byte-identical against the committed `src/localization.cpp` (LF) and `tests/localization_catalog.inc`
  (CRLF) first.
- Tests: `advanced_tests.cpp` `trigger_damping` (Off, moving at 4/10/33 ms frames, noise, 0/100%, wrong side, either,
  soft with hysteresis and tail, full, view change mid-pull, triggers gone, save/load, choice labels); the menu
  reachability audit now enables it. GyroLib x64: 51/51 ctest (runtime_three_file_distribution skipped, no pwsh).
  Gyro4All x64 built against that GyroLib (`build/Gyro4All-damping`): 1749 + 32 checks pass. x86: the pinned source plus
  the x86 patch plus this change (`build/gyrolib-src-damping`), GyroLib Win32 49/49 ctest with the SDK's existing patched
  SDL, Gyro4All x86 (`build/Gyro4All-x86-damping`) 1705 checks pass. Not tested in game yet.
- Constants to tune in game: 3% travel, 10% / 95% thresholds, 60 ms hold, 100 ms fade.
- `TriggerTrace=1` (Gyro4All.ini, `core/trigger_trace.hpp`, unit-tested): one log line per trigger hold with the range of
  the held trigger after its first 200 ms and the count of 3% moves, to see whether adaptive trigger effects or vibration
  keep the "while the trigger moves" mode dampening. No game result yet.
- `ZoomCameraField=` (profile key, `[Unity]`): the camera whose FOV the zoom compensation reads. The Steam build read 60 from
  `weaponCamera` against `initialFOV` 100, a constant x0.484. `profiles/Mullet Mad Jack.ini` now ships with
  `ZoomCameraField=mainCamera`; on the GOG build it reads 60 against 60 at rest (pistol, no zoom). Whether `mainCamera` is the
  camera that zooms is not confirmed yet.

## 2026-12-15 Far Cry 3: gyro on mounted weapons (works in 1.03; current Steam build not tested)

- The current Steam build's `FC3.dll` keeps the on-foot layout (A's yaw C+0x58C is the source; C+0x37C, +0x388 copies; the view's direction at the camera object's +0xC0), from a log of the diagnostic build.
- Dead end there: the listeners can't be found by class name. The pointers before each name aren't the listener's vtable (its slots pop 0, 4 or 12 bytes instead of 8) and the constructor lookup gives one shared vtable (+0x1F31B3C) for twelve classes, so the diagnostic build's mounted-weapon and free-look hooks never ran in this build; the seat pattern has no match either. The diagnostic build now only patches a vtable whose slots 1 and 3 both pop 8 bytes.
- On a mounted weapon A and B hold still, the free-look flag (C+0x184 bit 0) is set and the integrator doesn't run. B's yaw (C+0x37C) is then written about once a frame at FC3.dll+0x12A09AC, whose caller is the one that calls the on-foot listener's update (return address +0x16EEA6E): the mounted weapon's update. On foot that code never writes B. Other writers while off foot, not read: +0x138D83F, +0x1A07CD9, +0x19E509A.
- Fix (`dunia_engine.cpp`, in the normal builds too): the mounted weapon's update is hooked and the gyro's turn goes into B's angles right before it. 1.03 and Blood Dragon: by the function's start (one match in each of the four DLLs). Current Steam build: by the instructions that store the angles (+0x12A0985), then the nearest vtable entry before them whose code runs up to there and pops 8 bytes (`dunia_code.cpp`). If that fails, the log says `mounted weapon update not found` and the rest works as before.
- Checked without the game: the real module on the four DLLs mapped without running them: hooked, the turn reaches A on foot and B on the weapon, nothing is applied in between, on a reset or once the input object is gone; also with the Steam build's instructions planted in 1.03's function. Not checked: the game, the Steam build's own DLL (not available here: that its update also reads B back is taken from 1.03) and whether its DX11 DLL has the same instructions.
- The diagnostic build also logs the code around that store, and now searches in states without a known listener (none of them were searched in the Steam build).
- Diagnostic build, 1.03 only: the game closed on loading a game (access violation at FC3_d3d11.dll+0x6C5691). Our seat reader took a call's relative offset with `mem::rdp`, which gives 0 for a value that isn't a plausible pointer, so it called the address after the call. Read as an `int32_t` now. The normal build has no seat reader; on the current Steam build its pattern has no match, so it never ran there.
- In game, 1.03 (DX11, DualSense): the gyro turns a vehicle's mounted gun. The log shows `gunner, mounted weapon` with `CMountedWeaponInputListener` running, the target `mounted weapon` and the turn applied. The seat reader works there (type 2) and loading a game no longer closes it.

### 2026-12-15 Far Cry 3 1.03: no gyro in the drug trip of Mushrooms in the Deep (fixed)

- The on-foot integrator runs there and the stick turns A, but input+0x1F8 is 0, so our cutscene gate held the gyro off. That byte alone isn't a cutscene flag.
- In the same session's cutscenes (11 logged states) C+0x184 bit 0 (free look) is set and no look rate arrives; in the trip and in short scripted stretches before it the bit is clear and look rates arrive. The gate is now both: input+0x1F8 = 0 and C+0x184 bit 0 set. In game (1.03, DX11, DualSense) the gyro turns the view in the trip.

### 2026-12-15 Far Cry 3 1.03: shooting as a passenger

- In game (DX11, DualSense; the car escape of Island Port Hotel): the seat reads passenger (type 3), the on-foot integrator runs and the gyro turns the view through it, with no code of its own. The free-look flag is set there but input+0x1F8 is 1, so the cutscene gate stays open.

## 2026-12-15 Far Cry 3 saves of the Orbit emulator

- A `.sav` is `CC DD EE FF`, then Blowfish ECB (whole 8-byte blocks, the rest of the tail plain) keyed by the emulator's user name (`UserName=` in `orbit_api.ini`; `ReLOADeD` by default in RLD wrappers); the plain text has `fc3_main` at +0x18. A save made under another name isn't listed; decrypted and encrypted again with the local name, it is listed. The plain text doesn't hold the name.

## 2026-12-15 Trigger damping: presses between two frames (GyroLib fork)

- A trigger pressed and released between two updates never dampened, in any mode. Two causes: `gl_submit_trigger_input` kept only the last report, and the in-process SDL reader (`sdl.cpp`) read each trigger once per poll. Now each endpoint queues its changes until the next `gl_update` (`trigger_samples`, like `flick_samples`), and the SDL event watch collects the trigger axis events between polls. The sensor worker already sent every change.
- Our legacy Steam Input reader (`submit_triggers`) polls Steam once per frame, so it can still miss such a press.
- A travel of exactly 3% didn't count because of float rounding; the comparison has a 1e-6 tolerance now.
- Regression tests in `advanced_tests.cpp` (30 FPS, 3 modes, both triggers) and `sdl_tests.cpp` (virtual pad); both failed before the fix. GyroLib x64: 57 of 57. Not tested in game. Pinned in `tools/gyrolib-sdk.sh` (`1389fc4`).

## 2026-12-15 Cronos under Steam Input: false "DualSense ignored" notice

- Cronos supports the DualSense natively, but with Steam Input on it opens the physical pad every 0.5 s, its handles report 0-byte input reports and it never reads one. After 30 s `dualsense_closed_unread()` took that as "only knows the DualShock 4": the notice, and `DualSenseAsDualShock4=1` and `Learned=1` in the profile.
- Fix: once Steam Input had the selected controller (`nativepad::steam_input_seen`), that check stays false for the session. It also keeps `learned_ds4_rejected()` from taking back a correct learned value. Not tested in game yet.


## 2026-12-11 Cyberpunk 2077: the on-foot weapon state (entSlotComponent +0x07C)

- The seated pair (`kFppSeatedCombatA`/`B`, +0x454/+0x460: 10/50 driving, 0 with a weapon out) is a **vehicle seat only**.
  On foot both stay 0 through five cued draw/holster cycles, and a scan of the whole `gameFPPCameraComponent`
  (+0x000..+0x500, 320 dwords) found no low-cardinality value that followed them; the only moving values were the
  orientation quaternion (+0xF0), a periodic ~9.8 s token (+0x148) and counters. **Dead end.**
- The on-foot weapon state is the player's weapon slot: `entSlotComponent +0x07C`, 3 with nothing in hand, 4 with one
  weapon, 5 with two (dual wield); `+0x0AC` is always exactly one less. Measured on 2.51 with cued draw (single press of
  Y) and holster (double press) on a virtual Xbox pad, four transitions per run, each within 0.5 s of the scheduled
  press. Single pistol 3/4, dual pistols 3/5 (4 for one frame while drawing), sniper rifle 3/4: the value counts the
  weapons in hand, not the weapon class.
- The player entity carries 10 `entSlotComponent`s and only that one follows the weapon, so the module finds it by
  checking both offsets against each other (`+0x07C - +0x0AC == 1`, both in 3..5) before using it, and re-checks the
  class every frame like the other cached components (`weapon_slot_state`).
- New view 4, `On foot (weapon drawn)`, inheriting the on-foot view: `read_frame()` reports it while on foot with a
  weapon in hand. Nothing changes until it is configured (an inherited view has the on-foot settings), so a player can
  give the gyro its own activation there, e.g. off for the empty-handed view.
- **Not verified in game with gyro yet:** the test rig had no pad with motion sensors (a virtual Xbox pad has none), so
  only the view selection and its log lines were checked.

## 2026-12-06 Gyro4All Manager: a window that finds the games and installs Gyro4All in them

- New `src/manager/` (`Gyro4AllManager.exe`, x64, static CRT, ImGui 1.92.9b built from `third_party/` on its own D3D11
  device, `AddFontDefaultVector` + `StyleColorsDark` like the panel, Segoe UI merged in for non-Latin game names). Its own
  zip, `Gyro4All-v<version>-manager.zip` (`tools/package-manager.sh`): the exe plus `payload/x64` and `payload/x86`, the
  release zips' own files. Portable: `base\` (base settings), `games.txt` (added exes), `reports\` beside the exe.
- Games: Steam (`HKCU\Software\Valve\Steam` `SteamPath`, `steamapps\libraryfolders.vdf`, `appmanifest_*.acf`), Epic
  (`%ProgramData%\Epic\EpicGamesLauncher\Data\Manifests\*.item`), GOG (`HKLM\SOFTWARE\WOW6432Node\GOG.com\Games`),
  plus exes the user adds. Not the Xbox app / Game Pass.
- The game's exe, best first: a stem with a shipped profile or named in `docs/GAMES.md` ("next to `<exe>`"),
  `*-Shipping.exe`, a Unity player (`<stem>_Data`), an exe named like the game, the largest exe that isn't a tool. Walk
  limited to 6 levels, without `Content`, `Paks`, `*_Data`, redistributables.
- Anti-cheat: refused when the install folder has `EasyAntiCheat`, `EasyAntiCheat_EOS`, `BattlEye`, `AntiCheat`,
  `EAAntiCheat` folders, `start_protected_game.exe`, `*_BE.exe` or an `*anticheat*.exe`; VAC leaves no file, so Steam
  apps 730, 570, 440 and 1422450 are listed by id. No override.
- Install = the deploy script's rules: never over another mod's `winmm.dll` (goes in as `version.dll`), one proxy of
  ours per folder, the proxy copied last, the x86 payload for a 32-bit exe (PE machine 0x14C). Base settings
  (`Gyro4All.ini`, `gyrolib.ini`) are copied only where the game has none.
- Play button: `steam://rungameid/<appid>` for Steam games, `com.epicgames.launcher://apps/<AppName>?action=launch&silent=true`
  for Epic (untested: no Epic library on the dev PC), else the exe started from its own folder.
- Report: the game's `*.ini`, `*.log`, `*.csv`, `*.txt` and its own profiles, with `%USERPROFILE%`'s path replaced,
  zipped by Windows' `tar.exe`; then the `game_support.md` issue form with title and body prefilled. The user attaches
  and submits; the manager sends nothing.
- Tested: 1651 + 32 unit checks pass (store file parsing, exe choice, install / base / remove / report on a temporary
  tree). On the dev PC the scan listed 19 Steam games with the right exe (after two fixes: EA's anti-cheat exe, and
  Yakuza Kiwami 2, where a mod manager was the largest exe). Install, report and remove were clicked through on a
  fake game folder. **Not tested:** an install into a real game followed by a game start, Epic and GOG libraries
  (none on the dev PC), 32-bit installs (no x86 build on the dev PC), gamepad navigation of the window.
- Found on the way: `tools/build-gyro4all.sh` wipes the build folder when its `grep -qiF` on `CMakeCache.txt` aborts
  (seen in one shell here), and a first `cmake` on PATH from another toolchain defaults to Ninja; `CMAKE_GENERATOR="Visual
  Studio 18 2026"` worked around it. Not fixed.

## 2026-12-16 Gyro4All Manager rewritten in C# / WinUI 3

- The ImGui version above is gone: `src/manager/` is now C# (WinUI 3 2.7.2, .NET 10), one self-contained exe of 70 MB (no
  runtime to install). Out of the CMake build: `tools/build-manager.sh`, then `tools/package-manager.sh`. The look follows RHI
  (a GPL-3.0 project: none of its code is used).
- `PublishSingleFile` with the Windows App SDK extracts everything to `%TEMP%\.net` at start: files beside the exe are found
  through `Environment.ProcessPath`, the packed ones (`app.ico`, `logo.png`) through `AppContext.BaseDirectory`.
- Install rules moved out of GAMES.md's prose into `games.json` (14 names, and Titanfall 2's `bin\x64_retail` except on Steam).
  Anti-cheat folders now refuse only games that GAMES.md doesn't list; a listed one (GTA V Enhanced, Space Marine 2, Halo MCC)
  asks for confirmation. VAC games stay refused.
- The game's exe, best first: named in its GAMES.md row (the row's folder decides between two copies), known exe or profile,
  `*-Shipping.exe`, any exe in `Binaries\Win64` (Unreal games with a renamed exe), Unity player, named like the game, largest.
- ASI loader: any DLL in the folder whose version information says "ASI Loader" (`ProductName` `Ultimate-ASI-Loader`).
- Games: also the Xbox app (`.GamingRoot`: `RGBX`, 4 bytes, the folder in UTF-16), and the `EA Games`, `Ubisoft\Launcher\Installs`
  and `Rockstar Games` keys under `HKLM\SOFTWARE\WOW6432Node`. Rockstar lists GTA IV by a folder inside Steam's: one
  install folder inside another counts as the same game.
- Default settings: a game's `Gyro4All.ini` and `gyrolib.ini`, without the keys that answer for one game (`Engine`, `XInput`,
  `StickCamera`, `ZoomReferenceFOV`, `ZoomSource`, `ZoomLevelsFOV`, `Probe`, `WriteWatch`). Replaced settings stay as `.bak`.
- Self-update: the release's `-manager.zip`, checked against GitHub's `digest` (SHA256); the running exe is renamed into
  `update.old`, the new files take its place, the next start deletes it. Any failure puts the old files back.
- Support shown per game: listed in GAMES.md = "Supported"; not listed but Unreal Engine 4/5 (`*-Shipping.exe`, or
  `Binaries\<platform>` beside `Content\Paks`), Unity (`UnityPlayer.dll` or `<exe>_Data`) or with a shipped profile =
  "Probably supported"; anything else, and games refused for anti-cheat = "Not supported", with a button to the
  `game_support.md` form. The probe's steps show only for those two engines; reports open the `bug_report.md` form.
- A form edits `Gyro4All.ini` with the settings of the in-game window (`GameSettings.All`). Only changed keys are written, in
  their own line or in the commented `;Key=default` that documents them. A key set by the game's profile is shown but not
  editable, because the profile wins.
- The menu key (`ui.menu_key`) is edited in `gyrolib.ini` only once that file exists: a file without GyroLib's `schema=` line fails
  to load (`GL_INVALID`).
- An unsupported game shows only "What to know"; with Gyro4All already installed, also the card that removes it.
- "Update all": every game whose Gyro4All is older than the payload, hidden ones included, after a confirmation that lists them.
  Same DLL name, settings kept; a game that fails is reported and the rest go on. Refused games are left as they are.
- The name of the game the default settings come from is kept as `DefaultsFrom` in `settings.json` and shown next to them.
- Notices: one card each, in a 720-wide list of at most 560 that scrolls. Their text takes a small part of markdown (`Markdown.cs`: bold,
  italic, lists, line breaks); no library for it.
- Scan: each start used to read the version information of every DLL beside every game's exe (441 in 21 games) to find an ASI loader.
  Warm that is under 0.1 s of 0.45 s; a first start took 10-20 s, and disk plus antivirus on those files is the suspected cause, **not
  confirmed**. The loader is now looked for only on the page of a game that gets `gyro4all.asi`, and before installing it. `manager.log`
  has each scan's time and slowest game. A progress bar shows when a scan takes over 0.5 s.
- Tested: 32 unit tests; on a PC with 19 games the list shows each once. Clicked through on copies of a Windows exe in a scan folder:
  install (x64 and x86), default settings, the ASI loader prompt, "Update all" (two games, and one of them read-only);
  the file swap of an update with the manager running.
  **Not tested:** Remove, the report, the anti-cheat confirmation and the restart as administrator in the window, an install into a real game followed by a game start, an update downloaded from a real release (none has a
  manager zip yet), games from the EA, Ubisoft and Xbox stores, Windows 10, the GitHub runners.

## 2026-12-18 Unity probe: Saleblazers (Cinemachine brain, 89000 scripts); failed test turns left in place

Probe log from Gyro4All 1.16.0 (Mono). Main camera `PF_CutsceneBrain < PF_HRGameManager (1) < GameStuff`, perspective; a second,
orthographic `PassiveSnapshotCaptureCamera` (not main). Every run ended with "no camera" (nothing turned it / no Transform the scripts
hold turns the yaw).
- The camera is placed in world space each frame (Cinemachine brain, by its name): yaw tests on its parents `GameStuff` and
  `PF_HRGameManager (1)` and on `BasePlayerRig.CharacterRef` moved it 0.0.
- **Bug, fixed:** a failed Transform test (`xform_step`, `body_step`) was never undone, on the assumption that the game had undone it.
  Here it stayed: `GameStuff` went 0 -> 3 -> 6 -> 9 degrees and `PF_HRGameManager (1)` 24 -> 27 -> 30 -> 33 local over the runs.
  Now `undo_failed_turn` puts back the rotation held before the turn when the Transform still holds what was written.
- **Scan cap:** 89000-91000 active scripts, only ~1400 scanned before the 30000 floats ran out (NPC classes: `HRMineableComponent`,
  `BaseWeapon`, `FlexNetworkTransform`, `HeroPlayerCharacter`, ...). No camera or Cinemachine script appears in the log. The scan now
  takes the camera/look/player-named classes (`camera_class_name`) first.
- Not verified in game: whether the camera's controller is reached now, and which value it turns. Next: a new probe log from the user.

## 2026-12-19 Godot engine module; MOLDRISE

- MOLDRISE: Godot `4.7.2.stable.custom_build` (MSVC, RTTI present), x64, D3D12, `MOLDRISE.pck` with an encrypted directory (pack
  format 4, flags 3). Not decrypted: the running game's reflection has everything needed.
- **Way in:** the GDExtension C interface. `gdextension_setup_interface()` registers every interface function by name, compiled as
  alternating `lea` of the name and `lea` of the function. Found from the only reference to the string `get_godot_version`, its
  bounds from `.pdata`. Same shape in MOLDRISE (MSVC, 161 functions) and in the official 4.3 build (GCC, 150), 31-63 ms. Not in
  4.0 or Godot 3 (another interface): there the gyro goes to the stick, blind.
- Everything goes through `variant_call` by method name, so no method hashes or memory layouts. `Array.get()` doesn't exist in
  4.3: `variant_get_indexed`. Detection: the `pck` PE section every Windows export template has.
- **No common look state** (no ControlRotation): each game's scripts turn nodes, or rebuild them from their own variables. The
  search reads every `Node3D.rotation` and script variable at rest, before and after a turn; what changed by the same angle twice
  is tested live (2 degrees, must stay written and turn the camera). Script variables are tested before nodes. A node that passes
  with a variable of the same value that failed: the script copies it on look input only, so both are turned.
- MOLDRISE's view: `Player.target_rotation` (Vector3, radians) `.y` yaw, `.x` pitch, applied to `Player.rotation.y` and
  `Head.rotation.x`. Camera `res://content/player/Player.tscn::Head/CamShakeMount/CinematicShakeContainer/CameraTakeover/Camera3D`.
  `Player.last_rot` follows the yaw but is a copy. 4000 nodes, 4836 values: 5-12 ms per scan, at rest only.
- The world is drawn in a SubViewport (`GameViewportContainer/GameViewport`), the window itself has no camera; others
  (`HallucinationViewport`) have cameras too. Chosen: the least nested, then the largest.
- **The core's stick fallback took over 0.1 s after the view was found:** the script applies `target_rotation` on a later physics step,
  8 or more frames at ~490 fps, which looked like undone writes. `view_angles` and the pitch stop now read the value written, not the
  camera.
- **Pause menu with the pad:** the mouse stays captured and `SceneTree.paused` false. Signals used: the turned node's `can_process()`,
  and a visible control with the focus (`Viewport.gui_get_focus_owner()`). A view is dropped only when the player's look input turns
  the camera and its value stays behind, not when the camera ignores the gyro (the pause menu had done that).
- Live test verdicts: "undone" only when the value is back where it was; any other value is input the test didn't see, tried again.
- Tested on the official 4.3 build with a test project at 480 fps, synthetic mouse turns, no controller: body + head nodes, smoothed
  variables, orbit in degrees, variables copied on input only, state in a RefCounted, camera copied inside a SubViewport. All found;
  a 10/5 degree test turn moved each camera by 10.00/5.00.
- Verified in MOLDRISE (Steam; DualSense, 64-byte reports 0x01; not under Steam Input): view found by the search from play, then from the
  shipped profile; gyro written directly for over a minute with no stick fallback; pause menu: gyro off, back on at once with the view
  kept (there only the control's focus tells the menu). Gyro frame 0.13 ms on average at ~490 fps.
- **Not verified:** C# games, double-precision builds, Godot versions other than 4.3 and 4.7.2, cameras tilted off the world's up, zoom
  compensation (`ZoomReferenceFOV=`, read from `Camera3D.fov`), recentering. A pitch past a limit the script applies on look input
  only comes back with the next one.
- **Look locked by the game:** the Ideas wheel, cutscenes and conversations ignore the stick while the gyro still turned the view;
  no engine-level signal tells (mouse captured, tree and player running, no focus). New `[Godot]` `Look=` conditions, and
  `GodotStates=1` (F6/F8 dumps of every script variable) to find them. Ideas wheel:
  `/root/PlayStage/PlayerUI/Ideas` `is_visible_in_tree()` (gyro off there, verified in game). Conversations:
  `CameraTakeover.target_camera` (the camera's parent) is an object, null in play; `PlayerUI/DialogPlayer.dialog_player` too.
  `Player.block_movement` and `block_interactions` stay false. The `target_camera` condition turns the gyro off and back
  on around each takeover (game log). Whether cutscenes use the same takeover is unknown. Inventory: `PlayerUI.inventory_open`
  is true (also `PlayerUI/Inventory` visible). The mouse mode becomes 3 (confined, gyro off) there, but in two of the dumps only
  right after the F6 key press, so with the pad alone it probably stays captured: added to `Look=`, not tested in game yet.
- **Crash fixed** (`MOLDRISE.exe+0x2cafce4`, 0xC0000005, in `Object::callp`): calling `get_instance_id` on a Variant whose object was
  freed (`DialogPlayer.dialog_player` after a conversation) goes through the dead object's vtable in release builds. The camera
  search read such variables too. The id now comes from `variant_get_object_instance_id` (4.4+), or the Variant's own bytes before.
  Dumps after a conversation no longer crash the game.
- **Search never started with the pad in the hands:** the first snapshot needs the camera at rest, and the gyro as right-stick
  input kept it moving (45 s of play without a `godot: search: N nodes` line). The gyro now also pauses 0.6 s at a time (every
  1.8 s) until that first snapshot. The search also shows on-screen notices: what to do, up/down still missing, camera found.
