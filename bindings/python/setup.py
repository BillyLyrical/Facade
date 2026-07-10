from setuptools import setup, Extension

setup(
    name="masque",
    version="0.1.0",
    packages=["masque"],
    ext_modules=[
        Extension(
            "_masque_bind",
            ["_masque_bind.c"],
include_dirs=["../../masque/src/bind", "../../masque/src/com"],
library_dirs=["../../masque/lib"],
            libraries=["masque-bind"],
        )
    ],
)
