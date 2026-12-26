Widget(
	id(15)
	name(TextArea)
	properties(text placeholder align wrap onchange muted highlight tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Multiline text input. Vertical scrollbar when content exceeds height.

### Properties

- text: Current content.
- placeholder: Ghost text.
- align: "left", "center", "right". Default "left".
- wrap: Bool. Word-boundary wrapping. Default true.
- onchange: Event slot on change.
- muted: Bool. De-emphasize. Face dims opacity or secondary color.
- tooltip: Hover text.
- hint: Cosmetic tokens. "monospace", "readonly", "code".
- alt_text: Accessibility.

### Syntax Example

TextArea(wrap(true) placeholder("Notes...") onchange("on_notes_changed"))
