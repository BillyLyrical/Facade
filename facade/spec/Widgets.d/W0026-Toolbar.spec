Widget(
	id(26)
	name(Toolbar)
properties(hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Icon button row below MenuBar. Contains ToolItem children. Horizontal layout.

### Properties

- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

Toolbar()[
    ToolItem(text("New") signal("file_new") icon("document-new"))
    ToolItem(text("Save") signal("file_save") icon("document-save"))
]
