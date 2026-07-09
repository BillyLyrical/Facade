Widget(
	id(18)
	name(Button)
	properties(text onclick tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

Clickable action control. Dispatches a named signal to Logic on activation.

Interactive: participates in tab-focus loop. Space/Enter triggers click. Visual states: normal, hovered, focused, active, disabled. Text centred by default.

### Properties

- text: Label text on button face.
- onclick: Event slot name dispatched to Logic.
- tooltip: Hover text.
- hint: Cosmetic tokens. "default" = primary accent, "flat" = minimal borders, "danger" = destructive warning.
- alt_text: Accessibility.

### Syntax Example

Button(text("Apply") onclick("apply_settings") hint("default"))
