#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "$PWD/build/gui.XXXXXX")
trap 'rm -rf "$work"' EXIT
cp -R "build/Overcooked Controller Setup.app" "$work/Test.app"
swiftc -DTESTING -parse-as-library -swift-version 5 -module-cache-path build/ModuleCache gui/Profile.swift gui/Setup.swift tests/TestGame.swift -o "$work/Test.app/Contents/MacOS/Setup"
codesign -fs - "$work/Test.app"
"$work/Test.app/Contents/MacOS/Setup" "$PWD/build/tests/stock.dll"
