Widget(
	id(24)
	name(Menu)
	properties(text hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Dropdown or submenu. Child of MenuBar or MenuItem. Contains MenuItem children.

### Properties

- text: Menu label.
- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

Menu(text("File"))[
    MenuItem(text("New") signal("file_new"))
    MenuItem(text("Save") signal("file_save"))
]
