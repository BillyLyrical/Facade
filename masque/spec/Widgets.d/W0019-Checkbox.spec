Widget(
	id(19)
	name(Checkbox)
	properties(text checked alignment onchange tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

Binary toggle with label. Spacebar/Enter toggles when focused.

### Properties

- text: Label beside checkbox.
- checked: Bool. Current state. Default false.
- alignment: Label position: "left", "right". Default "left".
- onchange: Event slot on toggle.
- tooltip: Hover text.
- hint: Cosmetic tokens. "bold", "danger".
- alt_text: Accessibility.

### Syntax Example

Checkbox(text("Enable logging") checked(false) onchange("on_toggle"))
