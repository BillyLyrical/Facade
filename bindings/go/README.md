# Facade Go Binding

Go package wrapping `libfacade-bind` via cgo (trampolines in `trampoline.c`).
Write Facade **apps** in Go: connect to facaded, register a blueprint, receive
signals/vars, push vars and signals.

> **Apps only.** Faces use the C `libfacade-face` API (`../c/README.md`).
> There is no Go face wrapper.

## Quick Start

```sh
# Build the package (needs facade/lib + nng)
make -C bindings/go

# Run the example (facaded must be listening on facaded.sock)
cd bindings/go/examples
go run . unix://$HOME/.facade/sock/facaded.sock
```

Module path: `github.com/facade/bindings/go` (see `go.mod`).

```go
import facade "github.com/facade/bindings/go"
```

Full example: [`examples/main.go`](examples/main.go)
Real app: [`../../apps/brochure/main.go`](../../apps/brochure/main.go)

## Requirements

- Go 1.24+ with cgo enabled
- C99 compiler
- `libfacade-bind.so` built (`facade/lib`)
- libnng
- facaded running (`$HOME/.facade/sock/facaded.sock`)

## Install / Build

```sh
# From the repo root — builds against facade/lib
make -C bindings/go

# Or just type-check / build in place
cd bindings/go && go build
```

The cgo directives in `facade.go` already point at the in-tree SDK and
`facade/lib`. For a deployed app, either:

- keep `LD_LIBRARY_PATH` pointing at the installed `libfacade-bind.so`, or
- install the shared lib where the loader finds it
  (`make -C facade/src/bind install` → `~/.facade/lib`).

## API Overview

```go
package main

import (
    "fmt"
    facade "github.com/facade/bindings/go"
)

func main() {
    /* Connect */
    b, err := facade.Connect("unix:///home/you/.facade/sock/facaded.sock")
    if err != nil { panic(err) }
    defer b.Close()

    /* Handshake */
    if err := b.Hello("myapp", false); err != nil { panic(err) }
    if err := b.Register(blueprintText); err != nil { panic(err) }

    /* Callbacks */
    b.OnSurfaceReady(func(surfaceID uint16, reason uint8) {
        // re-push authoritative UI state — see below
        _ = b.SendVarString("title", curTitle)
    })
    b.OnSignal("click", func(surfaceID uint16, name string, val any) {
        fmt.Println("click on surface", surfaceID)
    })
    b.OnVarAll(func(surfaceID uint16, name string, val any) {
        fmt.Printf("var %s = %v\n", name, val)
    })
    b.OnFaceCrashed(func() { /* face process died */ })

    /* Event loop */
    for {
        if _, err := b.Poll(100); err != nil { break }
        if _, err := b.Drain(); err != nil { break }
    }

    /* Send (targets b.SurfaceID()) */
    _ = b.SendVarString("title", "Hello")
    _ = b.SendVarInt("count", 42)
    _ = b.SendVarFloat("ratio", 0.5)
    _ = b.SendVarBool("on", true)
    _ = b.SendSignalString("click", "pressed")
}
```

`Send*` helpers always target `b.SurfaceID()` (the current surface of this
connection). For multi-surface apps that need an explicit target, use the
C `*_to` APIs from a thin cgo shim — the Go surface does not wrap them.

### Methods

| Method | Purpose |
|--------|---------|
| `Connect(uri)` | Connect to facaded bind socket |
| `Hello(name, isAdmin)` | HELLO handshake |
| `Register(bp)` | Register blueprint text |
| `OnSignal(name, fn)` | Per-name signal callback |
| `OnVar(name, fn)` | Per-name var callback (one slot — last wins) |
| `OnVarAll(fn)` | Catch-all var callback |
| `OnSurfaceReady(fn)` | Surface live — **re-push snapshot** |
| `OnSurfaceClosed(fn)` | Surface went away |
| `OnFaceCrashed(fn)` | Face process crashed |
| `OnDisconnected(fn)` | Broker connection lost |
| `OnAck(fn)` | ACK / NACK |
| `OnState(fn)` | Raw STATE_* payload |
| `OnCapture(fn)` | PNG capture result |
| `SendVarString/Int/Float/Bool` | Push var to current surface |
| `SendSignalString/Int/Float/None` | Push signal to current surface |
| `SendShutdown()` | Ask facaded to shut down |
| `ReopenSurface(id, because)` | Countermand a close |
| `CaptureSurface(id)` | Request PNG capture |
| `Poll(timeoutMs)` / `Drain()` | Event loop |
| `FD()` | Socket fd (select/epoll) |
| `SurfaceID()` | Current surface id (0 = none yet) |
| `Close()` | Disconnect and free handlers |

Errors are Go `error` values built from `facade_bind_error_string`.

## Re-publish on surface ready

Bind caches every `send_var` and replays the cache on `OK_SURFACE` reconnect
(`FACE_SWAP`, `HOT_RELOAD`, `FACE_RESTARTED`). That covers values the app
has already sent. A freshly attached face has no history — if a var was
never sent (or the cache missed), the face paints its `default`.

On every `OnSurfaceReady`, push a snapshot of authoritative UI state
(option lists, labels, current selection). Do not treat
“value unchanged ⇒ skip send” as safe across a seat change.

```go
// Last painted state — re-published on every surface-ready.
var curTitle, curBody, curPick string

show := func(title, body, pick string) {
    curTitle, curBody, curPick = title, body, pick
    _ = b.SendVarString("title", title)
    _ = b.SendVarString("body", body)
    _ = b.SendVarString("pick", pick)
}

b.OnSurfaceReady(func(surfaceID uint16, reason uint8) {
    _ = b.SendVarString("docs", comboOptions(docs))
    _ = b.SendVarString("title", curTitle)
    _ = b.SendVarString("body", curBody)
    _ = b.SendVarString("pick", curPick)
})
```

`reason` is `REASON_NONE` (0) on first connect and
`REASON_FACE_SWAP` (6) / `REASON_HOT_RELOAD` (5) /
`REASON_FACE_RESTARTED` (7) after a cutover. Same snapshot contract in
all cases. Change-gating live updates is fine; skipping the ready-time
snapshot is not.

Full contract: [`facade/doc/writing_apps.md`](../../facade/doc/writing_apps.md)
→ *Re-publish on surface ready*.

## Callback Signatures

Topology A: every callback carries `surfaceID` (which window).

```go
// Variable update from the face
func(surfaceID uint16, name string, val any)

// Signal from the face
func(surfaceID uint16, name string, val any)

// Surface live (first connect or after swap/reload) — re-push snapshot
func(surfaceID uint16, reason uint8)

// Surface closed
func(surfaceID uint16, reason uint8, remaining uint32, text string)

// Face process crashed / disconnected
func()

// ACK
func(ok bool, msg string)

// Raw state payload
func(msgType uint8, payload []byte)

// PNG capture result
func(png []byte)
```

Register per-name handlers with `OnSignal("name", fn)` / `OnVar("name", fn)`.
`OnVarAll` sees every var. `OnVar` holds a single slot per bind — a second
`OnVar` replaces the first; use `OnVarAll` if you need one catch-all.

## Value Types

`val any` is decoded from the wire tag before your callback runs:

| Tag | Constant | Go type |
|-----|----------|---------|
| 1 | `TagString` | `string` |
| 2 | `TagInt` | `int32` |
| 3 | `TagFloat` | `float64` |
| 4 | `TagBool` | `bool` |

A missing/NULL value arrives as `nil`. Constants are exported from the
package (`facade.TagString`, …).

## Gotchas

- **Do not `Poll`/`Drain` from a callback.** The C bind layer is not
  re-entrant (`FACADE_BIND_ERR_REENTRANT`). Set a flag; drain in the main loop.
- **Wait for a surface before the first push.** `SurfaceID()` is 0 until
  `OnSurfaceReady` / first `OK_SURFACE`. Sending then is a no-op or error.
- **One `Bind` per goroutine of control.** Handler maps are mutex-guarded;
  the poll loop itself is not meant to be shared across goroutines without
  external serialization.
- **cgo + signals:** keep callbacks small; heavy work should hand off to
  channels.

## Project Structure

```
bindings/go/
├── facade.go            # public API (cgo)
├── trampoline.c         # C callbacks → Go
├── go.mod               # module github.com/facade/bindings/go
├── Makefile             # go build / test
├── examples/
│   └── main.go          # minimal app
├── plan.md              # design notes / wire rules
└── README.md            # This file
```

## See also

- Wire rules / trampolines: [`../plan.md`](../plan.md)
- C API (authoritative): [`../c/README.md`](../c/README.md)
- App authoring guide: [`facade/doc/writing_apps.md`](../../facade/doc/writing_apps.md)

## License

Facade Framework License
