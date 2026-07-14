# rapture — Clay/Raylib Facade for Masque

## Overview

rapture is a Masque facade that renders widget trees using Clay layout and Raylib rendering.
It links against libmasque-face.so, Clay, and Raylib.
One process per session, serves multiple surfaces.

## Architecture

```
masqued ──FACE──▶ rapture ──Raylib──▶ GPU window(s)
                    ▲
                    │ app connects directly
                    │ (after handoff)
App A ────────────▶│
App B ────────────▶│
```

## Build Dependencies

- Clay layout library: `~/dev/clay/`
- Raylib: `~/dev/raylib/src/`
- libmasque-face.so (build from `masque/src/face/`)
- libipc.a (build from `masque/src/com/`)
- libnng (build from `~/dev/nng/build/`)
- libcmark: **not required** — Markdown widget is a plain-text stub

## Widget Mapping

| Opcode | Masque Widget | Clay/Raylib | Notes |
|--------|--------------|-------------|-------|
| 2 | App | passthrough | No visual |
| 3 | Window | CLAY + Raylib window | title, width, height |
| 5 | Box | CLAY flex layout | orientation |
| 6 | Label | CLAY_TEXT | text prop |
| 7 | ScrolledViewport | CLAY scroll | wraps child |
| 8 | Notebook | CLAY tab bar | children = tabs |
| 9 | HSpacer | CLAY width fixed | |
| 10 | VSpacer | CLAY height fixed | |
| 11 | Image | Raylib DrawTexture | URI/file |
| 12 | Separator | CLAY line | orientation |
| 13 | Link | CLAY_TEXT clickable | target_url |
| 14 | Entry | CLAY input | text, placeholder |
| 15 | TextArea | CLAY multiline | wrap mode |
| 16 | Stepper | CLAY +/- buttons | min, max, step |
| 17 | Slider | CLAY drag bar | min, max, value |
| 18 | Button | CLAY clickable | text, onclick |
| 19 | CheckBox | CLAY toggle | checked |
| 20 | Radio | CLAY radio | grouped |
| 21 | ComboBox | CLAY dropdown | options |
| 22 | ProgressBar | CLAY bar | value |
| 23-27 | Menu/Toolbar | CLAY container | hierarchy |
| 28 | StatusBar | CLAY_TEXT | text |
| 29 | Grid | CLAY flex | row/col spacing |
| 30 | FilePicker | stub | not implemented |
| 31 | Dialog | CLAY modal | |
| 35 | Markdown | CLAY_TEXT (plain) | no CommonMark rendering |
