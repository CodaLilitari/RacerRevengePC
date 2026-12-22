# Racer Revenge PC

A native Windows PC port of *Star Wars: Racer Revenge*, reconstructed from the PlayStation 2 game. The project uses your original disc data for its courses, pods, menus, and audio.

## Install 0.9.3 on Windows x64

Use a graphics driver that provides desktop OpenGL 4.0 or newer. Stock courses such as the Mos Espa Open use its multisample rendering features.

1. Download **RacerRevengePC-0.9.3-Windows-x64.zip** from the [0.9.3 release](https://github.com/GTTeancum/RacerRevengePC/releases/tag/v0.9.3). Extract the ZIP into a fresh folder and open **RacerRevengeLauncher.exe**.
2. Select your *Racer Revenge* PS2 disc. Use **Image…** for an ISO, raw BIN, single-data-track CUE, self-contained CD/DVD CHD, or a ZIP or 7z containing one disc. Keep a BIN/CUE pair together and select the CUE. Use **Folder…** for an extracted disc root. The readers are bundled and work offline.
3. Choose **stock** by leaving **Include Arcade + Nintendo 64 content** unchecked. For the **full installation**, check it and supply both your Racer Arcade chip-set ZIP (`swracer.zip`) and your USA Episode I Racer ROM (`.z64`, `.v64`, or `.n64`). The full installation adds two Arcade courses, six Arcade pilots, and eight N64 courses. Development builds after 0.9.3 add all four Arcade race courses, including Bantha Tracks and Boonta Eve Classic on Tatooine. Setup verifies both dumps and converts them locally with the bundled offline tools.
4. Choose a **new** installation folder outside the extracted disc folder and click **Install**. ROM conversion can take several minutes. After setup, choose your video and control settings and click **Play**.

**Pugwis** is ready to select on the rider screen after either installation. Setup also keeps an editable copy in `Templates/demolition-pugwis`.

Version 0.9.3 keeps career progress, in-game settings and DLC progress in **Saves** beside the game executable. On its first run in a folder without **Saves**, it copies existing 0.9.2 saves from `%LOCALAPPDATA%\RacerRevengePC\Saves`. Copy the whole **Saves** folder when moving your installation.

You can launch **RacerRevengePC.exe** directly after setup. Open the installed launcher to change settings. Saved changes take effect the next time the game starts. To change which ROMs you import, run a freshly extracted launcher and choose a new destination.

[Watch the 32-second release trailer](https://github.com/GTTeancum/RacerRevengePC/releases/download/v0.9.0/RacerRevengePC-0.9.0-Release-Trailer.mp4)

### Tested PS2 discs

Setup reads the PS2 boot configuration and checks the game's resource layout. Both the USA disc (`SLUS_202.68`) and the European PAL disc (`SLES_503.66`) have been tested from the launcher into Mos Espa. The PAL test also completed a one-lap race and returned to course selection. Other regional releases are unverified.

## The Mos Espa Open

![Mos Espa in 3440×1440 ultrawide, with rival pods on both sides of the starting straight](docs/screenshots/mos-espa-ultrawide.jpg)

At **3440×1440**, the race camera shows more track to either side while keeping the same vertical field of view. The lap display, minimap, and engine gauges follow the edges of the window.

| 16:9 gameplay at 3840×2160 | Course selection at 2560×1080 |
| --- | --- |
| [![A 4K race frame with the player's pod, opponents and race HUD](docs/screenshots/mos-espa-4k.jpg)](docs/screenshots/mos-espa-4k.jpg) | [![The original Mos Espa course-selection screen centered on an ultrawide display](docs/screenshots/course-select-ultrawide.jpg)](docs/screenshots/course-select-ultrawide.jpg) |

## Windows development build

The Mos Espa screenshots above were captured on November 24, 2026, from development build **cr-179**. The launcher started the game, which went through the original rider and course menus into a race. The game captured native frames at **3840×2160**, **2560×1080**, and **3440×1440**. The original menus retain their proportions on ultrawide displays.

## Launcher controls and video

![Launcher settings for input device, player presets, window size, widescreen and FXAA](docs/screenshots/launcher-settings.png)

In development build **cr-181**, choose a player and a preset under **Controller bindings** to change which physical button, trigger, or stick axis performs a race action. For example, Player 1 can use the left trigger for throttle while Player 2 uses the right bumper. The original in-game prompts still show the PS2 layout. **Keyboard bindings** has separate layouts for Standard driving and Twin engine driving.

**USB joysticks and split throttles (development build).** Open **USB joystick…** in the launcher, select your device, and use **Listen** to bind each control. For two engine levers, start both at idle, bind **Left engine lever** and **Right engine lever** one at a time, and choose a **Twin engine** scheme for that player. Bind Cross, Triangle, Start, and D-pad directions for the menus. Click **Use bindings**, then **Save settings**. A split throttle must expose both levers as independent axes on one USB device. Each configured device uses one available player slot. Existing gamepads get first choice of slots at startup unless you check **Use for Player 1 at startup** on a joystick.

| Keyboard bindings | Controller bindings |
| --- | --- |
| [![Standard keyboard layout waiting for a new throttle key](docs/screenshots/launcher-keyboard.png)](docs/screenshots/launcher-keyboard.png) | [![Controller editor with throttle assigned to the left trigger and steering to the right stick](docs/screenshots/launcher-controller.png)](docs/screenshots/launcher-controller.png) |

## Building from source

The Windows port and offline converter sources are included here. Supply original game data locally when building.

- [Windows x64 build guide](platform/windows/native/README-interactive50du.md)
- [Native build guide and dependencies](docs/interactive-build50dv.md)
- [Required local inputs and generated fixtures](docs/source-only-exclusions.md)
- [0.9.3 release notes and current build information](https://github.com/GTTeancum/RacerRevengePC/releases/tag/v0.9.3)
- [0.9.0 maintainer handoff and recovery instructions](docs/HANDOFF-20261124-release.md)

## License

Original RacerRevengePC project code, including the offline converters, is under the [MIT License](LICENSE). Third-party code remains under its own licenses and notices. The MIT license does not cover original game data, artwork, audio, trademarks, or other third-party assets.
