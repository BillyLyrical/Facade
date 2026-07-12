Widget(
	id(6)
	name(Label)
	properties(name text alignment wrap tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

Read-only text display. Non-interactive, bypassed by tab-focus.

Without wrap: single-line, expands or clips. With wrap: word-boundary line breaks.

### Properties

- name: Widget identifier for Var binding and signal routing.
- text: Display characters.
- alignment: "left", "center", "right". Default "left".
- wrap: Bool. Word-boundary wrapping. Default false.
- tooltip: Hover text.
- hint: "heading", "monospace", "muted".
- alt_text: Accessibility.

### Syntax Example

Label(text("Status: OK") hint("muted"))
