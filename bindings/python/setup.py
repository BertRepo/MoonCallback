import os
from pathlib import Path
import shutil
import sys
import tempfile

from setuptools import Extension, setup


# PEP 517 passes absolute output paths. Stage only the files needed by the
# build, leaving the checkout clean and keeping the sdist self-contained.
here = Path(__file__).resolve().parent
core = here if (here / 'mooncallback.c').is_file() else here.parent.parent
flags = [] if sys.platform == 'win32' else ['-pthread', '-fvisibility=hidden']
with tempfile.TemporaryDirectory() as stage:
    for name in ('setup.py', 'pyproject.toml', 'README.md', 'MANIFEST.in',
                 'mooncallback.py', 'native.c'):
        shutil.copyfile(here / name, Path(stage) / name)
    for name in ('mooncallback.c', 'mooncallback.h', 'LICENSE'):
        shutil.copyfile(core / name, Path(stage) / name)
    previous = Path.cwd()
    try:
        os.chdir(stage)
        setup(
            py_modules=['mooncallback'],
            ext_modules=[Extension(
                '_mooncallback', ['native.c', 'mooncallback.c'],
                define_macros=[('Py_LIMITED_API', '0x03080000')],
                py_limited_api=True,
                extra_compile_args=flags, extra_link_args=flags,
            )],
            options={'bdist_wheel': {'py_limited_api': 'cp38'}},
        )
    finally:
        os.chdir(previous)
