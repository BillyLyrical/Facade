from setuptools import setup, Extension

setup(
    name="facade",
    version="0.1.0",
    packages=["facade"],
    ext_modules=[
        Extension(
            "_facade_bind",
            ["_facade_bind.c"],
include_dirs=["../../facade/src/bind", "../../facade/src/com"],
library_dirs=["../../facade/lib"],
            libraries=["facade-bind"],
        )
    ],
)
