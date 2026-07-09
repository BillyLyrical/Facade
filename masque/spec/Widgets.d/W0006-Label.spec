Widget(
	id(6)
	name(Label)
	properties(text alignment wrap tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

Read-only text display. Non-interactive, bypassed by tab-focus.

Without wrap: single-line, expands or clips. With wrap: word-boundary line breaks.

### Properties

- text: Display characters.
- alignment: "left", "center", "right". Default "left".
- wrap: Bool. Word-boundary wrapping. Default false.
- tooltip: Hover text.
- hint: "heading", "monospace", "muted".
- alt_text: Accessibility.

### Syntax Example

Label(text("Status: OK") hint("muted"))
