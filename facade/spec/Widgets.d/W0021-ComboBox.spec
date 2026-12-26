Widget(
	id(21)
	name(ComboBox)
	properties(options selected align onchange muted highlight tooltip hint alt_text rows editable placeholder row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Dropdown selection. Opens popup on click.

### Properties

- options: Comma-separated choices.
- selected: Currently selected value.
- align: Text align when closed: "left", "center", "right". Default "left".
- onchange: Event slot on selection.
- muted: Bool. De-emphasize. Face dims opacity or secondary color.
- tooltip: Hover text.
- hint: Cosmetic tokens. "search" = search dropdown with GtkEntryCompletion.
- alt_text: Accessibility.
- rows: Integer. Visible items before scrolling. Default 8.
- editable: Bool. Allow typing to filter or enter custom values.
- placeholder: String. Text when nothing selected.

### Syntax Example

ComboBox(
    options("Small,Medium,Large")
    selected("Medium")
    rows(3)
    onchange("on_size_changed")
)
