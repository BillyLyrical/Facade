# Python binding — LLM/dev notes

## Audience

Agents extending `bindings/python`. Humans: [`README.md`](README.md).

## Shape

| File | Role |
|------|------|
| `_facade_bind.c` | CPython ExtensionModule; wraps `facade_bind_*` |
| `facade/__init__.py` | `from _facade_bind import Bind` |
| `setup.py` | setuptools Extension: link `-lfacade-bind`, rpath `../../facade/lib` |
| `Makefile` | in-tree build helper |

Include/lib paths (setup.py): `../../facade/sdk/2025/include`, `../../facade/src/bind`,
`../../facade/src/com`, `library_dirs=../../facade/lib`.

## Invariants

Same as [`../plan.md`](../plan.md): header surface_id; name/type/value framing;
NULL val → Python `None`; post-handoff direct face connection.

## Callbacks

C function pointers registered on `Bind`; must release the GIL around
blocking `poll`/`drain` if those can run long; hold GIL when invoking
Python callables.

## Tests

`tools/test.sh python` (repo test suite).

## Non-goals

- asyncio event loop integration (poll/drain only for now)
- Face-side Python bindings
