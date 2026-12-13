# rapture — Clay/Raylib Face for Facade

## Overview

rapture is a Facade face that renders widget trees using Clay layout and Raylib rendering.
It links against libfacade-face.so, Clay, and Raylib.
One process per session, serves multiple surfaces.

## Architecture

```
facaded ──FACE──▶ rapture ──Raylib──▶ GPU window(s)
                    ▲
                    │ app connects directly
                    │ (after handoff)
App A ────────────▶│
App B ────────────▶│
```

## Build Dependencies

- Clay layout library: `~/dev/clay/`
- Raylib: `~/dev/raylib/src/`
- libfacade-face.so (build from `facade/src/face/`)
- libipc.a (build from `facade/src/com/`)
- libnng (build from `~/dev/nng/build/`)
- libcmark: **not required** — Markdown widget is a plain-text stub

## Widget Mapping

| Opcode | Facade Widget | Clay/Raylib | Notes |
|--------|--------------|-------------|-------|
| 2 | App | passthrough | No visual |
| 3 | Window | one OS window per Window[] | title, width, height; secondary via GLFW share |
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

## Multi-window (countdown2.face)

One OS window per top-level `Window[]` under `App` (same rule as veneer).

- **Window 0 (primary):** raylib `InitWindow` — owns VSYNC, capture, input via raylib.
- **Window 1..N (secondary):** `glfwCreateWindow(..., share=primary)` — raw GLFW;
  each frame make context current, set 2D ortho, Clay-layout that Window's
  subtree only, `Clay_Raylib_Render`, swap. Flush primary batch before context switch.
- **Input:** widgets use `render_input_down/pressed/hand()` — raylib mouse APIs
  only see the primary window. Secondaries snapshot GLFW cursor/button per frame.
- **Close:** last open OS window → surface CLOSE handshake. Non-last → hide primary
  / destroy that secondary; surface stays up.
- **Hot-swap / hide:** `render_hide/show` minimize primary and hide/show secondaries.

**Tricky:** `on_widget` resets the tree when `nid==0` — NEW_SURFACE node ids restart
at 0; without the reset, reload leaves stale widgets and `rapture_find` hits old ids.

## Close lifecycle

| Event | Behavior |
|-------|----------|
| User window X (last open) | Hide all → `CMD_CLOSE(session_id, surface)` → wait `CLOSE_ACK` (≤2s) → close |
| User window X (not last) | Hide primary / destroy secondary only — surface stays |
| Broker `CMD_CLOSE` / `SURFACE_GONE` | `on_close`: hide all + `g_shutdown` — exit promptly |
| Broker `CLOSE_ACK` | `on_close_ack`: set `g_close_acked` / exit |
| Hide-for-replace | `on_hide` only minimizes — process stays for swap-back |

**Tricky:** `render_loop` must copy `session_id` into widget globals. Sending
`session_id=0` makes `FACE_CLOSE` miss; process exits while surface is still
RUNNING → crash recovery respawns (zombie window loop).

Shared flags: `g_running`, `g_shutdown`, `g_close_acked` (main.c ↔ widget.c).
