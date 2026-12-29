"""Build a test copy or switch the installed game between native and stock."""
import argparse
import hashlib
import json
import struct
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
# Fingerprints for restoring the pre-metadata installation and its original.
PREVIOUS_PATCH = '5d9b979cf2aaa46490c7edb2a85d63e8f565bb69db090ccdf89751f4a7af7bab'
PREVIOUS_ORIGINAL = '8d548c632f48b07883e4e9861ddb834588f6edca9ff56920316daf5e33647159'


def digest(data):
    return hashlib.sha256(data).hexdigest()


MAGIC = b'OC2-v7\0'


def backup_path(dll, sha):
    return dll.with_name('oc2-original-' + sha + '.dll.bak')


def stamped(original, plugin, direct, diagnostics):
    data = assembly.patch(original,plugin,direct=direct,diagnostics=diagnostics)
    return data + MAGIC + hashlib.sha256(original).digest() + bytes([direct, diagnostics])


def identify(app, data):
    dll = app / DLL
    plugin = dll.with_name(PLUGIN)
    if data[-34-len(MAGIC):-34] == MAGIC:
        sha = data[-34:-2].hex()
        original = backup_path(dll,sha).read_bytes()
        direct, diagnostics = data[-2:]
        if (digest(original) != sha or max(direct,diagnostics)>1 or
                data != stamped(original,plugin,direct,diagnostics)):
            raise ValueError('Patch or matching backup has changed.')
        return ('direct' if direct else 'native'), original, bool(diagnostics), False
    if digest(data) == PREVIOUS_PATCH:
        original = dll.with_suffix('.dll.bak').read_bytes()
        if digest(original) != PREVIOUS_ORIGINAL:
            raise ValueError('Missing verified original game backup.')
        return 'direct', original, True, True
    # Always validate the current game independently of older backups.
    assembly.patch(data,plugin)
    return 'original', data, False, False


def stock(app):
    return identify(app,(app / DLL).read_bytes())[1]


def mode(app,data):
    return identify(app,data)[0]


def check_files(app):
    dll = app / DLL
    if dll.is_symlink() or not dll.resolve().is_relative_to(app.resolve()):
        raise ValueError('Expected a regular DLL inside the game bundle.')
    plugin = dll.with_name(PLUGIN)
    marker = plugin.with_suffix('.sha256')
    if plugin.is_symlink() or marker.is_symlink() or (plugin.exists() and
            (not marker.exists() or marker.read_text().strip() != digest(plugin.read_bytes()))):
        raise ValueError('Unrecognized controller library. No changes made.')
    return dll, plugin, marker


def inspect(app):
    dll, plugin, marker = check_files(app)
    current, original, diagnostics, old = identify(app,dll.read_bytes())
    return dict(mode=current, build=digest(original), diagnostics=diagnostics,
                upgrade=old, missing=not plugin.exists(), restore=current!='original' or marker.exists())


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


def compile_plugin(path, diagnostics=False):
    bundled = ROOT / ('debug' if diagnostics else 'release') / PLUGIN
    if bundled.is_file():
        shutil.copyfile(bundled,path)
        return
    subprocess.run(['clang', f'-DDIAGNOSTICS={int(diagnostics)}', '-arch', 'x86_64', '-Wall', '-Werror', '-dynamiclib',
                    '-framework', 'CoreFoundation', '-framework', 'IOKit',
                    str(ROOT / 'native' / 'native.c'), '-o', str(path)], check=True)


def apply(app, restore, *, diagnostics=False):
    dll, plugin, marker = check_files(app)
    before = dll.read_bytes()
    current, original, _, _ = identify(app,before)
    if restore and current == 'original' and not marker.exists():
        print('Already original.')
        return
    closed(app)
    if restore:
        changes = [(dll,original),(plugin,None),(marker,None)]
    else:
        patched = stamped(original,plugin,True,diagnostics)
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / PLUGIN
            if diagnostics:
                compile_plugin(binary,True)
            else:
                compile_plugin(binary)
            payload = binary.read_bytes()
        backup = backup_path(dll,digest(original))
        if backup.is_symlink() or (backup.exists() and backup.read_bytes()!=original):
            raise ValueError('Damaged build backup. Refusing to replace it.')
        if not backup.exists():
            replace(backup,original,0o644)
        changes = [(plugin,payload),(marker,digest(payload).encode()),(dll,patched)]
    closed(app)
    check_files(app)
    if dll.read_bytes()!=before:
        raise ValueError('Game changed while preparing. Retry after updates finish.')
    undo = []
    try:
        for path, content in changes:
            previous = path.read_bytes() if path.exists() else None
            if previous == content:
                continue
            permissions = path.stat().st_mode & 0o777 if previous is not None else (0o644 if path==marker else 0o755)
            if content is None:
                path.unlink()
            else:
                replace(path,content,permissions)
            undo.append((path,previous,permissions))
            if (path.read_bytes() if path.exists() else None)!=content:
                raise ValueError('Installation verification failed.')
    except Exception:
        for path,previous,permissions in reversed(undo):
            if previous is None:
                path.unlink(missing_ok=True)
            else:
                replace(path,previous,permissions)
        raise
    print('Original game restored and verified.' if restore else 'Patch installed and verified.')


def build(app, *, diagnostics=False):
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
            copy.rename(target)
    apply(target, False, diagnostics=diagnostics)


def launch(app, *, diagnostics=False):
    if app != APP.resolve():
        raise ValueError('Steam launch requires the default Steam installation.')
    apply(app, False, diagnostics=diagnostics)
    print('Native patch installed. Run python3 patch.py restore to remove it.')
    subprocess.run(['/usr/bin/open', 'steam://rungameid/728880'], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['build', 'install', 'restore', 'status', 'launch', 'inspect'])
    parser.add_argument('--app', type=Path, default=APP)
    parser.add_argument("--diagnostics",action="store_true")
    args = parser.parse_args()
    app = args.app.expanduser().resolve()
    try:
        if args.action == 'inspect':
            print(json.dumps(inspect(app)))
        elif args.action == 'launch':
            launch(app, diagnostics=args.diagnostics)
        elif args.action == 'status':
            print(f'{app}: {mode(app, (app / DLL).read_bytes())}')
        elif args.action == 'build':
            build(app, diagnostics=args.diagnostics)
        else:
            apply(app, args.action == 'restore', diagnostics=args.diagnostics)
    except (struct.error, IndexError, OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
