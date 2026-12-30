# Overcooked! 2 controller patch for macOS

[![Latest release](https://img.shields.io/github/v/release/Moiralex/overcooked2_macos_controller_patch)](https://github.com/Moiralex/overcooked2_macos_controller_patch/releases/latest)
[![DMG downloads](https://img.shields.io/github/downloads/Moiralex/overcooked2_macos_controller_patch/OvercookedControllerSetup.dmg?displayAssetName=false)](https://github.com/Moiralex/overcooked2_macos_controller_patch/releases)

This patch adds support for up to four USB or Bluetooth gamepads in the
Steam version of Overcooked! 2. It addresses two problems in local multiplayer:
controllers the game fails to recognize, and missed button presses or movement
that stops while a stick is still held.

[**Download the universal macOS installer**](https://github.com/Moiralex/overcooked2_macos_controller_patch/releases/latest/download/OvercookedControllerSetup.dmg)

## Compatibility

The universal installer targets Intel and Apple Silicon Macs running macOS
13 Ventura or later. On Apple Silicon, the Steam version of Overcooked! 2
requires Rosetta.

**Tested on macOS 26.7.3 on Apple Silicon.** Earlier macOS versions back to
Ventura should work, but have not been tested. Testing on Intel hardware is
also pending.

Steam Input is optional. The following controllers have built-in profiles
and have been tested together in four-player gameplay.

| Controller | Connection |
| --- | --- |
| Xbox 360 | USB |
| DualShock 4 | Bluetooth |
| PlayStation 3 controller | USB |
| 2In1 USB Joystick / Piranha xtreme | USB |

## Installation

Open `OvercookedControllerSetup.dmg`, drag **Overcooked Controller Setup**
into **Applications**, then eject the disk image. The app includes its own
runtime. No development tools are required.

The app is locally signed and has not been notarized by Apple. macOS may
block it on first launch. If you prefer to build it yourself, follow the
[build instructions](#build-from-source).

1. Quit Overcooked! 2 and open **Overcooked Controller Setup**.
2. The app looks for the game in the default Steam library. To select a
   different installation, open **Game Location** → **Choose Location…**
   and select `Overcooked2.app`.
3. Click **Patch game**. If the app detects an earlier patch, click
   **Upgrade patch**.
4. Connect your controllers and launch Overcooked! 2 from Steam.

You can close the setup app. The patch stays installed between launches.
If a Steam update replaces it, reopen the setup app and refresh the game
status to check whether you can reapply it.

## Controller settings

Open **Controllers** and select a connected gamepad. To calibrate the sticks,
release them and click **Capture neutral position**. Use the live preview to
check the dead zone and axis directions. You can also remap buttons.

For gamepads without a built-in profile, use **Learn** to assign buttons or
**Import SDL mapping** to load a compatible entry from a local
`gamecontrollerdb.txt` file. Some devices may require additional support.

Click **Save profile** and restart the game. Controllers with the same vendor
and product IDs share a profile.

## Troubleshooting

If a controller is missing, try disabling Steam Input for Overcooked! 2.

To investigate missed inputs, quit the game, enable **Input diagnostics**
and click **Apply changes**. Launch the game, reproduce the problem and
search `~/Library/Logs/Unity/Player.log` for `[OC2Native]`. Diagnostics are
off by default.

## Uninstall

Quit the game, open **Overcooked Controller Setup** and click **Restore
original…**. Confirm to restore the original game assembly and remove the
input library. Saved controller profiles are retained.

Restore the game before moving it to another folder. The patch records the
full path to the input library.

## How it works

The installer locates the game's controller detection and input methods in
`Assembly-CSharp.dll`. It checks their signatures and instructions before
redirecting them to a small input library. If it cannot identify the methods
unambiguously, installation stops. A separate backup of the original assembly
is kept for each game build.

During play, the library reads each physical controller directly from macOS,
ignores duplicate virtual devices and translates the controls into the Xbox
360 layout the game understands. It records each controller's stick and
button states once per game input update. This keeps repeated reads consistent
and lets the game register brief taps between updates.

## Build from source

The command-line patcher requires Python 3.9 or later and Apple's Command
Line Tools. To build the app, install `uv` with `brew install uv`. The build
uses it to obtain a portable Python 3.12 runtime. Users of the packaged app
don't need to install Python.

Run these commands from the repository root to build for your Mac.

```sh
./package.sh
open "build/Overcooked Controller Setup.app"
```

To run the tests, quit the game and run `python3 patch.py build` to create
a separate test copy on APFS, then run `./test.sh`.

## Publishing a release

Merge changes into `release` and push the branch. GitHub Actions builds and
checks one universal disk image on each push. Once the build passes, tag the
tested commit with a new version such as `v1.0.1` and push the tag.

```sh
git switch release
git push -u origin release
git tag -a v1.0.1 -m "Overcooked Controller Setup 1.0.1"
git push origin v1.0.1
```

The [release workflow](.github/workflows/release.yml) attaches the DMG and
its SHA-256 checksum to the GitHub release. To build locally without publishing,
run `./release.sh v1.0.1`. The script uses `uv` to download both Python
architectures and writes the DMG and checksum to `build/`.

## License

The controller patch is available under the [MIT License](LICENSE).
