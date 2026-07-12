Widget(
	id(21)
	name(ComboBox)
	properties(options selected alignment onchange muted tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

Dropdown selection. Opens popup on click.

### Properties

- options: Comma-separated choices.
- selected: Currently selected value.
- alignment: Text alignment when closed: "left", "center", "right". Default "left".
- onchange: Event slot on selection.
- muted: Bool. De-emphasize. Facade dims opacity or secondary color.
- tooltip: Hover text.
- hint: Cosmetic tokens. "editable" = allow typed filtering, "search" = search dropdown.
- alt_text: Accessibility.

### Syntax Example

ComboBox(options("Small,Medium,Large") selected("Medium") onchange("on_size_changed"))
