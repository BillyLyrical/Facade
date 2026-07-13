# New Widgets & Properties — Facade Implementation Checklist

Track what needs implementing in each facade after spec pipeline runs.

## ComboBox Enhancements (P0053-rows, P0054-editable, P0055-placeholder)

### veneer (GTK3)
- [ ] `rows`: Set popup height via `gtk_list_store` + height request on popup window
- [ ] `editable`: Switch between GtkComboBoxText (non-editable) and GtkComboBox with GtkEntry (editable)
- [ ] `placeholder`: Call `gtk_combo_box_set_placeholder_text()` (GTK 3.6+)

### rapture (Raylib)
- [ ] `rows`: Limit visible items in custom dropdown render
- [ ] `editable`: Custom text input overlay on dropdown
- [ ] `placeholder`: Render placeholder text when nothing selected

### waxeye (wxWidgets)
- [ ] `rows`: Set popup size via `SetPopupControl()` + `SetBestSize()`
- [ ] `editable`: Switch between wxChoice (non-editable) and wxComboBox (editable)
- [ ] `placeholder`: wxWidgets 3.1+ `SetPlaceholder()` or custom draw

---

## Keyboard Mnemonics (`{X}` syntax in text)

No spec change. Facades parse `{X}` in text properties and convert to
toolkit-native mnemonic format.

**Syntax:** `{S}end` → Alt+S focuses/activates this widget

**Conversion:**
- GTK3/4: `{S}` → `_S` (gtk_button_new_with_mnemonic)
- Qt: `{S}` → `&S` (QPushButton("&Send"))
- wxWidgets: `{S}` → `&S` (wxButton("&Send"))

**Affected widgets:** Button, MenuItem, Checkbox, Radio, Label (focus target for Entry)

**Pattern:** `{` char `}` — any single character A-Z, a-z, 0-9

### veneer (GTK3)
- [ ] Parse `{X}` in text property, extract mnemonic char
- [ ] Button: use `gtk_button_new_with_mnemonic()` instead of `_with_label()`
- [ ] MenuItem: use `gtk_menu_item_new_with_mnemonic()`
- [ ] Checkbox/Radio: use `_with_mnemonic()` variants
- [ ] Label: use `gtk_label_new_with_mnemonic()` + `gtk_label_set_mnemonic_widget()` for Entry

### rapture (Raylib)
- [ ] Parse `{X}` in text, render mnemonic with underline

### waxeye (wxWidgets)
- [ ] Parse `{X}` in text, convert to `&X` format

---

## Emoji Widget (W0032)

Lightweight Button that renders a Unicode glyph. Properties: char, size, colour, onclick, tooltip, alt_text.

### veneer (GTK3)
- [ ] Create `w_emoji()` in widget.c — render as GtkLabel with large font
- [ ] Handle `char` property — set label text to emoji
- [ ] Handle `size` property — set font size via Pango attributes
- [ ] Handle `colour` property — set text colour via GtkCssProvider or Pango
- [ ] Handle `onclick` — connect clicked signal (use event box or GtkButton wrapper)
- [ ] Handle `tooltip` — `gtk_widget_set_tooltip_text()`
- [ ] Handle `alt_text` — `gtk_widget_set_name()` for accessibility
- [ ] Add to dispatch table: `[WIDGET_EMOJI] = w_emoji`

### rapture (Raylib)
- [ ] Render emoji glyph using Raylib text functions
- [ ] Handle size, colour, click detection

### waxeye (wxWidgets)
- [ ] Render as wxStaticText with large font, wrap in wxButton if clickable
- [ ] Handle size, colour, click event

---

## Underline Property (P0059)

Bool. Same pattern as bold. Added to: Label, Button, Checkbox, Radio, MenuItem, ToolItem, StatusBar.

### veneer (GTK3)
- [ ] Add `ph_underline()` handler — apply PANGO_UNDERLINE_SINGLE attribute
- [ ] Add to `prop_handlers[]`: `[PROP_UNDERLINE] = ph_underline`

### rapture (Raylib)
- [ ] Render underlined text

### waxeye (wxWidgets)
- [ ] Use wxTEXT_ATTR_UNDERLINE

---

## Highlight Property (P0060)

Bool. Opposite of muted — emphasises background. Same 10 widgets as muted: Label, Entry, TextArea, Button, Checkbox, Radio, ComboBox, MenuItem, ToolItem, StatusBar.

### veneer (GTK3)
- [ ] Add `ph_highlight()` handler — lighten background via Pango attribute or CSS
- [ ] Add to `prop_handlers[]`: `[PROP_HIGHLIGHT] = ph_highlight`

### rapture (Raylib)
- [ ] Draw highlighted background behind widget

### waxeye (wxWidgets)
- [ ] Set background colour to highlight colour

---

## Title Widget (W0033)

Prominent text display for headers, countdowns, clocks. Properties: text, font, style, size, colour, bg_colour, align, effect, speed.

### veneer (GTK3)
- [ ] Create `w_title()` — render as GtkLabel with Pango font attributes
- [ ] Handle `font` — map font types to Pango font descriptions
- [ ] Handle `style` — apply PANGO_WEIGHT_BOLD, PANGO_STYLE_ITALIC
- [ ] Handle `size` — set font size via PANGO_ATTR_FONT_DESC
- [ ] Handle `colour` — set text colour via Pango or CSS
- [ ] Handle `bg_colour` — set widget background via GtkCssProvider
- [ ] Handle `align` — set label alignment
- [ ] Handle `effect` — flashing: g_timeout_add() toggle, marquee: scrolling container, drop_shadow: CSS text-shadow
- [ ] Handle `speed` — control animation timing
- [ ] Add to dispatch table: `[WIDGET_TITLE] = w_title`

### rapture (Raylib)
- [ ] Map font types to Raylib font loading
- [ ] Implement effects: flashing via alpha toggle, marquee via offset animation, drop shadow via offset text draw

### waxeye (wxWidgets)
- [ ] Map font types to platform font APIs
- [ ] Implement effects where supported

---

## Expander Widget (W0034)

Collapsible section. Click header to show/hide content. Properties: text, expanded, onchange, tooltip, alt_text.

### veneer (GTK3)
- [ ] Create `w_expander()` — use `gtk_expander_new()` + `build_children()`
- [ ] Handle `expanded` — `gtk_expander_set_expanded()`
- [ ] Handle `onchange` — connect `notify::expanded` signal
- [ ] Add to dispatch table: `[WIDGET_EXPANDER] = w_expander`

### rapture (Raylib)
- [ ] Custom collapsible panel with toggle button

### waxeye (wxWidgets)
- [ ] Use `wxCollapsiblePane`

---

*Append new items below this line when adding more widgets/properties.*
