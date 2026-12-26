Widget(
	id(18)
	name(Button)
	properties(text onclick bold italic strikethrough underline muted highlight heft tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Clickable action control. Dispatches a named signal to Logic on activation.

Interactive: participates in tab-focus loop. Space/Enter triggers click. Visual states: normal, hovered, focused, active, disabled. Text centred by default.

### Properties

- text: Label text on button face.
- onclick: Event slot name dispatched to Logic.
- bold: Bool. Bold text weight.
- italic: Bool. Italic text style.
- strikethrough: Bool. Strikethrough decoration.
- muted: Bool. De-emphasize.
- heft: Quantized visual weight. "small" (0.8x), "large" (1.2x).
- tooltip: Hover text.
- hint: Cosmetic tokens. "default" = primary accent, "flat" = minimal borders, "danger" = destructive warning.
- alt_text: Accessibility.

### Syntax Example

Button(text("Apply") onclick("apply_settings") hint("default"))
