# facade/sdk — public C SDK surface

Year-versioned export tree for faces, apps & bindings.

## Layout

```
sdk/<year>/include/facade/   # symlink farm = public headers only
```

- Symlinks point at the live sources under `facade/src/` — never stale.
- If a header is not linked here, it is **not** public API.
- Umbrellas (`facade-face.h`, `facade-bind.h`) are real files (packaging).
- Install dereferences (`cp -L`) into `$FACADE_HOME/include/facade/` so the
  shipped SDK is a frozen snapshot for that year.

## Versioning

**Current: `sdk/2025/` — pre-demo alpha.** Not frozen; expect churn until
there is dev uptake. Same year epoch as the widget spec and SONAMEs
(`facade/spec/plan.md`).

Once uptake happens: formalize and freeze a **2026** spec (likely next
year), then begin work on **2027**. A breaking public-header change ships
as a new `sdk/<year>/` alongside the previous one.

## Consumers

- In-tree: `-I facade/sdk/<year>/include` (exported as `FACADE_SDK_INC`
  from `config.mk`) so headers can use `#include <facade/...>`.
- External: `pkg-config --cflags facade-face` / `facade-bind`
  after `bindings/c make install` (cp -L from this tree).
