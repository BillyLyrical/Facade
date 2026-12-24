# flintlock

**FLTK** face (C++) — veneer parity target for opcodes, multi-surface,
hide/close, stylesheet dialects.

## Build / run

```sh
# FLTK ≥ 1.4 via fltk-config — any installed FLTK dev package
# (Debian: libfltk1.4-dev); no sibling source tree
make -C faces/flintlock
make -C faces/flintlock install

squiz -f "$PWD/faces/flintlock/flintlock" -b apps/hello/hello.face -l apps/hello/hello \
      -- --blueprint "$PWD/apps/hello/hello.face"
```

Discovery order for `fltk-config`: `FLTK_CONFIG` → `FLTK_DIR` → PATH.

Design notes for agents: [`plan.md`](plan.md)
