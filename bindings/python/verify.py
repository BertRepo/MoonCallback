"""Build once and run the consumer in fresh, offline environments."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile


here = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as tmp:
    app = Path(tmp).resolve()
    subprocess.run([sys.executable, '-m', 'build', '--sdist', '--no-isolation',
                    '--outdir', str(app), str(here)], cwd=app, check=True)
    source, = app.glob('mooncallback-*.tar.gz')
    root = source.name[:-7]
    expected = {'setup.py', 'pyproject.toml', 'MANIFEST.in', 'README.md', 'native.c',
                'mooncallback.py', 'mooncallback.h', 'mooncallback.c', 'LICENSE'}
    metadata = {'PKG-INFO', 'setup.cfg', 'mooncallback.egg-info/PKG-INFO',
                'mooncallback.egg-info/SOURCES.txt', 'mooncallback.egg-info/top_level.txt',
                'mooncallback.egg-info/dependency_links.txt'}
    with tarfile.open(source) as archive:
        names = {m.name[len(root)+1:] for m in archive if not m.isdir()}
        assert expected <= names <= expected | metadata, names
        for name in ('mooncallback.c', 'mooncallback.h', 'LICENSE'):
            assert archive.extractfile(f'{root}/{name}').read() == (here.parents[1] / name).read_bytes()
    subprocess.run([sys.executable, '-m', 'pip', 'wheel', '--no-build-isolation',
                    '--no-deps', '--no-index', '--no-cache-dir', '-w', str(app), str(source)],
                   cwd=app, check=True)
    wheel, = app.glob('mooncallback-*-cp38-abi3-*.whl')
    with zipfile.ZipFile(wheel) as archive:
        license_path, = [name for name in archive.namelist() if name.endswith('/LICENSE')]
        assert archive.read(license_path) == (here.parents[1] / 'LICENSE').read_bytes()
    shutil.copyfile(here / 'consumer.py', app / 'consumer.py')
    for index, python in enumerate([sys.executable, *sys.argv[1:]]):
        env = app / f'env{index}'
        subprocess.run([python, '-I', '-m', 'venv', str(env)], check=True)
        exe = env / ('Scripts/python.exe' if os.name == 'nt' else 'bin/python')
        subprocess.run([str(exe), '-I', '-m', 'pip', 'install', '--no-index',
                        str(wheel)], cwd=app, check=True)
        subprocess.run([str(exe), '-I', 'consumer.py'], cwd=app, check=True, timeout=45)
