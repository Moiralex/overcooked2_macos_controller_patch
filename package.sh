#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
app="${OUTPUT_DIR:-build}/Overcooked Controller Setup.app"
contents="$app/Contents"
res="$contents/Resources"
py="${PY311:-/opt/homebrew/opt/python@3.11/Frameworks/Python.framework/Versions/3.11}"
lib="$py/lib/python3.11"
runtime="$res/runtime"
dyn="$runtime/lib/python3.11/lib-dynload"
test -f "$py/Python"
mkdir -p build
if [[ -f "$contents/MacOS/Setup" ]] && /usr/sbin/lsof -t "$contents/MacOS/Setup" >/dev/null; then
    echo "Quit Controller Setup before rebuilding."
    exit 1
fi
rm -rf "$app"
mkdir -p "$contents/MacOS" "$res"/{release,debug} "$runtime/bin" "$dyn"
"$py/bin/python3.11" -I scripts/bytecode.py "$lib" "$res"
for mode in release debug; do
    flag=0
    if [[ $mode == debug ]]; then flag=1; fi
    clang -arch x86_64 -Wall -Werror -O2 -DDIAGNOSTICS=$flag -dynamiclib -framework CoreFoundation -framework IOKit native/native.c -o "$res/$mode/libOC2Native.dylib"
done
cp "$py/Python" "$runtime/Python"
cp "$py/Resources/Python.app/Contents/MacOS/Python" "$runtime/bin/python3.11"
cp "$lib/LICENSE.txt" "$runtime/"
for mod in _bisect _blake2 _md5 _posixsubprocess _random _sha1 _sha256 _sha3 _sha512 _struct binascii fcntl math select zlib _json; do
    cp "$lib/lib-dynload/$mod".*.so "$dyn/"
done
if otool -L "$dyn"/*.so | grep -E '^[[:space:]]+/(opt|usr/local)/'; then exit 1; fi
exe="$runtime/bin/python3.11"
old=$(otool -L "$exe" | awk '/\/Python \(/{print $1}')
install_name_tool -change "$old" @executable_path/../Python "$exe"
install_name_tool -id @executable_path/../Python "$runtime/Python"
codesign -fs - "$runtime/Python" "$exe" "$res"/{release,debug}/*.dylib
cp gui/Info.plist "$contents"
if [[ -n "${RELEASE_VERSION:-}" ]]; then
    for key in CFBundleVersion CFBundleShortVersionString; do
        plutil -replace "$key" -string "$RELEASE_VERSION" "$contents/Info.plist"
    done
fi
swiftc -parse-as-library -swift-version 5 -module-cache-path build/ModuleCache gui/Profile.swift gui/Setup.swift -o "$contents/MacOS/Setup"
codesign -fs - "$app"
codesign --verify --deep --strict "$app"
"$exe" -BESs "$res/patch.pyc" --help >/dev/null
if [[ -d build/Overcooked2.app ]]; then
    "$contents/MacOS/Setup" --inspect "$PWD/build/Overcooked2.app"
fi
