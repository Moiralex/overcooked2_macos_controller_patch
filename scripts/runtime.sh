#!/bin/bash
# Keep the packaging runtime separate from the Python used to run patch.py.
set -euo pipefail
res=$1
runtime="$res/runtime"
dyn="$runtime/lib/python3.12/lib-dynload"
mkdir -p "$runtime/bin" "$dyn"

if [[ -z "${PYTHON_ROOT:-}" ]]; then
    if ! command -v uv >/dev/null; then
        echo 'Install uv (brew install uv) or set PYTHON_ROOT to a standalone CPython 3.12 installation.' >&2
        exit 1
    fi
    uv python install 3.12
    PYTHON_ROOT=$(uv python find --system --managed-python 3.12)
    PYTHON_ROOT="${PYTHON_ROOT%/bin/*}"
fi
host="$PYTHON_ROOT/bin/python3.12"
lib="$PYTHON_ROOT/lib/python3.12"
"$host" -I scripts/bytecode.py "$lib" "$res"
cp "$lib/LICENSE.txt" "$runtime/"

# An Intel runner can execute the x86_64 slice while also shipping native arm64.
# Apple Silicon development builds need only the local slice.
roots=("$PYTHON_ROOT")
if [[ -n "${ARM_PYTHON_ROOT:-}" ]]; then
    roots+=("$ARM_PYTHON_ROOT")
fi
bundle_binary() {
    local relative=$1 destination=$2 root
    local files=()
    for root in "${roots[@]}"; do
        files+=("$root/$relative")
    done
    if [[ ${#files[@]} == 1 ]]; then
        cp "${files[0]}" "$destination"
    else
        lipo -create "${files[@]}" -output "$destination"
    fi
    chmod u+w "$destination"
    codesign -fs - "$destination"
}
bundle_binary bin/python3.12 "$runtime/bin/python3"
if otool -L "$host" | grep 'libpython3.12.dylib' >/dev/null; then
    bundle_binary lib/libpython3.12.dylib "$runtime/lib/libpython3.12.dylib"
fi
for mod in _bisect _blake2 _md5 _posixsubprocess _random _sha1 _sha2 _sha3 _struct binascii fcntl math select zlib _json; do
    file="$mod.cpython-312-darwin.so"
    bundle_binary "lib/python3.12/lib-dynload/$file" "$dyn/$file"
done
