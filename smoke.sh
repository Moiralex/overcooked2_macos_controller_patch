#!/bin/sh
set -eu
contents="$1/Contents"
managed="$contents/Resources/Data/Managed"
clang -arch x86_64 -Wall -Werror smoke.c -o build/smoke
build/smoke "$contents/Frameworks/Mono/MonoEmbedRuntime/osx/libmono.0.dylib" "$managed" "$managed/Assembly-CSharp.dll"
