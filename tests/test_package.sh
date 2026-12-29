#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
app="$PWD/build/Overcooked2.app"
bundle="$PWD/build/Overcooked Controller Setup.app"
res="$bundle/Contents/Resources"
dll="$app/Contents/Resources/Data/Managed/Assembly-CSharp.dll"
test ! -L "$app"
test -f build/tests/stock.dll
codesign --verify --deep --strict "$bundle"
backend() {
    "$res/runtime/bin/python3.11" -BESs "$res/patch.pyc" --app "$app" "$@"
}
check_title() {
    "$bundle/Contents/MacOS/Setup" --inspect "$app" | grep -F "$1"
}
backend restore
cmp "$dll" build/tests/stock.dll
check_title 'Original game'
backend install
check_title 'Patched · Physical controllers'
backend inspect | grep '"diagnostics": false'
sh tests/smoke.sh "$app" >build/tests/quiet.log 2>&1
if grep -F '[OC2Native]' build/tests/quiet.log; then exit 1; fi
backend install --diagnostics
backend inspect | grep '"diagnostics": true'
sh tests/smoke.sh "$app" >build/tests/debug.log 2>&1
grep -F '[OC2Native] chef=' build/tests/debug.log
backend restore
cmp "$dll" build/tests/stock.dll
backend install
backend inspect | grep '"diagnostics": false'
check_title 'Patched · Physical controllers'
