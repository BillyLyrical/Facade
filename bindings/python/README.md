# Python binding

CPython extension `_facade_bind` exposing class `Bind` (package `facade`).

## Build / use

```sh
# needs facade/lib + headers (SDK)
make -C bindings/python
# or: python setup.py build_ext --inplace

python -c "from facade import Bind; print(Bind)"
```

Example path: see `Makefile` targets and `test/python` under the repo test
suite (`tools/test.sh python`).

Wire rules / trampolines: [`../plan.md`](../plan.md)
