#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
work=$(mktemp -d "$PWD/build/gui.XXXXXX")
trap 'rm -rf "$work"' EXIT
cp -R "build/v9/Overcooked Controller Setup.app" "$work/Test.app"
swiftc -DTESTING -parse-as-library -swift-version 5 -module-cache-path build/ModuleCache Profile.swift Setup.swift TestGame.swift -o "$work/Test.app/Contents/MacOS/Setup"
codesign -fs - "$work/Test.app"
"$work/Test.app/Contents/MacOS/Setup" "$PWD/build/Overcooked2.app/Contents/Resources/Data/Managed/Assembly-CSharp.dll.bak"
