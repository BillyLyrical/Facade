Widget(
	id(27)
	name(ToolItem)
	properties(text signal icon bold italic strikethrough underline muted highlight heft hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Child of Toolbar. Action item with icon and signal.

### Properties

- text: Label text.
- signal: Event slot name dispatched to Logic.
- icon: Icon identifier.
- bold: Bool. Bold text weight.
- italic: Bool. Italic text style.
- strikethrough: Bool. Strikethrough decoration.
- muted: Bool. De-emphasize.
- heft: Quantized visual weight. "small" (0.8x), "large" (1.2x).
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

ToolItem(text("New") signal("file_new") icon("document-new"))
