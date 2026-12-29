"""Bundle the installer and Python 3.11 standard library without source paths."""
from pathlib import Path
import py_compile
import sys
import tempfile
import zipfile

if sys.version_info[:2] != (3, 11):
    raise SystemExit('Packaging requires Python 3.11')

lib, resources = map(Path, sys.argv[1:])


def compile_file(source, name, target):
    py_compile.compile(str(source), cfile=str(target), dfile=str(name), doraise=True,
                       invalidation_mode=py_compile.PycInvalidationMode.UNCHECKED_HASH)


for name in ('patch.py', 'cli_image.py', 'assembly.py'):
    compile_file(name, name, resources / (name + 'c'))

# Store the standard library uncompressed so it can bootstrap before zlib loads.
packages = ('', 'collections', 'encodings', 'importlib', 'importlib/resources', 'json', 're', 'urllib')
archive = resources / 'runtime/lib/python311.zip'
with tempfile.TemporaryDirectory() as work, zipfile.ZipFile(archive, 'w') as bundle:
    tmp = Path(work) / 'module.pyc'
    for folder in packages:
        for source in sorted((lib / folder).glob('*.py')):
            name = source.relative_to(lib)
            compile_file(source, name, tmp)
            bundle.write(tmp, str(name) + 'c')
