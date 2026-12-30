#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
app="${OUTPUT_DIR:-build}/Overcooked Controller Setup.app"
contents="$app/Contents"
res="$contents/Resources"
target=$(plutil -extract LSMinimumSystemVersion raw gui/Info.plist)
export MACOSX_DEPLOYMENT_TARGET="$target"
mkdir -p build
if [[ -f "$contents/MacOS/Setup" ]] && /usr/sbin/lsof -t "$contents/MacOS/Setup" >/dev/null; then
    echo "Quit Controller Setup before rebuilding."
    exit 1
fi
rm -rf "$app"
mkdir -p "$contents/MacOS" "$res"/{release,debug}
./scripts/runtime.sh "$res"
for mode in release debug; do
    flag=0
    if [[ $mode == debug ]]; then flag=1; fi
    clang -arch x86_64 -Wall -Werror -O2 -DDIAGNOSTICS=$flag -dynamiclib -install_name @loader_path/libOC2Native.dylib -framework CoreFoundation -framework IOKit native/native.c -o "$res/$mode/libOC2Native.dylib"
done
codesign -fs - "$res"/{release,debug}/*.dylib
cp LICENSE "$res/LICENSE.txt"
cp gui/Info.plist "$contents"
if [[ -n "${RELEASE_VERSION:-}" ]]; then
    for key in CFBundleVersion CFBundleShortVersionString; do
        plutil -replace "$key" -string "$RELEASE_VERSION" "$contents/Info.plist"
    done
fi
compile_gui() {
    swiftc -target "$1-apple-macosx$target" -parse-as-library -swift-version 5 \
        -module-cache-path build/ModuleCache gui/Profile.swift gui/Setup.swift -o "$2"
}
if [[ "${UNIVERSAL:-0}" == 1 ]]; then
    archs=(x86_64 arm64)
    compile_gui x86_64 build/Setup.x86_64
    compile_gui arm64 build/Setup.arm64
    lipo -create build/Setup.{x86_64,arm64} -output "$contents/MacOS/Setup"
else
    archs=("$(uname -m)")
    compile_gui "$(uname -m)" "$contents/MacOS/Setup"
fi
python3 scripts/check_bundle.py "$app" "${archs[@]}"
codesign -fs - "$app"
codesign --verify --deep --strict "$app"
"$res/runtime/bin/python3" -BESs "$res/patch.pyc" --help >/dev/null
if [[ -d build/Overcooked2.app ]]; then
    "$contents/MacOS/Setup" --inspect "$PWD/build/Overcooked2.app"
fi
