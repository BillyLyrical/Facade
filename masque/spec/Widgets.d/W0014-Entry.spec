Widget(
	id(14)
	name(Entry)
	properties(text placeholder password numeric onchange tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

Single-line text input. Handles selection, clipboard, drag-select, double-click word select. Horizontal overflow scrolls.

### Properties

- text: Current or initial value.
- placeholder: Ghost text when empty.
- password: Bool. Mask input with dots. Default false.
- numeric: Bool. Intercept non-numeric keys. Default false.
- onchange: Event slot on modify or Enter.
- tooltip: Hover text.
- hint: Cosmetic tokens. "flat-edges", "search-icon".
- alt_text: Accessibility.

### Syntax Example

Entry(placeholder("Enter name...") onchange("on_name_changed"))
