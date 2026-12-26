Widget(
	id(19)
	name(Checkbox)
	properties(text checked align onchange bold italic strikethrough underline muted highlight heft tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Binary toggle with label. Spacebar/Enter toggles when focused.

### Properties

- text: Label beside checkbox.
- checked: Bool. Current state. Default false.
- align: Label position: "left", "right". Default "left".
- onchange: Event slot on toggle.
- bold: Bool. Bold text weight.
- italic: Bool. Italic text style.
- strikethrough: Bool. Strikethrough decoration.
- muted: Bool. De-emphasize.
- heft: Quantized visual weight. "small" (0.8x), "large" (1.2x).
- tooltip: Hover text.
- hint: Cosmetic tokens. "bold", "danger".
- alt_text: Accessibility.

### Syntax Example

Checkbox(text("Enable logging") checked(false) onchange("on_toggle"))
