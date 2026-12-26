Widget(
	id(16)
	name(Stepper)
	properties(value min max step numeric tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Increment/decrement control. Two buttons (−/+) flanking a numeric display. Also accepts direct keyboard input.

### Properties

- value: Current value (float).
- min: Floor (float).
- max: Ceiling (float).
- step: Increment size. Default 1.0.
- numeric: Bool. Default true.
- tooltip: Hover text.
- hint: Cosmetic tokens. "compact", "labeled".
- alt_text: Accessibility.

### Syntax Example

Stepper(min(0) max(100) step(1) value(50))
