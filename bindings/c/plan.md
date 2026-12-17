# C SDK binding — LLM/dev notes

## Audience

Agents changing SDK install or examples. Humans: [`README.md`](README.md).

## Role of this directory

`bindings/c` is **packaging**, not a separate runtime:

| Artifact | Purpose |
|----------|---------|
| `facade-bind.pc` / `facade-face.pc` | pkg-config for apps / faces |
| `examples/example_app.c` | minimal bind app |
| `examples/example_facade.c` | minimal face |
| `Makefile` | `make install` → headers + .pc under `$FACADE_HOME` or PREFIX |

Public headers are **not** authored here — they live in the year-versioned
SDK tree and are copied on install:

```
facade/sdk/2025/include/facade/   →  $PREFIX/include/facade/
```

Umbrella headers: `facade-bind.h`, `facade-face.h` → live `bind.h` / `face.h`.

## Install contract

```make
make install   # PREFIX default $FACADE_HOME (or /usr/local)
```

Copies headers (dereference symlinks) + writes `.pc` with Version **2025**
(`FACADE_SDK_YEAR`). Shared objects come from `facade/src/{bind,face}` —
this Makefile does not build `.so`s.

After header changes: `make -C bindings/c install` (and refresh any
in-tree consumers’ `-I$(FACADE_SDK_INC)`).

## Invariants

- `-fvisibility=hidden` + `FACADE_API` on public functions (never strip)
- `#include <facade/…>` for third parties; in-tree uses `-I$(FACADE_SDK_INC)`
- Wire rules: [`../plan.md`](../plan.md)

## Non-goals

- Language FFI beyond C (see sibling go/python/perl)
- Versioning scheme changes (year epoch is spec/SONAME — `facade/spec/plan.md`)
