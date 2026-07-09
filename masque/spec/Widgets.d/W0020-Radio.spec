Widget(
	id(20)
	name(Radio)
	properties(text value checked alignment onchange tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

One-of-N selection. Multiple Radio widgets sharing the same Var binding form a group. Facade enforces mutual exclusion.

### Properties

- text: Label beside radio button.
- value: Value submitted when selected.
- checked: Bool. Whether this option is selected.
- alignment: Label position: "left", "right". Default "left".
- onchange: Event slot on selection.
- tooltip: Hover text.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

Box(orientation("vertical"))
    Radio(text("Small") value("small") Var[ bind("size") default("medium") ])
    Radio(text("Medium") value("medium") Var[ bind("size") default("medium") ])
    Radio(text("Large") value("large") Var[ bind("size") default("medium") ])
)
