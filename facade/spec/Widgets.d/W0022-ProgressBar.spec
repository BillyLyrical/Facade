Widget(
	id(22)
	name(ProgressBar)
	properties(value orientation text tooltip hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Visual progress indicator. Non-interactive.

### Properties

- value: Progress (float 0.0–1.0). Default 0.0.
- orientation: "horizontal" or "vertical". Default "horizontal".
- text: Label beside bar.
- tooltip: Hover text.
- hint: Cosmetic tokens. "indeterminate" = animated pulsing, "striped" = striped pattern.
- alt_text: Accessibility.

### Syntax Example

ProgressBar(value(0.75) text("Uploading..."))
