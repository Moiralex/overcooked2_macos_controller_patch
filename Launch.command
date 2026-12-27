#!/bin/bash
set -eu
cd "$(dirname "$0")"
app="$PWD/build/Overcooked2.app"
if [[ ! -x "$app/Contents/MacOS/Overcooked2" ]]; then
    echo "Build the native copy first with python3 patch.py"
    exit 1
fi
export SteamAppId=728880 SteamGameId=728880
echo "Launching the standalone copy. Leave this Terminal open while playing."
exec "$app/Contents/MacOS/Overcooked2" -logFile "$PWD/build/Player.log" >"$PWD/build/launch.log" 2>&1
