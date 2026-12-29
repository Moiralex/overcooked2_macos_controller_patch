# Overcooked! 2 controller setup for macOS

## Install or restore

1. Quit Overcooked! 2 and open **build/Overcooked Controller Setup.app**.
   The local package targets Apple Silicon on macOS 26 with Rosetta for the
   x86_64 game. It includes its Python runtime and prebuilt input libraries.
2. Open **Game Location** to see the current path. **Choose Location…**
   selects a different Overcooked2.app.
   Use the refresh button after a Steam update.
3. The app always installs direct physical input. Choose
   **Patch game** on stock or **Upgrade patch** for a recognized earlier
   installation. A missing library offers **Repair patch**.
4. Connect up to four gamepads and launch normally from Steam. The patch
   stays installed until manually removed or overwritten by Steam.
5. To undo, quit the game, choose **Restore original** and confirm. This
   returns to the matching unmodified DLL and removes the managed plugin.
   Saved profiles and backups are retained. Restore before moving the game
   because Mono references the plugin by absolute path.

**Enable input diagnostics** defaults to off for a new patch or upgrade.
Change it on a patched game with **Apply changes**. When enabled, search
`~/Library/Logs/Unity/Player.log` for `[OC2Native]`. The pad summaries
report axis snapshots, polling failures, corrections and button presses.
Chef summaries show movement reaching the game and its suppression flag.
Turn diagnostics off and apply again after collecting logs.

## Controllers

| Model | Connection | Vendor and product | In-game join |
|---|---|---|---|
| Xbox 360 | USB | 045e:028e | A |
| DualShock 4 | Bluetooth | 054c:05c4 | Cross |
| PLAYSTATION(R)3 Controller | USB | 054c:0268 | Cross |
| 2In1 USB Joystick / Piranha xtreme | USB | 0e8f:0003 | Button 3 |

The two USB joysticks use a different HID device class from the original pair.
The PS3 parser uses the [SDL PS3 HID report layout](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_ps3.c).
The 2In1 layout uses the Piranha mapping recorded by Steam on this Mac.
All four models have been tested together in live gameplay.

The defaults remain active until you save overrides. In **Controllers**,
select a model, release the sticks and choose **Capture neutral position**.
Adjust dead zone and inversion while watching the axis previews. Remap
buttons by choosing an Xbox-equivalent source for each action. **Save
profile** writes to `~/Library/Application Support/OC2Native/profiles.plist`.
Restart the game to load changes. **Reset profile** deletes the override.
All devices sharing a vendor/product ID use the same profile.

For other HID gamepads, choose the stick usages, click **Learn** and press
each button, or enter its HID usage. Set the Unity device name if it
differs from the product string. **Import SDL mapping** accepts a local
`gamecontrollerdb.txt` entry for Mac OS X matching the vendor/product ID.
It maps full stick axes, numbered buttons and standard first-hat directions.
SDL numbering is approximated from sorted HID usages. Verify the result
before saving. Vendor protocols, unusual hats, split axes and devices
invisible to Unity may require additional code.

The patch reads physical controllers and ignores Steam virtual duplicates.
If Steam holds a controller, try disabling Steam Input for this game.

The home screen reads the banner and logo from the local Steam library
cache for game 728880. If unavailable, it displays a gradient and title.
No game artwork is included in the bundle.

## Compatibility and recovery

The writer reads PE sections and ECMA-335 metadata at runtime. It resolves
the InControl types, methods, signatures, field references and profile
literals, checks the expected input code, and appends the native bridge.
It redirects detection, axis reads, button reads and per-device updates.
The optional fifth hook observes movement only with diagnostics enabled.
A fingerprint check supports upgrading or restoring the previously installed
patch using its verified original backup.

Each new installation keeps the original in the Managed folder as
`oc2-original-<SHA256>.dll.bak`. The patched DLL records the matching hash,
mode and diagnostics flag. Restore verifies both the backup and regenerated
patch. A new Steam DLL is evaluated independently. Incompatible layouts,
ambiguous methods and altered backups stop installation. Compatibility
with every future build cannot be guaranteed. If the backup is missing,
use Steam’s game file verification to recover the distributed DLL.

## Development

The CLI requires Python 3.9+ and Apple command line tools. Run
`python3 patch.py install` to patch, `python3 patch.py restore` to revert
or `python3 patch.py launch` to patch and launch through Steam. Add
`--diagnostics` to opt in. Use `python3 patch.py inspect` for JSON status.
Select a different game location with `--app /path/to/Overcooked2.app`.

Build and test from this directory on the development Mac with the game
closed. The package script uses Homebrew Python 3.11. Override PY311 with
the framework’s Versions/3.11 directory if needed. The app is locally
signed and generated files are excluded from Git.

```sh
python3 patch.py build
./package.sh
./test.sh
```

The build command creates an APFS test copy under build/ on first use.
The package script produces `build/Overcooked Controller Setup.app`.
The test suite checks the installer, GUI, native library and controller
profiles. It patches and restores the separate copy, runs patched code in
the game’s Mono runtime and simulates all four physical models. The copy
ends up patched with logging off. It shares saves and preferences with
the Steam installation.

For a live regression, join each pad separately, check vertical direction,
pickup, chop and dash, then hold all four sticks simultaneously. Check for
freezes, lost presses and input crossing between players. Automated tests
cannot verify real Bluetooth or USB behavior.
