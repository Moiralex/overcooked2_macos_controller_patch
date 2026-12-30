"""Reject packages whose Mach-O dependencies exceed the advertised macOS minimum."""
import plistlib
import re
import subprocess
import sys
from pathlib import Path


def output(*args):
    return subprocess.check_output(args, text=True)


def version(value):
    numbers = list(map(int, value.split('.')))
    return tuple(numbers + [0] * (3 - len(numbers)))


contents = Path(sys.argv[1]) / 'Contents'
resources = contents / 'Resources'
target = plistlib.loads((contents / 'Info.plist').read_bytes())['LSMinimumSystemVersion']
gui = contents / 'MacOS/Setup'
runtime = resources / 'runtime'
architectures = sys.argv[2:]
binaries = [gui, runtime / 'bin/python3', *runtime.rglob('*.so'), *runtime.rglob('*.dylib')]
plugins = [resources / mode / 'libOC2Native.dylib' for mode in ('debug', 'release')]
for path in binaries + plugins:
    required = ['x86_64'] if path in plugins else architectures
    subprocess.run(['lipo', path, '-verify_arch', *required], check=True)

# Check every slice, including Python extensions and the game's Intel plugin.
report = output('otool', '-arch', 'all', '-l', *binaries, *plugins)
minimums = re.findall(r'cmd LC_(?:BUILD_VERSION|VERSION_MIN_MACOSX)\s+cmdsize \d+\s+'
                      r'(?:platform \S+\s+minos|version) ([\d.]+)', report)
if len(minimums) < len(binaries) * len(architectures) + len(plugins):
    raise SystemExit('Missing macOS deployment target in packaged binaries')
if any(version(v) > version(target) for v in minimums):
    raise SystemExit(f'The package targets {target} but a binary needs {max(minimums,key=version)}')
# Inspect actual load commands, excluding each dylib's own install name.
for name in re.findall(r'cmd LC_(?:LOAD|LOAD_WEAK|REEXPORT)_DYLIB\s+cmdsize \d+\s+name (.+?) \(offset', report):
    if name.startswith(('/System/Library/', '/usr/lib/')):
        continue
    if name.startswith(('@executable_path/', '@loader_path/', '@rpath/')) and (runtime / 'lib' / Path(name).name).is_file():
        continue
    raise SystemExit(f'Unexpected runtime dependency: {name}')
print(f'Verified macOS {target} compatibility metadata for {len(minimums)} binary slices')
