#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
app="$PWD/build/Overcooked2.app"
bundle="$PWD/build/v9/Overcooked Controller Setup.app"
res="$bundle/Contents/Resources"
dll="$app/Contents/Resources/Data/Managed/Assembly-CSharp.dll"
test ! -L "$app"
test -f "$dll.bak"
codesign --verify --deep --strict "$bundle"
backend() {
    "$res/runtime/bin/python3.11" -BESs "$res/patch.py" --app "$app" "$@"
}
check_title() {
    "$bundle/Contents/MacOS/Setup" --inspect "$app" | grep -F "$1"
}
backend restore
cmp "$dll" "$dll.bak"
check_title 'Original game'
backend install --direct
check_title 'Patched · Physical controllers'
backend inspect | grep '"diagnostics": false'
sh smoke.sh "$app" >build/quiet.log 2>&1
if grep -F '[OC2Native]' build/quiet.log; then exit 1; fi
backend install --direct --diagnostics
backend inspect | grep '"diagnostics": true'
sh smoke.sh "$app" >build/debug.log 2>&1
grep -F '[OC2Native] chef=' build/debug.log
backend install
check_title 'Patched · Steam Input'
sh smoke.sh "$app"
backend restore
cmp "$dll" "$dll.bak"
backend install --direct
backend inspect | grep '"diagnostics": false'
check_title 'Patched · Physical controllers'
