A place for AIs (and Users) to put requests, suggestions, plans etc for new widgets and properties.
Just append ideas here while you're busy doing something else.
This is so they don't get distracted from their current tasks.
Periodically we'll come through and sort/reprioritize this file.


## Pending specs (pointers to detailed docs)

- **Filepicker macro** — see `macro.md`
- **Emoji widget** — new widget spec, see `emojis.md`
- **Title widget** — see `title_widget.md`
- **Swell[]** — squeeze-box title bar widget, proposal in `window_sizing.md`


## V1 Widget Union — GTK3, GTK4, Qt, wxWidgets

Widgets that all four toolkits have. This is the reasonable v1 target.
If we implement these, veneer (GTK) can render them, and a Qt or
wxWidgets face could too without spec changes.

### Containers

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| Window | GtkWindow | QMainWindow | wxFrame | Top-level window |
| Box | GtkBox | QHBoxLayout / QVBoxLayout | wxBoxSizer | Horizontal/vertical layout |
| Grid | GtkGrid | QGridLayout | wxGridBagSizer | Row/column layout |
| Notebook | GtkNotebook | QTabWidget | wxNotebook | Tabbed container |
| ScrolledWindow | GtkScrolledWindow | QScrollArea | wxScrolledWindow | Scrollable viewport |
| Frame | GtkFrame | QGroupBox | wxStaticBox | Titled border group |
| Separator | GtkSeparator | QFrame (shape) | wxStaticLine | Horizontal/vertical line |
| Paned | GtkPaned | QSplitter | wxSplitterWindow | Resizable split |
| Stack | GtkStack | QStackedWidget | — | Switchable child (no tabs) |

### Buttons

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| Button | GtkButton | QPushButton | wxButton | Click to action |
| ToggleButton | GtkToggleButton | QPushButton (checkable) | wxToggleButton | Click to toggle state |
| CheckButton | GtkCheckButton | QCheckBox | wxCheckBox | Checkbox toggle |
| RadioButton | GtkRadioButton | QRadioButton | wxRadioButton | Radio group selection |

### Text

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| Label | GtkLabel | QLabel | wxStaticText | Read-only text |
| Entry | GtkEntry | QLineEdit | wxTextCtrl (single) | Single-line input |
| TextArea | GtkTextView | QPlainTextEdit | wxTextCtrl (multi) | Multi-line input |
| SpinButton | GtkSpinButton | QSpinBox | wxSpinButton | Numeric input with arrows |

### Selection

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| ComboBox | GtkComboBoxText | QComboBox | wxChoice / wxComboBox | Dropdown selection |
| ListBox | GtkListBox | QListWidget | wxListBox | Scrollable item list |
| TreeView | GtkTreeView / GtkColumnView | QTreeView / QTreeWidget | wxTreeCtrl | Hierarchical data |
| Menu | GtkMenu | QMenu | wxMenu | Popup/context menu |
| MenuBar | GtkMenuBar | QMenuBar | wxMenuBar | Top menu strip |
| Toolbar | GtkToolbar | QToolBar | wxToolBar | Icon button bar |

### Display

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| Image | GtkImage | QLabel (pixmap) | wxStaticBitmap | Display image |
| ProgressBar | GtkProgressBar | QProgressBar | wxGauge | Progress indication |
| StatusBar | GtkStatusbar | QStatusBar | wxStatusBar | Bottom status line |
| Spinner | GtkSpinner | QSpinner | wxActivityIndicator | Activity animation |

### Range

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| Scale | GtkScale | QSlider | wxSlider | Slider (continuous value) |
| Scrollbar | GtkScrollbar | QScrollBar | wxScrollBar | Manual scrollbar |

### Dialogs

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| FileDialog | GtkFileChooserDialog | QFileDialog | wxFileDialog | File picker |
| ColorDialog | GtkColorChooserDialog | QColorDialog | wxColourDialog | Color picker |
| FontDialog | GtkFontChooserDialog | QFontDialog | wxFontDialog | Font picker |
| MessageDialog | GtkMessageDialog | QMessageBox | wxMessageDialog | Alert/confirm/prompt |

### Other

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| Calendar | GtkCalendar | QCalendarWidget | wxCalendarCtrl | Date picker |
| Expander | GtkExpander | QGroupBox (checkable) | wxCollapsiblePane | Collapsible section |
| Link | GtkLinkButton | — | wxHyperlinkCtrl | Clickable URL |

### Count: 35 widgets

These are the widgets where we can write one spec and get faces in
GTK, Qt, and wxWidgets without any toolkit-specific compromises.

### What's NOT in the union

Widgets that only some toolkits have:

| Widget | Toolkits | Why excluded |
|--------|----------|-------------|
| FlowBox | GTK3/4, Qt (FlowLayout) | wxWidgets has WrapSizer but different semantics |
| Revealer | GTK3/4 only | Animation-specific, no Qt/wx equivalent |
| ActionBar | GTK3/4 only | Qt has QToolBar, wx has wxToolBar — use Toolbar |
| HeaderBar | GTK3/4 only | Qt has no CSD equivalent |
| SearchEntry | GTK3/4, Qt (QLineEdit+icon) | wxWidgets has wxSearchCtrl but platform-dependent |
| Switch | GTK3/4, Qt (QCheckBox styled) | wxWidgets has no native switch |
| Popover | GTK3/4 only | Qt has QMenu/QPopup, wx has wxPopupTransientWindow — different model |
| ColorButton | GTK3/4 only | Qt has QPushButton+QColorDialog, wx has wxColourPickerWidget |
| VolumeButton | GTK3/4 only | No Qt/wx equivalent |
| LevelBar | GTK3/4 only | Qt has no direct equivalent |

These can be added later as face-specific extensions or as new specs
when we have a second face that supports them.

## Missing from Facade (from all_widgets.md cross-toolkit analysis)

### High priority (common need)

| Widget | Description | Complexity |
|--------|-------------|------------|
| ColorPicker | Color chooser dialog | Low |
| FontPicker | Font chooser dialog | Low |
| WebView | Embedded web content | High |
| TreeView | Hierarchical list/table | High |
| Expander | Collapsible section | Low |

### Medium priority (nice to have)

| Widget | Description | Complexity |
|--------|-------------|------------|
| Paned | Resizable split pane | Medium |
| FlowBox | Auto-wrapping grid | Medium |
| Calendar | Date picker | Medium |
| MediaPlayer | Audio/video playback | High |
| Canvas/GL | Custom drawing area | High |
| Assistant | Wizard/stepper UI | Medium |

### Low priority (specialized)

| Widget | Description | Complexity |
|--------|-------------|------------|
| WebView | Browser engine | Very High |
| PrintPreview | Print dialog | Medium |
| Stack/Switcher | Page switcher | Low |
| InfoBar/Toast | Notification bar | Low |
| LevelBar | Battery/signal meter | Low |


## glow() — Universal Focus Indicator

A property that applies to **every visible widget**. Unlike `highlight`
which emphasises background, `glow()` is a transient visual cue that
directs the user's eye to a specific element. Think: tutorial overlays,
validation errors, "look here" moments.

### Purpose

- Tutorial mode: "Click this button next"
- Validation: "This field has an error"
- Onboarding: Guide user through first-run flow
- Notifications: "Something changed here"

### Properties

| Property | Type | Description |
|----------|------|-------------|
| `glow` | bool | Enable/disable glow effect |
| `glow_colour` | string | Glow colour (default: accent colour) |
| `glow_style` | string | "pulse", "border", "shadow", "outline" |

### Syntax

```
Button[ text("Next") glow(true) glow_style("pulse") ]
Entry[ placeholder("Name") glow(true) glow_colour("#ff0000") glow_style("border") ]
Label[ text("Important!") glow(true) glow_style("outline") ]
```

### Implementation

- GTK3/4: CSS `box-shadow` or `border` animation via `GtkCssProvider`
- Qt: `QGraphicsDropShadowEffect` or stylesheet
- wxWidgets: Custom paint or `wxEvtHandler` timer

### Scope

**Every visible widget.** This is intentionally universal — any widget
might need to attract attention. Unlike `highlight` (10 widgets, static
emphasis), `glow` is dynamic and context-driven.

### State model

Glow can be:
- **Static**: `glow(true)` in blueprint — always glowing
- **Runtime**: Logic sends `glow_state = "error"` — face enables glow
- **Timed**: Face auto-disables after N seconds (tutorial mode)

No new protocol needed — `glow` is a standard bool property, driven
by Var binding like any other property.


## TreeView — Hierarchical Data Display

> Status: Proposal — needs design
> Date: 2026-07-14
> Complexity: High

### What it does

Displays hierarchical data in a tree with columns. Think: file browser,
translation list, settings tree, process monitor.

```
▸ Applications
  ▸ groucho
    v0.2.7    groucho-admin-v0.2.7.face    [pinned]
    v0.2.4    groucho.face (was groucho-0.2.4.face)
  ▸ fonzie
    v0.2.2    fonzie.face                   [pinned]
  ▸ countdown
    v1.0      countdown.face
```

### Why it's hard

TreeView combines several complex features:
- **Tree data model** — parent/child/sibling relationships
- **Column definitions** — multiple columns, different types
- **Cell renderers** — text, icon, checkbox, progress per cell
- **Selection** — single, multi, range
- **Sorting** — click column header
- **Filtering** — show/hide rows
- **Editing** — inline cell edit
- **Virtual loading** — lazy load for 100k+ rows

No toolkit has a simple TreeView. GTK's GtkTreeView is 3000+ lines of
documentation. Qt's QTreeView is equally complex. This is a project, not
a widget.

### Design questions (need answers before implementing)

#### 1. Data model: How does Logic send tree data?

**Option A: Flat list with parent pointers**
```c
// Logic sends rows one at a time
facade_bind_send_var_string(b, "tree_add", "id=1,parent=0,text=Applications");
facade_bind_send_var_string(b, "tree_add", "id=2,parent=1,text=groucho");
facade_bind_send_var_string(b, "tree_add", "id=3,parent=2,text=v0.2.7");
```
Simple but verbose. Every row is a message.

**Option B: JSON-like structure**
```c
// Logic sends entire tree as JSON
const char *json = "[{name:'Applications',children:[{name:'groucho',children:[...]}]}]";
facade_bind_send_var_string(b, "tree_data", json);
```
Compact but needs JSON parser in face.

**Option C: Column-oriented**
```c
// Logic sends columns separately
facade_bind_send_var_string(b, "tree_names", "Applications,groucho,v0.2.7");
facade_bind_send_var_string(b, "tree_parents", "0,1,2");
facade_bind_send_var_string(b, "tree_values", ",,pinned");
```
Efficient for bulk updates but complex.

**Recommendation:** Option A (flat list with parent IDs). Simple, works
with existing Var protocol, easy to incremental update.

#### 2. Blueprint syntax: How are columns defined?

```
TreeView[
  columns("Name:expand,Version:80,Status:60")
  sort_column("Name")
  sort_order("ascending")
  onselect("on_tree_select")
  onedit("on_tree_edit")
]
```

- `columns` — comma-separated `name:width` pairs
- `sort_column` — default sort column
- `sort_order` — ascending/descending
- `onselect` — signal when selection changes
- `onedit` — signal when cell is edited

#### 3. Selection model

| Mode | Behaviour |
|------|-----------|
| `single` | One row selected at a time |
| `multi` | Ctrl+click to toggle, Shift+click for range |
| `browse` | Single selection, click to move |

Property: `select_mode("single")` on TreeView.

#### 4. Cell types

| Type | Renderer | Use case |
|------|----------|----------|
| `text` | Text label | Default, most columns |
| `icon` | Emoji/icon | Status indicators |
| `checkbox` | Toggle | Boolean flags |
| `progress` | Progress bar | Usage, completion |
| `link` | Clickable text | URLs, actions |

Column definition: `columns("Name:text,Status:icon,Used:progress")`

#### 5. Lazy loading (virtual model)

For large datasets (100k+ rows), face can't hold all data in memory.
Need on-demand loading:

```
// Logic tells TreeView total count
facade_bind_send_var_int(b, "tree_count", 100000);

// Face requests rows as user scrolls
// on_scroll(first_visible, last_visible) signal to Logic
// Logic sends requested rows back
```

This is a significant protocol extension. Defer to v2.

### Simplified v1 scope

**Defer:**
- Inline editing (v2)
- Lazy loading (v2)
- Drag and drop (v2) — conventions proposed in `drag_drop.md`
- Multi-column sorting (v2)

**Implement in v1:**
- Read-only tree display
- Single selection
- Column definitions (text only)
- Sort by clicking column header
- Expand/collapse nodes
- Var-driven data updates

### Wire protocol (v1)

No new opcodes needed. Use existing Var protocol:

```
// Clear tree
facade_bind_send_var_string(b, "tree_clear", "")

// Add row: id, parent_id, column_values...
facade_bind_send_var_string(b, "tree_add", "1,0,Applications")
facade_bind_send_var_string(b, "tree_add", "2,1,groucho")
facade_bind_send_var_string(b, "tree_add", "3,2,v0.2.7")

// Remove row
facade_bind_send_var_string(b, "tree_remove", "3")

// Update cell
facade_bind_send_var_string(b, "tree_update", "3,2,v0.2.8")
```

Face parses the comma-separated values and updates the tree model.

### Properties (v1)

| Property | Type | Description |
|----------|------|-------------|
| `columns` | string | Column definitions: "Name:expand,Version:80,Status:60" |
| `select_mode` | string | Selection mode: "single", "multi", "browse" |
| `sort_column` | string | Default sort column name |
| `sort_order` | string | "ascending" or "descending" |
| `onselect` | string | Signal on selection change |
| `onedit` | string | Signal on cell edit (v2) |
| `tooltip` | string | Hover text |
| `alt_text` | string | Accessibility |

### Face complexity

| Face | Widget | Lines (est.) |
|--------|--------|-------------|
| veneer | GtkTreeView + GtkTreeStore | 300-400 |
| flintlock | Custom tree render | 400-600 |
| waxeye | wxDataViewCtrl | 300-400 |

### Implementation order

1. Design data protocol (this proposal)
2. Implement in veneer first (reference)
3. Test with groucho translations list
4. Port to flintlock/waxeye
5. Add advanced features (editing, lazy load) in v2

### Use cases

- **Groucho translations**: List of translation entries with source, target, language
- **Groucho blueprints**: Tree of registered blueprints with versions
- **File browser**: Directory tree with files
- **Settings editor**: Hierarchical settings with values
- **Process monitor**: Process tree with CPU/memory


## TextArea sizing — no size story in the spec (2026-12-23)

The demonstrator hit this: the narration TextArea cannot be sized from
the face.

- `height` / `expandable` on TextArea are **rejected by lint** —
  `VALIDATE ERROR: property 'height' not allowed on widget 'TextArea'`.
  The allowed-props bitmap is generated from `spec/Widgets.d`, and
  TextArea's spec carries no size props (only text, alt_text, align,
  hint, wrap, tooltip, placeholder, onchange, muted, highlight).
- Growing the Window does **not** grow the box: veneer packs TextArea
  without expand (`pack_child`'s expand-by-default list is
  ScrolledViewport/Markdown only), so extra window height lands as
  dead space below the buttons. Measured 360 vs 420 — box unchanged.
- Demo workaround (accepted): make the copy fit the fixed ~6.5-line
  box — single line breaks, `height(480)`, A2 trimmed. Root cause
  deferred to the spec.

Request: give TextArea (and content panes generally) a legal sizing
story — either allow `height`/`expandable` on TextArea, or state in
the spec that content panes absorb leftover box space, and implement
that uniformly in every face.


## Widget specs: formalized, thorough, correct (→ Committee)

The TextArea gap is one instance of a class: **specs don't state
layout semantics**. What a complete widget spec should declare — with
every face deriving from that one authoritative source:

- allowed properties (already generated → `allowed_props.h` — good)
- size behaviour: natural size requested, whether it expands to
  absorb leftover box space, and the defaults
- what happens when the window gives more (or less) space than the
  content needs

Two divergences found the same day, both from missing/incorrect spec
text:

- **TextArea**: no size props, no expansion statement — veneer guesses
  with a hardcoded `gtk_widget_set_size_request(sw, -1, 120)`.
- **VSpacer**: spec says `expandable` **default true**
  (`W0010-VSpacer.spec`); veneer's `pack_child` defaults it to
  **false** when the prop is absent. One of them is wrong and nothing
  but reading both sides reveals it.

Task for the Committee: audit every widget spec for correctness and
completeness (properties, layout/size semantics, defaults,
cross-face expectations), reconcile against what the faces actually
do today, and keep `tools/make_validate.pl` regeneration as the
single source of truth.
