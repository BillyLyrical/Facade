# All Widgets — Cross-Toolkit Reference

Widget availability across Masque, GTK3/4, Qt, wxWidgets, and FLTK.
Sorted by utility (most universally useful first).

## Opcode Encoding

Masque uses two encoding layers:

**Basic opcodes** (opcodes.h) — compile-time classification:
- Positive widgets: runtime (sent to facade)
- Negative widgets: meta/compile-time (stripped before emission)
- Positive properties: runtime (sent to facade)
- Negative properties: metadata (stripped before emission)
- Opcode 0: terminator

**Wire opcodes** (emitted binary) — runtime encoding:
- Widgets: written as-is (positive)
- Properties: written negated (positive basic → negative on wire)
- Opcode 0: terminator `]`
- On the wire, sign distinguishes widget from property

Meta widgets and properties survive validation but are stripped by the emitter.
The facade never sees them.

## Meta Widgets (negative opcodes, compile-time only)

| Opcode | Widget | Behaviour |
|--------|--------|-----------|
| -1 | Blueprint | Emitter skips it, emits its children (runtime widgets). Meta properties (author, version, etc.) are NOT sent. |
| -2 | Macro | Inline expansion at parse time. Expands into standard primitives. Does not exist at emission. |
| -3 | Translate | Emitter strips it entirely. @key properties collected by translate pass, not emitted. |
| -4 | Layout | Container for macro body. Emitter skips it, emits children directly. |
| -5 | Unresolved | Placeholder for unknown widget names. Parser produces these; expansion pass resolves them to real widgets or errors. |

## Meta Properties (negative opcodes, parser-only)

| Opcode | Property | Allowed On |
|--------|----------|------------|
| -1 | version | Blueprint only |
| -2 | author | Blueprint only |
| -3 | language | Blueprint only |
| -5 | url | Blueprint only |
| -6 | source | Blueprint only |
| -7 | date | Blueprint only |
| -8 | description | Blueprint only |
| -9 | translate_key | Translate only |
| -10 | params | Macro only (space-separated param names) |

Meta properties are NOT allowed on runtime widgets. Each meta property
is restricted to its specific meta widget. They're stripped during emission.

## Runtime Widgets (positive opcodes, sent to facade)

| # | Widget | Opcode | Status | Notes |
|---|--------|--------|--------|-------|
| 1 | Window | 3 | ✅ | Top-level surface |
| 2 | Box | 5 | ✅ | Layout (horizontal/vertical) |
| 3 | Label | 6 | ✅ | Read-only text |
| 4 | Button | 18 | ✅ | Clickable trigger |
| 5 | Entry | 14 | ✅ | Single-line text input |
| 6 | CheckBox | 19 | ✅ | Binary toggle |
| 7 | ComboBox | 21 | ✅ | Drop-down selection |
| 8 | Slider | 17 | ✅ | Continuous value |
| 9 | Separator | 12 | ✅ | Visual divider |
| 10 | Image | 11 | ✅ | Image display |
| 11 | Grid | 29 | ✅ | 2D layout |
| 12 | FilePicker | 30 | ✅ | Native file dialog |
| 13 | TextArea | 15 | ✅ | Multi-line text |
| 14 | ProgressBar | 22 | ✅ | Progress indicator |
| 15 | StatusBar | 28 | ✅ | Status text |
| 16 | Notebook | 8 | ✅ | Tabbed container |
| 17 | Link | 13 | ✅ | Clickable URL |
| 18 | Stepper | 16 | ✅ | Numeric spinner |
| 19 | ScrolledViewport | 7 | ✅ | Scrollable container |
| 20 | MenuBar | 23 | ✅ | Menu bar |
| 21 | Menu | 24 | ✅ | Dropdown menu |
| 22 | MenuItem | 25 | ✅ | Menu item |
| 23 | Toolbar | 26 | ✅ | Toolbar |
| 24 | ToolItem | 27 | ✅ | Toolbar button |
| 25 | Radio | 20 | ✅ | Radio button |
| 26 | HSpacer | 9 | ✅ | Horizontal spacer |
| 27 | VSpacer | 10 | ✅ | Vertical spacer |
| 28 | Var | 4 | ✅ | Data binding (non-rendering) |
| 29 | App | 2 | ✅ | Root container (non-rendering) |
| 30 | Dialog | 31 | ✅ | Sub-window / modal panel |
| 31 | Emoji | 32 | ✅ | Icon button (Unicode glyph) |
| 32 | Title | 33 | ✅ | Prominent text with font/colour/effects |
| 33 | Expander | 34 | ✅ | Collapsible section |
| 34 | Markdown | 35 | ✅ | CommonMark text (Pango attrs). Optional source editing via GtkStack toggle |

## Cross-Toolkit Widget Matrix

### Tier 1: Universal (all toolkits)

| Widget | Masque | GTK3 | GTK4 | Qt | wxWidgets | FLTK |
|--------|--------|------|------|----|-----------|------|
| Window | ✅ | GtkWindow | GtkWindow | QWidget/QMainWindow | wxFrame | Fl_Window |
| Box/Layout | ✅ | GtkBox | GtkBox | QVBoxLayout/QHBoxLayout | wxBoxSizer | Fl_Pack |
| Label | ✅ | GtkLabel | GtkLabel | QLabel | wxStaticText | Fl_Box |
| Button | ✅ | GtkButton | GtkButton | QPushButton | wxButton | Fl_Button |
| Entry/Input | ✅ | GtkEntry | GtkEntry | QLineEdit | wxTextCtrl | Fl_Input |
| CheckBox | ✅ | GtkCheckButton | GtkCheckButton | QCheckBox | wxCheckBox | Fl_Check_Button |
| Separator | ✅ | GtkSeparator | GtkSeparator | QFrame | wxStaticLine | Fl_Box (inset) |
| ComboBox/DropDown | ✅ | GtkComboBoxText | GtkDropDown | QComboBox | wxChoice/ComboBox | Fl_Choice |

### Tier 2: Very Common (most toolkits)

| Widget | Masque | GTK3 | GTK4 | Qt | wxWidgets | FLTK |
|--------|--------|------|------|----|-----------|------|
| ProgressBar | ✅ | GtkProgressBar | GtkProgressBar | QProgressBar | wxGauge | Fl_Progress |
| Slider/Scale | ✅ | GtkScale | GtkScale | QSlider | wxSlider | Fl_Slider |
| ScrolledArea | ✅ | GtkScrolledWindow | GtkScrolledWindow | QScrollArea | wxScrolledWindow | Fl_Scroll |
| Spinner/Stepper | ✅ | GtkSpinButton | GtkSpinButton | QSpinBox | wxSpinCtrl | Fl_Spinner |
| RadioButton | ✅ | GtkRadioButton | GtkCheckButton (radio) | QRadioButton | wxRadioButton | Fl_Radio_Button |
| StatusBar | ✅ | GtkStatusbar | — | QStatusBar | wxStatusBar | Fl_Output (read-only) |
| Group/Box | ✅ | GtkFrame/GtkBox | GtkFrame | QGroupBox | wxStaticBox | Fl_Group |
| Image | ✅ | GtkImage | GtkPicture | QLabel (pixmap) | wxStaticBitmap | Fl_Box (image) |

### Tier 3: Common (3-4 toolkits)

| Widget | Masque | GTK3 | GTK4 | Qt | wxWidgets | FLTK |
|--------|--------|------|------|----|-----------|------|
| Tab/Notebook | ✅ | GtkNotebook | GtkNotebook | QTabWidget | wxNotebook | Fl_Tabs |
| MenuBar | ✅ | GtkMenuBar | GtkPopoverMenuBar | QMenuBar | wxMenuBar | Fl_Menu_Bar |
| Menu | ✅ | GtkMenu | GtkPopoverMenu | QMenu | wxMenu | Fl_Menu_ |
| MenuItem | ✅ | GtkMenuItem | GtkModelButton | QAction/QMenuItem | wxMenuItem | Fl_Menu_Item |
| Toolbar | ✅ | GtkToolbar | GtkHeaderBar | QToolBar | wxToolBar | Fl_Tile |
| ToolItem | ✅ | GtkToolButton | — | QToolButton | wxToolTool | — |
| TextArea/TextView | ✅ | GtkTextView | GtkTextView | QPlainTextEdit/QTextEdit | wxTextCtrl (multiline) | Fl_Text_Editor |
| FilePicker | ✅ | GtkFileChooserDialog | GtkFileDialog | QFileDialog | wxFileDialog | Fl_File_Chooser |
| Expander | ✅ | GtkExpander | GtkExpander | QGroupBox (checkable) | wxCollapsiblePane | — |
| Emoji | ✅ | GtkLabel (styled) | GtkLabel (styled) | QLabel (styled) | wxStaticText (styled) | — |
| Title | ✅ | GtkLabel (styled) | GtkLabel (styled) | QLabel (styled) | wxStaticText (styled) | — |

### Tier 4: Useful (2-3 toolkits) — NOT YET IMPLEMENTED

These widgets exist in multiple toolkits but have no Masque opcode yet.
See `masque/todo/new_widgets.md` for candidates.

### Tier 5: Specialized (1-2 toolkits) — NOT YET IMPLEMENTED

These widgets are toolkit-specific or niche. See `masque/todo/new_widgets.md`.

## Text Formatting Properties

Universal properties for text display widgets. Applied via Pango attributes.

| Property | Type | Widgets | Description |
|----------|------|---------|-------------|
| bold | bool | Label, Button, MenuItem, ToolItem, Checkbox, Radio, StatusBar | Bold text weight |
| italic | bool | Label, Button, MenuItem, ToolItem, Checkbox, Radio, StatusBar | Italic text style |
| strikethrough | bool | Label, Button, MenuItem, ToolItem, Checkbox, Radio | Strikethrough decoration |
| underline | bool | Label, Button, MenuItem, ToolItem, Checkbox, Radio, StatusBar | Underline decoration |
| muted | bool | Label, Button, MenuItem, ToolItem, Checkbox, Radio, StatusBar, Entry, TextArea, ComboBox | De-emphasize (dims opacity or secondary color) |
| highlight | bool | Label, Button, MenuItem, ToolItem, Checkbox, Radio, StatusBar, Entry, TextArea, ComboBox | Emphasize background |
| heft | string | Label, Button, MenuItem, ToolItem, Checkbox, Radio, StatusBar | Quantized visual weight: "small" (0.8x), "large" (1.2x) |

## New Widget Properties

Properties specific to new widgets (Emoji, Title, Expander, ComboBox).

| Property | Type | Widgets | Description |
|----------|------|---------|-------------|
| rows | integer | ComboBox | Visible items before scrolling (default 8) |
| editable | bool | ComboBox | Allow typing to filter/select |
| char | string | Emoji | Unicode emoji character(s) to display |
| size | integer | Emoji, Title | Display size (Emoji: pixels, Title: pt) |
| colour | string | Emoji, Title | Tint/stroke colour (CSS format) |
| font | string | Title | Font type: led, pixel, mono, sans, serif, display, small, cursive, system |
| style | string | Title | Font style: bold, italic, bold-italic |
| bg_colour | string | Title | Background colour (CSS format) |
| effect | string | Title | Visual effect: flashing, marquee, drop_shadow |
| speed | string | Title | Animation speed: fast, slow |
| expanded | bool | Expander | Initial collapsed/expanded state |

### Markdown Widget

Renders CommonMark via cmark library + Pango text buffer tags (bold, italic, code, headings, links, blockquotes). When `editable(true)`, a toggle button switches between rendered view and plain-text source editor. Veneer (GTK3) uses GtkOverlay + GtkStack. Rapture displays plain text (no CommonMark parsing).

| Property | Type | Description |
|----------|------|-------------|
| text | string | Markdown source content |
| editable | bool | Enable editing toggle (default false) |
| onchange | string | Event slot on text change |

## Design Considerations

### What Masque gets for free from facades

Masque is renderer-agnostic — the facade implements widgets natively.
Adding a new opcode is cheap: just the opcode + properties in the parser.
The facade does the real work (GTK, Qt, etc.).

### Widget selection principles

1. **Must work across all facades** — If FLTK can't render it, don't add it
2. **Must map to native** — No custom drawing, use platform widgets
3. **Must be declarative** — Properties only, no callback logic in blueprint
4. **Must compose** — Widgets should nest and lay out naturally
