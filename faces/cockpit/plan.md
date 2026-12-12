# cockpit — 3D Rack-Mount Face for Facade

## Overview

cockpit is a Facade face that renders widget trees as extruded controls on a
3D rack-mount panel (C99 + Raylib). First cut by Gemini; structured like
veneer (separate tree / widgets / stylesheet / main).

One process per session. Single surface for now (squiz / hello path).

## Architecture

```
facaded ──FACE──▶ cockpit ──Raylib──▶ 3D window
                    ▲
                    │ app connects directly
App A ─────────────▶│
```

## Files

```
faces/cockpit/
├── plan.md           # This file
├── Makefile          # Compile C against face + raylib
├── cockpit.h         # Types: CockpitWidget, CockpitTree, CockpitTheme, CockpitCtx
├── cockpit.c         # Tree storage: add/find/set/get (flat array)
├── main.c            # Entry: parse args, connect face, render loop, capture
├── widget.c          # Layout, lit-box 3D draw, pointer input
├── widget.h          # Widget function declarations
└── stylesheet.c      # facade-kv → CockpitTheme (defaults live here)
```

## Widget Mapping (first cut)

Layout is a flat vertical stack of leaf widgets on the panel face — hierarchy
(App/Window/Box) is not yet used for nesting. Containers are skipped.

| Opcode | Facade Widget | Cockpit treatment |
|--------|--------------|-------------------|
| 2/3/5 | App/Window/Box | passthrough (no panel body) |
| 6/33/28 | Label/Title/StatusBar | shallow extrusion + text |
| 18 | Button | clickable extrusion, hover/press colors |
| 19/20 | CheckBox/Radio | accent when checked, click toggles |
| 16 | Stepper | left/right half click steps value |
| 17 | Slider | click sets value from X position |
| 21 | ComboBox | click cycles OPTIONS |
| 22 | ProgressBar | medium extrusion |
| 12 | Separator | thin accent bar |
| 9/10 | H/VSpacer | layout gap only (not drawn) |
| other | * | default block + TEXT/TITLE label |

Signals: ONCLICK / ONCHANGE via `facade_face_send_signal_string`.

## Lighting

Mouse X sweeps light azimuth (−135°…+135°); mouse Y shifts elevation.
A small accent sphere above the rack shows the current light direction.

## Fixed view / cached projection

Camera and rack pitch/yaw are **fixed** — only the light follows the mouse.
Screen positions of widget centres therefore only change when:
- the tree re-lays out (new/changed props), or
- the window resizes.

`cockpit_project()` writes `sx,sy` once; `cockpit_draw_labels()` reads them.
No `GetWorldToScreen` per frame. `g_need_project` is set from on_prop/on_done/resize.

## Stylesheet

`STYLE_DIALECT_FACADE_KV` only: bg / surface / accent / text colors and
font_size applied to `cockpit_theme`. CSS dialect not applicable (no CSS engine).

## Lifecycle (V4)

- User closes window → MinimizeWindow + `facade_face_close`, wait CLOSE_ACK
- Broker `on_close` → clear tree (ready for rebuild)
- `on_close_ack` / ACK timeout → exit loop, send `"exit"` signal, disconnect
- Capture: `on_capture` → PNG from screen via `LoadImageFromScreen`

## Build Dependencies

- Raylib: `$(FACADE_ROOT)/../raylib` (see config.mk) — static `libraylib.a`
- libfacade-face.so, libipc, libnng — same as veneer/rapture
- X11 + GL (raylib desktop backend)

## Build

```bash
make -C faces/cockpit
# binary: faces/cockpit/cockpit → install via tools/update.sh → ~/bin/cockpit
```

## Testing

```bash
# one-shot (no facaded):
LD_LIBRARY_PATH=facade/lib timeout 15 facade/src/squiz/squiz \
  -f faces/cockpit/cockpit -b apps/hello/hello.face -l apps/hello/hello \
  -- --blueprint apps/hello/hello.face

# or register as default face and run apps via facaded
```

Logs: `~/dev/tmp/cockpit-<session>.log`

## Known gaps (post-demo / community poll)

- No multi-surface; tree is a single global
- Flat layout ignores Box/Grid hierarchy
- Entry/TextArea not typeable yet
- No hot-reload rebuild path (close clears tree; face exits on close-ack)
