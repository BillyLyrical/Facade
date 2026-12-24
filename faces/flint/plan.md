# flint — FLTK Face for Facade

## Overview

flint is a Facade face that renders widget trees using FLTK (C++). It links
against `libfacade-face` (installed SDK or tree) and FLTK 1.4+. One process
per session; serves multiple surfaces. Target: **veneer parity** (all ~34
opcodes, multi-surface, hide/close lifecycle, stylesheet dialects).

```
facaded ──FACE──▶ flint ──FLTK──▶ window(s)
                   ▲
                   │ app connects directly (after handoff)
App A ────────────▶│
```

## FLTK discovery (portable)

`fltk-config` is FLTK's own discovery tool — works for any distro dev
package and any `--prefix` install:

1. `FLTK_CONFIG=/path/to/fltk-config` (explicit)
2. `FLTK_DIR` → `$FLTK_DIR/fltk-config` or `$FLTK_DIR/bin/fltk-config`
3. `fltk-config` on `PATH`

No sibling source tree, no pinned package: whatever `fltk-config` is
installed supplies the flags. FLTK ≥ 1.4 is a code floor (`Fl_Flex`,
`Fl_Grid`), not a package name.

## Files

```
faces/flint/
├── plan.md           # This file
├── Makefile          # fltk-config + facade-face pkg-config / FACADE_ROOT
├── flint.h           # FlintWidget / FlintTree / FlintSurface / FlintCtx
├── flint.cpp         # Tree storage (add/find/set/get) — no FLTK
├── main.cpp          # Entry: connect, callbacks, Fl::run, lifecycle
├── widget.h          # widget_build_tree declaration
├── widget.cpp        # Opcode → Fl_* dispatch, signals, on_var updates
└── stylesheet.cpp    # facade-kv → Fl fonts/colours; CSS logged unsupported
```

Language is **C++** (FLTK API). Facade headers are pulled in under
`extern "C"` (face.h has no C++ guards).

## Event loop

GTK uses `g_timeout_add`; FLTK uses `Fl::add_timeout` / `Fl::repeat_timeout`:

```cpp
static void ipc_poll(void *) {
    facade_face_drain(face);
    Fl::repeat_timeout(0.01, ipc_poll);
}
```

Startup: `facade_face_wait_for_tree()` → build surfaces → `Fl::run()`.
Do **not** hand-roll the first-tree wait (same warning as veneer).

## Two-phase tree build

1. **Populate** (`on_widget` / `on_prop`): fill flat `FlintTree` — no FLTK.
2. **Build** (`on_done` → idle): walk from root, create `Fl_Double_Window`
   → children. Each `FlintWidget` stores `Fl_Widget *fl` for later vars.

## Widget mapping

| Opcode | Facade | FLTK | Notes |
|--------|--------|------|-------|
| 2 | App | passthrough | children only |
| 3 | Window | Fl_Double_Window | content wrapped in Fl_Flex; resizable prop |
| 5 | Box | Fl_Flex | ORIENTATION → HORIZONTAL/VERTICAL |
| 6 | Label | Fl_Box | text |
| 7 | ScrolledViewport | Fl_Scroll | h/v scroll props |
| 8 | Notebook | Fl_Tabs | child label = tab title |
| 9 | HSpacer | Fl_Box | fixed width via flex.fixed |
| 10 | VSpacer | Fl_Box | fixed height |
| 11 | Image | Fl_Box + Fl_Shared_Image | URI |
| 12 | Separator | Fl_Box | thin flat line |
| 13 | Link | Fl_Button | click → fl_open_uri |
| 14 | Entry | Fl_Input / Fl_Secret_Input | send_mode: changed / enter |
| 15 | TextArea | Fl_Text_Editor in Fl_Scroll | wrap mode |
| 16 | Stepper | Fl_Spinner | min/max/step/value |
| 17 | Slider | Fl_Value_Slider | min/max/value, draw value |
| 18 | Button | Fl_Button | onclick signal |
| 19 | CheckBox | Fl_Check_Button | checked, onchange |
| 20 | Radio | Fl_Radio_Round_Button | mutual exclusion in parent |
| 21 | ComboBox | Fl_Choice | OPTIONS comma list; suppress onchange on rebuild |
| 22 | ProgressBar | Fl_Progress | value/max |
| 23 | MenuBar | Fl_Menu_Bar | dynamic `add("Path/Item", …)` |
| 24–25 | Menu/MenuItem | submenu paths on Fl_Menu_Bar | FL_SUBMENU markers |
| 26–27 | Toolbar/ToolItem | Fl_Flex + Fl_Button | |
| 28 | StatusBar | Fl_Box (down box) | bottom of window |
| 29 | Grid | Fl_Grid | `widget(w, row, col, rowspan, colspan)` |
| 30 | FilePicker | Fl_Button + Fl_Native_File_Chooser | mode 0 open / 1 save / 2 dir |
| 31 | Dialog | Fl_Double_Window | modal top-level |
| 32 | Emoji | Fl_Box | large label font |
| 33 | Title | Fl_Box | font/colour props |
| 34 | Expander | Fl_Toggle_Button + Fl_Group | show/hide body |
| 35 | Markdown | Fl_Help_View | cmark → HTML; editable → Fl_Text_Editor |

## Signals

- Button/emoji click → `facade_face_send_signal_string(…, sig, NULL)`
- Entry/slider/spinner/checkbox/combo → string value (`"true"`/`"false"`, `"%g"`, index)
- Callback data: `FlintCb : Fl_Callback_User_Data` with `auto_free` so
  widget destruction frees the heap context (no dangling stack copies —
  the trap veneer hit with `g_new` + rebuild).

## Close lifecycle (same as veneer / flint)

| Event | Behavior |
|-------|----------|
| User X (last window) | hide → `CMD_CLOSE` → wait `CLOSE_ACK` |
| User X (not last) | hide only — surface stays |
| Broker `CMD_CLOSE` | destroy windows, clear tree, ready for rebuild |
| `CLOSE_ACK` | destroy, `Fl::quit()` |
| `HIDE_SURFACE` | hide only — process stays (swap) |
| PROMPT_REOPEN | `fl_choice` OK → show + reopen_ok; Force Close → destroy + force_close |

State enum: `FLINT_NORMAL | FLINT_CLOSING | FLINT_DEAD`.
Key surfaces by `(session_id, surface_id)` — Topology A.

## Stylesheet

- Set dialect priority: **FACADE_KV first**, CSS second (FLTK has no CSS).
- facade-kv: `font` → `Fl::set_font`, `font_size` → walk labels, colour
  keys (`text`, `bg`, …) → `fl_color`/`labelcolor` on window tree.
- CSS dialect: logged as unsupported, ignored.

## Build deps

| Dep | Discovery |
|-----|-----------|
| FLTK ≥ 1.4 | `fltk-config` (see above) |
| libcmark | pkg-config `libcmark` (Markdown) |
| libfacade-face + libipc + libnng | pkg-config `facade-face` or `FACADE_ROOT` tree |

Install: `make install` → `~/bin/flint`.
facaded spawns by path (`face.default = /…/flint`) or registry name.

## Testing

```bash
cd faces/flint && make          # builds against system fltk-config
make install                    # ~/bin/flint
# swap demo: set ~/.facade [face] default to ~/bin/flint, restart facaded
# or facade-ctl / blueprint face= path
```

Lifecycle 20/20 remains the demo gate; flint must not regress close/hide.

## Implementation steps

1. Scaffold: `flint.h`, `flint.cpp`, `Makefile` — compile empty main
2. `main.cpp`: connect, callbacks, wait_for_tree, Fl::run, lifecycle flags
3. `widget.cpp`: dispatch all opcodes, pack/layout, signal wiring
4. `on_var` live updates + stylesheet
5. Markdown (cmark→HTML), file picker, grid, menus
6. Build, install, smoke against a simple blueprint

## User Zoom (Ctrl+Wheel)

`ZoomWindow` (Fl_Double_Window subclass) sees `FL_MOUSEWHEEL`+`FL_CTRL`
even over Fl_Scroll. `flint_zoom_step` ratio-walks labels/textsizes so
heft and PROP_SIZE stay proportional. Stylesheet writes `base*zoom`.
In-process only.

## Surface capture

`CMD_CAPTURE_REQUEST` → `on_capture` → `fl_read_image` on the first
`Fl_Double_Window` (after `make_current` + `Fl::flush`) → RGB →
`fl_write_png` → read the temp file back → `facade_face_send_capture_image`.
Same shape as veneer (window pixels, not a widget dump). Failures reply
`len = 0`.

FLTK 1.4 `fl_write_png` is **file-only** — no in-memory writer. Capture is
synchronous per request, so a fixed `/tmp/flint-cap-<session>-<sid>.png`
cannot collide. Text capture is unsupported (face lib auto-replies empty).
