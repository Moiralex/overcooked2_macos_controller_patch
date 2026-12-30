#!/bin/bash
# Build a standalone release without copying the repository or any game files.
set -euo pipefail
cd "$(dirname "$0")"
if [[ $# != 1 || ! $1 =~ ^v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]]; then
    echo "Usage: ./release.sh vMAJOR.MINOR.PATCH" >&2
    exit 2
fi
mkdir -p build
work=$(mktemp -d "$PWD/build/release.XXXXXX")
trap 'rm -rf "$work"' EXIT
stage="$work/image"
name="Overcooked Controller Setup"
dmg=OvercookedControllerSetup.dmg
UNIVERSAL=1 RELEASE_VERSION="${1#v}" OUTPUT_DIR="$stage" ./package.sh
ln -s /Applications "$stage/Applications"
if [[ -n $(find "$stage" -type f \( -name '*.py' -o -name '*.swift' -o -name '*.c' -o -name '*.dll' \) -print -quit) ]]; then
    echo "Unexpected source or game files in the release." >&2
    exit 1
fi
# Build an HFS+ image without attaching a temporary writable volume.
hdiutil makehybrid -hfs -hfs-volume-name "$name" -o "$work/base.dmg" "$stage"
hdiutil convert "$work/base.dmg" -format UDZO -o "$work/$dmg"
hdiutil verify "$work/$dmg"
mv -f "$work/$dmg" "build/$dmg"
(cd build && shasum -a 256 "$dmg" > "$dmg.sha256")
echo "Created build/$dmg for $1"
