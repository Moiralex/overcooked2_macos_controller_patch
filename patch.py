"""Build a test copy or switch the installed game between native and stock."""
import argparse
import hashlib
import json
import struct
import legacy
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
    known = KNOWN.get(digest(data))
    if known == 'original':
        return known, data, False, False
    if not known and b'.ocinput' not in data[:4096]:
        # A Steam update takes priority over every older backup.
        assembly.patch(data,plugin,direct=True)
        return 'original', data, False, False
    original = dll.with_suffix('.dll.bak').read_bytes()
    if digest(original) != assembly.BASE:
        raise ValueError('Missing verified legacy backup.')
    if known:
        return known, original, known == 'diagnostic', True
    for path in (plugin, BUILD / PLUGIN):
        for name, refresh, direct in [('direct',True,True),('native',True,False),('native-v1',False,False)]:
            if data == legacy.patch(original,path,refresh,direct):
                return name, original, refresh, True
    raise ValueError('Unrecognized patch. Refusing to overwrite.')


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
                    str(ROOT / 'native.c'), '-o', str(path)], check=True)


def apply(app, restore, direct=False, diagnostics=False):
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
        patched = stamped(original,plugin,direct,diagnostics)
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
        # Keep the original v6 tools usable for the original game build.
        old = dll.with_suffix('.dll.bak')
        if digest(original)==assembly.BASE and not old.exists():
            replace(old,original,0o644)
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


def build(app, direct=False, diagnostics=False):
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
    apply(target, False, direct, diagnostics)


def launch(app, direct=False, diagnostics=False):
    if app != APP.resolve():
        raise ValueError('Steam launch requires the default Steam installation.')
    apply(app, False, direct, diagnostics)
    print('Native patch installed. Use Restore.command to remove it.')
    subprocess.run(['/usr/bin/open', 'steam://rungameid/728880'], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['build', 'install', 'restore', 'status', 'launch', 'inspect'])
    parser.add_argument('--app', type=Path, default=APP)
    parser.add_argument('--direct', action='store_true', help='Read supported physical USB and Bluetooth controllers.')
    parser.add_argument("--diagnostics",action="store_true")
    args = parser.parse_args()
    app = args.app.expanduser().resolve()
    try:
        if args.action == 'inspect':
            print(json.dumps(inspect(app)))
        elif args.action == 'launch':
            launch(app, args.direct, args.diagnostics)
        elif args.action == 'status':
            print(f'{app}: {mode(app, (app / DLL).read_bytes())}')
        elif args.action == 'build':
            build(app, args.direct, args.diagnostics)
        else:
            apply(app, args.action == 'restore', args.direct, args.diagnostics)
    except (struct.error, IndexError, OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
