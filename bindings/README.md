# bindings/ — Language bindings

Wrap `libfacade-bind` so apps can be written outside C.

All bindings are **app-side** (libfacade-bind). Faces use the C
`libfacade-face` API in [`c/README.md`](c/README.md) only.

| Binding | Status | Usage guide | Design notes |
|---------|--------|-------------|--------------|
| [C SDK](c/) | Primary (headers + pkg-config, apps + faces) | [`c/README.md`](c/README.md) | [`c/plan.md`](c/plan.md) |
| [Go](go/) | cgo over bind.h | [`go/README.md`](go/README.md) | [`go/plan.md`](go/plan.md) |
| [Python](python/) | CPython extension | [`python/README.md`](python/README.md) | [`python/plan.md`](python/plan.md) |
| [Perl](perl/) | XS | [`perl/README.md`](perl/README.md) | [`perl/plan.md`](perl/plan.md) |

Each usage guide covers Quick Start, install, the full method/callback
API, value types, and the **Re-publish on surface ready** contract.

Shared contract (normative):
[`facade/doc/writing_apps.md`](../facade/doc/writing_apps.md) → *Re-publish on surface ready*

Wire rules, trampoline pattern, how to add a language: [`plan.md`](plan.md)
