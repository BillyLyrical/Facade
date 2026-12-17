# Go binding (cgo)

Go package wrapping `libfacade-bind` via cgo + trampolines in `trampoline.c`.

## Build

```sh
# requires facade libs built (facade/lib) and nng
make -C bindings/go
# or from bindings/go:
go build
```

Module: `github.com/facade/bindings/go` (see `go.mod`).

Example: [`examples/main.go`](examples/main.go)

Design notes / wire rules: [`../plan.md`](../plan.md)
