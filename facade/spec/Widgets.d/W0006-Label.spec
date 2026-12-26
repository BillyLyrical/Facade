Widget(
	id(6)
	name(Label)
	properties(name text align wrap bold italic strikethrough underline muted highlight heft tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Read-only text display. Non-interactive, bypassed by tab-focus.

Without wrap: single-line, expands or clips. With wrap: word-boundary line breaks.

### Properties

- name: Widget identifier for Var binding and signal routing.
- text: Display characters.
- align: "left", "center", "right". Default "left".
- wrap: Bool. Word-boundary wrapping. Default false.
- tooltip: Hover text.
- bold: Bool. Bold text weight.
- italic: Bool. Italic text style.
- strikethrough: Bool. Strikethrough decoration.
- muted: Bool. De-emphasize. Face dims opacity or secondary color.
- heft: Quantized visual weight. "small" (0.8x), "large" (1.2x).
- hint: "heading", "monospace", "muted".
- alt_text: Accessibility.

### Syntax Example

Label(text("Status: OK") hint("muted"))
