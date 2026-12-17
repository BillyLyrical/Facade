# flint

**FLTK** face (C++) — veneer parity target for opcodes, multi-surface,
hide/close, stylesheet dialects.

## Build / run

```sh
# FLTK 1.4+ — apt libfltk1.4-dev or fltk-config on PATH / ../fltk build
make -C faces/flint
make -C faces/flint install

squiz -f "$PWD/faces/flint/flint" -b apps/hello/hello.face -l apps/hello/hello \
      -- --blueprint "$PWD/apps/hello/hello.face"
```

Discovery order for `fltk-config`: `FLTK_CONFIG` → `FLTK_DIR` → PATH →
`../../../fltk`.

Design notes for agents: [`plan.md`](plan.md)
