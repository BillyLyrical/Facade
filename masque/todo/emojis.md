# Emojis as GUI Primitives

> Status: Proposal — under discussion
> Date: 2026-07-11

## Principle

Emojis are legitimate GUI elements. Not decoration — primitives. Where the
alternative is shipping icon assets (PNG/SVG/icon fonts), emojis replace them
with universal Unicode glyphs that every system renders, scale with text, and
cost zero bytes of asset.

The user hates emojis. This is the one place they're the right tool.

## Why Emojis Work as GUI Primitives

| Property | Detail |
|----------|--------|
| Universal | Every OS, every toolkit, every font renders them |
| Scalable | Vector glyphs — crisp at any size, any DPI |
| Zero assets | No PNG, no SVG, no icon font — just Unicode |
| Scale-invariant | They're text — they swell, zoom, and scale with `em` sizing |
| Instantly readable | 🔒 means locked. Everyone knows. No tooltip needed. |
| Accessible | Screen readers announce them by name ("lock", "warning") |

## Widget Candidates

### Tier 1 — Best candidates (replace icon assets)

| Widget | Emoji use | Current cost | Emoji cost |
|--------|-----------|-------------|------------|
| **StatusBar** | Status indicators: ✅ ⚠️ ❌ | Custom icon set (3+ SVGs) | 3 Unicode chars |
| **Button** | Icon buttons: 💾 ↩️ ↪️ 🗑️ 📋 ✂️ | Icon assets per action | Zero |
| **MenuItem** | Menu icons: 📂 ✏️ ❓ ⚙️ | Icon assets per menu | Zero |
| **ToolItem** | Toolbar icons: ↩️ ↪️ 💾 🗑️ | Icon assets per tool | Zero |
| **Error** | Severity: ❌ ⚠️ ℹ️ | Custom error icons | 3 Unicode chars |

**Note:** Some toolkits (GTK, Qt) provide their own checkbox/radio/combobox assets
(native checkmarks, radio dots, dropdown arrows). We do NOT replace those — toolkit
defaults look correct on each platform. Emojis are for cases where Masque would
otherwise need to ship its own icon assets.

### Tier 2 — Useful in specific contexts

| Widget | Emoji use | Context |
|--------|-----------|---------|
| **Link** | External indicator: 🔗 ↗ | After link text |
| **Stepper** | Arrow buttons: ⬆️ ⬇️ | Instead of button assets |
| **Slider** | Context icons: 🔇 🔊 🌑 ☀️ | Volume, brightness |
| **FilePicker** | File type: 📄 📁 📂 | File list icons |
| **Notebook/Tab** | Tab actions: ✕ ⚙️ | Close, settings |
| **ProgressBar** | Activity: ⏳ | During indeterminate progress |

### Not candidates

| Widget | Why not |
|--------|---------|
| Box, Grid, Separator, Spacer | Pure layout, no icons needed |
| Label, Entry, TextArea | Text content, not iconography |
| Window, Dialog | Chrome handled by OS/toolkit |
| App, Blueprint, Var, Macro, Swell | Non-rendering widgets |
| Image | Displays actual images, not emoji substitutes |
| ComboBox | Dropdown arrow is a toolkit widget |

## Emoji Sets for Common Actions

### Status (StatusBar, Error)

| Meaning | Emoji | Unicode |
|---------|-------|---------|
| Success / OK | ✅ | U+2705 |
| Warning | ⚠️ | U+26A0 |
| Error | ❌ | U+274C |
| Info | ℹ️ | U+2139 |
| Loading | ⏳ | U+23F3 |

### Actions (Button, MenuItem, ToolItem)

| Action | Emoji | Unicode |
|--------|-------|---------|
| Save | 💾 | U+1F4BE |
| Undo | ↩️ | U+21A9 |
| Redo | ↪️ | U+1F501 |
| Delete | 🗑️ | U+1F5D1 |
| Copy | 📋 | U+1F4CB |
| Cut | ✂️ | U+2702 |
| Paste | 📄 | U+1F4C4 |
| Edit | ✏️ | U+270F |
| Search | 🔍 | U+1F50D |
| Settings | ⚙️ | U+2699 |
| Help | ❓ | U+2753 |
| Open | 📂 | U+1F4C2 |
| Close | ✕ | U+2715 |
| Add | ➕ | U+2795 |
| Remove | ➖ | U+2796 |
| Refresh | 🔄 | U+1F504 |
| Lock | 🔒 | U+1F512 |
| Unlock | 🔓 | U+1F513 |

### Navigation

| Direction | Emoji | Unicode |
|-----------|-------|---------|
| External link | 🔗 | U+1F517 |
| Open in new | ↗ | U+2197 |
| Back | ◀ | U+25C0 |
| Forward | ▶ | U+25B6 |

### File types (FilePicker)

| Type | Emoji | Unicode |
|------|-------|---------|
| File | 📄 | U+1F4C4 |
| Folder | 📁 | U+1F4C1 |
| Folder open | 📂 | U+1F4C2 |
| Image | 🖼️ | U+1F5BC |
| Audio | 🎵 | U+1F3B5 |
| Video | 🎬 | U+1F3AC |

## Implementation Notes

- Emojis are rendered as **text** by the facade's text engine — no special code needed
- They scale with `em` sizing — swell, zoom, and DPI adaptation work automatically
- They participate in the normal text layout — no special positioning required
- Accessibility: screen readers announce emoji by Unicode name ("lock", "warning")
- Fallback: if a system doesn't render an emoji, the text engine shows a placeholder glyph (□)

## Design Rule

**Use Emoji widget where the alternative is an icon asset.** Don't use emojis for:
- Decorative purposes (user hates them)
- Cases where a custom icon conveys specific meaning (company logo)
- Cases where the toolkit provides a better default (dropdown arrow, scrollbar)

The test: "Would this need a PNG/SVG to look right?" If yes, use an Emoji widget.

## Emoji Widget

`Emoji` is a **widget**, not a text value. Three properties make it a widget:

| Property | What it means | Why it matters |
|----------|--------------|----------------|
| **clickable** | `onclick` signal | Interactive — sends signals to Logic, like Button |
| **colourable** | Tint/stroke colour | Styled — not just a monochrome glyph |
| **stateful** | State → different emoji | 🔒↔🔓, ✅↔❌, ▶↔⏸ — toggle, not static |

A `Label[ text("🔒") ]` is read-only text. An `Emoji` is an interactive element.

### Properties

| Property | Type | Description |
|----------|------|-------------|
| `char` | string | The emoji character(s) to display (e.g., `"🔒"`, `"✅"`, `"💾"`) |
| `size` | number + unit | Size in du/em, independent of surrounding text |
| `colour` | colour | Tint/stroke colour |
| `onclick` | string | Signal name sent to Logic on click |
| `tooltip` | string | Hover text |
| `alt_text` | string | Accessibility description ("lock icon", "save button") |

### Examples

```
# Static icon — no interaction
Emoji[ char("📁") size(32) ]

# Clickable action button
Emoji[ char("💾") size(24) onclick("save") tooltip("Save") ]

# Stateful toggle — bind to a Var
Var[ bind("lock_state") default("locked") ]
Emoji[
  char("🔒") size(24)
  onclick("toggle_lock")
  tooltip("Lock")
  alt_text("Lock toggle")
]

# Status indicator — logic sets the emoji
Var[ bind("status") default("ok") ]
Emoji[ char("✅") size(20) colour("#28a745") ]

# Colourable
Emoji[ char("⚠️") size(24) colour("#ffc107") ]

# In a StatusBar
StatusBar[
  Emoji[ char("✅") size(16) ] Label[ text("Ready") ]
]
```

### State Model

Emoji state is driven by **Var binding** via the existing IPC pipeline:

1. Logic sets a variable: `status = "ok"` or `status = "error"`
2. Blueprint maps states to emojis: `states("ok:✅,error:❌,warning:⚠️")`
3. Emoji reads the Var value, displays the mapped emoji
4. On click, sends signal to Logic, Logic updates the Var, Emoji updates

The `char` value arrives via `MSG_FACE_VAR_SET` — same pipeline as any other
variable. No new protocol. The Emoji can be:

- **Static**: `Emoji[ char("🔒") ]` — set at blueprint time
- **i18n**: `Emoji[ char(@status_icon) ]` — translated per locale
- **Runtime**: Logic sends `status = "❌"` — facade updates the glyph
- **Toggled**: Logic sends `status = "🔓"` — stateful toggle

This keeps the widget simple and the logic in the app where it belongs.

### Not a New Concept

Emoji is a **lightweight Button that renders a glyph instead of text**. It
inherits Button's signal model (`onclick`) but strips the chrome — no border,
no background, no padding. Just a clickable, colourable, stateful pictograph.

## Widget Inventory

Full list from `masque/spec/Widgets.d/` (32 widgets):

### Non-rendering / metadata
| # | Widget | Purpose |
|---|--------|---------|
| -1 | Blueprint | Compile-time meta container (i18n, language) |
| -2 | Macro | Compile-time macro, resolved by parser |
| 0 | END | Terminator opcode |
| 4 | Var | Non-rendering binding (Logic variable ↔ Facade property) |
| 1 | Error | Parser-synthesized error display |

### Root / Window
| # | Widget | Purpose |
|---|--------|---------|
| 2 | App | Root container, passthrough, multiple Windows |
| 3 | Window | Top-level display surface |

### Layout
| # | Widget | Purpose |
|---|--------|---------|
| 5 | Box | Linear layout (horizontal/vertical) |
| 7 | ScrolledViewport | Scrollable container |
| 8 | Notebook | Tabbed container |
| 9 | HSpacer | Horizontal spring |
| 10 | VSpacer | Vertical spring |
| 29 | Grid | 2D layout with row/column spanning |

### Display (non-interactive)
| # | Widget | Purpose |
|---|--------|---------|
| 6 | Label | Read-only text display |
| 11 | Image | Image display |
| 12 | Separator | Visual divider |
| 22 | ProgressBar | Progress indicator |

### Input (interactive)
| # | Widget | Purpose |
|---|--------|---------|
| 13 | Link | Clickable text → URL |
| 14 | Entry | Single-line text input |
| 15 | TextArea | Multiline text input |
| 16 | Stepper | Increment/decrement control |
| 17 | Slider | Continuous value input |
| 18 | Button | Clickable action |
| 19 | Checkbox | Binary toggle |
| 20 | Radio | One-of-N selection |
| 21 | ComboBox | Dropdown selection |

### Chrome (menus, toolbar, status)
| # | Widget | Purpose |
|---|--------|---------|
| 23 | MenuBar | Top-dock menu bar |
| 24 | Menu | Dropdown/submenu |
| 25 | MenuItem | Menu action item ✅ has `icon` |
| 26 | Toolbar | Icon button row |
| 27 | ToolItem | Toolbar action item ✅ has `icon` |
| 28 | StatusBar | Bottom-dock status bar |

### Widgets that SHOULD get `icon` property

| Widget | Current | Why add `icon` |
|--------|---------|----------------|
| Button | `text`, `onclick` | Icon buttons (💾 Save, 🗑️ Delete) |
| MenuItem | has `icon` ✅ | Already covered |
| ToolItem | has `icon` ✅ | Already covered |
| StatusBar | `text`, `datasource` | Status icons (✅ ⚠️ ❌) |
| Error | `text`, `alt_text` | Severity icons (❌ ⚠️ ℹ️) |
| Label | `text` | Optional leading icon |
| MenuItem | has `icon` ✅ | Already covered |
