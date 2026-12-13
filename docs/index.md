# <img src="https://github.com/gfgerard/Gyro4All/raw/main/logo.png" alt="Gyro4All logo" width="64px" />Gyro4All

**Gyro4All** brings native gyroscope aiming to PC games across multiple engines and renders—translating controller motion directly to the camera without relying on right-stick emulation or remappers that break native controller features.

## Quick Links

- [Supported Games & Profiles](https://gfgerard.github.io/Gyro4All/GAMES.html) — Engine support, per-game installation paths, and notes.
- [Advanced Configuration](ADVANCED.md) — Custom camera profiles, `Gyro4All.ini` options, and diagnostic flags.
- [Troubleshooting](TROUBLESHOOTING.md) — Address any problems.
- [Credits](CREDITS.md) — Third-party licenses and disclaimers.

## Key Highlights

- **Native Camera Movement:** No Steam input or remappers nedded, no mixed input. Direct gyro-to-camera translation with zoom/FOV compensation and automatic pause behavior in menus, cutscenes, or when alt-tabbed.
- **Broad Engine Coverage:** Support across Unreal Engine (UE3, UE4, UE5), Unity (including profile generation / camera probe tools), Glacier 2, Northlight, RAGE, and more.
- **Controller Compatibility:** Support for gyro-capable controllers (such as DualSense and Switch Pro) alongside controller translation/emulation options when games expect standard XInput/DS4 devices.

## Getting Started

1. Download the latest release from the [Gyro4All Releases](https://github.com/gfgerard/Gyro4All/releases) page.
2. Optional: check the download against the release's SHA256SUMS.txt. In PowerShell: `Get-FileHash .\Gyro4All-vX.Y.Z.zip -Algorithm SHA256` must print the same hash. 
   The nightly prerelease is an automatic, untested build of the latest code; use a regular release unless you want to try a fix early.
3. Place the mod files in the target game's binary/executable folder as indicated in [Supported Games & Profiles](https://gfgerard.github.io/Gyro4All/GAMES.html) (or rename/load as an `.asi` plugin if using an ASI loader).
4. Launch the game, open the in-game settings panel (e.g., `F10`), and tune sensitivity, activation mode, and calibration.

## SteamOS / Linux Support 

- Not developed with Linux support in mind. Relies completely on Proton and Wine.
- Some features are expected to not work or fail depending on the game.
- It may work in many games by starting with this Steam launch parameters:<br/>
  In *game → Properties → Launch Options*. Paste `WINEDLLOVERRIDES="winmm=n,b" %command%` (if you installed Gyro4All as `version.dll`, use `version=n,b` instead)

### Steam Deck & Steam family of controllers (2015/2026)

In Steam: *game → Properties → Launch Options*:

> [!NOTE]
> Launch parameter to use (change *winmm* to *version* if needed):<br/> 
> `PROTON_ENABLE_HIDRAW=1 SDL_GAMECONTROLLER_IGNORE_DEVICES= WINEDLLOVERRIDES="winmm=n,b" %command%`
   
- Steam controllers don't need any extra settings.

- In Steam deck we need to turn on the gyro sensor via Steam Input:

1. In Steam Deck, using the basic launch parameter, you will only get Steam Input's gyro from its mouse emulation. Gyro4All settings panel won't work, only the option `steam input mouse` to *block/convert/pass through* steam input mouse will be useful:

   `WINEDLLOVERRIDES="winmm=n,b" %command%`

2. ***Recommended***: to **get the Deck's gyro sensor directly into Gyro4All** and be able to set up your usual sensitivity settings in Gyro4All's panel, we need to "turn on its sensor":

   - In the game's steam input layout, assign the gyro to something (for example, gyro as mouse to some activation button you'll use / always on). Otherwise Steam leaves the sensor off and there is no gyro.
   
## Contributing & Feedback

- **Report issues or bugs:** Open an issue on [GitHub Issues](https://github.com/gfgerard/Gyro4All/issues).
- **Request a game:** Submit a game support request using the repository's issue templates.
- **Source code:** Browse the repository at [gfgerard/Gyro4All](https://github.com/gfgerard/Gyro4All).