"""Build once and run the consumer in fresh, offline environments."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


here = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as tmp:
    app = Path(tmp).resolve()
    subprocess.run([sys.executable, '-m', 'pip', 'wheel', '--no-build-isolation',
                    '--no-deps', '--no-index', '-w', str(app), str(here)],
                   cwd=app, check=True)
    wheel, = app.glob('mooncallback-*-cp38-abi3-*.whl')
    shutil.copyfile(here / 'consumer.py', app / 'consumer.py')
    for index, python in enumerate([sys.executable, *sys.argv[1:]]):
        env = app / f'env{index}'
        subprocess.run([python, '-I', '-m', 'venv', str(env)], check=True)
        exe = env / ('Scripts/python.exe' if os.name == 'nt' else 'bin/python')
        subprocess.run([str(exe), '-I', '-m', 'pip', 'install', '--no-index',
                        str(wheel)], cwd=app, check=True)
        subprocess.run([str(exe), '-I', 'consumer.py'], cwd=app, check=True, timeout=45)
