#!/bin/sh
set -eu
mkdir -p build
clang -arch x86_64 -Wall -Werror -framework CoreFoundation -framework IOKit test_native.c -o build/test_native
HOME="$PWD/build" build/test_native
clang -arch x86_64 -Wall -Werror -dynamiclib fixture.c -o build/fixture.dylib
app="$PWD/build/Overcooked2.app"
managed="$app/Contents/Resources/Data/Managed"
python3 - "$managed/Assembly-CSharp.dll.bak" <<'PY'
from pathlib import Path
import assembly, sys
from cli_image import Image
source = Path(sys.argv[1]).read_bytes()
# Use a relocated metadata stream to exercise the new writer in real Mono.
source = Image(source).emit(b'.update')
Path('build/test.dll').write_bytes(assembly.patch(source, Path('build/fixture.dylib').resolve()))
PY
sh smoke.sh "$app"
build/smoke "$app/Contents/Frameworks/Mono/MonoEmbedRuntime/osx/libmono.0.dylib" "$managed" "$PWD/build/test.dll" fixture
swiftc -parse-as-library -module-cache-path build/ModuleCache Profile.swift TestProfile.swift -o build/profile_test
build/profile_test build/test.plist
clang -arch x86_64 -Wall -Werror -framework CoreFoundation -framework IOKit test_profiles.c -o build/test_profiles
HOME="$PWD/build" build/test_profiles build/test.plist
