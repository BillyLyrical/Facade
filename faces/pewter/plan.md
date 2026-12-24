# pewter — newt TUI Face for Facade

## Overview

pewter is a Facade face that renders widget trees with **newt** (S-Lang
TUI, Debian `libnewt-dev` + `libslang2-dev`). One process per session.
Links `libfacade-face.so` + `newt`. Parity target: trinket/veneer — all
widget opcodes in `opcodes.h`.

## Architecture

```
facaded ──FACE──▶ pewter ──newt──▶ terminal (one form + tab strip)
                   ▲
                   │ app connects directly (after handoff)
App A ────────────▶│
```

One visible form. **Extra surfaces are tabs, not windows.** Countdown's
"Toggle View" (second surface) becomes tab 2 — no window-flipping.

```
┌ 1:Countdown  2:Log ─────────────────────────┐
│  100                                       │
│  ─────────────────────────────────────     │
│  [Start] [Stop] [Reset] [Toggle View]      │
│  Ready                                     │
└ F2 tab · ^Q quit ──────────────────────────┘
```

## Files

```
faces/pewter/
├── plan.md          # This file
├── Makefile         # C against face + newt
├── pewter.h         # PewWidget, PewTree, PewSurface, PewCtx
├── pewter.c         # Tree storage (trinket mirror: add/find/set/get)
├── main.c           # Entry, face callbacks, newt form loop, tab strip
├── widget.c         # Opcode → newt create/measure/layout/dispatch
└── widget.h
```

## Key Design

### Tabs for extra surfaces

- Surface list is the tab bar (row 0). First live surface is tab 1.
- Keys: **F1–F8** jump, **`[` / `]`** prev/next. One surface → no tab bar.
- Switching tabs destroys the form's components and rebuilds the
  active surface's tree. Other surfaces keep their model in memory.
- Window title / PROP_TITLE names the tab (fallback `surface N`).

### Event loop: newtFormRun + watch + timer

newt owns the key loop. Facade IPC is **two** fds; newtFormWatchFd
takes one. AI trap: `facade_face_fd` is the broker socket only. App
vars land on `facade_face_app_fd` (the face listen socket). Watch
app_fd; the 20ms timer covers the broker. Drain on **every** wake so
neither path starves — live `on_var` looked dead when only face_fd
was watched.

```c
int watch_fd = app_fd >= 0 ? app_fd : facade_face_fd(face);
newtFormSetTimer(form, 20);
newtFormWatchFd(form, watch_fd, NEWT_FD_READ);
while (running) {
    if (rebuild_pending) do_rebuild();
    newtFormRun(form, &es);
    facade_face_drain(face);   /* every wake, not just FDREADY */
    switch (es.reason) {
    case NEWT_EXIT_COMPONENT: handle_activate(es.u.co); break;
    case NEWT_EXIT_HOTKEY:  handle_key(es.u.key); break;
    }
}
```

Callbacks never call newtFormRun (re-entrancy). Vars during drain
mutate the model + `g_need_draw`; the next loop iteration rebuilds.

### Layout: measure, then place

newt components get coordinates at creation. Two passes:

1. **measure(node)** → preferred `{w,h}` (text length, options, rows…)
2. **place(node, rect)** → `newtLabel(x,y,…)`, `newtFormAddComponent`

- Box `orientation(vertical|horizontal)` stacks with 1-cell gap;
  spacers absorb leftover.
- Grid: `newtCreateGrid` / `newtGridSetField` / `newtGridAddComponentsToForm`
- Window fills the content rect (terminal minus tab strip / help line)
- Dialog = `newtGridWrappedWindow` push (nested form)

### Widget map (opcode → newt)

| Opcode | Widget | newt |
|--------|--------|------|
| 2 | App | tab host; children are surfaces/windows |
| 3 | Window | content rect (tab body) |
| 4 | Var | skip (parser-only) |
| 5 | Box | layout stack |
| 6 | Label | `newtLabel` |
| 7 | ScrolledViewport | `newtForm` + scrollbar, clipped body |
| 8 | Notebook | horizontal tab labels + body (inner tabs) |
| 9/10 | H/VSpacer | empty, expands |
| 11 | Image | `newtLabel` `[img:name]` (TUI honest stub) |
| 12 | Separator | `newtLabel` `──…` |
| 13 | Link | `newtLabel` + Enter = open URL (`xdg-open`) |
| 14 | Entry | `newtEntry` (password, placeholder, send_mode) |
| 15 | TextArea | `newtTextbox` + SCROLL |
| 16 | Stepper | `newtEntry` + numeric filter (min/max/step) |
| 17 | Slider | `newtScale` + value label |
| 18 | Button | `newtButton` → onclick signal |
| 19 | Checkbox | `newtCheckbox` |
| 20 | Radio | `newtRadiobutton` chain per parent |
| 21 | ComboBox | `newtListbox` height rows(3) |
| 22 | ProgressBar | `newtScale` (disabled look) or `====----` |
| 23–25 | MenuBar/Menu/MenuItem | hotkey help line (F-keys) |
| 26–27 | Toolbar/ToolItem | horizontal `newtCompactButton` row |
| 28 | StatusBar | bottom `newtDrawRootText` / label |
| 29 | Grid | newtGrid |
| 30 | FilePicker | entry + `newtWinMenu` browse |
| 31 | Dialog | `newtGridWrappedWindow` |
| 32 | Emoji | `newtLabel` of `PROP_CHAR` |
| 33 | Title | `newtLabel` (root line / bold) |
| 34 | Expander | `newtCheckbox` header, hide/show children |
| 35 | Markdown | `newtReflowText` + `newtTextbox` |

### Vars & signals

- `on_bind` records `(node, prop, var)` on the widget.
- `on_var` sets that prop and marks draw (default seeds included —
  face `on_var` is the paint path; see `facade/doc/todo/defaults.md`).
- Prop strings are **heap** (`pew_set_str_n` copies `len` bytes). A fixed
  256-byte slot truncated brochure bodies (~3KB) and the docs list.
  `pew_tree_init` frees before reset — rebuilds must go through it.
- User activation: `PROP_ONCLICK` / `PROP_ONCHANGE` →
  `facade_face_send_signal_string`. Bound value props also
  `facade_face_send_var_*`. Programmatic writes set `g_suppress_sig`.
- ComboBox options split on `\n|,` (brochure sends comma-separated keys).
  Listbox data is the entry **index**, never a strtok pointer.

### Rebuild / lifecycle

Same H1 trap as trinket: `mark_unbuilt` only while `surf->rebuilding`.
Close = drop that surface's tab and model. User quit sends `"exit"`
then disconnects.

## Terminal-only (maybe forever)

pewter is **started on a terminal** and stays there. Useful over SSH:
you already have a TTY on the far side — no DISPLAY, no window system.

- Requires stdin/stdout to be a TTY (`isatty`). No TTY → refuse to start.
- **Never** spawns a terminal emulator or allocates a pty (`xterm`,
  `foot`, `forkpty`, …). Broker-driven hot-swap into a daemon's empty
  TTY must fail cleanly, not open a surprise window. That would be a
  security hole (focus steal + shell surface nobody asked for).
- How you run it: from a shell (`squiz` / `pewter` argv), or over SSH
  with a TTY. Not as a window facaded invents.
- Maybe forever: if we later want broker-side launch, it must be an
  explicit user gesture ("open in terminal"), not the broker deciding.

## Styling (CSS-like, pewter's own)

`writing_facades.md`: each face owns its style system; the only
constraint is a **text file**. pewter accepts `STYLE_DIALECT_CSS` as a
tiny CSS-like dialect (`style.c`) and maps selectors onto newt
coloursets:

```
:root { fg: white; bg: black }
Title { fg: bright-cyan }
Button { fg: white; bg: blue }
Button:active { bg: bright-cyan }
Entry:focus { bg: cyan }
Listbox:selected { fg: black; bg: white }
```

| Selector | newt coloursets |
|---|---|
| `:root` / `Window` | ROOT, ROOTTEXT, HELPLINE, WINDOW, BORDER |
| `Title` / `Tab` | TITLE |
| `Label` | LABEL |
| `Button`, `Button:active` | BUTTON, COMPACTBUTTON / ACTBUTTON |
| `Checkbox` / `Radio` | CHECKBOX / ACTCHECKBOX |
| `Entry`, `Entry:focus`, `Entry:disabled` | ENTRY / ACTENTRY / DISENTRY |
| `Listbox` / `Combobox` (+ `:selected`) | LISTBOX, SELLISTBOX / ACTLISTBOX |
| `TextArea` / `Markdown` | TEXTBOX / ACTTEXTBOX |
| `Slider` / `ProgressBar` | EMPTYSCALE, FULLSCALE |
| `StatusBar` | HELPLINE, ROOTTEXT |

Props: `fg`/`bg` (newt colour names, `bright-*` allowed). `bold`/`dim`
are parsed but colour-only in a TUI. `STYLE_DIALECT_FACADE_KV` sets
root colours only (font/zoom are meaningless in cells).

Sample: `styles/pewter-default.css`. Hot-reload: `on_config` re-parses
and `newtSetColor`s; next draw picks it up.

## Build

```bash
cd faces/pewter && make
```

Deps: `libnewt-dev libslang2-dev`. Uses installed C SDK
(`pkg-config facade-face`).

## Test

```bash
# interactive TUI (no DISPLAY needed)
facade/src/squiz/squiz -f $PWD/faces/pewter/pewter \
    -b apps/countdown/countdown.face -l apps/countdown/countdown
```

Logs: `~/dev/tmp/pewter-<session>.log`.

## Capture (text + PNG)

Snapshots the live **SLsmg grid** (what the user sees — chrome on).
Text is plain UTF-8 rows, no ANSI. PNG is that grid rasterised with
**stylesheet RGB** (never slang's opaque palette) + embedded 8×16
DejaVuSansMono glyphs (`font.h`, generated by `_tmp/gen_font.py`).

| Piece | File |
|---|---|
| Grid → UTF-8 / PNG | `capture.c` |
| RGB8 → PNG (stored deflate, no zlib) | `png.c` |
| colourset names → RGB | `style.c` `pew_colorset_rgb` |
| Embedded glyphs | `font.h` |

Wire: `CMD_CAPTURE_TEXT_REQUEST` 0x2D / `CMD_CAPTURE_TEXT` 0x2E
(plus existing 0x26/0x27). Missing handler → `len=0` (the face lib
does this; pewter always registers both).

AI trap: `SLsmg_read_raw` from each row after the last draw (drain
time). Do **not** re-render the widget tree for capture — that
diverges from the screen and produces heisenbugs in agent loops.

PNG size note: stored-deflate is correct but fat (~700KB for 80×24).
Switch to zlib `compress()` if agent-loop payloads matter.

Gate: `test/pewter/test_capture.sh` (squiz + PTY + `capture_probe`).
