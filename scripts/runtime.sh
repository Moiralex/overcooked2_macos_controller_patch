#!/bin/bash
# Keep the packaging runtime separate from the Python used to run patch.py.
set -euo pipefail
res=$1
runtime="$res/runtime"
dyn="$runtime/lib/python3.12/lib-dynload"
mkdir -p "$runtime/bin" "$dyn"

# A release always contains both architectures. Compile bytecode using the
# host interpreter and merge matching interpreter and extension binaries.
if [[ "${UNIVERSAL:-0}" == 1 ]]; then
    if [[ -z "${INTEL_PYTHON_ROOT:-}" || -z "${ARM_PYTHON_ROOT:-}" ]]; then
        command -v uv >/dev/null || { echo 'Universal builds require uv (brew install uv).' >&2; exit 1; }
        export UV_PYTHON_INSTALL_DIR
        UV_PYTHON_INSTALL_DIR=$(mktemp -d "$PWD/build/python.XXXXXX")
        trap 'rm -rf "$UV_PYTHON_INSTALL_DIR"' EXIT
        uv python install --no-bin cpython-3.12-macos-x86_64-none cpython-3.12-macos-aarch64-none
        intel=("$UV_PYTHON_INSTALL_DIR"/cpython-3.12.*-macos-x86_64-none)
        INTEL_PYTHON_ROOT="${intel[0]}"
        ARM_PYTHON_ROOT="${INTEL_PYTHON_ROOT%-x86_64-none}-aarch64-none"
    fi
    roots=("$INTEL_PYTHON_ROOT" "$ARM_PYTHON_ROOT")
    lipo "$INTEL_PYTHON_ROOT/bin/python3.12" -verify_arch x86_64
    lipo "$ARM_PYTHON_ROOT/bin/python3.12" -verify_arch arm64
    if [[ "$(uname -m)" == arm64 ]]; then
        PYTHON_ROOT="$ARM_PYTHON_ROOT"
    else
        PYTHON_ROOT="$INTEL_PYTHON_ROOT"
    fi
else
    if [[ -z "${PYTHON_ROOT:-}" ]]; then
        uv python install 3.12
        PYTHON_ROOT=$(uv python find --system --managed-python 3.12)
        PYTHON_ROOT="${PYTHON_ROOT%/bin/*}"
    fi
    roots=("$PYTHON_ROOT")
fi
host="$PYTHON_ROOT/bin/python3.12"
lib="$PYTHON_ROOT/lib/python3.12"
"$host" -I scripts/bytecode.py "$lib" "$res"
cp "$lib/LICENSE.txt" "$runtime/"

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
# Python builds can provide modules as built-ins, optional accelerators or
# shared libraries. Use the actual extension names from this Python build.
for extension in "$lib"/lib-dynload/*.so; do
    file=${extension##*/}
    case "${file%%.*}" in
        _bisect|_blake2|_md5|_posixsubprocess|_random|_sha1|_sha2|_sha3|_struct|binascii|fcntl|math|select|zlib|_json)
            bundle_binary "lib/python3.12/lib-dynload/$file" "$dyn/$file" ;;
    esac
done
