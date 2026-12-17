# Go binding — LLM/dev notes

## Audience

Agents implementing or debugging `bindings/go`. Humans: [`README.md`](README.md).

## Shape

- `facade.go` — cgo import of `bind.h` + `wire.h`; public Go API
- `trampoline.c` — C callbacks (`c_signal_trampoline`, `c_var_trampoline`,
  crash/disconnect/ack/state/capture/surface_closed/ready) → Go via `uintptr` handle
- `handlers map[uintptr]*handlerSet` + `sync.Mutex` — one set per `Bind` instance
- `go.mod` — module `github.com/billylyrical/facade/bindings/go` (verify path in tree)

## cgo flags (in source)

```
CFLAGS:  -I../../facade/sdk/2025/include -I../../facade/src/bind -I../../facade/src/com
LDFLAGS: -L../../facade/lib -lfacade-bind -lnng
```

Relative to `bindings/go/`. Requires built `facade/lib/libfacade-bind.so`.

## Invariants (from bindings/plan.md)

1. Surface id lives in the **message header**, not the payload.
2. Signal/var wire: `[name_len:2][name][type:1][value…]` — no val_len between type and value.
3. `NULL` val → Go nil / zero; trampolines must not dereference NULL.
4. After handoff, traffic is **direct to the face**, not via facaded.

## Non-goals

- Face library (libfacade-face) Go wrapper — not in this package
- Admin CMD helpers beyond what bind.h already exposes via state/ack trampolines

## Related

- Parent rules: [`../plan.md`](../plan.md)
- C API: `facade/src/bind/bind.h`
