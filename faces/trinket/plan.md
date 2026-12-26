# trinket — Tk (ttk) Face for Facade

## Overview

trinket is a Facade face that renders widget trees with Tcl/Tk 8.6,
using **ttk themed widgets** for controls (classic `menu`, `text`,
`toplevel` where ttk has no equivalent). It links against
`libfacade-face.so` and `tk8.6`/`tcl8.6` (Debian `tk8.6-dev` +
`tcl8.6-dev`). One process per session, serves multiple surfaces.

Parity target: veneer — all widget opcodes in `opcodes.h`.

## Architecture

```
facaded ──FACE──▶ trinket ──Tcl/Tk──▶ Tk toplevel(s)
                   ▲
                   │ app connects directly (after handoff)
App A ────────────▶│
```

trinket embeds a Tcl interpreter: widgets are created and configured
by building Tcl scripts (`ttk::button .tw0.w18 -text …`) evaluated
with `Tcl_EvalEx`. Events flow back to C through one registered Tcl
command, `trinket_signal`.

## Files

```
faces/trinket/
├── plan.md          # This file
├── Makefile         # Compile C against face + tk8.6
├── trinket.h        # Internal types: TrinkWidget, TrinkTree, TrinkCtx, sb helper
├── trinket.c        # Tree storage: add/find/set/get (flat array, veneer mirror)
├── main.c           # Entry: args, face callbacks, Tcl/Tk event loop, lifecycle
├── widget.c         # Opcode → Tk widget creation, prop application, dispatch
├── widget.h         # widget_build_tree declaration
├── markdown.c       # cmark-gfm → Tk `text` tags (offset-based, no Gtk marks)
├── markdown.h
├── script.c         # Tcl bootstrap: signal helpers, dialogs, scrolled frame
└── README.md
```

## Widget Mapping (opcode → Tk)

| Opcode | Widget | Tk implementation |
|--------|--------|-------------------|
| 2 | App | passthrough (children built as windows) |
| 3 | Window | `toplevel` + `wm title/geometry` — `wm withdraw` until built |
| 4 | Var | skip (parser-only) |
| 5 | Box | `ttk::frame`, children `pack` (orientation → fill/expand) |
| 6 | Label | `ttk::label` |
| 7 | ScrolledViewport | canvas-scrollable frame (`trinket_scrolled` in script.c) |
| 8 | Notebook | `ttk::notebook`, children = tabs |
| 9 | HSpacer | `ttk::frame` width request, pack expand |
| 10 | VSpacer | `ttk::frame` height request, pack expand |
| 11 | Image | `ttk::label` + `image create photo -file` |
| 12 | Separator | `ttk::separator` |
| 13 | Link | `ttk::label`, Button-1 → `xdg-open` |
| 14 | Entry | `ttk::entry` (show=*, placeholder via focus swap) |
| 15 | TextArea | `text` + `ttk::scrollbar` (wrap/state from props) |
| 16 | Stepper | `ttk::spinbox` |
| 17 | Slider | `ttk::scale` + value `ttk::label` |
| 18 | Button | `ttk::button -command` |
| 19 | CheckBox | `ttk::checkbutton` + variable |
| 20 | Radio | `ttk::radiobutton`, variable grouped per parent |
| 21 | ComboBox | `ttk::combobox -values` |
| 22 | ProgressBar | `ttk::progressbar -maximum/-value` |
| 23 | MenuBar | classic `menu` via `wm config -menu` |
| 24 | Menu | classic `menu` (cascade) |
| 25 | MenuItem | `menu add command/separator/cascade` |
| 26 | Toolbar | `ttk::frame` row of toolitems |
| 27 | ToolItem | `ttk::button` (icon+text) |
| 28 | StatusBar | `ttk::label` packed bottom |
| 29 | Grid | `ttk::frame`, children `grid` (row/col/rowspan/colspan) |
| 30 | FilePicker | `ttk::button` → `tk_getOpenFile`/`tk_chooseDirectory` |
| 31 | Dialog | `toplevel` + `wm transient` + `grab` |
| 32 | Emoji | `ttk::label` -font size; Button-1 if onclick |
| 33 | Title | `ttk::label` font/colour/align |
| 34 | Expander | header `ttk::checkbutton` (▸/▾) toggles child pack/forget |
| 35 | Markdown | `text` + tags; editable = twin text + ✎ toggle |

## Key Design Decisions

### One Tcl command is the whole event bridge

`trinket_signal {sid} {sig} {value}` (C: `Tcl_CreateObjCommand`) —
every widget `-command`/`bind` script is a thin Tcl proc that extracts
its value (`[$path get]`) and calls it. No per-widget C callbacks.

### Event loop: poll + DoOneEvent

```c
while (g_running) {
    process pending rebuilds;
    facade_face_poll(face, 10);     /* ≤10ms IPC wait */
    facade_face_drain(face);
    while (Tcl_DoOneEvent(TCL_ALL_EVENTS|TCL_DONT_WAIT)) {}
}
```

No `Tk_MainLoop` — the face owns the loop so IPC and Tk events
interleave. Rebuilds are flagged during drain, executed between
drains (veneer's g_idle_add re-entrancy rule, without GLib).

### No GLib

Plain C + Tcl objects + cmark-gfm. String building via `TrinkSb`
in trinket.h. This keeps the link line to `tk8.6 tcl8.6 cmark-gfm
facade-face`.

### Markdown: offset-based tags, not marks

veneer's md_render tracks GtkTextMark left-gravity (a known trap).
trinket renders into a plain C string; a mark is just `sb.len` at
insert time. Tag ranges = {start,end,tag}; one Tcl script applies
`insert` + `tag add` in a single eval.

### Hide until built

Toplevels are `wm withdraw`n at creation, `wm deiconify`d after the
tree is complete (same lesson as dandy: never flash a default size).

### Stylesheets

Declare `{STYLE_DIALECT_FACADE_KV, STYLE_DIALECT_CSS}`. FACADE_KV is
the dialect we paint from (`style.c`):

```
theme=gunmetal
bg=#2b3036
fg=#dce1e7
selectbg=#4a6f96
selectfg=#f0f4f8
font=DejaVu Sans
font_size=14
```

- `theme=NAME` → `styles/NAME.tcl` if the name is not already in
  `ttk::style theme names` (stock clam/alt/classic arrive with Tk;
  custom `gunmetal.tcl` does `theme create -parent clam`). Then
  `ttk::style theme use NAME`.
- Named colours map onto `ttk::style configure`/`map` (ttk refuses
  -fg/-bg — `accepts_font` in widget.c is the same trap). Keys:
  `bg`/`fg`/`selectbg`/`selectfg`/`disabledfg`/`fieldbg`/`trough`.
- Toplevels are classic Tk: after theme/colour apply we set
  `$win configure -background` from `ttk::style lookup . -background`.
- CSS is logged and ignored (flintlock precedent — Tk has no CSS engine).
- Hot-reload: `on_config` re-runs the same path.

`styles/` is **trinket's** pack (`{name}.tcl`, not tk's `{name}Theme.tcl`).
Resolved next to the binary (`/proc/self/exe`, then argv0).

### Limitations vs veneer

- Zoom / default font are Tk-global (`option add`), not per-surface —
  Tk's option database has no per-toplevel scope.
- Capture: `XGetImage` on the first Tk toplevel → RGB → libpng
  (`capture.c`). Use Tk's `Display` + `XSync` before the grab; async
  X errors (unmapped) reply `len=0`. Text capture is still unsupported
  (`len=0`).
- Radio groups by parent; does not emit onchange (veneer parity).

## Build

```bash
cd faces/trinket && make
```

Uses installed C SDK (`pkg-config facade-face`) + `pkg-config tk`.
Debian deps: see INSTALL (`tcl8.6-dev tk8.6-dev libcmark-gfm-dev
libcmark-gfm-extensions-dev libpng-dev libx11-dev`).

## Test

```bash
export DISPLAY=localhost:11.0
facade/src/squiz/squiz -f $PWD/faces/trinket/trinket \
    -b apps/countdown/countdown.face -l apps/countdown/countdown
```

Logs: `$FACADE_HOME/log/trinket.log`.

## Live `muted` (Var push)

`trinket_emit_muted` is the one place for the look, shared by the build
handler and live `on_var`, so the two cannot drift. Unmute emits
`configure -foreground {}` — the empty value restores the theme default;
without it a live unmute would stick. Build time still emits nothing when
unmuted, so the generated Tcl stays quiet.

Gate is `accepts_font` (the label family): ttk::entry/button/combobox refuse
`-foreground`, so a muted row greys its Name label but not the combo cells.
`on_var` accepts `TAG_BOOL` as well as `TAG_STRING` — a binding's
`default(false)` arrives typed.
