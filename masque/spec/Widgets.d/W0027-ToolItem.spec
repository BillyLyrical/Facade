Widget(
	id(27)
	name(ToolItem)
	properties(text signal icon hint alt_text)
)
------------------------------------------------------------------------

### About

Child of Toolbar. Action item with icon and signal.

### Properties

- text: Label text.
- signal: Event slot name dispatched to Logic.
- icon: Icon identifier.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

ToolItem(text("New") signal("file_new") icon("document-new"))
