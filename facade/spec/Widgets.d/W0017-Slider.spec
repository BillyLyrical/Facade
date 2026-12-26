Widget(
	id(17)
	name(Slider)
	properties(value min max orientation tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Continuous value input along an axis. Thumb dragged along track.

### Properties

- value: Current position (float).
- min: Minimum. Default 0.0.
- max: Maximum. Default 1.0.
- orientation: "horizontal" or "vertical". Default "horizontal".
- tooltip: Hover text.
- hint: Cosmetic tokens. "filled", "discrete" (snaps to integer steps).
- alt_text: Accessibility.

### Syntax Example

Slider(min(0) max(100) value(50) orientation("horizontal"))
