# Gyro4All: games

- [Supported games](#supported-games): tested and working
- [Games and engines to be tested next](#games-and-engines-to-be-tested-next): not supported yet

## Supported games

> [!TIP]
> **Your game isn't listed?** Many games made with the tested engines work without any setup: just try it.
> If the game isn't working you can [suggest adding support for it here](https://github.com/gfgerard/Gyro4All/issues/new?template=game_support.md)

> [!TIP]
> ## Unreal Engine and Unity
> **Games that don't work "out of the box" (most in Unity): the probe**. When the camera doesn't follow the gyro, the
> probe starts by itself and tells you on screen how to proceed. Turn the right stick when it tells you, then leave
> the controller alone for a few seconds. If successful it creates the game's profile (`Gyro4All\profiles\<game exe>.ini`), and the camera follows
> the gyro from then on (restart the game if the on-screen message asks you to). 
> You can also start the probe by hand with `Ctrl+F7`.
> [Details in Advanced](ADVANCED.md#finding-the-camera-of-a-new-game).
>
> In both engines, **play windowed or borderless**: the probe's on-screen messages don't show in exclusive fullscreen.

<br/>
<br/>

| Game | Status | Engine | Arch | What to know |
|---|---|---|---|---|
| 007 First Light | ✅ Works (tested on the Steam version) | Glacier 2 | x64 | Install in `Retail`, next to `007FirstLight.exe`. |
| Alan Wake 2 | ✅ Works | Northlight | x64 | Install next to `AlanWake2.exe` in the game's main folder. Rename `msvcp140.dll` and `msvcp140_2.dll` in that folder (e.g. to `.bak`: incompatible old VC++ runtime shipped). |
| Alan Wake Remastered | ✅ Works (tested on the Epic version) | Northlight | x64 | Install next to `Game_f_x64_EOS.exe` in the game's main folder. |
| Alien: Isolation | ✅ Works | Cathode | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install next to `AI.exe` in the game's main folder. |
| AMID EVIL | ✅ Works | Unreal Engine 4 | x64 | Install next to `AmidEvil-Win64-Shipping.exe`, in the game's `Binaries\Win64` folder. |
| Atomic Heart | ✅ Works (tested on the Steam version) | Unreal Engine 4 | x64 | Install in `AtomicHeart\Binaries\Win64`, next to `AtomicHeart-Win64-Shipping.exe`. |
| Battle Shapers | ✅ Works | Unity (Mono) | x64 | Install next to `BattleShapers.exe` in the game's main folder. Needs the profile provided. |
| Battlefield 4 | ✅ Works (tested on the EA app version, Game Pass) | Frostbite 3 | x64 | Install next to `bf4.exe` in the game's main folder. Turn off the EA app's in-game overlay for the game (it freezes on start otherwise). Move the right stick once in game to start the gyro. On foot only so far (vehicles not tested). Campaign only: never play multiplayer with it (PunkBuster). |
| Battlefield Hardline | ✅ Works (tested on the EA app version, Game Pass) | Frostbite 3 | x64 | Install next to `bfh.exe` in the game's main folder. Move the right stick once in game to start the gyro (again after cutscenes). Off in vehicles. Campaign only: never play multiplayer with it (PunkBuster). |
| BioShock Remastered | ✅ Works (tested on the Steam version) | Unreal Engine 2.5 (modified) | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install in `Build\Final`, next to `BioshockHD.exe`. |
| BioShock 2 Remastered | ✅ Works (tested on the Steam version) | Unreal Engine 2.5 (modified) | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install in `Build\Final`, next to `Bioshock2HD.exe`. |
| BioShock Infinite | ✅ Works (tested on the Steam version) | Unreal Engine 3 (modified) | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install in `Binaries\Win32`, next to `BioShockInfinite.exe`. |
| Borderlands 4 | ✅ Works | Unreal Engine 5 | x64 | Install in `OakGame\Binaries\Win64`, next to `Borderlands4.exe`. Single-player only: never play online co-op with it. |
| Call of Juarez (2006) | ✅ Works (GOG version, DX10. No controller support, needs a remapper.) | Chrome Engine 3 | x86 |  32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install next to `CoJ_DX10.exe` and `CoJ.exe`. No gyro in duels and no zoom compensation. |
| Call of Juarez: Bound in Blood | ✅ Works (tested on the GOG version) | Chrome Engine 4 | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install next to `CoJBiBGame_x86.exe`. |
| Call of Juarez: Gunslinger | ✅ Works (tested on the GOG version) | Chrome Engine 5 | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install next to `CoJGunslinger.exe`. Duels not supported |
| Control (2019, Ultimate Edition) | ✅ Works (tested on the Steam version, DX12) | Northlight | x64 | Install next to `Control_DX12.exe` in the game's main folder. DX11 (`Control_DX11.exe`) not tested. |
| Cronos: The New Dawn | ✅ Works | Unreal Engine 5.5.4 | x64 | |
| Crysis (2007) | ✅ Works (tested on the EA app version, 1.2.1, 64-bit) | CryEngine 2 | x64 | Install in `Bin64`, next to `Crysis64.exe`. 64-bit only. |
| Crysis 2 Remastered | ✅ Works | CryEngine | x64 | Install in `Bin64`, next to `Crysis2Remastered.exe`. Rename `MSVCP140.dll`.|
| Crysis Remastered | ✅ Works | CryEngine | x64 | Install in `Bin64`, next to `CrysisRemastered.exe`. Rename `MSVCP140.dll`.|
| Cyberpunk 2077 | ✅ Works (tested on the GOG version, patch 2.50, and the Steam version, patch 2.51) | REDengine 4 | x64 | Install in `bin\x64`, next to `Cyberpunk2077.exe`. With RED4ext installed (it uses `winmm.dll`), install Gyro4All **as `version.dll`** (rename `winmm.dll`). ASI loader: Also works with `Gyro4All` folder + `gyro4all.asi` inside the `plugins` folder . Gyro on foot, in vehicles with a weapon drawn (first and third person), in the Basilisk and on vehicle-mounted turrets; off while driving without a weapon. On foot with a weapon in hand it switches to the **On foot (weapon drawn)** view, which inherits the on-foot one: set the gyro's activation there to gate it on the weapon (off for the empty-handed view). |
| Days Gone | ✅ Works (tested on the Steam version) | Unreal Engine 4 | x64 | Install in `BendGame\Binaries\Win64`, next to `DaysGone.exe`. Aim has its own view in settings. Bike has its own `Vehicle` view in the `F10` panel: set its Activation to Off to keep the gyro off on the bike. |
| Dead Island 2 | ✅ Works (tested on the Epic version) | Unreal Engine 4 | x64 | Install in `DeadIsland\Binaries\Win64`. Single-player only: never play online co-op with it. |
| Dead Space (2023) | ✅ Works (tested on the Steam version) | Frostbite | x64 | Install next to `Dead Space.exe` in the game's main folder.|
| Death Stranding Director's Cut | ✅ Works (tested on the Epic version & Steam) | Decima | x64 | Install next to `DeathStranding.exe`/`ds.exe` in the game's main folder.|
| Death Stranding 2: On the Beach | ✅ Works (tested on the Steam version) | Decima | x64 | Install next to `DS2.exe` in the game's main folder. |
| Deep Rock Galactic |  ✅ Works  | Unreal Engine 4 | x64 | Install next to the exe in `FSD\Binaries\Win64`. |
| Deus Ex: Mankind Divided | ✅ Works (tested on the GOG version, 1.19) | Dawn | x64 | Install in `retail`, next to `DXMD.exe`. |
| Dishonored (Definitive Edition) | ✅ Works (tested on the Epic version) | Unreal Engine 3 | x64 | Install in `Binaries\Win64`, next to `Dishonored.exe`. |
| DOOM (2016) | ✅ Works (tested on the Steam version, Vulkan and OpenGL) | id Tech 6 | x64 | Install in the game's main folder, next to `DOOMx64vk.exe` and `DOOMx64.exe`. Gyro turns off in the pause menu, the map and during glory kills. Campaign only: never play multiplayer or SnapMap online with it. |
| DOOM Eternal | ✅ Works (tested on the Steam version) | id Tech 7 | x64 | Install next to `DOOMEternalx64vk.exe` in the game's main folder. Turn Steam Input off for the game. Campaign only: never play BattleMode online with it. |
| DOOM: The Dark Ages | ✅ Works (tested on the Steam version) | id Tech 8 | x64 | Install next to `DOOMTheDarkAges.exe` in the game's main folder. Turn Steam Input off for the game. |
| DUSK | ✅ Works (tested on the Steam version) | Unity | x64 | Install next to `DUSK.exe` in the game's main folder. For the controller, set `controllermode = ds4` in the game's `mappings\*.ini` files (they ship as `xbox360`: with a PlayStation pad the camera looks up and spins). |
| ELEX | ✅ Works (tested on the Steam version) | Genome | x64 | Install in `system`, next to `ELEX.exe`, renamed to `version.dll` (tested that way; the default `winmm.dll` should load too, untested). *Ranged aim* view in the panel. Gyro only while aiming: *Default* tab's Activation Mode Off, *Ranged aim* Always on (tested).|
| ELEX II | ✅ Works (tested on the Steam version) | Genome | x64 | Install in `system`, next to `ELEX2.exe`, renamed to `version.dll` (tested that way). Steam's DirectX 11 mode starts a separate copy of the game: install there too, in `ELEX2DX11\system` (tested). *Ranged aim* view in the panel while the game is in aim mode, e.g. holding LB; gyro only while aiming: *Default* tab's Activation Mode Off, *Ranged aim* Always on |
| EVERSPACE | ✅ Works | Unreal Engine | x64 | Install next to `RSG-Win64-Shipping.exe`. |
| EVERSPACE 2 | ✅ Works | Unreal Engine 5 | x64 | Install in `ES2\Binaries\Win64`, next to `ES2-Win64-Shipping.exe`. |
| Far Cry 3 | ✅ Works (tested on the Steam version) | Dunia 2 | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install in `bin`, next to `farcry3.exe` and `farcry3_d3d11.exe`. Apply the [4GB patch](https://ntcore.com/4gb-patch/) to the exe you play with: without it the game runs out of memory and crashes when loading a save. |
| Far Cry 4 | ✅ Works (tested on the Steam version) | Dunia 2 | x64 | Install in `bin`, next to `FarCry4.exe`. If the game closes on start, load Gyro4All through the x64 [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) instead (`winmm.dll` renamed to `gyro4all.asi`). Disable Ubisoft in-game overlay.|
| Far Cry 5 | ✅ Works (tested on the Steam version) | Dunia 2 | x64 | Install in `bin`, next to `FarCry5.exe`, through the x64 [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) named `dinput8.dll`, with `winmm.dll` renamed to `gyro4all.asi`. Disable Ubisoft in-game overlay. |
| The Forest | ✅ Works | Unity (Mono) | x64 | Install next to `TheForest.exe` in the game's main folder. Single-player only: never play multiplayer with it. |
| Gears of War: E-Day (Game Pass) | ⚠️ Campaign only, **with EasyAntiCheat disabled**. Only usable with "snap" aim assist | Unreal Engine 5.6.1 | x64 | Install in `Binaries\WinGDK`. The gyro starts a few seconds after the main menu appears. Never play online with it. |
| Ghostrunner | ✅ Works | Unreal Engine 4.26.2 | x64 | |
| Ghostrunner II | ✅ Works | Unreal Engine 4.27.2 | x64 | |
| Ghostwire: Tokyo | ✅ Works | Unreal Engine 4.27.2 | x64 | |
| God of War (2018) | ✅ Works (tested on the Steam version) | Kinetica | x64 | Install next to `GoW.exe` in the game's main folder as `version.dll` (rename `winmm.dll`). |
| GTA IV: The Complete Edition | ✅ Works (tested on the Steam version) | RAGE | x86 | 32-bit: use the **x86** release. Needs win32 [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) (included in FusionFix): next to `GTAIV.exe`, the ASI Loader's DLL named `dinput8.dll` and Gyro4All's `winmm.dll` renamed to `gyro4all.asi`. Gyro off while driving; drive-by shooting has its own *Drive-by* view (hold L1). |
| GTA V Enhanced | ✅⚠️ Story Mode only, **with BattlEye disabled** (tested on the Steam and Epic versions) | RAGE | x64 | Install next to `GTA5_Enhanced.exe` in the game's main folder. Turn BattlEye off in the Rockstar Games Launcher and never play GTA Online with it. Gyro off while driving; drive-by shooting has its own *Drive-by* view (hold L1). |
| Gunfire Reborn | ✅ Works | Unity | x64 | Install next to `Gunfire Reborn.exe` in the game's main folder. Needs the profile provided. |
| Halo: The Master Chief Collection | ✅ Works (tested on the Xbox app / Game Pass version) | Blam! | x64 | Install in `Content\mcc\binaries\win64`, next to `MCCWinStore-Win64-Shipping.exe`. Start MCC without anti-cheat. Gyro tested in Halo CE, Halo 2 (campaign and multiplayer) and Halo 2: Anniversary multiplayer; Halo 3, ODST, Reach and Halo 4. Zoom compensation (*Adapt to Zoom*) in all seven games, following MCC's FOV settings |
| Hitman 3 (World of Assassination) | ✅ Works (tested on the Epic version) | Glacier 2 | x64 | Install in `Retail`, next to `HITMAN3.exe`. Offline / single-player only: never play the online modes with it. |
| Hogwarts Legacy | ✅ Works | Unreal Engine 4 | x64 | Needs custom profile |
| Horizon Zero Dawn (2020 PC version) | ✅ Works (Steam version Steam Input enabled) | Decima | x64 | Install next to `HorizonZeroDawn.exe` in the game's main folder. The game reads controllers only through Steam Input: keep it on, with Steam's official layout for the game. Turn Steam's own gyro off, or set Block in the panel. |
| Horizon Zero Dawn Remastered | ✅ Works | Decima | x64 | Install next to `HorizonZeroDawnRemastered.exe` in the game's main folder. |
| Horizon Forbidden West (Complete Edition) | ✅ Works (tested on the Steam version) | Decima | x64 | Install next to `HorizonForbiddenWest.exe` in the game's main folder. |
| Indiana Jones and the Great Circle | ✅ Works (tested on the Game Pass / Microsoft Store version) | Motor (id Tech 7 based) | x64 | Install next to `TheGreatCircle.exe` |
| Kena: Bridge of Spirits | ✅ Works | Unreal Engine 4 | x64 | DX12 tested |
| Kingdom Come: Deliverance | ✅ Works (tested on the Epic version, 1.9.7) | CryEngine (Warhorse's) | x64 | Install in `bin\Win64MasterMasterEpicPGO`, next to `KingdomCome.exe`, **as `version.dll`** (rename `winmm.dll`). Gyro4All shows your controller to the game as an Xbox one. `F10` panel works (DX11). |
| The Last of Us Part I | ✅ Works (tested on the Steam version) | Naughty Dog | x64 | Install next to `tlou-i.exe` in the game's main folder. Turn the game's own gyro option off, or aiming turns twice.|
| The Last of Us Part II Remastered | ✅ Works (tested on the Steam version) | Naughty Dog | x64 | Install next to `tlou-ii.exe` in the game's main folder. Turn the game's own gyro option off, or aiming turns twice.|
| Life is Strange Remastered | ✅ Works | Unreal Engine 4.23.1 | x64 | DX11: the `F10` panel isn't verified in this game yet; you can always change settings in `gyrolib.ini` (see [Using it](../README.md#using-it)). |
| Luto | ✅ Works | Unreal Engine 5.5.4 | x64 | |
| Mafia: Definitive Edition | ✅ Works (tested on the GOG version) | Fusion | x64 | Install next to `mafiadefinitiveedition.exe` in the game's main folder. Gyro on foot; off while driving. |
| Mafia II: Definitive Edition | ✅ Works (tested on the Steam version and GOG) | Illusion | x64 | Install in `pc`, next to `Mafia II Definitive Edition.exe`. Gyro on foot and in cover; off in cars. |
| Marvel's Guardians of the Galaxy | ✅ Works (tested on the Epic version) | Dawn | x64 | Install in `retail`, next to `gotg.exe`. Needs renaming `msvcp140.dll` to `msvcp140.dll.bak`|
| Marvel's Spider-Man Remastered | ✅ Works (tested on the Steam version) | Insomniac | x64 | Install next to `Spider-Man.exe` in the game's main folder. Only the latest game version is supported. |
| Marvel's Spider-Man: Miles Morales | ✅ Works (tested on the Steam version) | Insomniac | x64 | Install next to `MilesMorales.exe` in the game's main folder. Only the latest game version is supported. |
| Mass Effect (Legendary Edition) | ✅ Works (tested on the Steam version) | Unreal Engine 3 | x64 | Install in `Game\ME1\Binaries\Win64`. |
| Mass Effect 2 (Legendary Edition) | ✅ Works (tested on the Steam version) | Unreal Engine 3 | x64 | Install in `Game\ME2\Binaries\Win64`. |
| Mass Effect 3 (Legendary Edition) | ✅ Works (tested on the Steam version) | Unreal Engine 3 | x64 | Install in `Game\ME3\Binaries\Win64`. |
| Mass Effect: Andromeda | ✅ Works | Frostbite 3 | x64 | |
| Max Payne 3 | ✅ Works | RAGE | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install next to `MaxPayne3.exe` in the game's main folder. Story and Arcade only: never play multiplayer with it. The game's aim assist is turned off. Keep zoom compensation on: without it, the gyro doesn't slow down in scopes. |
| Metal Eden | ✅ Works | Unreal Engine 5 | x64 | Install next to the game's `*-Win64-Shipping.exe`, in its `Binaries\Win64` folder. |
| Metal Gear Solid 4: Guns of the Patriots (Master Collection) | ✅ Works | Own engine (Konami) | x64 | In the `MGS4` folder, next to `mgs4.exe`. MGSPatriotFix's ASI loader holds `winmm.dll` there, and a `version.dll` beside the exe never loads: rename Gyro4All's `winmm.dll` to `gyro4all.asi` (needs MGSPatriotFix or another [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)). The gyro turns the free camera, the over-the-shoulder aim (L2) and first person (L2 + Triangle); it waits in the pause menu and in cutscenes. |
| Metal: Hellsinger | ✅ Works | Unity | x64 | Install next to `Metal.exe` in the game's main folder. |
| Metro 2033 Redux | ✅ Works (tested on the Steam version) | 4A Engine | x64 | Install next to `metro.exe` in the game's main folder. |
| Metro Exodus Enhanced Edition | ✅ Works (tested on the Steam version) | 4A Engine | x64 | Install next to `MetroExodus.exe` in the game's main folder. |
| Metro: Last Light Redux | ✅ Works (tested on the Epic Games Store version) | 4A Engine | x64 | Install next to `metro.exe` in the game's main folder. |
| MOLDRISE | ✅ Works (tested on the Steam version) | Godot 4 | x64 | Install next to `MOLDRISE.exe` in the game's main folder. Needs the profile provided. |
| MOUSE: P.I. For Hire | ✅ Works | Unity 6 (Mono) | x64 | Install next to `MOUSE.exe` in the game's main folder. Gyro off in menus, dialogue and cutscenes; not in the boss cannon sequence. |
| Mortal Shell | ✅ Works | Unreal Engine 4.25.0 | x64 | `F10` panel works (DX11). The game's own PlayStation support only knows the DualShock 4: its profile makes Gyro4All show your DualSense (USB or Bluetooth) to it as one, with PlayStation icons, rumble and light bar. |
| Mortal Shell II | ✅ Works (tested on the demo) | Unreal Engine 5 | x64 | Install in `MortalShell2\Binaries\Win64`, next to `MortalShell2-Win64-Shipping.exe`. |
| Mullet Mad Jack | ✅ Works (tested on the GOG and Steam versions) | Unity (Mono on GOG, IL2CPP on Steam) | x64 | Install next to `Mullet Mad Jack.exe` in the game's main folder. Needs the profile provided. |
| Neon White | ✅ Works | Unity (Mono) | x64 | Install next to `Neon White.exe` in the game's main folder.|
| NieR:Automata | ✅ Works | PlatinumGames engine | x64 | Install next to `NieRAutomata.exe` in the game's main folder. Set the game's camera **Pursuit Speed** to the maximum, otherwise the camera's smoothing makes the gyro feel laggy. Gyro off in some camera modes (mostly 2D sections). |
| NieR Replicant ver.1.22474487139 | ✅ Works (tested on the Steam version) | Toylogic | x64 | Install next to `NieR Replicant ver.1.22474487139.exe` in the game's main folder. |
| No Man's Sky | ✅ Works (tested on Steam build 27085133, exe 187408) | No Man's Sky | x64 | Install in `Binaries` next to `NMS.exe`. Gyro controls both on-foot views, starship cockpit look, and exterior and cockpit exocraft cameras. Use the left stick for starship steering. The exterior starship view has no gyro control. Open the panel with `F10` or, with the gamepad shortcut enabled, Start + Back on the game's Steam Input layout. |
| Onimusha: Way of the Sword | ✅ Works (tested on the demo) | RE Engine | x64 | Install next to the game's exe in its main folder. The gyro turns off during lock-on. Needs REFramework installed.|
| Out of sight | ✅ Works | Unreal Engine 5.5.4 | x64 | |
| Firewatch | ✅ Works | Unity (Mono) | x64 | Install next to `Firewatch.exe` in the game's main folder. |
| Outer Wilds | ✅ Works (tested on the Steam version) | Unity 2019 (Mono) | x64 | Install next to `OuterWilds.exe` in the game's main folder. Gyro off at the ship's flight console (the right stick turns the ship there); ship free look not covered. |
| The Outer Worlds: Spacer's Choice Edition | ✅ Works | Unreal Engine 4.27.2 | x64 | Native DualSense support: Gyro4All leaves the controller to the game. |
| Pacific Drive | ✅ Works | Unreal Engine 4.27 | x64 | Gyro on foot **and** in the car. |
| Palworld | ✅ Works (tested on the Steam version) | Unreal Engine 5 | x64 | Install in `Pal\Binaries\Win64`, next to `Palworld-Win64-Shipping.exe`. |
| PAYDAY 3 | ✅ Works | Unreal Engine 5.5.4 | x64 | ✅⚠️ **Always-online co-op game: use at your own risk**, in private or solo lobbies only. Its profile lets the gyro follow the camera during actions that take it over. |
| The Planet Crafter | ✅ Works (tested on the demo) | Unity (Mono) | x64 | Install next to `Planet Crafter.exe` in the game's main folder. |
| POSTAL 2 | ✅ Works (tested on the 2014 build) | Unreal Engine 2 | x86 | 32-bit: use the **x86** release. Install in `System`, next to `Postal2.exe`. The F10 panel needs the OpenGL renderer: set `RenderDevice=OpenGLDrv.OpenGLRenderDevice` in `System\Postal2.ini`; the default Direct3D 8 renderer has no panel. |
| PowerWash Simulator | ✅ Works | Unity (IL2CPP) | x64 | Install next to `PowerWashSimulator.exe` in the game's main folder. |
| PowerWash Simulator 2 | ✅ Works | Unity (IL2CPP) | x64 | Install next to `PowerWashSimulator 2.exe` in the game's main folder. |
| Pragmata | ✅ Works, **with [REFramework](https://github.com/praydog/REFramework)** | RE Engine | x64 | Install next to `PRAGMATA.exe` in the game's main folder, **together with a recent REFramework**: the game has Capcom's anti-tamper, which crashes the game about 30 s after start without it (an older REFramework build crashed it too). **Turn off the game's own gyro option** (it works while aiming with L2): Gyro4All's gyro also works while aiming, and the two would add up. |
| Queen's Domain | ✅ Works | Unreal Engine | x64 | Install next to the game's `*-Win64-Shipping.exe`, in its `Binaries\Win64` folder. |
| RAGE (2011) | ✅ Works (tested on the Steam version) | id Tech 5 | x64 | Install next to `Rage64.exe` in the game's main folder. 64-bit only (`Rage.exe` not supported). Gyro off in vehicles. |
| Ratchet & Clank: Rift Apart | ✅ Works (tested on the Steam version) | Insomniac | x64 | Install next to `RiftApart.exe` in the game's main folder as `version.dll` (rename `winmm.dll`).|
| Red Dead Redemption | ✅ Works (tested on the Epic version) | RAGE | x64 | Set `targeting mode` to 'Expert', `Auto-center` OFF.  Install next to `RDR.exe` in the game's main folder.|
| Red Dead Redemption 2 | ✅ Works (tested on the Rockstar launcher version / Steam) | RAGE | x64 |  Install next to `RDR2.exe` in the game's main folder. Story mode only: never play Red Dead Online with it. Binoculars turn through the right stick (less precise). |
| Remnant 2 | ✅ Works | Unreal Engine 5 | x64 | Needs the profile provided |
| Remnant: From the Ashes | ✅ Works (tested on the Steam version) | Unreal Engine 4 | x64 | Needs the profile provided |
| Resident Evil 2 (remake) | ✅ Works (tested on the Game Pass & Steam versions) | RE Engine | x64 | Install next to `re2.exe` in the game's main folder **as `version.dll`** (rename `winmm.dll`): this version never loads a `winmm.dll` from its folder. Gyro in free look and while aiming; off in the inventory, the pause menu, cutscenes and fixed or puzzle cameras. REFramework is not needed. The game reads the DualSense through DirectInput; Gyro4All can't show a controller as an Xbox one in this version. |
| Resident Evil 3 (remake) | ✅ Works (tested on the Game Pass version) | RE Engine | x64 | Install next to `re3.exe` in the game's main folder **as `version.dll`** (rename `winmm.dll`), as for RE2. Gyro in free look and while aiming; off in the inventory, the pause menu, cutscenes and fixed cameras. REFramework is not needed. The game reads the DualSense through DirectInput; Gyro4All can't show a controller as an Xbox one in this version. |
| Resident Evil 4 (remake) | ✅ Works | RE Engine | x64 | Install next to `re4.exe` in the game's main folder. Gyro with the player's own camera (on foot and the boat); other cameras (inventory, merchant, cutscenes) are left to the game. Tested with REFramework installed (not known to be needed). |
| Resident Evil 5 | ✅ Works (tested on the Steam version) | MT Framework | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install next to `re5dx9.exe` in the game's main folder. **Gyro only while aiming** to avoid game breaking scenarios. In split screen only the player on the gyro controller gets it. |
| Resident Evil 6 | ✅ Works (tested on the Steam version) | MT Framework | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install next to `BH6.exe` in the game's main folder. **Gyro only while aiming** to avoid game breaking scenarios and the helicopter. Split screen not tested. |
| Resident Evil 7 biohazard | ✅ Works | RE Engine | x64 | Install next to `re7.exe` in the game's main folder. Gyro in free look; off in cutscenes and scripted camera moments. Tested with Steam Input off. |
| Resident Evil 8 Village | ✅ Works | RE Engine | x64 | Install next to `re8.exe` in the game's main folder. Gyro in free look; off in the pause menu, the inventory, cutscenes and scripted camera moments. Tested with REFramework installed (not known to be needed). The third-person mode (Gold Edition) is not supported yet. |
| Resident Evil 9 Requiem | ✅ Works, **with [REFramework](https://github.com/praydog/REFramework)** | RE Engine | x64 | Install next to `re9.exe` in the game's main folder, **together with REFramework**: the game has Capcom's anti-tamper, which crashes the game when a mod changes it. Gyro in first and third person and while aiming (scopes, laser sights), with zoom compensation. Turn the game's own gyro option off, or aiming turns twice. |
| Returnal | ✅ Works | Unreal Engine 4.25.1 | x64 | Tip: in the settings panel, set the gyro to work only while L2/R2 is held. |
| Rise of the Tomb Raider | ✅ Works (tested on the Epic version) | Foundation | x64 | Install next to `ROTTR.exe` in the game's main folder. Rename `msvcp140.dll` to disable it |
| Risen | ✅ Works (Steam version, 2023 64-bit release) | Genome | x64 | Install in `bin`, next to `Risen.exe`, renamed to `version.dll` (tested that way). Tested with Steam Input off: Gyro4All then would show a DualSense to the game as an Xbox controller. Gyro in third person and with weapons drawn (own *Ranged weapon* view in the panel while the bow or crossbow is out, and *Magic*, which follows it, while a spell is out: for gyro only then, set *Default*'s Activation Mode to Off and *Ranged weapon*'s to Always on); off in the menu (inventory, map, log, character), dialogs, trading, looting, the pause menu and loading screens. The original 32-bit release can't load Gyro4All. |
| Risen 3: Titan Lords | ✅ Works (tested on the Steam version, 64-bit Enhanced Edition) | Genome | x64 | Install in `system`, next to `Risen3.exe`, renamed to `version.dll` (tested that way; the default `winmm.dll` should load too, untested). Turn the gamepad on in the game's options. Gyro in third person and while aiming ranged weapons (own *Ranged aim* view in the panel); |
| Risk of Rain 2 | ✅ Works | Unity (Mono) | x64 | Install next to `Risk of Rain 2.exe`. |
| Robocop: Rogue city | ✅ Works | Unreal Engine 5.2.0 | x64 | |
| Roboquest | ✅ Works (tested on the demo) | Unreal Engine 4 | x64 | Install next to `RoboQuest-Win64-Shipping.exe`, in the game's `Binaries\Win64` folder. Needs the profile provided. |
| Routine | ✅ Works | Unreal Engine | x64 | Install in `Routine\Binaries\Win64`, next to `Routine-Win64-Shipping.exe`. Needs the profile provided. |
| SCRAPSCRAP | ✅ Works (tested on Steam build 27323992) | Unity 6 (IL2CPP) | x64 | Install next to `scrapscrap.exe` in the game's main folder. Needs the included profile. Both gyro axes were verified in solo first-person gameplay. |
| Severed Steel | ✅ Works (tested on the demo) | Unreal Engine 4 | x64 | DX11: the `F10` panel isn't verified in this game yet. Rename `MSVCP140.dll` and `MSVCP140_2.dll` in its `Binaries\Win64` folder (e.g. to `.bak`): it ships an old VC++ runtime that GyroLib can't use. Until you do, Gyro4All leaves the gyro off and tells you so on screen. |
| Shadow of the Tomb Raider | ✅ Works (tested on the Epic version) | Foundation | x64 | Install next to `SOTTR.exe` in the game's main folder. Rename `msvcp140.dll` to disable it |
| Silent Hill 2 (remake) | ✅ Works (tested on the Steam version) | Unreal Engine 5 | x64 | Install in `SHProto\Binaries\Win64`. Needs the custom profile in `Gyro4All\profiles` dir |
| Star Wars Jedi: Fallen Order | ✅ Works | Unreal Engine 4 | x64 | |
| Stellar Blade | ✅ Works | Unreal Engine 4 | x64 | Install next to the `*-shipping.exe` |
| Subnautica | ✅ Works | Unity (Mono) | x64 | Install next to `Subnautica.exe` in the game's main folder. |
| Sunset Overdrive | ✅ Works (tested on the Steam version) | Insomniac | x64 | Install next to `Sunset.exe` in the game's main folder. |
| Tainted Grail: The Fall of Avalon | ✅ Works (tested on the Steam version) | Unity 6 (Mono) | x64 | Install next to `Fall of Avalon.exe` in the game's main folder. Needs the profile provided. Set the game's **Aim assist** to Low or Off: on High it holds the view on enemies against the gyro. Gyro off on a mount; third person not tested. |
| Terminator: resistance | ✅ Works | Unreal Engine 4 | x64 | DX11: the `F10` panel isn't verified in this game yet |
| The Evil Within | ✅ Works (tested on the Epic version) | id Tech 5 | x64 | Install next to `EvilWithin.exe` in the game's main folder. Rename `msvcp140.dll`. |
| The Evil Within 2 | ✅ Works (tested on the Epic version) | id Tech 5 | x64 | Install next to `TEW2.exe` in the game's main folder. Rename `msvcp140.dll`. |
| Titanfall 2 | ✅ Works (tested on the EA app and Steam versions) | Source (Respawn) | x64 | EA app version: install in `bin\x64_retail`, **not** next to `Titanfall2.exe` (it never loads a `winmm.dll` from the main folder). Steam version: install next to `Titanfall2.exe` in the game's main folder (Steam's overlay, loaded even when it's turned off, takes Windows' own `winmm.dll` before the game would load the one in `bin\x64_retail`). If Gyro4All fails to load, close the game, go to **EA app → Settings → Application → In-game overlay → Turn it off** | 
| Tomb Raider (2013) | ✅ Works (tested on the GOG version) | Foundation | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Needs win32 [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader): Next to `TombRaider.exe`: the ASI Loader's DLL named `xinput9_1_0.dll`, Gyro4All's `winmm.dll` renamed to `gyro4all.asi`. |
| UNCHARTED: Legacy of Thieves Collection | ✅ Works (tested on the Steam version) | Naughty Dog | x64 | Install next to `u4.exe` and `tll.exe`. Gyro off in vehicles. |
| Valor Mortis | ✅ Works | Unreal Engine 5.7.3 | x64 | |
| Valheim | ✅ Works (tested on the Steam version) | Unity (Mono) | x64 | Install next to `valheim.exe` in the game's main folder. Needs the profile provided. |
| Vanquish | ✅ Works | PlatinumGames engine | x86 | 32-bit: use the **x86** release (`Gyro4All-v<version>-x86.zip`). Install next to `Vanquish.exe` in the game's main folder. Gyro on foot, aiming, in cover and on mounted turrets, with zoom compensation. Other game builds than the tested one get the gyro as right-stick input only. |
| Viewfinder | ✅ Works (tested on the Epic version) | Unity (IL2CPP) | x64 | Install next to `Viewfinder.exe` in the game's main folder. |
| Visage | ✅ Works | Unreal Engine 4.24.3 | x64 | DX11: the `F10` panel isn't verified in this game yet (or change settings in `gyrolib.ini`). |
| Warhammer 40,000: Boltgun II | ✅ Works | Unreal Engine 5 | x64 | Install next to the game's `*-Win64-Shipping.exe`, in its `Binaries\Win64` folder. |
| Warhammer 40,000: Space Marine 2 | ✅⚠️ Solo / private lobbies only, **with EasyAntiCheat disabled** (tested on the Steam version) | Swarm Engine | x64 | Install in `client_pc\root\bin\pc`, next to `Warhammer 40000 Space Marine 2 - Retail.exe`. Rename `msvcp140.dll` in that folder (e.g. to `.bak` incompatible VC++ old runtime shipped). |
| Witchfire | ✅ Works (tested on the Steam version) | Unreal Engine 4.27 | x64 | Install in `Witchfire\Binaries\Win64`, next to `Witchfire-Win64-Shipping.exe`. |
| Wolfenstein II: The New Colossus | ✅ Works (tested on the Game Pass / Microsoft Store version) | id Tech 6.5 | x64 | Install next to `NewColossus_x64vk.exe`  | 
| Wolfenstein: The New Order | ✅ Works (tested on the Game Pass / Microsoft Store and GOG versions) | id Tech 5 | x64 | Install next to `WolfNewOrder_x64.exe` in the game's main folder |
| Zombie Army 4: Dead War | ✅ Works (tested on the Epic version) | Asura | x64 | Install in `bin`, next to `ZA4_vulkan.exe` and `ZA4_dx12.exe`. Denuvo: if the game shows error `88500006` after installing or updating Gyro4All, wait 24 hours. Single-player only: never play online co-op with it. |

## Games and engines to be tested next

Games requested in [open requests](https://github.com/gfgerard/Gyro4All/issues) will be addressed next.
