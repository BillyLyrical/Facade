Widget(
	id(28)
	name(StatusBar)
	properties(text datasource bold italic strikethrough underline muted highlight heft tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Auto-docked footer bar. Always at bottom of parent Window.

### Properties

- text: Status message.
- datasource: Logic variable name to auto-display.
- bold: Bool. Bold text weight.
- italic: Bool. Italic text style.
- strikethrough: Bool. Strikethrough decoration.
- muted: Bool. De-emphasize.
- heft: Quantized visual weight. "small" (0.8x), "large" (1.2x).
- tooltip: Hover text.
- hint: Cosmetic tokens. "segments", "grippers".
- alt_text: Accessibility.

### Syntax Example

StatusBar(datasource("status_text"))
