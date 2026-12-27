# Overcooked! 2 native input experiment

Standalone macOS patch for a single verified Steam x86_64 build. Requires
Python 3.9+, Apple command line tools, Steam and the original game
or its original Assembly-CSharp.dll.bak. The old patcher is independent.

## Direct physical mode (v6)

Connect the controllers before launch, close the game and run `Direct.command`.
This installs the physical reader and launches through Steam. It stays installed.
The patch supports up to four physical devices with these names and IDs.

| Model | Connection | Vendor and product | In-game join |
|---|---|---|---|
| Xbox 360 | USB | 045e:028e | A |
| DualShock 4 | Bluetooth | 054c:05c4 | Cross |
| PLAYSTATION(R)3 Controller | USB | 054c:0268 | Cross |
| 2In1 USB Joystick / Piranha xtreme | USB | 0e8f:0003 | Button 3 |

The two USB joysticks use a different HID device class from the original pair.
The PS3 parser uses the [SDL PS3 HID report layout](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_ps3.c).
The 2In1 layout uses the Piranha mapping recorded by Steam on this Mac.
Both new models have been tested with simulated inputs only.

The reader filters
out virtual pads and translates physical controls to the Xbox 360 Mac profile.
Steam Input remapping does not apply to direct mode.

Check ~/Library/Logs/Unity/Player.log for `v6 physical`, `HID open 0x0`,
the connected model names and nonzero physical slot assignments. A persistent slot 0
means no physical device was paired. If Steam is holding a device, try disabling
Steam Input just for Overcooked! 2 and relaunching with the controllers connected.
Re-enable it when returning to the virtual mode. No Steam settings are changed
by the scripts. Use `Launch.command` to return to v3 or `Restore.command` for stock.

To upgrade from v4 or v5, run `Direct.command` again with the game closed.
The Xbox stick Y axes now use the sign expected by the Mac profile.
For DualShock 4, look for `DS4 raw report=0x11` (enhanced Bluetooth) or
`DS4 raw report=0x1` (standard) and a nonzero `rawPackets` count. The raw
reader replaces stale generic HID values once a valid packet arrives.
The Bluetooth layout was checked against the
[SDL PS4 HID driver](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_ps4.c).

## Steam virtual mode (v3)

Close the game, enable Steam Input for Overcooked! 2 and double-click
`Launch.command` once. It installs the native patch and starts the game
through Steam. `TestInSteam.command` does the same thing. Both leave the patch
installed, even if the launch fails. You can close Terminal and use Steam Play
on future launches. Steam updates or verifying game files can overwrite it.
To install without launching, run `python3 patch.py install`.

## Restore the original Steam game

Quit Overcooked. Double-click `Restore.command` or run `python3 patch.py restore`.
This targets the Steam installation and verifies the stock DLL against the
original SHA-256 in assembly.py. It removes the native plugin installed by this
tool and retains the original backup. The original game may list Steam pads
as unknown again. The test copy under build/ is separate.

## Try it without changing Steam files

1. Run `python3 patch.py build` from this folder. This creates a separate
   app using macOS copy-on-write cloning on APFS. Keep the copy in place
   because its DLL references an absolute library path.
2. Run `sh test.sh` for native routing tests and the bundled Mono integration
   tests. Simulated readings do not verify real HID access.
3. With Steam running and the original game closed, double-click
   `LaunchCopy.command`. Leave Terminal open. Check build/Player.log and
   build/launch.log for startup errors and lines containing [OC2Native].
   A normal Steam Play launch targets the installed game instead. Steam
   may apply different controller settings to a separately launched copy.
4. Verify that each expected GamePad has an X and Y axis and its own Unity
   assignment. Test one pad first, then two, holding one stick steady while
   the other pad stays idle. Repeat with the controllers reversed.

The test copy shares game preferences and saves with the installed game.
To revert the test copy itself, run
`python3 patch.py restore --app build/Overcooked2.app`.

## Installation details

With the game closed, `python3 patch.py install` builds directly from the
verified stock DLL and installs the native plugin. Use `python3 patch.py status`
to check the installed mode. The restore command always returns to stock.
Use `--app /path/to/Overcooked2.app` for a non-default Steam library.
Restore before moving the game or changing versions.

## How it works

Both modes add a managed bridge and hook four InControl methods and observe chef movement.
In virtual mode DetectJoystickDevice accepts Microsoft GamePad-1 through -4 and records
the actual Steam suffix for each Unity ID. Physical joystick duplicates
are skipped. Unity's keyboard path is separate. UnityAnalogSource.GetValue
and UnityButtonSource.GetState ask a native x86_64 plugin for the matching
input. It listens for virtual HID gamepads on the main run loop and caches
each device independently. UnityInputDevice.Update refreshes both sticks
from macOS once per input update. All directional reads share that snapshot.
A failed read retains the last event. Missing devices or unsupported controls use
the original Unity read. An HID open error means native polling is unavailable.
The Steam Xbox HID descriptor on this Mac defines the button translation.
Other layouts and hot-plug behavior still need live testing.

Only the original build fingerprint is accepted as patch input. Binary offsets
and metadata tokens are specific to it. Do not change the hash to force another
build. Generated libraries, managed assemblies and game assets stay out of Git.

## Diagnosing a stop while holding right

Hold both sticks right in a clear lane and keep holding for three seconds
after a stop. The Steam launch writes per-second summaries in Unity's
Player.log. Search for [OC2Native]. The pad lines count updates with raw X
above 0.7, center readings, corrections relative to events, and failed polls.
The chef lines count movement steps at the entrance to Update_MovementSuppression,
including the incoming X/Z and the suppression flag from the previous step.
Chef identifiers are instance hashes, not pad numbers. Compare proportions
within each line, since movement steps and device ticks can run at different
rates. A held input at both stages points to later movement or physics logic.

## Updating from the first native version

Quit the game and run `Launch.command` again after updating the patcher.
Steam Play keeps using the previously installed build. Check for
`Verified native v3 Steam virtual patch` in Terminal and
`[OC2Native] v3 stick and button snapshots enabled` in Unity's Player.log.
The reader polls button states once per update and also retains a press that
begins and ends between updates for a single tick. The per-pad summaries
include press counts, short taps and button corrections from polling.

## Next session — four-player test

The Xbox 360 and DualShock 4 worked together in live gameplay on v5
(`96c5474`). The v6 four-controller simulation passed. The PS3 and 2In1
USB mappings still need a live test.

1. Connect all four pads, quit Overcooked and run `./Direct.command`.
   Confirm Terminal says `Verified native v6 direct physical patch`.
2. Join one pad at a time using the buttons above. Check that each controls
   one chef. Test up and down, pickup, chop and dash individually.
3. Move all four at once. If a chef stops unexpectedly, keep holding the
   direction for five seconds. Note the controller and approximate time.
4. Before relaunching, inspect `[OC2Native]` lines in
   `~/Library/Logs/Unity/Player.log` for model names, four distinct slot
   assignments, button presses and the movement counters described above.

## Future work — reusable Mono patching

After the four-player test, explore discovering InControl methods by type,
name and signature instead of fixed offsets. Validate the original method
bodies before modifying them and refuse ambiguous matches. Keep the HID
reader independent of game-specific patches. Use this verified build as
the first regression fixture, then test other Mono builds individually.
