import sys
from setuptools import Extension, setup

flags = [] if sys.platform == 'win32' else ['-pthread', '-fvisibility=hidden']
setup(
    py_modules=['mooncallback'],
    ext_modules=[Extension(
        '_mooncallback', ['native.c', 'core.c'],
        depends=['../../mooncallback.c', '../../mooncallback.h'],
        define_macros=[('Py_LIMITED_API', '0x03080000')],
        py_limited_api=True,
        extra_compile_args=flags, extra_link_args=flags,
    )],
    options={'bdist_wheel': {'py_limited_api': 'cp38'}},
)
