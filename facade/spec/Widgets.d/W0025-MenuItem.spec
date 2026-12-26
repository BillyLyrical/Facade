Widget(
	id(25)
	name(MenuItem)
	properties(text signal icon checked bold italic strikethrough underline muted highlight heft hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Action item in a Menu. Fires a signal to Logic on activation.

### Properties

- text: Label text.
- signal: Event slot name dispatched to Logic.
- icon: Icon identifier.
- checked: Bool. Toggle state for checkable items.
- bold: Bool. Bold text weight.
- italic: Bool. Italic text style.
- strikethrough: Bool. Strikethrough decoration.
- muted: Bool. De-emphasize.
- heft: Quantized visual weight. "small" (0.8x), "large" (1.2x).
- hint: Cosmetic tokens. "separator" = draws divider line instead of item.
- alt_text: Accessibility.

### Syntax Example

MenuItem(text("Save") signal("file_save") icon("document-save"))
