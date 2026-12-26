Widget(
	id(23)
	name(MenuBar)
	properties(hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Top-dock menu bar. Contains Menu children which contain MenuItem children. Text labels, horizontal layout.

### Properties

- hint: Cosmetic tokens.
- alt_text: Accessibility.

### Syntax Example

MenuBar()[
    Menu(text("File"))[
        MenuItem(text("New") signal("file_new"))
        MenuItem(text("Open") signal("file_open"))
    ]
    Menu(text("Edit"))[
        MenuItem(text("Undo") signal("edit_undo"))
    ]
]
