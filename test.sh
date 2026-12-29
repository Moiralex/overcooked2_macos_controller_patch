#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build/tests
python3 -m unittest discover -s tests -q
python3 - <<'PYTHON'
from patch import BUILD, stock
(BUILD/'tests'/'stock.dll').write_bytes(stock(BUILD/'Overcooked2.app'))
PYTHON
bash tests/test_gui.sh
bash tests/test_package.sh
clang -arch x86_64 -Wall -Werror -framework CoreFoundation -framework IOKit -Inative tests/test_native.c -o build/tests/test_native
HOME="$PWD/build/tests" build/tests/test_native
clang -arch x86_64 -Wall -Werror -dynamiclib tests/fixture.c -o build/tests/fixture.dylib
app="$PWD/build/Overcooked2.app"
managed="$app/Contents/Resources/Data/Managed"
python3 - build/tests/stock.dll <<'PY'
from pathlib import Path
import assembly, sys
from cli_image import Image
source = Path(sys.argv[1]).read_bytes()
# Use a relocated metadata stream to exercise the new writer in real Mono.
source = Image(source).emit(b'.update')
Path('build/tests/test.dll').write_bytes(assembly.patch(source, Path('build/tests/fixture.dylib').resolve()))
PY
sh tests/smoke.sh "$app"
build/tests/smoke "$app/Contents/Frameworks/Mono/MonoEmbedRuntime/osx/libmono.0.dylib" "$managed" "$PWD/build/tests/test.dll" fixture
swiftc -parse-as-library -module-cache-path build/ModuleCache gui/Profile.swift tests/TestProfile.swift -o build/tests/profile_test
build/tests/profile_test build/tests/test.plist
clang -arch x86_64 -Wall -Werror -framework CoreFoundation -framework IOKit -Inative tests/test_profiles.c -o build/tests/test_profiles
HOME="$PWD/build/tests" build/tests/test_profiles build/tests/test.plist
