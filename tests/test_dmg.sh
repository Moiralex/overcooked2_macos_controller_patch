#!/bin/bash
# Exercise the published layout on a Mac with access to disk devices.
set -euo pipefail
cd "$(dirname "$0")/.."
(cd build && shasum -a 256 -c OvercookedControllerSetup.dmg.sha256)
work=$(mktemp -d "$PWD/build/mount.XXXXXX")
mount="$work/volume"
cleanup() {
    if [[ -d "$mount" ]]; then
        hdiutil detach "$mount" || return 1
    fi
    rm -rf "$work"
}
trap cleanup EXIT
hdiutil attach -nobrowse -readonly -mountpoint "$mount" build/OvercookedControllerSetup.dmg
test "$(readlink "$mount/Applications")" = /Applications
app="$work/Overcooked Controller Setup.app"
ditto "$mount/Overcooked Controller Setup.app" "$app"
codesign --verify --deep --strict "$app"
test "$(plutil -extract CFBundleShortVersionString raw "$app/Contents/Info.plist")" = "${1#v}"
python3 scripts/check_bundle.py "$app" x86_64 arm64
res="$app/Contents/Resources"
cmp LICENSE "$res/LICENSE.txt"
"$res/runtime/bin/python3" -BESs "$res/patch.pyc" --help >/dev/null
test -x "$app/Contents/MacOS/Setup"
test -f "$res/release/libOC2Native.dylib"
test -f "$res/debug/libOC2Native.dylib"
