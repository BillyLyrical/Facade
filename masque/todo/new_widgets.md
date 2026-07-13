A place for AIs (and Users) to put requests, suggestions, plans etc for new widgets and properties.
Just append ideas here while you're busy doing something else.
This is so they don't get distracted from their current tasks.
Periodically we'll come through and sort/reprioritize this file.


FontPicker — would simplify the font entry (currently manual path typing)

Expander — could collapse sections within tabs

TreeView — for the translations list (currently ComboBox with comma-sep

does Label[] need a name() ?  why?


## Traffic throttle policy (groucho-configurable)

masqued should rate-limit var updates and message sizes per-app.
Policy table in DB: max_var_updates/sec, max_payload_bytes, burst_limit.
Groucho admin UI to configure per-app. Prevents any single app from
flooding the IPC pipe (especially over ssh -X where X11 compounds it).
Fonzie's 128/type cap is the first instance of this pattern.


macro.md
Filepicker macro


emojis.md
Emoji widget - new widget spec


title_widget.md

Swell[] widget - new widget spec for SqueezeBox
(proposal in masque/todo/window_sizing.md)


## V1 Widget Union — GTK3, GTK4, Qt, wxWidgets

Widgets that all four toolkits have. This is the reasonable v1 target.
If we implement these, veneer (GTK) can render them, and a Qt or
wxWidgets facade could too without spec changes.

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

These are the widgets where we can write one spec and get facades in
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

These can be added later as facade-specific extensions or as new specs
when we have a second facade that supports them.

## Missing from Masque (from all_widgets.md cross-toolkit analysis)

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
