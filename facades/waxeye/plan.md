# waxeye — wxWidgets Facade for Masque

## Overview

waxeye is a Masque facade that renders widget trees using wxWidgets.
It links against libmasque-face.so and wxWidgets (GTK backend on Linux).
One process per session, serves multiple surfaces.

## Architecture

```
masqued ──FACE──▶ waxeye ──wxWidgets──▶ GTK window(s)
                     ▲
                     │ app connects directly
                     │ (after handoff)
App A ──────────────▶│
App B ──────────────▶│
```

waxeye receives widget trees from masqued, creates wxWidgets objects,
and forwards app signals/vars through the face library.

## Widget Mapping

| Opcode | Masque Widget | wxWidgets Class |
|--------|--------------|-----------------|
| 3 | Window | wxFrame |
| 5 | Box | wxBoxSizer (orientation prop) |
| 6 | Label | wxStaticText |
| 7 | ScrolledViewport | wxScrolledWindow |
| 8 | Notebook | wxNotebook |
| 9 | HSpacer | spacer in wxBoxSizer |
| 10 | VSpacer | spacer in wxBoxSizer |
| 11 | Image | wxStaticBitmap |
| 12 | Separator | wxStaticLine |
| 13 | Link | wxHyperlinkCtrl |
| 14 | Entry | wxTextCtrl |
| 15 | TextArea | wxTextCtrl (wxTE_MULTILINE) |
| 16 | Stepper | wxSpinCtrl |
| 17 | Slider | wxSlider |
| 18 | Button | wxButton |
| 19 | CheckBox | wxCheckBox |
| 20 | Radio | wxRadioButton |
| 21 | ComboBox | wxComboBox |
| 22 | ProgressBar | wxGauge |
| 23 | MenuBar | wxMenuBar (attached to frame) |
| 24 | Menu | wxMenu |
| 25 | MenuItem | wxMenuItem |
| 26 | Toolbar | wxToolBar |
| 27 | ToolItem | wxToolBarTool |
| 28 | StatusBar | wxStatusBar |
| 29 | Grid | wxGrid |
| 30 | FilePicker | wxFileCtrl |
| 31 | Dialog | wxDialog |
| 32 | Emoji | wxStaticText (styled) |
| 33 | Title | wxStaticText (styled) |
| 34 | Expander | wxCollapsiblePane |
| 35 | Markdown | wxTextCtrl (readonly) |

## Files

```
facades/waxeye/
├── plan.md
├── Makefile
├── waxeye.h            # Internal types: surface state, widget node map
├── main.cpp            # Entry: parse args, connect face, wxApp event loop
├── dispatch.cpp        # Opcode → wxWidget creation, prop application
├── surface.cpp         # Per-surface wxFrame/panel management
├── props.cpp           # Property apply functions (size, text, events)
├── signals.cpp         # Event → Masque signal forwarding
└── wx_app.cpp          # wxApp subclass, custom event loop integration
```

## Key Design Decisions

### wxApp + face event loop integration

wxWidgets owns its own event loop. face uses poll()/drain(). We bridge them:

1. Use `wxApp::OnRun()` with a custom event loop that calls `masque_face_poll(fd, timeout_ms)` instead of wx's built-in select
2. Or: Run face poll on a timer (wxTimer, 16ms) and let wxWidgets run its normal loop
3. **Chosen approach**: wxTimer at 16ms calls `masque_face_drain()`. wxWidgets handles all GTK interaction. Simple, no custom event loop hacks.

### Surface management

- Each surface gets its own wxFrame (or wxPanel if embedded)
- `waxeye_surface_t` holds: frame, panel, sizer stack, widget hash by node_id
- Surface ID → wxFrame* mapping via hash table

### Widget tree building

face callbacks fire in this order:
1. `on_widget(surface_id, widget_type, node_id)` — create wx object, store in hash
2. `on_prop(surface_id, node_id, prop_key, type, val, len)` — apply property to widget
3. `on_bind(surface_id, node_id, prop_key, bind_type, var_name)` — register binding
4. `on_done(surface_id)` — show frame, send FACE_READY

### Signal forwarding

- `PROP_ONCLICK` on Button → wxButton EVT_BUTTON → `masque_face_send_signal_string()`
- `PROP_ONCHANGE` on Entry → wxTextCtrl EVT_TEXT → `masque_face_send_signal_string()`
- Other events mapped similarly

### Var updates from app

- `on_var` callback fires → lookup binding → update widget property
- E.g. var "counter" bound to Label text → `SetLabel(new_value)`

## Implementation Steps

### Phase 1: Scaffold
1. Create `facades/waxeye/` directory
2. Write `waxeye.h` — surface struct, widget hash, forward decls
3. Write `Makefile` — compile C++ against face + wxWidgets

### Phase 2: Core
4. Write `wx_app.cpp` — wxApp subclass with wxTimer-based face drain
5. Write `main.cpp` — entry point, arg parsing, face connect, wx startup
6. Write `dispatch.cpp` — opcode switch, wxWidget creation, prop application

### Phase 3: Properties & Signals
7. Write `props.cpp` — property apply functions for all PROP_* opcodes
8. Write `signals.cpp` — event handlers that forward to masque

### Phase 4: Surfaces
9. Write `surface.cpp` — surface create/destroy, sizer management

## wxWidgets Build

wxWidgets at ~/dev/wxWidgets needs to be built first:

```bash
cd ~/dev/wxWidgets
mkdir -p build-gtk && cd build-gtk
../configure --with-gtk --enable-unicode --disable-shared \
    --enable-monolithic --prefix=$HOME/.masque/wx
make -j$(nproc)
make install
```

waxeye Makefile will use `wx-config --cxxflags --libs` from the install prefix.

## Properties Supported

Most PROP_* map naturally:

| PROP | wxWidgets |
|------|-----------|
| NAME | stored, not visual |
| TEXT | SetLabel/SetTitle |
| TITLE | wxFrame::SetTitle |
| WIDTH/HEIGHT | SetSize |
| RESIZABLE | wxFrame::SetSizeHints |
| ORIENTATION | wxBoxSizer direction |
| ALIGNMENT | sizer item proportion/flag |
| TOOLTIP | SetToolTip |
| ONCLICK | Bind event handler |
| ONCHANGE | Bind event handler |
| PLACEHOLDER | SetHint (GTK) |
| PASSWORD | wxTE_PASSWORD |
| CHECKED | SetValue(bool) |
| MIN/MAX | wxSpinCtrl/wxSlider range |
| VALUE | SetValue |
| OPTIONS | wxComboBox/ListBox items |
| SELECTED | SetSelection |
| MARGIN | sizer borders |
| EXPANDABLE | wxEXPAND flag |
| H_SCROLL/V_SCROLL | wxScrolledWindow style |
| TAB_POSITION | wxNotebook::SetTabPos |
| ICON | SetIcons |
| DISABLED | Enable(false) |
