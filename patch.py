"""Build a test copy or switch the installed game between native and stock."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import assembly

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / 'build'
APP = Path.home() / 'Library/Application Support/Steam/steamapps/common/Overcooked! 2/Overcooked2.app'
DLL = Path('Contents/Resources/Data/Managed/Assembly-CSharp.dll')
PLUGIN = 'libOC2Native.dylib'
KNOWN = {
    assembly.BASE: 'original',
    '19e71543739f9d91688a929000ac9a5126c959de3f64772c8342092d118005be': 'legacy',
    '0a5b2c9e26fe4f72c8d6dfd595cc9a298c6a6cdb453d06039b270931df5771c6': 'diagnostic',
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def stock(app):
    for path in (app / DLL, (app / DLL).with_suffix('.dll.bak')):
        if path.is_file():
            data = path.read_bytes()
            if digest(data) == assembly.BASE:
                return data
    raise ValueError('No verified original DLL or backup. No changes made.')


def mode(app, data):
    if digest(data) in KNOWN:
        return KNOWN[digest(data)]
    original = stock(app)
    for plugin in ((app / DLL).with_name(PLUGIN), BUILD / PLUGIN):
        if data == assembly.patch(original, plugin):
            return 'native'
        if data == assembly.patch(original, plugin, refresh=False):
            return 'native-v1'
        if data == assembly.patch(original, plugin, direct=True):
            return 'direct'
    raise ValueError('Unknown or updated DLL. Refusing to overwrite it.')


def closed(app):
    exe = app / 'Contents/MacOS/Overcooked2'
    check = subprocess.run(['/usr/sbin/lsof', '-t', str(exe)], capture_output=True)
    if check.stdout or check.returncode != 1 or check.stderr:
        raise ValueError(f'Close {app} before modifying it, then retry.')


def replace(path, data, permissions=0o755):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        temp = Path(f.name)
        try:
            f.write(data)
            f.close()
            temp.chmod(permissions)
            if temp.read_bytes() != data:
                raise ValueError(f'Failed to verify {path.name}')
            os.replace(temp, path)
        finally:
            temp.unlink(missing_ok=True)


def compile_plugin(path):
    subprocess.run(['clang', '-arch', 'x86_64', '-Wall', '-Werror', '-dynamiclib',
                    '-framework', 'CoreFoundation', '-framework', 'IOKit',
                    str(ROOT / 'native.c'), '-o', str(path)], check=True)


def apply(app, restore, direct=False):
    dll = app / DLL
    if dll.is_symlink() or not dll.resolve().is_relative_to(app.resolve()):
        raise ValueError('Expected a regular DLL inside the game bundle.')
    before = dll.read_bytes()
    current = mode(app, before)
    original = stock(app)
    plugin = dll.with_name(PLUGIN)
    marker = plugin.with_suffix('.sha256')
    if restore and current == 'original' and not marker.exists():
        print('Already original. SHA-256 verified. No changes made.')
        return
    closed(app)
    if marker.exists() and plugin.exists() and marker.read_text().strip() != digest(plugin.read_bytes()):
        raise ValueError('Unexpected library contents. Refusing to overwrite.')
    if restore:
        replace(dll, original)
        if digest(dll.read_bytes()) != assembly.BASE:
            raise ValueError('Could not verify restoration.')
        if marker.exists():
            plugin.unlink(missing_ok=True)
            marker.unlink()
        print('Original unmodified game restored and verified.')
        return
    if plugin.exists() and not marker.exists():
        raise ValueError('Unrecognized plugin already exists.')
    backup = dll.with_suffix('.dll.bak')
    if backup.exists() and digest(backup.read_bytes()) != assembly.BASE:
        raise ValueError('Backup is not the original. Refusing to replace it.')
    patched = assembly.patch(original, plugin, direct=direct)
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / PLUGIN
        compile_plugin(binary)
        payload = binary.read_bytes()
    if not backup.exists():
        replace(backup, original)
    if dll.read_bytes() != before:
        raise ValueError('Game changed while building. Retry after updates finish.')
    replace(plugin, payload)
    replace(marker, digest(payload).encode(), 0o644)
    replace(dll, patched)
    if (dll.read_bytes() != patched or plugin.read_bytes() != payload
            or marker.read_text() != digest(payload)):
        raise ValueError('Installation verification failed. Run Restore.command before playing.')
    version = 'v6 direct physical' if direct else 'v3 Steam virtual'
    print(f'Verified native {version} patch in {app}')


def build(app, direct=False):
    original = stock(app)
    BUILD.mkdir(exist_ok=True)
    target = BUILD / 'Overcooked2.app'
    if target.resolve() == app.resolve() or target.is_symlink():
        raise ValueError('Build target must be separate from the Steam installation.')
    if not target.exists():
        with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
            copy = Path(tmp) / target.name
            subprocess.run(['cp', '-cR', str(app), str(copy)], check=True)
            replace(copy / DLL, original)
            replace((copy / DLL).with_suffix('.dll.bak'), original)
            copy.rename(target)
    apply(target, False, direct)


def launch(app, direct=False):
    if app != APP.resolve():
        raise ValueError('Steam launch requires the default Steam installation.')
    apply(app, False, direct)
    print('Native patch installed. Use Restore.command to remove it.')
    subprocess.run(['/usr/bin/open', 'steam://rungameid/728880'], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['build', 'install', 'restore', 'status', 'launch'])
    parser.add_argument('--app', type=Path, default=APP)
    parser.add_argument('--direct', action='store_true', help='Read supported physical USB and Bluetooth controllers.')
    args = parser.parse_args()
    app = args.app.expanduser().resolve()
    try:
        if args.action == 'launch':
            launch(app, args.direct)
        elif args.action == 'status':
            print(f'{app}: {mode(app, (app / DLL).read_bytes())}')
        elif args.action == 'build':
            build(app, args.direct)
        else:
            apply(app, args.action == 'restore', args.direct)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
