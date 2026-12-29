# Overcooked! 2 controller setup for macOS

Use up to four physical gamepads with the Steam version of Overcooked! 2.
The patch reads USB and Bluetooth input directly from macOS. Steam Input
is optional.

## Setup

The packaged app targets Apple Silicon Macs running macOS 26 with Rosetta
for the Intel version of the game. If you cloned this repository, first
[build the app](#build-from-source).

1. Quit Overcooked! 2 and open `build/Overcooked Controller Setup.app`.
2. If the game isn't detected, open **Game Location** → **Choose Location…**
   and select `Overcooked2.app` in your Steam library.
3. Click **Patch game** or **Upgrade patch** if an earlier patch is installed.
4. Connect your controllers and launch the game from Steam. You can close
   the setup app. The patch stays installed between launches.

**To uninstall**, quit the game, click **Restore original…** and confirm.
This restores the original game files and keeps your controller profiles.
Restore before moving the game because the patch stores the library's full
path. If a Steam update replaces the patch, reopen the app and refresh
the game status.

## Controllers

Built-in profiles cover Xbox 360 (USB), DualShock 4 (Bluetooth), PlayStation 3
(USB) and 2In1 USB Joystick / Piranha xtreme (USB).

For calibration or remapping, open **Controllers** and select a gamepad.
Release the sticks, click **Capture neutral position**, then adjust the dead
zone, axis direction or buttons. For other gamepads, use **Learn** or import
a local SDL `gamecontrollerdb.txt` mapping. Click **Save profile** and restart
the game. Controllers with the same vendor and product IDs share a profile.

If a controller is missing, try disabling Steam Input for Overcooked! 2.
**Input diagnostics** is off by default. To collect logs, enable it, click
**Apply changes** and launch the game. Search `~/Library/Logs/Unity/Player.log`
for `[OC2Native]`.

## How it works

- **SwiftUI** detects the installation state and provides the patch, restore
  and controller configuration screens.
- **Python** finds the InControl methods in `Assembly-CSharp.dll` by name
  and signature, checks their bytecode and redirects input to a native
  library. It saves a verified backup for each game build and stops if the
  expected methods are missing or ambiguous.
- **C** reads physical gamepads through macOS IOHID, filters out virtual
  duplicates and maps inputs to the game's Xbox 360 layout. Each controller
  gets its own snapshot per update so repeated reads agree.

## Build from source

Install Apple's Command Line Tools and Homebrew Python 3.11. From the
repository root, run

```sh
./package.sh
open "build/Overcooked Controller Setup.app"
```

The app bundles Python and the native library. To run the regression and
integration tests, quit the game and run `python3 patch.py build` to create
a separate APFS test copy, then run `./test.sh`.
