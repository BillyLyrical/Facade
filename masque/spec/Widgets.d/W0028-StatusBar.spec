Widget(
	id(28)
	name(StatusBar)
	properties(text datasource tooltip hint alt_text)
)
------------------------------------------------------------------------

### About

Auto-docked footer bar. Always at bottom of parent Window.

### Properties

- text: Status message.
- datasource: Logic variable name to auto-display.
- tooltip: Hover text.
- hint: Cosmetic tokens. "segments", "grippers".
- alt_text: Accessibility.

### Syntax Example

StatusBar(datasource("status_text"))
