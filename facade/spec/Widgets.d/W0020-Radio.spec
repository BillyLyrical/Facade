Widget(
	id(20)
	name(Radio)
	properties(text value checked align onchange bold italic strikethrough underline muted highlight heft tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

One-of-N selection. Multiple Radio widgets sharing the same Var binding form a group. Face enforces mutual exclusion.

### Properties

- text: Label beside radio button.
- value: Value submitted when selected.
- checked: Bool. Whether this option is selected.
- align: Label position: "left", "right". Default "left".
- onchange: Event slot on selection.
- bold: Bool. Bold text weight.
- italic: Bool. Italic text style.
- strikethrough: Bool. Strikethrough decoration.
- muted: Bool. De-emphasize.
- heft: Quantized visual weight. "small" (0.8x), "large" (1.2x).
- tooltip: Hover text.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

Box(orientation("vertical"))
    Radio(text("Small") value("small") Var[ bind("size") default("medium") ])
    Radio(text("Medium") value("medium") Var[ bind("size") default("medium") ])
    Radio(text("Large") value("large") Var[ bind("size") default("medium") ])
)
